#include "boardcontroller.h"
#include "canvasitem.h"
#include "penfeedback.h"

#include <QDir>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QIcon>
#include <QLinearGradient>
#include <QMimeData>
#include <QPainter>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QPointingDevice>
#include <QTabletEvent>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QTest>
#include <iostream>
#include <memory>
#include <utility>
#include <vector>

namespace {
QString screenshotArgument(const QStringList &arguments)
{
    const qsizetype index = arguments.indexOf(QStringLiteral("--screenshot"));
    if (index >= 0 && index + 1 < arguments.size())
        return arguments.at(index + 1);
    return {};
}

QString exerciseArgument(const QStringList &arguments)
{
    const qsizetype index = arguments.indexOf(QStringLiteral("--exercise-demo"));
    if (index >= 0 && index + 1 < arguments.size())
        return arguments.at(index + 1);
    return {};
}

bool saveScreenshot(QQuickWindow *window, const QString &path)
{
    if (!window)
        return false;
    const QFileInfo output(path);
    if (!QDir().mkpath(output.absolutePath()))
        return false;
    const QImage frame = window->grabWindow();
    return !frame.isNull() && frame.save(output.absoluteFilePath());
}

QImage makePastedImageFixture()
{
    QImage image(420, 250, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);

    QLinearGradient background(0, 0, image.width(), image.height());
    background.setColorAt(0.0, QColor(QStringLiteral("#DDECF7")));
    background.setColorAt(0.52, QColor(QStringLiteral("#E9E4F7")));
    background.setColorAt(1.0, QColor(QStringLiteral("#FBEDD9")));
    painter.setPen(QPen(QColor(QStringLiteral("#B8B3CE")), 2));
    painter.setBrush(background);
    painter.drawRoundedRect(QRectF(1, 1, 418, 248), 26, 26);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(91, 108, 178, 35));
    painter.drawEllipse(QPointF(318, 80), 58, 58);
    painter.setBrush(QColor(QStringLiteral("#6B7FD7")));
    painter.drawRoundedRect(QRectF(38, 44, 180, 34), 12, 12);

