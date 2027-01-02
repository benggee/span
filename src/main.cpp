#include "boardcontroller.h"
#include "canvasitem.h"
#include "penfeedback.h"

#include <QDir>
#include <QClipboard>
#include <QElapsedTimer>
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
#include <QWindow>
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

Stroke makeBenchmarkStroke(int serial, int sampleCount, double spacing, const QColor &color)
{
    Stroke stroke;
    stroke.id = QStringLiteral("bench-%1").arg(serial);
    stroke.origin = QPointF(-420.0 + (serial * 47) % 240, -260.0 + (serial * 71) % 160);
    stroke.brush.color = color;
    stroke.brush.width = 4.0;
    stroke.brush.opacity = 1.0;
    stroke.samples.reserve(sampleCount);
    for (int i = 0; i < sampleCount; ++i) {
        const qreal x = i * spacing;
        const qreal y = 18.0 * std::sin(i * 0.19) + 7.0 * std::cos(i * 0.43);
        stroke.samples.append({QPointF(x, y), 0.35F + 0.5F * static_cast<float>(0.5 + 0.5 * std::sin(i * 0.11)),
                               i * 8});
    }
    return stroke;
}

QByteArray makeBenchmarkContent(BoardController *board)
{
    const QVector<QColor> colors = {QColor(QStringLiteral("#25272B")), QColor(QStringLiteral("#2E63D9")),
                                    QColor(QStringLiteral("#D64F49"))};
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 80; ++i)
        board->commitStroke(makeBenchmarkStroke(i, 80, 2.2, colors.at(i % colors.size())));
    return QByteArray::number(timer.nsecsElapsed() / 1.0e6, 'f', 1);
}

void printTiming(const char *name, qint64 count, qint64 totalNs, qint64 maxNs)
{
    const double averageMs = count > 0 ? totalNs / 1.0e6 / count : 0.0;
    std::cout << name << "Frames=" << count << ' ' << name << "AvgMs=" << averageMs << ' ' << name
              << "MaxMs=" << maxNs / 1.0e6 << ' ';
}

struct InkPosition
{
    qint64 pixels = 0;
    QPointF centroid;
};

InkPosition inkPositionInSceneRect(const QImage &frame, QQuickWindow *window, const QRectF &sceneRect)
{
    InkPosition result;
    if (frame.isNull() || !window || sceneRect.isEmpty())
        return result;
    const qreal scaleX = frame.width() / qreal(qMax(1, window->width()));
    const qreal scaleY = frame.height() / qreal(qMax(1, window->height()));
    const QRect pixelRect = QRectF(sceneRect.x() * scaleX, sceneRect.y() * scaleY,
                                   sceneRect.width() * scaleX, sceneRect.height() * scaleY)
                                .toAlignedRect()
                                .intersected(frame.rect());
    qreal sumX = 0.0;
    qreal sumY = 0.0;
    for (int y = pixelRect.top(); y <= pixelRect.bottom(); ++y) {
        for (int x = pixelRect.left(); x <= pixelRect.right(); ++x) {
            const QColor color = frame.pixelColor(x, y);
            if (qGray(color.rgb()) < 128) {
                ++result.pixels;
                sumX += x;
                sumY += y;
            }
        }
    }
    if (result.pixels > 0)
        result.centroid = QPointF(sumX / result.pixels, sumY / result.pixels);
    return result;
}

