#include "boardcontroller.h"
#include "inksmoothing.h"

#include <QFileInfo>
#include <QBuffer>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

namespace {
Stroke makeStroke(const QString &id, const QPointF &origin, qreal width = 3.2, bool highlighter = false)
{
    Stroke stroke;
    stroke.id = id;
    stroke.origin = origin;
    stroke.brush.color = highlighter ? QColor(QStringLiteral("#F4CC36")) : QColor(QStringLiteral("#25272B"));
    stroke.brush.width = width;
    stroke.brush.opacity = highlighter ? 0.34 : 1.0;
    stroke.brush.highlighter = highlighter;
    stroke.samples = {
        {QPointF(0, 0), 0.25F, 0},
        {QPointF(20, 4), 0.75F, 12},
        {QPointF(40, 0), 0.5F, 25},
    };
    return stroke;
}

ImageObject makeImageObject(const QString &id)
{
    QImage pixels(160, 90, QImage::Format_ARGB32_Premultiplied);
    pixels.fill(QColor(QStringLiteral("#B9D9F2")));
    for (int x = 20; x < 110; ++x) {
        for (int y = 20; y < 55; ++y)
            pixels.setPixelColor(x, y, QColor(QStringLiteral("#F2B46E")));
    }
    QByteArray encoded;
    QBuffer buffer(&encoded);
    buffer.open(QIODevice::WriteOnly);
    pixels.save(&buffer, "PNG");

    ImageObject image;
    image.id = id;
    image.center = QPointF(40, 30);
    image.size = QSizeF(320, 180);
    image.format = QStringLiteral("png");
    image.encodedData = encoded;
    return image;
}
}

class CoreTests : public QObject
{
    Q_OBJECT

private slots:
    void newDocumentIsImmediatelyWritableAndSaved();
    void undoRedoAndRestartPreserveUserVisibleResult();
    void pressureAndBrushSurviveRoundTrip();
    void autosaveCoalescesBurstsAndFlushesOnExit();
    void eraserTargetsInkBeforeHighlightersAndUndoRestores();
    void titleChangeIsPersisted();
    void adaptiveFilterStabilizesJitterAndFollowsFastMotion();
    void curveInterpolationIsDenseContinuousAndKeepsPressureValid();
    void incrementalCurveSegmentsMatchWholeStrokeSampling();
    void pagesCanBeCreatedRenamedSwitchedDeletedAndReopened();
    void embeddedImagesTransformFlipUndoAndSurviveReopen();
    void versionOneDocumentRemainsReadable();
};

void CoreTests::newDocumentIsImmediatelyWritableAndSaved()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("notes.sqlite"));

    BoardController board(databasePath);
    QCOMPARE(board.title(), QStringLiteral("未命名笔记"));
    QCOMPARE(board.saveStatus(), QStringLiteral("已保存"));
    QVERIFY(!board.saveFailed());
    QCOMPARE(board.strokeCount(), 0);
    QVERIFY(QFileInfo::exists(databasePath));
}

void CoreTests::undoRedoAndRestartPreserveUserVisibleResult()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("notes.sqlite"));

    {
        BoardController board(databasePath);
        board.commitStroke(makeStroke(QStringLiteral("first"), QPointF(0, 0)));
        board.commitStroke(makeStroke(QStringLiteral("second"), QPointF(100, 40)));
        QCOMPARE(board.strokeCount(), 2);
        QVERIFY(board.canUndo());
        QVERIFY(!board.canRedo());

        board.undo();
        QCOMPARE(board.strokeCount(), 1);
        QCOMPARE(board.document().strokeAt(0).id, QStringLiteral("first"));
        QVERIFY(board.canRedo());

        board.redo();
        QCOMPARE(board.strokeCount(), 2);
        QCOMPARE(board.document().strokeAt(1).id, QStringLiteral("second"));
        board.undo();
        // Autosave is coalesced and runs off the UI thread; "已保存" may only
        // appear after the background write actually commits.
        QTRY_COMPARE_WITH_TIMEOUT(board.saveStatus(), QStringLiteral("已保存"), 3000);
    }

    BoardController reopened(databasePath);
    QCOMPARE(reopened.strokeCount(), 1);
    QCOMPARE(reopened.document().strokeAt(0).id, QStringLiteral("first"));
    QCOMPARE(reopened.saveStatus(), QStringLiteral("已保存"));
    QVERIFY(!reopened.canRedo());
}