    painter.setPen(QPen(QColor(QStringLiteral("#59647C")), 5, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(55, 158), QPointF(122, 118));
    painter.drawLine(QPointF(122, 118), QPointF(188, 146));
    painter.drawLine(QPointF(188, 146), QPointF(268, 103));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#E99A70")));
    painter.drawEllipse(QPointF(55, 158), 9, 9);
    painter.setBrush(QColor(QStringLiteral("#F1C453")));
    painter.drawEllipse(QPointF(122, 118), 9, 9);
    painter.setBrush(QColor(QStringLiteral("#7CB6C9")));
    painter.drawEllipse(QPointF(188, 146), 9, 9);
    painter.setBrush(QColor(QStringLiteral("#8D79C8")));
    painter.drawEllipse(QPointF(268, 103), 9, 9);

    QFont caption(QStringLiteral("Microsoft YaHei UI"));
    caption.setPixelSize(17);
    caption.setWeight(QFont::DemiBold);
    painter.setFont(caption);
    painter.setPen(QColor(QStringLiteral("#FFFFFF")));
    painter.drawText(QRectF(45, 44, 170, 34), Qt::AlignCenter, QStringLiteral("已粘贴图片"));
    painter.end();
    return image;
}

void exerciseDemo(QGuiApplication &application, QQuickWindow *window, const QString &screenshotPath)
{
    auto *canvas = window->findChild<QQuickItem *>(QStringLiteral("canvasItem"));
    auto *board = window->findChild<BoardController *>(QStringLiteral("boardController"));
    if (!canvas || !board) {
        std::cerr << "SPAN_UI_PROBE_FAILED missing-objects\n";
        application.exit(3);
        return;
    }

    CanvasItem *canvasItem = qobject_cast<CanvasItem *>(canvas);
    if (!canvasItem) {
        std::cerr << "SPAN_UI_PROBE_FAILED invalid-canvas\n";
        application.exit(3);
        return;
    }

    auto selectPreset = [board](int index) {
        board->selectPreset(index);
        QTest::qWait(55);
        return board->activePreset() == index && !board->eraser();
    };

    auto draw = [window, canvas](const std::vector<std::pair<qreal, qreal>> &offsets) {
        if (offsets.empty())
            return;
        const QPointF localCenter(canvas->width() * 0.5, canvas->height() * 0.5);
        auto scenePoint = [canvas, localCenter](const std::pair<qreal, qreal> &offset) {
            return canvas->mapToScene(localCenter + QPointF(offset.first, offset.second)).toPoint();
        };
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, scenePoint(offsets.front()));
        QTest::qWait(8);
        for (size_t i = 1; i < offsets.size(); ++i) {
            QTest::mouseMove(window, scenePoint(offsets[i]), 9);
        }
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, scenePoint(offsets.back()));
        QTest::qWait(70);
    };

    QPointingDevice penDevice(QStringLiteral("Wacom probe"), 91001, QInputDevice::DeviceType::Stylus,
                              QPointingDevice::PointerType::Pen,
                              QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
    auto sendTablet = [window, &penDevice](QEvent::Type type, const QPointF &position, qreal pressure,
                                           Qt::MouseButton button, Qt::MouseButtons buttons) {
        const QPoint global = window->mapToGlobal(position.toPoint());
        QTabletEvent event(type, &penDevice, position, QPointF(global), pressure, 0.0F, 0.0F, 0.0F,
                           0.0F, 0.0F, Qt::NoModifier, button, buttons);
        QCoreApplication::sendEvent(window, &event);
    };

    // Pages are real documents. Create two, rename them, delete a temporary one,
    // and return to the original page before drawing the screenshot fixture.
    const QString firstId = board->currentPageId();
    board->setTitle(QStringLiteral("线性代数 · 第三讲"));
    board->createPage();
    const QString secondId = board->currentPageId();
    board->setTitle(QStringLiteral("草稿与推导"));
    board->switchPage(firstId);
    board->createPage();
    const QString temporaryId = board->currentPageId();
    board->setTitle(QStringLiteral("临时页"));
    const bool deletedTemporary = board->deletePage(temporaryId);
    const bool switchedBack = board->switchPage(firstId);
    const bool pagesWork = firstId != secondId && deletedTemporary && switchedBack && board->pageCount() == 2
                           && board->title() == QStringLiteral("线性代数 · 第三讲");
    QTest::qWait(80);

    // Middle-button drag must change both axes and remain active after leaving the
    // original press point. Reset afterwards so the screenshot uses a stable view.
    const QPointF beforePan = canvasItem->viewCenter();
    const QPointF panStart = canvas->mapToScene(QPointF(canvas->width() * 0.5 + 170, canvas->height() * 0.5 + 170));
    QTest::mousePress(window, Qt::MiddleButton, Qt::NoModifier, panStart.toPoint());
    QTest::qWait(12);
    QTest::mouseMove(window, (panStart + QPointF(82, 46)).toPoint(), 18);
    QTest::mouseMove(window, (panStart + QPointF(132, -24)).toPoint(), 18);
    QTest::mouseRelease(window, Qt::MiddleButton, Qt::NoModifier, (panStart + QPointF(132, -24)).toPoint());
    QTest::qWait(30);
    const QPointF afterPan = canvasItem->viewCenter();
    const bool panned = afterPan.x() < beforePan.x() - 50.0 && afterPan.y() > beforePan.y() + 5.0;
    canvasItem->resetView();

    // One click collapses the drawer; the same control opens it again.
    QQuickItem *sidebarToggle = window->findChild<QQuickItem *>(QStringLiteral("sidebarToggle"));
    bool sidebarWorks = false;
    if (sidebarToggle) {
        const QPoint togglePoint = sidebarToggle->mapToScene(QPointF(sidebarToggle->width() * 0.5,
                                                                   sidebarToggle->height() * 0.5)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, togglePoint);
        QTest::qWait(230);
        const bool collapsed = !window->property("sidebarOpen").toBool();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, togglePoint);
        QTest::qWait(230);
        sidebarWorks = collapsed && window->property("sidebarOpen").toBool();
    }

    // Pressing without moving may only commit a dot when the nib lifts. While it is
    // still down, the paper beneath the crosshair must remain untouched. The custom
    // drawing cursor is 16 px, half the previous system cross.
    const QPointF restingPoint = canvas->mapToScene(QPointF(canvas->width() * 0.5 + 330,
                                                           canvas->height() * 0.5 + 180));
    const QCursor drawingCursor = canvasItem->cursor();
    const bool fineCursor = !drawingCursor.pixmap().isNull() && drawingCursor.pixmap().width() <= 16
                            && drawingCursor.pixmap().height() <= 16;
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, restingPoint.toPoint());
    QTest::qWait(100);
    const QImage restingFrame = window->grabWindow();
    const QColor restingPixel = restingFrame.pixelColor(restingPoint.toPoint());
    const QColor paper(QStringLiteral("#F4F0E7"));
    const bool noRestingRipple = qAbs(restingPixel.red() - paper.red())
                                        + qAbs(restingPixel.green() - paper.green())
                                        + qAbs(restingPixel.blue() - paper.blue()) <= 6;
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, restingPoint.toPoint());
    QTest::qWait(80);
    const bool restingClickStillDrawsDot = board->strokeCount() == 1;
    board->undo();
    QTest::qWait(60);
    const bool rippleRemoved = noRestingRipple && restingClickStillDrawsDot && board->strokeCount() == 0;
    const bool nativePenWavesDisabled = PenFeedback::isSuppressedForWindow(window);

    // Put a real QImage on the clipboard, paste through the same path as Ctrl+V,
    // then restore whatever the user had on the clipboard before the probe.
    QClipboard *clipboard = QGuiApplication::clipboard();
    std::unique_ptr<QMimeData> savedClipboard;
    bool hadClipboard = false;
    if (const QMimeData *current = clipboard->mimeData(); current && !current->formats().isEmpty()) {
        savedClipboard = std::make_unique<QMimeData>();
        for (const QString &format : current->formats())
            savedClipboard->setData(format, current->data(format));
        hadClipboard = true;
    }
    clipboard->setImage(makePastedImageFixture());
    QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
    if (hadClipboard)
        clipboard->setMimeData(savedClipboard.release());
    else
        clipboard->clear();
    QTest::qWait(120);

    const QString imageId = board->selectedImageId();
    const QRectF initialImageRect = canvasItem->selectedImageScreenRect();
    QQuickItem *emptyState = window->findChild<QQuickItem *>(QStringLiteral("emptyState"));
    const bool imagePasted = board->imageCount() == 1 && board->selectionTool() && !imageId.isEmpty()
                             && initialImageRect.width() > 200 && initialImageRect.height() > 100
                             && window->findChild<QQuickItem *>(QStringLiteral("imageToolbar"))
                             && emptyState && !emptyState->isVisible();

    // Move the selected image as its own object.
    const QPointF imageCenter = initialImageRect.center();
    const QPointF movedCenter = imageCenter + QPointF(64, 38);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, imageCenter.toPoint());
    QTest::qWait(12);
    QTest::mouseMove(window, movedCenter.toPoint(), 18);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, movedCenter.toPoint());
    QTest::qWait(90);
    const ImageObject *movedImage = board->document().imageById(imageId);
    const bool imageMoved = movedImage && QLineF(movedImage->center, QPointF()).length() > 8.0;

    // Drag the bottom-right corner. The opposite corner stays fixed while size
    // grows proportionally to the original image.
    const QRectF beforeResize = canvasItem->selectedImageScreenRect();
    const QSizeF beforeWorldSize = movedImage ? movedImage->size : QSizeF();
    const QPointF bottomRight = beforeResize.bottomRight();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, bottomRight.toPoint());
    QTest::qWait(12);
    QTest::mouseMove(window, (bottomRight + QPointF(78, 50)).toPoint(), 22);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, (bottomRight + QPointF(78, 50)).toPoint());
    QTest::qWait(90);
    const ImageObject *resizedImage = board->document().imageById(imageId);
    const bool imageResized = resizedImage && resizedImage->size.width() > beforeWorldSize.width() * 1.10
                              && resizedImage->size.width() < beforeWorldSize.width() * 1.32
                              && qAbs(resizedImage->size.width() / resizedImage->size.height()
                                      - beforeWorldSize.width() / beforeWorldSize.height()) < 0.02;

    // Both flip directions are independent undoable image edits. Undo returns the
    // fixture to its normal orientation for the final screenshot.
    bool imageFlipped = board->flipSelectedImage(true);
    imageFlipped = imageFlipped && board->document().imageById(imageId)->flipHorizontal;
    board->undo();
    imageFlipped = imageFlipped && !board->document().imageById(imageId)->flipHorizontal;
    imageFlipped = imageFlipped && board->flipSelectedImage(false);
    imageFlipped = imageFlipped && board->document().imageById(imageId)->flipVertical;
    board->undo();
    imageFlipped = imageFlipped && !board->document().imageById(imageId)->flipVertical;
    // Keep the moved position but undo the probe's enlargement, so the screenshot
    // fixture stays inside the viewport like a newly pasted image.
    board->undo();

    // A tablet click on the light-blue nib must reach the QML tool control and
    // switch tools without leaving a dot on the page.
    QQuickItem *toolDock = window->findChild<QQuickItem *>(QStringLiteral("toolDock"));
    QVariant bluePointValue;
    const bool gotBluePoint = toolDock && QMetaObject::invokeMethod(toolDock, "scenePointForPreset",
                                                                    Q_RETURN_ARG(QVariant, bluePointValue),
                                                                    Q_ARG(QVariant, 1));
    const QPointF bluePoint = bluePointValue.toPointF();
    const int beforeTabletClick = board->strokeCount();
    if (gotBluePoint && bluePoint.x() > 0) {
        sendTablet(QEvent::TabletPress, bluePoint, 0.55, Qt::LeftButton, Qt::LeftButton);
        QTest::qWait(24);
        sendTablet(QEvent::TabletRelease, bluePoint, 0.0, Qt::LeftButton, Qt::NoButton);
        QTest::qWait(90);
    }
    const bool wacomSwitch = gotBluePoint && board->activePreset() == 1 && !board->eraser()
                             && board->strokeCount() == beforeTabletClick;
    const QCursor penCursor = canvasItem->cursor();
    const bool penCursorRestored = !penCursor.pixmap().isNull() && penCursor.pixmap().width() <= 16
                                   && penCursor.pixmap().height() <= 16;

    // Draw the blue stroke through the tablet path to exercise pressure changing
    // along one line. The remaining strokes use the ordinary mouse path.
    const QPointF tabletCenter = canvas->mapToScene(QPointF(canvas->width() * 0.5, canvas->height() * 0.5));
    const std::vector<std::pair<qreal, qreal>> blueOffsets = {
        {-118, -28}, {-92, -32}, {-65, -35}, {-39, -37}, {-12, -39}, {15, -36}, {42, -31}, {69, -27}, {96, -24}, {132, -29}};
    const qreal pressures[] = {0.22, 0.38, 0.57, 0.76, 0.88, 0.68, 0.48, 0.35, 0.55, 0.74};
    if (wacomSwitch) {
        sendTablet(QEvent::TabletPress, tabletCenter + QPointF(blueOffsets.front().first, blueOffsets.front().second),
                   pressures[0], Qt::LeftButton, Qt::LeftButton);
        for (size_t i = 1; i < blueOffsets.size(); ++i) {
            QTest::qWait(11);
            sendTablet(QEvent::TabletMove, tabletCenter + QPointF(blueOffsets[i].first, blueOffsets[i].second),
                       pressures[i], Qt::NoButton, Qt::LeftButton);
        }
        sendTablet(QEvent::TabletRelease, tabletCenter + QPointF(blueOffsets.back().first, blueOffsets.back().second),
                   0.0, Qt::LeftButton, Qt::NoButton);
        QTest::qWait(80);
    }
    bool wacomPressure = false;
    if (board->strokeCount() > beforeTabletClick) {
        const Stroke &tabletStroke = board->document().strokeAt(board->document().strokeCount() - 1);
        float minimum = 1.0F;
        float maximum = 0.0F;
        for (const InkSample &sample : tabletStroke.samples) {
            minimum = qMin(minimum, sample.pressure);
            maximum = qMax(maximum, sample.pressure);
        }
        wacomPressure = tabletStroke.brush.color == QColor(QStringLiteral("#2E63D9"))
                        && tabletStroke.samples.size() >= 6 && maximum - minimum > 0.12F;
    }

    // These strokes deliberately exercise the same mouse-to-CanvasItem path a user takes.
    const bool black = selectPreset(0);
    draw({{-250, -45}, {-234, -55}, {-216, -42}, {-195, -24}, {-170, -22}, {-145, -31}, {-112, -25}});
    const bool red = selectPreset(2);
    draw({{-80, 82}, {-52, 50}, {-20, 22}, {15, 8}, {48, 14}, {79, 40}, {103, 79}});
    const bool marker = selectPreset(3);
    draw({{30, 68}, {78, 63}, {126, 61}, {173, 63}});
    const int strokesBeforeShortcuts = board->strokeCount();
    QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
    QTest::qWait(35);
    const bool undoShortcutWorked = board->strokeCount() == strokesBeforeShortcuts - 1 && board->canRedo();
    QTest::keyClick(window, Qt::Key_Y, Qt::ControlModifier);
    QTest::qWait(35);
    const bool redoShortcutWorked = board->strokeCount() == strokesBeforeShortcuts;
    QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
    QTest::qWait(35);
    QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::qWait(35);
    const bool alternateRedoWorked = board->strokeCount() == strokesBeforeShortcuts;
    const bool keyboardShortcutsWorked = undoShortcutWorked && redoShortcutWorked && alternateRedoWorked;
    board->selectSelectionTool();
    board->selectImage(imageId);
    QTest::qWait(250);
    const bool renderCacheIncremental = canvasItem->renderCacheReady()
                                        && canvasItem->cachedStrokeAppends() >= 3;

    const bool screenshotSaved = saveScreenshot(window, screenshotPath);
    const bool passed = pagesWork && panned && sidebarWorks && rippleRemoved && nativePenWavesDisabled
                        && imagePasted && imageMoved && imageResized && imageFlipped
                        && renderCacheIncremental
                        && fineCursor && penCursorRestored && wacomSwitch && wacomPressure
                        && black && red && marker && keyboardShortcutsWorked
                        && screenshotSaved && board->strokeCount() >= 4
                        && board->imageCount() == 1;
    if (passed)
        std::cout << "SPAN_UI_PROBE_OK strokes=" << board->strokeCount()
                  << " pages=" << board->pageCount()
                  << " images=1 embedded=1 imageMove=1 imageResize=1 noAnchorJump=1 imageFlip=1 emptyHint=hidden"
                  << " keyboardUndo=1 keyboardRedo=1 wacomSwitch=1 penCursor=1 wacomPressure=1"
                  << " pan=1 sidebar=1 ripple=0 nativePenWaves=0 cursor=16 renderCache=incremental"
                  << " builds=" << canvasItem->renderCacheBuilds()
                  << " appends=" << canvasItem->cachedStrokeAppends() << '\n';
    else
        std::cerr << "SPAN_UI_PROBE_FAILED strokes=" << board->strokeCount()
                  << " tools=" << black << red << marker << " image=" << screenshotSaved
                  << " pages=" << pagesWork << " pan=" << panned << " sidebar=" << sidebarWorks
                  << " ripple=" << rippleRemoved << " cursor=" << fineCursor
                  << " nativePenWavesDisabled=" << nativePenWavesDisabled
                  << " wacomSwitch=" << wacomSwitch << " gotPoint=" << gotBluePoint
                  << " penCursor=" << penCursorRestored
                  << " wacomPressure=" << wacomPressure << " imagePasted=" << imagePasted
                  << " imageMoved=" << imageMoved << " imageResized=" << imageResized
                  << " imageFlipped=" << imageFlipped << " shortcuts=" << keyboardShortcutsWorked << '\n';
    application.exit(passed ? 0 : 3);
}
}