void zoomDrawProbe(QGuiApplication &application, QQuickWindow *window, const QString &prefix)
{
    auto *canvas = window->findChild<QQuickItem *>(QStringLiteral("canvasItem"));
    auto *board = window->findChild<BoardController *>(QStringLiteral("boardController"));
    auto *canvasItem = qobject_cast<CanvasItem *>(canvas);
    if (!canvas || !board || !canvasItem) {
        std::cerr << "SPAN_ZOOM_PROBE_FAILED missing-objects\n";
        application.exit(3);
        return;
    }
    QPointingDevice penDevice(QStringLiteral("Zoom probe pen"), 93001, QInputDevice::DeviceType::Stylus,
                              QPointingDevice::PointerType::Pen,
                              QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
    auto sendTablet = [window, &penDevice](QEvent::Type type, const QPointF &position, qreal pressure,
                                           Qt::MouseButton button, Qt::MouseButtons buttons) {
        const QPoint global = window->mapToGlobal(position.toPoint());
        QTabletEvent event(type, &penDevice, position, QPointF(global), pressure, 0.0F, 0.0F, 0.0F, 0.0F,
                           0.0F, Qt::NoModifier, button, buttons);
        QCoreApplication::sendEvent(window, &event);
    };
    auto sendWheel = [canvas](const QPointF &local, int angle) {
        const QPointF global = canvas->mapToGlobal(local);
        QWheelEvent event(local, global, QPoint(), QPoint(0, angle), Qt::NoButton, Qt::ControlModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(canvas, &event);
    };
    board->selectPreset(0);
    QTest::qWait(120);
    const qreal beforeZoom = canvasItem->zoom();

    // Stay clear of the sidebar and toolbar at every supported window size, so
    // the ink mask below contains only the test stroke.
    const QPointF baseLocal(qMax(canvas->width() * 0.5, 520.0), canvas->height() * 0.5);
    const QPointF baseScene = canvas->mapToScene(baseLocal);
    const QRectF strokeRegion(baseScene.x() - 170.0, baseScene.y() - 130.0, 370.0, 320.0);
    const QVector<QPointF> offsets = {QPointF(-120, -80), QPointF(-85, -50), QPointF(-45, -10),
                                      QPointF(0, 50), QPointF(40, 100), QPointF(95, 130),
                                      QPointF(150, 140)};

    auto runStroke = [&](const QString &label, qreal *centroidDelta, qreal *expectedDeltaOut) {
        if (board->strokeCount() != 0)
            board->undo();
        QTest::qWait(80);
        const QPointF start = baseScene + offsets.front();
        sendTablet(QEvent::TabletPress, start, 0.6, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i < offsets.size(); ++i) {
            QTest::qWait(25);
            sendTablet(QEvent::TabletMove, baseScene + offsets.at(i), 0.4 + 0.05 * i,
                       Qt::NoButton, Qt::LeftButton);
        }
        QTest::qWait(90);
        const QImage liveFrame = window->grabWindow();
        const InkPosition liveInk = inkPositionInSceneRect(liveFrame, window, strokeRegion);
        sendTablet(QEvent::TabletRelease, baseScene + offsets.back(), 0.0, Qt::LeftButton, Qt::NoButton);
        QTest::qWait(120);
        const QImage committedFrame = window->grabWindow();
        const InkPosition committedInk = inkPositionInSceneRect(committedFrame, window, strokeRegion);
        if (!liveFrame.isNull())
            liveFrame.save(prefix + QStringLiteral("-") + label + QStringLiteral("-live.png"));
        if (!committedFrame.isNull())
            committedFrame.save(prefix + QStringLiteral("-") + label + QStringLiteral("-committed.png"));
        *centroidDelta = liveInk.pixels > 0 && committedInk.pixels > 0
                             ? QLineF(liveInk.centroid, committedInk.centroid).length()
                             : 1.0e9;

        // The committed ink must also land where the current view transform
        // projects the stored world-space stroke. This catches a shifted tile
        // grid even when preview and commit are wrong in the same way.
        qreal expectedDelta = 1.0e9;
        if (board->strokeCount() == 1) {
            const Stroke &stroke = board->document().strokeAt(0);
            const qreal frameScaleX = committedFrame.width() / qreal(qMax(1, window->width()));
            const qreal frameScaleY = committedFrame.height() / qreal(qMax(1, window->height()));
            const QPointF localCenter(canvas->width() * 0.5, canvas->height() * 0.5);
            QPointF previousPixel;
            bool hasPrevious = false;
            qreal weightSum = 0.0;
            qreal sumX = 0.0;
            qreal sumY = 0.0;
            QPointF firstPixel;
            for (const InkSample &sample : stroke.samples) {
                const QPointF local = (stroke.origin + sample.offset - canvasItem->viewCenter())
                                          * canvasItem->zoom() + localCenter;
                const QPointF scene = canvas->mapToScene(local);
                const QPointF pixel(scene.x() * frameScaleX, scene.y() * frameScaleY);
                if (!hasPrevious) {
                    firstPixel = pixel;
                    hasPrevious = true;
                } else {
                    const qreal length = QLineF(previousPixel, pixel).length();
                    if (length > 0.0) {
                        const QPointF middle = (previousPixel + pixel) * 0.5;
                        sumX += middle.x() * length;
                        sumY += middle.y() * length;
                        weightSum += length;
                    }
                }
                previousPixel = pixel;
            }
            const QPointF expectedCentroid = weightSum > 0.0
                                                 ? QPointF(sumX / weightSum, sumY / weightSum)
                                                 : firstPixel;
            if (committedInk.pixels > 0)
                expectedDelta = QLineF(committedInk.centroid, expectedCentroid).length();
        }
        *expectedDeltaOut = expectedDelta;
        std::cout << "  " << label.toStdString() << " zoom=" << canvasItem->zoom()
                  << " livePixels=" << liveInk.pixels << " committedPixels=" << committedInk.pixels
                  << " liveShiftPx=" << *centroidDelta << " expectedShiftPx=" << expectedDelta
                  << '\n';
        // The release handler intentionally rejoins the lifted nib to the true
        // raw endpoint, so live and committed may differ by a few pixels there.
        return board->strokeCount() == 1 && liveInk.pixels > 100 && committedInk.pixels > 100
               && *centroidDelta < 30.0 && expectedDelta < 8.0;
    };

    // Zoom in at an off-centre anchor, exactly like Ctrl+wheel over the paper,
    // draw, lift, and compare the live overlay with the committed tile result.
    for (int i = 0; i < 4; ++i)
        sendWheel(QPointF(canvas->width() * 0.68, canvas->height() * 0.42), 120);
    QTest::qWait(220);
    const qreal zoomIn = canvasItem->zoom();
    qreal deltaIn = 0.0;
    qreal expectedIn = 0.0;
    const bool zoomInOk = runStroke(QStringLiteral("zoom-in"), &deltaIn, &expectedIn);

    // Undo the first stroke, zoom below 100%, and repeat so both directions of
    // the tile grid change are covered.
    QTest::qWait(80);
    board->undo();
    QTest::qWait(100);
    for (int i = 0; i < 5; ++i)
        sendWheel(QPointF(canvas->width() * 0.68, canvas->height() * 0.42), -120);
    QTest::qWait(220);
    const qreal zoomOut = canvasItem->zoom();
    qreal deltaOut = 0.0;
    qreal expectedOut = 0.0;
    const bool zoomOutOk = runStroke(QStringLiteral("zoom-out"), &deltaOut, &expectedOut);

    const bool passed = zoomInOk && zoomOutOk && !qFuzzyCompare(beforeZoom, zoomIn)
                        && zoomIn > 1.0 && zoomOut < 1.0;
    if (passed) {
        std::cout << "SPAN_ZOOM_PROBE_OK zoomIn=" << zoomIn << " zoomOut=" << zoomOut
                  << " liveShiftInPx=" << deltaIn << " liveShiftOutPx=" << deltaOut
                  << " expectedInPx=" << expectedIn << " expectedOutPx=" << expectedOut << '\n';
    } else {
        std::cerr << "SPAN_ZOOM_PROBE_FAILED zoomIn=" << zoomIn << " zoomOut=" << zoomOut
                  << " liveShiftInPx=" << deltaIn << " liveShiftOutPx=" << deltaOut
                  << " expectedInPx=" << expectedIn << " expectedOutPx=" << expectedOut
                  << " zoomInOk=" << zoomInOk << " zoomOutOk=" << zoomOutOk
                  << " strokes=" << board->strokeCount() << '\n';
    }
    application.exit(passed ? 0 : 3);
}

void benchmarkDrawing(QGuiApplication &application, QQuickWindow *window)
{
    auto *canvas = window->findChild<QQuickItem *>(QStringLiteral("canvasItem"));
    auto *board = window->findChild<BoardController *>(QStringLiteral("boardController"));
    auto *canvasItem = qobject_cast<CanvasItem *>(canvas);
    if (!window || !canvas || !board || !canvasItem) {
        std::cerr << "SPAN_BENCH_FAILED missing-objects\n";
        application.exit(3);
        return;
    }

    QPointingDevice penDevice(QStringLiteral("Benchmark pen"), 92001, QInputDevice::DeviceType::Stylus,
                              QPointingDevice::PointerType::Pen,
                              QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 1);
    auto sendTablet = [window, &penDevice](QEvent::Type type, const QPointF &position, qreal pressure,
                                           Qt::MouseButton button, Qt::MouseButtons buttons) {
        const QPoint global = window->mapToGlobal(position.toPoint());
        QTabletEvent event(type, &penDevice, position, QPointF(global), pressure, 0.0F, 0.0F, 0.0F, 0.0F,
                           0.0F, Qt::NoModifier, button, buttons);
        QCoreApplication::sendEvent(window, &event);
    };
    auto canvasScenePoint = [canvas](qreal localX, qreal localY) {
        return canvas->mapToScene(QPointF(localX, localY));
    };

    // Keep the probe window active so a background application cannot inject a
    // tablet cancel halfway through the long measurement stroke.
    window->raise();
    window->requestActivate();
    QTest::qWait(100);
    board->selectPreset(0);
    const QByteArray contentCommitMs = makeBenchmarkContent(board);
    QElapsedTimer contentSaveWait;
    contentSaveWait.start();
    while (board->saveStatus() != QStringLiteral("已保存") && contentSaveWait.elapsed() < 5000)
        QTest::qWait(10);

    // A long, fast active stroke over an already populated page. This is the path
    // that must stay smooth while writing; it is independent of how many strokes
    // the page already holds once the committed page cache is warm.
    constexpr int LiveSampleCount = 520;
    auto livePoint = [&](int index) {
        const qreal x = 400.0 + index * 1.25 + 60.0 * std::sin(index * 0.06);
        const qreal y = 260.0 + 190.0 * std::sin(index * 0.085) + 35.0 * std::sin(index * 0.31);
        return canvasScenePoint(x, y);
    };
    canvasItem->resetRenderStats();
    board->resetSaveStats();
    const int cacheBuildsBeforeLive = canvasItem->renderCacheBuilds();
    const qint64 cacheNsBeforeLive = canvasItem->cacheBuildNanoseconds();
    QElapsedTimer inputTimer;
    qint64 inputTotalNs = 0;
    qint64 inputMaxNs = 0;
    sendTablet(QEvent::TabletPress, livePoint(0), 0.55, Qt::LeftButton, Qt::LeftButton);
    for (int i = 1; i < LiveSampleCount; ++i) {
        inputTimer.restart();
        sendTablet(QEvent::TabletMove, livePoint(i), 0.3 + 0.4 * (0.5 + 0.5 * std::sin(i * 0.07)),
                   Qt::NoButton, Qt::LeftButton);
        const qint64 elapsed = inputTimer.nsecsElapsed();
        inputTotalNs += elapsed;
        inputMaxNs = qMax(inputMaxNs, elapsed);
        QTest::qWait(4);
    }
    sendTablet(QEvent::TabletRelease, livePoint(LiveSampleCount - 1), 0.0, Qt::LeftButton, Qt::NoButton);
    QTest::qWait(40);
    const qint64 liveFrames = canvasItem->paintFrames();
    const qint64 livePaintTotal = canvasItem->paintTotalNanoseconds();
    const qint64 livePaintMax = canvasItem->paintMaxNanoseconds();
    const int liveCacheBuilds = canvasItem->renderCacheBuilds() - cacheBuildsBeforeLive;
    const qint64 liveCacheNs = canvasItem->cacheBuildNanoseconds() - cacheNsBeforeLive;
    QElapsedTimer liveSaveWait;
    liveSaveWait.start();
    while (board->saveStatus() != QStringLiteral("已保存") && liveSaveWait.elapsed() < 3000)
        QTest::qWait(10);
    const qint64 liveSaveCount = board->saveCount();
    const qint64 liveSaveTotal = board->saveTotalNanoseconds();
    const qint64 liveSaveMax = board->saveMaxNanoseconds();
    QTest::qWait(120);
    const qint64 settledSaveCount = board->saveCount();

    // Pan the populated page for one continuous drag. A healthy cache does not
    // rebuild the whole page for every pointer move.
    canvasItem->resetRenderStats();
    const int cacheBuildsBeforePan = canvasItem->renderCacheBuilds();
    const QPointF panStart = canvasScenePoint(canvas->width() * 0.58, canvas->height() * 0.55);
    QTest::mousePress(window, Qt::MiddleButton, Qt::NoModifier, panStart.toPoint());
    for (int i = 1; i <= 70; ++i) {
        const QPointF point(panStart.x() + i * 2.2, panStart.y() + std::sin(i * 0.12) * 46.0);
        QTest::mouseMove(window, point.toPoint(), 3);
        QTest::qWait(3);
    }
    QTest::mouseRelease(window, Qt::MiddleButton, Qt::NoModifier,
                        QPointF(panStart.x() + 154.0, panStart.y() + 20.0).toPoint());
    QTest::qWait(60);
    const qint64 panFrames = canvasItem->paintFrames();
    const qint64 panPaintTotal = canvasItem->paintTotalNanoseconds();
    const qint64 panPaintMax = canvasItem->paintMaxNanoseconds();
    const int panCacheBuilds = canvasItem->renderCacheBuilds() - cacheBuildsBeforePan;
    canvasItem->resetView();
    QTest::qWait(60);

    const qint64 liveSampleCount = board->strokeCount() > 0
                                       ? board->document().strokeAt(board->document().strokeCount() - 1).samples.size()
                                       : 0;
    const bool healthy = liveFrames > 0 && liveSampleCount >= 400 && panFrames > 0
                         && liveCacheBuilds <= 4 && panCacheBuilds <= 16
                         && liveSaveCount >= 1 && settledSaveCount >= 1;
    if (!healthy) {
        std::cerr << "SPAN_BENCH_FAILED liveFrames=" << liveFrames << " liveSamples=" << liveSampleCount
                  << " liveCacheBuilds=" << liveCacheBuilds << " panCacheBuilds=" << panCacheBuilds
                  << " liveSaveCount=" << liveSaveCount << " settledSaveCount=" << settledSaveCount
                  << " panFrames=" << panFrames << '\n';
        application.exit(3);
        return;
    }
    std::cout << "SPAN_BENCH_OK totalStrokes=" << board->strokeCount()
              << " contentCommitMs=" << contentCommitMs.constData()
              << " liveSamples=" << liveSampleCount << " liveFrames=" << liveFrames
              << " livePaintAvgMs=" << (liveFrames > 0 ? livePaintTotal / 1.0e6 / liveFrames : 0.0)
              << " livePaintMaxMs=" << livePaintMax / 1.0e6
              << " liveCacheBuilds=" << liveCacheBuilds << " liveCacheMs=" << liveCacheNs / 1.0e6
              << " liveInputAvgMs=" << (LiveSampleCount > 0 ? inputTotalNs / 1.0e6 / LiveSampleCount : 0.0)
              << " liveInputMaxMs=" << inputMaxNs / 1.0e6
              << " liveSaveCount=" << liveSaveCount
              << " liveSaveAvgMs=" << (liveSaveCount > 0 ? liveSaveTotal / 1.0e6 / liveSaveCount : 0.0)
              << " liveSaveMaxMs=" << liveSaveMax / 1.0e6
              << " settledSaveCount=" << settledSaveCount
              << " panFrames=" << panFrames
              << " panPaintAvgMs=" << (panFrames > 0 ? panPaintTotal / 1.0e6 / panFrames : 0.0)
              << " panPaintMaxMs=" << panPaintMax / 1.0e6
              << " panCacheBuilds=" << panCacheBuilds << '\n';
    application.exit(0);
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
    QElapsedTimer saveWait;
    saveWait.start();
    while (board->saveStatus() != QStringLiteral("已保存") && saveWait.elapsed() < 3000)
        QTest::qWait(20);
    const bool autosaveSettled = board->saveStatus() == QStringLiteral("已保存");

    const bool screenshotSaved = saveScreenshot(window, screenshotPath);

    // One button changes role: "full screen" while windowed, "shrink" while
    // full screen. A separate minimize control is deliberately not present.
    QQuickItem *windowModeButton = window->findChild<QQuickItem *>(QStringLiteral("windowModeButton"));
    auto clickItem = [window](QQuickItem *item) {
        if (!item || !item->isVisible())
            return false;
        const QPoint center = item->mapToScene(QPointF(item->width() * 0.5, item->height() * 0.5)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center);
        return true;
    };
    const QPointF modeOrigin = windowModeButton
                                   ? windowModeButton->mapToScene(QPointF(0, 0))
                                   : QPointF(-1, -1);
    const bool singleWindowControl = windowModeButton
                                     && !window->findChild<QQuickItem *>(QStringLiteral("fullscreenButton"))
                                     && !window->findChild<QQuickItem *>(QStringLiteral("minimizeButton"));
    const bool windowControlsVisible = singleWindowControl && windowModeButton->isVisible()
                                       && modeOrigin.x() > window->width() * 0.7
                                       && modeOrigin.y() < 120;
    const QFileInfo screenshotInfo(screenshotPath);
    const QString fullscreenScreenshotPath = screenshotInfo.dir().filePath(
        screenshotInfo.completeBaseName() + QStringLiteral("-fullscreen.png"));
    const QString compactScreenshotPath = screenshotInfo.dir().filePath(
        screenshotInfo.completeBaseName() + QStringLiteral("-compact.png"));
    const QString hoverWindowModeScreenshotPath = screenshotInfo.dir().filePath(
        screenshotInfo.completeBaseName() + QStringLiteral("-hover-window-mode.png"));
    const QString hoverSidebarScreenshotPath = screenshotInfo.dir().filePath(
        screenshotInfo.completeBaseName() + QStringLiteral("-hover-sidebar.png"));
    const QString hoverSidebarClosedScreenshotPath = screenshotInfo.dir().filePath(
        screenshotInfo.completeBaseName() + QStringLiteral("-hover-sidebar-closed.png"));
    const QPoint neutralPoint = canvas->mapToScene(QPointF(canvas->width() * 0.85,
                                                           canvas->height() * 0.85)).toPoint();
    auto moveAway = [window, neutralPoint]() {
        QTest::mouseMove(window, neutralPoint, 10);
        QTest::qWait(100);
    };
    auto hoverAndShoot = [&](QQuickItem *item, const QString &path) {
        if (!item || !item->isVisible())
            return false;
        const QPoint center = item->mapToScene(QPointF(item->width() * 0.5, item->height() * 0.5)).toPoint();
        QTest::mouseMove(window, center, 10);
        QTest::qWait(160);
        return item->property("hovered").toBool() && saveScreenshot(window, path);
    };

    // The full-screen/shrink icon is the same in both states, and both window
    // controls expose a hover background.
    const bool hoverWindowMode = windowControlsVisible
                                 && hoverAndShoot(windowModeButton, hoverWindowModeScreenshotPath);
    moveAway();
    const bool hoverSidebarOpen = sidebarToggle
                                  && hoverAndShoot(sidebarToggle, hoverSidebarScreenshotPath);
    bool hoverSidebarClosed = false;
    if (hoverSidebarOpen) {
        clickItem(sidebarToggle);
        QTest::qWait(230);
        const bool sidebarClosed = !window->property("sidebarOpen").toBool();
        hoverSidebarClosed = sidebarClosed && sidebarToggle->property("hovered").toBool()
                             && saveScreenshot(window, hoverSidebarClosedScreenshotPath);
        clickItem(sidebarToggle);
        QTest::qWait(230);
        moveAway();
    }

    bool fullscreenEntered = false;
    bool fullscreenExited = false;
    bool fullscreenScreenshotSaved = false;
    bool fullscreenHover = false;
    if (windowControlsVisible) {
        clickItem(windowModeButton);
        QTest::qWait(350);
        fullscreenEntered = window->visibility() == QWindow::FullScreen
                            || (window->windowStates() & Qt::WindowFullScreen);
        if (fullscreenEntered) {
            const QPoint center = windowModeButton
                                      ->mapToScene(QPointF(windowModeButton->width() * 0.5,
                                                           windowModeButton->height() * 0.5))
                                      .toPoint();
            QTest::mouseMove(window, center, 10);
            QTest::qWait(160);
            fullscreenHover = windowModeButton->property("hovered").toBool();
            moveAway();
            fullscreenScreenshotSaved = saveScreenshot(window, fullscreenScreenshotPath);
        }
        clickItem(windowModeButton);
        QTest::qWait(350);
        fullscreenExited = window->visibility() != QWindow::FullScreen
                           && !(window->windowStates() & Qt::WindowFullScreen);
    }

    bool compactControlsVisible = false;
    bool compactScreenshotSaved = false;
    if (windowControlsVisible) {
        const QSize originalSize = window->size();
        window->resize(980, 640);
        QTest::qWait(300);
        const QPointF compactOrigin = windowModeButton->mapToScene(QPointF(0, 0));
        compactControlsVisible = windowModeButton->isVisible()
                                 && compactOrigin.x() >= 0
                                 && compactOrigin.x() + windowModeButton->width() <= window->width()
                                 && compactOrigin.y() >= 0
                                 && compactOrigin.y() + windowModeButton->height() <= window->height();
        compactScreenshotSaved = saveScreenshot(window, compactScreenshotPath);
        window->resize(originalSize);
        QTest::qWait(300);
    }
    const bool windowControlsWork = windowControlsVisible && fullscreenEntered && fullscreenExited
                                    && fullscreenScreenshotSaved && compactControlsVisible
                                    && compactScreenshotSaved;
    const bool hoverStylesWork = hoverWindowMode && hoverSidebarOpen && hoverSidebarClosed
                                 && fullscreenHover;

    const bool passed = pagesWork && panned && sidebarWorks && rippleRemoved && nativePenWavesDisabled
                        && imagePasted && imageMoved && imageResized && imageFlipped
                        && renderCacheIncremental && autosaveSettled && windowControlsWork
                        && hoverStylesWork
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
                  << " autosave=settled windowMode=single fullscreen=1 compact=1 hover=1"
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
                  << " imageFlipped=" << imageFlipped << " shortcuts=" << keyboardShortcutsWorked
                  << " renderCache=" << renderCacheIncremental
                  << " autosave=" << autosaveSettled
                  << " windowControls=" << windowControlsWork
                  << " fullscreenEntered=" << fullscreenEntered << " fullscreenExited=" << fullscreenExited
                  << " fullscreenShot=" << fullscreenScreenshotSaved
                  << " compact=" << compactControlsVisible << " compactShot=" << compactScreenshotSaved
                  << " hover=" << hoverStylesWork << " hoverWindowMode=" << hoverWindowMode
                  << " hoverSidebarOpen=" << hoverSidebarOpen
                  << " hoverSidebarClosed=" << hoverSidebarClosed
                  << " fullscreenHover=" << fullscreenHover << '\n';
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
    const bool benchmarkDrawingRequested = application.arguments().contains(QStringLiteral("--benchmark-drawing"));
    const qsizetype zoomProbeIndex = application.arguments().indexOf(QStringLiteral("--probe-zoom-draw"));
    if (zoomProbeIndex >= 0 && zoomProbeIndex + 1 < application.arguments().size()) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        const QString prefix = application.arguments().at(zoomProbeIndex + 1);
        QTimer::singleShot(420, &application, [&application, window, prefix]() {
            zoomDrawProbe(application, window, prefix);
        });
    } else if (benchmarkDrawingRequested) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QTimer::singleShot(420, &application, [&application, window]() {
            benchmarkDrawing(application, window);
        });
    } else if (!exercisePath.isEmpty()) {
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