void CoreTests::pressureAndBrushSurviveRoundTrip()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("notes.sqlite"));

    {
        BoardController board(databasePath);
        board.selectPreset(3);
        Stroke highlighter = makeStroke(QStringLiteral("highlight"), QPointF(-35.5, 82.25), 24.0, true);
        board.commitStroke(highlighter);
    }

    BoardController reopened(databasePath);
    QCOMPARE(reopened.strokeCount(), 1);
    const Stroke &stroke = reopened.document().strokeAt(0);
    QCOMPARE(stroke.id, QStringLiteral("highlight"));
    QCOMPARE(stroke.origin, QPointF(-35.5, 82.25));
    QCOMPARE(stroke.samples.size(), 3);
    QCOMPARE(stroke.samples.at(1).offset, QPointF(20, 4));
    QCOMPARE(stroke.samples.at(1).pressure, 0.75F);
    QCOMPARE(stroke.samples.at(2).timestampMs, 25);
    QCOMPARE(stroke.brush.color, QColor(QStringLiteral("#F4CC36")));
    QCOMPARE(stroke.brush.width, 24.0);
    QVERIFY(qFuzzyCompare(stroke.brush.opacity, 0.34));
    QVERIFY(stroke.brush.highlighter);
}

void CoreTests::autosaveCoalescesBurstsAndFlushesOnExit()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("autosave.sqlite"));

    {
        BoardController board(databasePath);
        QCOMPARE(board.saveStatus(), QStringLiteral("已保存"));
        const qint64 initialSaves = board.saveCount();
        QVERIFY(initialSaves >= 1);

        for (int i = 0; i < 50; ++i) {
            board.commitStroke(makeStroke(QStringLiteral("burst-%1").arg(i),
                                          QPointF(i * 3.0, (i % 7) * 2.0)));
        }
        QCOMPARE(board.strokeCount(), 50);
        QCOMPARE(board.saveStatus(), QStringLiteral("保存中"));
        QTRY_COMPARE_WITH_TIMEOUT(board.saveStatus(), QStringLiteral("已保存"), 3000);
        // All 50 rapid edits share one coalesced background write.
        QVERIFY2(board.saveCount() - initialSaves <= 1,
                 qPrintable(QStringLiteral("saves during burst: %1").arg(board.saveCount() - initialSaves)));

        // The second edit must not wait for the coalescing timer: leaving the
        // scope must flush the latest committed document.
        board.commitStroke(makeStroke(QStringLiteral("last"), QPointF(12, 9)));
        QCOMPARE(board.saveStatus(), QStringLiteral("保存中"));
    }

    BoardController reopened(databasePath);
    QCOMPARE(reopened.strokeCount(), 51);
    QCOMPARE(reopened.document().strokeAt(50).id, QStringLiteral("last"));
    QCOMPARE(reopened.saveStatus(), QStringLiteral("已保存"));
}

void CoreTests::eraserTargetsInkBeforeHighlightersAndUndoRestores()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    BoardController board(directory.filePath(QStringLiteral("notes.sqlite")));

    board.commitStroke(makeStroke(QStringLiteral("marker"), QPointF(0, 0), 24.0, true));
    board.commitStroke(makeStroke(QStringLiteral("ink"), QPointF(0, 0)));

    QVERIFY(board.eraseAt(QPointF(10, 1), 4.0));
    QCOMPARE(board.strokeCount(), 1);
    QCOMPARE(board.document().strokeAt(0).id, QStringLiteral("marker"));

    board.undo();
    QCOMPARE(board.strokeCount(), 2);
    QCOMPARE(board.document().strokeAt(1).id, QStringLiteral("ink"));

    QVERIFY(board.eraseAt(QPointF(10, 1), 4.0));
    QVERIFY(board.eraseAt(QPointF(10, 1), 4.0));
    QCOMPARE(board.strokeCount(), 0);
}

void CoreTests::titleChangeIsPersisted()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("notes.sqlite"));

    {
        BoardController board(databasePath);
        board.setTitle(QStringLiteral("线性代数 · 第三讲"));
        QCOMPARE(board.title(), QStringLiteral("线性代数 · 第三讲"));
    }

    BoardController reopened(databasePath);
    QCOMPARE(reopened.title(), QStringLiteral("线性代数 · 第三讲"));
}