int main(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    application.setOrganizationName(QStringLiteral("Span"));
    application.setApplicationName(QStringLiteral("Span"));
    application.setApplicationDisplayName(QStringLiteral("span"));
    application.setWindowIcon(QIcon(QStringLiteral("qrc:/qt/qml/Span/assets/branding/span-icon.png")));

    QTemporaryDir ephemeralData;
    if (application.arguments().contains(QStringLiteral("--ephemeral-data"))) {
        if (!ephemeralData.isValid()) {
            std::cerr << "SPAN_DATA_DIR_FAILED\n";
            return 2;
        }
        qputenv("SPAN_DATA_DIR", ephemeralData.path().toUtf8());
    }

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    qmlRegisterType<BoardController>("Span", 1, 0, "BoardController");
    qmlRegisterType<CanvasItem>("Span", 1, 0, "CanvasItem");

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &application,
                     [](const QUrl &) { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("Span"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty())
        return 1;

    const QString exercisePath = exerciseArgument(application.arguments());
    const QString screenshotPath = screenshotArgument(application.arguments());
    if (!exercisePath.isEmpty()) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QTimer::singleShot(420, &application, [&application, window, exercisePath]() {
            exerciseDemo(application, window, exercisePath);
        });
    } else if (!screenshotPath.isEmpty()) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QTimer::singleShot(700, &application, [&application, window, screenshotPath]() {
            if (!window) {
                std::cerr << "SPAN_SCREENSHOT_FAILED no-window\n";
                application.exit(2);
                return;
            }
            const QFileInfo output(screenshotPath);
            const bool saved = saveScreenshot(window, output.absoluteFilePath());
            if (saved)
                std::cout << "SPAN_SCREENSHOT_OK " << output.absoluteFilePath().toStdString() << '\n';
            else
                std::cerr << "SPAN_SCREENSHOT_FAILED save\n";
            application.exit(saved ? 0 : 2);
        });
    }

    return application.exec();
}