void CoreTests::adaptiveFilterStabilizesJitterAndFollowsFastMotion()
{
    InkInputFilter slow;
    slow.begin(QPointF(0, 0), 0, 0.5F);
    qreal maximumDeviation = 0.0;
    QPointF slowOutput;
    for (int i = 1; i <= 100; ++i) {
        const QPointF jittery(i * 1.5, i % 2 == 0 ? 1.4 : -1.4);
        slowOutput = slow.filter(jittery, i * 8);
        if (i > 12)
            maximumDeviation = qMax(maximumDeviation, qAbs(slowOutput.y()));
    }
    QVERIFY2(maximumDeviation < 1.05, qPrintable(QStringLiteral("filtered jitter %1").arg(maximumDeviation)));
    QVERIFY(qAbs(slowOutput.x() - 150.0) < 8.0);

    InkInputFilter fast;
    fast.begin(QPointF(0, 0), 0, 0.5F);
    QPointF raw;
    QPointF output;
    for (int i = 1; i <= 50; ++i) {
        raw = QPointF(i * 9.0, i * 4.0);
        output = fast.filter(raw, i * 8);
    }
    const qreal lag = QLineF(raw, output).length();
    QVERIFY2(lag < 12.0, qPrintable(QStringLiteral("fast-motion lag %1").arg(lag)));
}

void CoreTests::curveInterpolationIsDenseContinuousAndKeepsPressureValid()
{
    const QVector<InkSample> input = {
        {QPointF(0, 0), 0.2F, 0},
        {QPointF(10, 0), 0.4F, 8},
        {QPointF(20, 10), 0.85F, 16},
        {QPointF(30, 10), 0.55F, 24},
    };
    const QVector<InkSample> rendered = smoothInkSamples(input, 1.0);
    QVERIFY(rendered.size() > input.size() * 2);
    QCOMPARE(rendered.constFirst().offset, input.constFirst().offset);
    QVERIFY(QLineF(rendered.constLast().offset, input.constLast().offset).length() < 0.0001);
    for (int i = 1; i < rendered.size(); ++i) {
        QVERIFY(rendered.at(i).timestampMs >= rendered.at(i - 1).timestampMs);
        QVERIFY(rendered.at(i).pressure >= 0.0F && rendered.at(i).pressure <= 1.0F);
        QVERIFY(QLineF(rendered.at(i - 1).offset, rendered.at(i).offset).length() < 8.0);
    }
}

void CoreTests::incrementalCurveSegmentsMatchWholeStrokeSampling()
{
    QVector<InkSample> input;
    for (int i = 0; i < 24; ++i) {
        input.append({QPointF(i * 5.5, 12.0 * std::sin(i * 0.4)), 0.15F + 0.03F * (i % 20),
                      static_cast<qint64>(i * 9)});
    }
    const QVector<InkSample> whole = smoothInkSamples(input, 1.6);

    // The live canvas bakes finished segments one at a time. Reassembling those
    // segments must produce exactly the same dense curve as the committed stroke.
    QVector<InkSample> assembled;
    for (int segment = 0; segment + 1 < input.size(); ++segment) {
        const QVector<InkSample> part = smoothInkSegment(input, segment, 1.6);
        QVERIFY(part.size() >= 3);
        for (int i = segment == 0 ? 0 : 1; i < part.size(); ++i)
            assembled.append(part.at(i));
    }
    QCOMPARE(assembled.size(), whole.size());
    for (int i = 0; i < whole.size(); ++i) {
        QVERIFY(QLineF(assembled.at(i).offset, whole.at(i).offset).length() < 0.000001);
        QVERIFY(qAbs(assembled.at(i).pressure - whole.at(i).pressure) < 0.000001F);
        QCOMPARE(assembled.at(i).timestampMs, whole.at(i).timestampMs);
    }
    QVERIFY(smoothInkSegment(input, -1, 1.6).isEmpty());
    QVERIFY(smoothInkSegment(input, input.size() - 1, 1.6).isEmpty());
}

void CoreTests::pagesCanBeCreatedRenamedSwitchedDeletedAndReopened()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("pages.sqlite"));
    QString firstId;
    QString secondId;

    {
        BoardController board(databasePath);
        QCOMPARE(board.pageCount(), 1);
        firstId = board.currentPageId();
        board.setTitle(QStringLiteral("第一讲"));
        board.commitStroke(makeStroke(QStringLiteral("page-one-ink"), QPointF(8, 12)));

        board.createPage();
        secondId = board.currentPageId();
        QVERIFY(firstId != secondId);
        QCOMPARE(board.pageCount(), 2);
        QCOMPARE(board.strokeCount(), 0);
        board.setTitle(QStringLiteral("第二讲"));
        board.commitStroke(makeStroke(QStringLiteral("page-two-ink"), QPointF(-20, 30)));

        QVERIFY(board.switchPage(firstId));
        QCOMPARE(board.title(), QStringLiteral("第一讲"));
        QCOMPARE(board.strokeCount(), 1);
        QCOMPARE(board.document().strokeAt(0).id, QStringLiteral("page-one-ink"));
        QVERIFY(board.switchPage(secondId));
        QCOMPARE(board.title(), QStringLiteral("第二讲"));
        QCOMPARE(board.document().strokeAt(0).id, QStringLiteral("page-two-ink"));
    }

    {
        BoardController reopened(databasePath);
        QCOMPARE(reopened.pageCount(), 2);
        QCOMPARE(reopened.currentPageId(), firstId);
        QVERIFY(reopened.deletePage(firstId));
        QCOMPARE(reopened.pageCount(), 1);
        QCOMPARE(reopened.currentPageId(), secondId);
        QCOMPARE(reopened.title(), QStringLiteral("第二讲"));
        QCOMPARE(reopened.strokeCount(), 1);
        QVERIFY(!reopened.deletePage(secondId));
    }

    BoardController finalOpen(databasePath);
    QCOMPARE(finalOpen.pageCount(), 1);
    QCOMPARE(finalOpen.currentPageId(), secondId);
    QCOMPARE(finalOpen.title(), QStringLiteral("第二讲"));
}

void CoreTests::embeddedImagesTransformFlipUndoAndSurviveReopen()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("images.sqlite"));
    const ImageObject source = makeImageObject(QStringLiteral("diagram-1"));

    {
        BoardController board(databasePath);
        QCOMPARE(board.addImage(source), source.id);
        QCOMPARE(board.imageCount(), 1);
        QVERIFY(board.selectionTool());
        QCOMPARE(board.selectedImageId(), source.id);

        board.selectPreset(0);
        QVERIFY(!board.selectionTool());
        QVERIFY(!board.hasSelectedImage());
        board.commitStroke(makeStroke(QStringLiteral("ink-over-image"), QPointF(40, 30)));

        board.selectSelectionTool();
        QVERIFY(board.selectImage(source.id));
        QVERIFY(board.updateImageTransform(source.id, QPointF(128.5, 74.25), QSizeF(480, 270)));
        const ImageObject &moved = board.document().imageAt(0);
        QCOMPARE(moved.center, QPointF(128.5, 74.25));
        QCOMPARE(moved.size, QSizeF(480, 270));

        board.undo();
        QCOMPARE(board.document().imageAt(0).center, source.center);
        QCOMPARE(board.document().imageAt(0).size, source.size);
        board.redo();
        QCOMPARE(board.document().imageAt(0).size, QSizeF(480, 270));

        QVERIFY(board.flipSelectedImage(true));
        QVERIFY(board.flipSelectedImage(false));
        QVERIFY(board.document().imageAt(0).flipHorizontal);
        QVERIFY(board.document().imageAt(0).flipVertical);
        board.undo();
        QVERIFY(!board.document().imageAt(0).flipVertical);
        board.redo();
        QVERIFY(board.document().imageAt(0).flipVertical);
    }

    BoardController reopened(databasePath);
    QCOMPARE(reopened.imageCount(), 1);
    QCOMPARE(reopened.strokeCount(), 1);
    const ImageObject &restored = reopened.document().imageAt(0);
    QCOMPARE(restored.id, source.id);
    QCOMPARE(restored.center, QPointF(128.5, 74.25));
    QCOMPARE(restored.size, QSizeF(480, 270));
    QVERIFY(restored.flipHorizontal);
    QVERIFY(restored.flipVertical);
    QCOMPARE(restored.format, QStringLiteral("png"));
    QCOMPARE(restored.encodedData, source.encodedData);

    reopened.selectSelectionTool();
    QVERIFY(reopened.selectImage(source.id));
    QVERIFY(reopened.deleteSelectedImage());
    QCOMPARE(reopened.imageCount(), 0);
    QVERIFY(!reopened.hasSelectedImage());
    reopened.undo();
    QCOMPARE(reopened.imageCount(), 1);
    QCOMPARE(reopened.document().imageAt(0).encodedData, source.encodedData);
}

void CoreTests::versionOneDocumentRemainsReadable()
{
    const QJsonObject legacy{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("id"), QStringLiteral("default-note")},
        {QStringLiteral("title"), QStringLiteral("旧版笔记")},
        {QStringLiteral("strokes"), QJsonArray()},
    };
    QString error;
    auto document = Document::fromJson(legacy, &error);
    QVERIFY2(document.has_value(), qPrintable(error));
    QCOMPARE(document->title(), QStringLiteral("旧版笔记"));
    QCOMPARE(document->imageCount(), 0);
    QCOMPARE(document->toJson().value(QStringLiteral("schemaVersion")).toInt(), 2);
}

QTEST_GUILESS_MAIN(CoreTests)
#include "tst_core.moc"
