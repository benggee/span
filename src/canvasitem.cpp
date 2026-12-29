#include "canvasitem.h"
#include "penfeedback.h"

#include <QMouseEvent>
#include <QCoreApplication>
#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QLineF>
#include <QCursor>
#include <QPointingDevice>
#include <QPixmap>
#include <QQuickWindow>
#include <QTabletEvent>
#include <QWheelEvent>
#include <QUuid>
#include <QUrl>
#include <QtMath>
#include <cmath>
#include <utility>

CanvasItem::CanvasItem(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton);
    setOpaquePainting(false);
    setAntialiasing(true);
    setAcceptHoverEvents(true);
    m_fineCrossCursor = createFineCrossCursor();
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
        if (m_window)
            m_window->removeEventFilter(this);
        m_window = window;
        if (m_window) {
            window->installEventFilter(this);
            PenFeedback::suppressForWindow(window);
        }
    });
    connect(this, &CanvasItem::viewChanged, this, [this]() { invalidateRenderCache(); });
    updateCursor();
}

void CanvasItem::setController(BoardController *controller)
{
    if (m_controller == controller)
        return;
    if (m_controller)
        QObject::disconnect(m_controller, nullptr, this, nullptr);
    m_controller = controller;
    if (m_controller) {
        connect(m_controller, &BoardController::strokeCommitted, this, [this](const Stroke &stroke) {
            m_cacheAppendPending = true;
            appendCommittedStrokeToCache(stroke);
        });
        connect(m_controller, &BoardController::strokesChanged, this, [this]() {
            if (m_cacheAppendPending)
                m_cacheAppendPending = false;
            else
                invalidateRenderCache();
            update();
        });
        connect(m_controller, &BoardController::eraserChanged, this, &CanvasItem::updateCursor);
        connect(m_controller, &BoardController::imagesChanged, this, [this]() {
            invalidateRenderCache();
            update();
            notifySelectionOverlay();
        });
        connect(m_controller, &BoardController::selectionChanged, this, [this]() {
            update();
            notifySelectionOverlay();
        });
        connect(m_controller, &BoardController::selectionToolChanged, this, [this]() {
            updateCursor();
            update();
            notifySelectionOverlay();
        });
        connect(m_controller, &BoardController::currentPageChanged, this, [this]() {
            m_imageCache.clear();
            m_imageDragMode = ImageDragMode::None;
            invalidateRenderCache();
            update();
            notifySelectionOverlay();
        });
    }
    m_cacheAppendPending = false;
    invalidateRenderCache();
    updateCursor();
    emit controllerChanged();
    update();
}

QCursor CanvasItem::createFineCrossCursor()
{
    // A 16 px cross replaces Qt's roughly 32 px system cross. Two short arms per
    // side leave the nib area clear and remain visible over both paper and ink.
    QPixmap image(16, 16);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, false);
    const QColor outline(0, 0, 0, 154);
    const QColor core(255, 255, 255, 235);
    auto drawArms = [&painter](const QColor &color, int width) {
        QPen pen(color);
        pen.setWidth(width);
        pen.setCapStyle(Qt::FlatCap);
        painter.setPen(pen);
        painter.drawLine(QPointF(8, 2.5), QPointF(8, 5.5));
        painter.drawLine(QPointF(8, 10.5), QPointF(8, 13.5));
        painter.drawLine(QPointF(2.5, 8), QPointF(5.5, 8));
        painter.drawLine(QPointF(10.5, 8), QPointF(13.5, 8));
    };
    drawArms(outline, 3);
    drawArms(core, 1);
    painter.end();
    return QCursor(image, 8, 8);
}

QImage CanvasItem::decodedImage(const ImageObject &image)
{
    const auto cached = m_imageCache.constFind(image.id);
    if (cached != m_imageCache.constEnd())
        return *cached;
    QImage decoded = QImage::fromData(image.encodedData);
    if (!decoded.isNull())
        m_imageCache.insert(image.id, decoded);
    return decoded;
}

QRectF CanvasItem::imageScreenRect(const ImageObject &image) const
{
    const QPointF center = worldToScreen(image.center);
    const QSizeF displaySize = image.size * m_zoom;
    return QRectF(center.x() - displaySize.width() * 0.5, center.y() - displaySize.height() * 0.5,
                  displaySize.width(), displaySize.height());
}

const ImageObject *CanvasItem::displayedImage(const QString &id) const
{
    if (m_imageDragMode != ImageDragMode::None && m_dragImageId == id)
        return &m_dragPreview;
    return m_controller ? m_controller->document().imageById(id) : nullptr;
}

QRectF CanvasItem::selectedImageScreenRect() const
{
    if (!m_controller || !m_controller->selectionTool() || !m_controller->hasSelectedImage())
        return {};
    const ImageObject *image = displayedImage(m_controller->selectedImageId());
    if (!image)
        return {};
    // Internal hit testing uses CanvasItem-local coordinates. The public QML
    // property uses scene/window coordinates so floating controls and input agree
    // with the painted image even though the canvas sits inside a small margin.
    const QRectF local = imageScreenRect(*image);
    return QRectF(mapToScene(local.topLeft()), mapToScene(local.bottomRight()));
}

void CanvasItem::notifySelectionOverlay()
{
    emit selectionOverlayChanged();
}

void CanvasItem::drawEmbeddedImage(QPainter *painter, const ImageObject &image)
{
    const QImage decoded = decodedImage(image);
    if (decoded.isNull())
        return;
    const QRectF target = imageScreenRect(image);
    const QPointF center = target.center();
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->translate(center);
    painter->scale(image.flipHorizontal ? -1.0 : 1.0, image.flipVertical ? -1.0 : 1.0);
    painter->translate(-center);
    painter->drawImage(target, decoded);
    painter->restore();
}

void CanvasItem::drawImageSelection(QPainter *painter) const
{
    const ImageObject *image = displayedImage(m_controller->selectedImageId());
    if (!image)
        return;
    const QRectF box = imageScreenRect(*image);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setBrush(Qt::NoBrush);
    QPen border(QColor(QStringLiteral("#7657E8")));
    border.setWidthF(1.6);
    border.setCosmetic(true);
    painter->setPen(border);
    painter->drawRect(box);

    painter->setPen(QPen(QColor(QStringLiteral("#7657E8")), 1.5));
    painter->setBrush(QColor(QStringLiteral("#FFFDF8")));
    const QPointF handles[] = {box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()};
    for (const QPointF &handle : handles)
        painter->drawEllipse(handle, 6.0, 6.0);
    painter->restore();
}

QString CanvasItem::imageAt(const QPointF &position) const
{
    if (!m_controller)
        return {};
    const QVector<ImageObject> &images = m_controller->document().images();
    for (int i = images.size() - 1; i >= 0; --i) {
        if (imageScreenRect(images.at(i)).contains(position))
            return images.at(i).id;
    }
    return {};
}

int CanvasItem::resizeHandleAt(const QPointF &position, const ImageObject &image) const
{
    const QRectF box = imageScreenRect(image);
    const QPointF handles[] = {box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()};
    for (int i = 0; i < 4; ++i) {
        if (QLineF(position, handles[i]).length() <= 12.0)
            return i;
    }
    return -1;
}

void CanvasItem::beginImageInteraction(const QPointF &position)
{
    if (!m_controller || !m_controller->selectionTool())
        return;
    m_imageDragMode = ImageDragMode::None;
    m_dragHandle = -1;
    if (m_controller->hasSelectedImage()) {
        const ImageObject *selected = m_controller->document().imageById(m_controller->selectedImageId());
        if (selected) {
            const int handle = resizeHandleAt(position, *selected);
            if (handle >= 0) {
                m_dragImageId = selected->id;
                m_dragOriginal = *selected;
                m_dragPreview = *selected;
                m_dragHandle = handle;
                m_imageDragMode = ImageDragMode::Resize;
                m_imageDragStartWorld = screenToWorld(position);
                invalidateRenderCache();
                update();
                return;
            }
        }
    }

    const QString hit = imageAt(position);
    if (hit.isEmpty()) {
        m_controller->clearSelection();
        return;
    }
    m_controller->selectImage(hit);
    const ImageObject *image = m_controller->document().imageById(hit);
    if (!image)
        return;
    m_dragImageId = hit;
    m_dragOriginal = *image;
    m_dragPreview = *image;
    m_imageDragMode = ImageDragMode::Move;
    m_imageDragStartWorld = screenToWorld(position);
    invalidateRenderCache();
    update();
}

void CanvasItem::continueImageInteraction(const QPointF &position)
{
    if (m_imageDragMode == ImageDragMode::None)
        return;
    const QPointF world = screenToWorld(position);
    if (m_imageDragMode == ImageDragMode::Move) {
        m_dragPreview.center = m_dragOriginal.center + (world - m_imageDragStartWorld);
    } else {
        const qreal signX = (m_dragHandle == 1 || m_dragHandle == 2) ? 1.0 : -1.0;
        const qreal signY = (m_dragHandle >= 2) ? 1.0 : -1.0;
        const QPointF halfVector(signX * m_dragOriginal.size.width() * 0.5,
                                 signY * m_dragOriginal.size.height() * 0.5);
        const QPointF oppositeCorner = m_dragOriginal.center - halfVector;
        const QPointF currentVector = world - oppositeCorner;
        const qreal denominator = QPointF::dotProduct(halfVector, halfVector);
        if (denominator <= 0.0001)
            return;
        const qreal minimumScale = qMax(28.0 / (m_dragOriginal.size.width() * m_zoom),
                                        28.0 / (m_dragOriginal.size.height() * m_zoom));
        // currentVector spans the whole opposite-to-handle diagonal (twice
        // halfVector). Projecting onto halfVector therefore needs the 0.5 factor:
        // at contact currentVector == 2 * halfVector and scale must be exactly 1.
        const qreal scale = qMax(minimumScale,
                                 0.5 * QPointF::dotProduct(currentVector, halfVector) / denominator);
        m_dragPreview.size = m_dragOriginal.size * scale;
        m_dragPreview.center = oppositeCorner + halfVector * scale;
    }
    notifySelectionOverlay();
    update();
}

void CanvasItem::finishImageInteraction()
{
    if (m_imageDragMode == ImageDragMode::None)
        return;
    const QString id = m_dragImageId;
    const ImageObject preview = m_dragPreview;
    const ImageObject original = m_dragOriginal;
    m_imageDragMode = ImageDragMode::None;
    m_dragImageId.clear();
    m_dragHandle = -1;
    if (m_controller && (preview.center != original.center || preview.size != original.size))
        m_controller->updateImageTransform(id, preview.center, preview.size);
    invalidateRenderCache();
    notifySelectionOverlay();
    update();
}

bool CanvasItem::insertImage(const QImage &image)
{
    if (!m_controller || image.isNull())
        return false;
    QByteArray encoded;
    QBuffer buffer(&encoded);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
        return false;
    const qreal ratio = image.devicePixelRatio() > 0.0 ? image.devicePixelRatio() : 1.0;
    QSizeF screenSize(image.width() / ratio, image.height() / ratio);
    const qreal fit = qMin<qreal>(1.0, qMin(width() * 0.76 / screenSize.width(), height() * 0.76 / screenSize.height()));
    const QSizeF worldSize = screenSize * fit / m_zoom;
    ImageObject object;
    object.center = m_center;
    object.size = worldSize;
    object.format = QStringLiteral("png");
    object.encodedData = encoded;
    return !m_controller->addImage(std::move(object)).isEmpty();
}

void CanvasItem::pasteFromClipboard()
{
    QClipboard *clipboard = QGuiApplication::clipboard();
    QImage image = clipboard->image();
    if (image.isNull() && clipboard->mimeData() && clipboard->mimeData()->hasUrls()) {
        for (const QUrl &url : clipboard->mimeData()->urls()) {
            if (!url.isLocalFile())
                continue;
            QImage fromFile(url.toLocalFile());
            if (!fromFile.isNull()) {
                image = fromFile;
                break;
            }
        }
    }
    if (!image.isNull())
        insertImage(image);
}

QPointF CanvasItem::screenToWorld(const QPointF &position) const
{
    return m_center + (position - QPointF(width() * 0.5, height() * 0.5)) / m_zoom;
}

QPointF CanvasItem::worldToScreen(const QPointF &position) const
{
    return (position - m_center) * m_zoom + QPointF(width() * 0.5, height() * 0.5);
}

qreal CanvasItem::widthFor(const StrokeBrush &brush, float pressure) const
{
    if (brush.highlighter)
        return brush.width * m_zoom;
    const qreal amount = 0.38 + 0.62 * qBound(0.0, static_cast<qreal>(pressure), 1.0);
    return qMax(0.9, brush.width * amount * m_zoom);
}

void CanvasItem::drawStroke(QPainter *painter, const Stroke &stroke, bool preview) const
{
    if (stroke.samples.isEmpty())
        return;
    painter->save();
    painter->setOpacity(stroke.brush.opacity);
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPen pen(stroke.brush.color);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);

    // Render from a dense Catmull-Rom curve instead of connecting raw samples.
    // This removes direction changes at input events while keeping pressure continuous.
    const QVector<InkSample> samples = smoothInkSamples(stroke.samples, m_zoom);
    auto sampleScreenPosition = [this, &stroke](const InkSample &sample) {
        return worldToScreen(stroke.origin + sample.offset);
    };

    if (samples.size() == 1) {
        // While the nib is merely touching down, do not paint a temporary round
        // "ripple" under the crosshair. A click that never moves still commits a dot.
        if (preview) {
            painter->restore();
            return;
        }
        const InkSample &sample = samples.constFirst();
        const qreal diameter = widthFor(stroke.brush, sample.pressure);
        painter->setPen(Qt::NoPen);
        painter->setBrush(stroke.brush.color);
        painter->drawEllipse(sampleScreenPosition(sample), diameter * 0.5, diameter * 0.5);
        painter->restore();
        return;
    }

    // A highlighter is one translucent shape. Drawing it segment by segment would
    // compound alpha at every joint and leave visible dark beads along a smooth stroke.
    if (stroke.brush.highlighter) {
        QPainterPath path(sampleScreenPosition(samples.constFirst()));
        for (int i = 1; i < samples.size(); ++i)
            path.lineTo(sampleScreenPosition(samples.at(i)));
        pen.setWidthF(widthFor(stroke.brush, 1.0F));
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(path);
        painter->restore();
        return;
    }

    for (int i = 1; i < samples.size(); ++i) {
        const InkSample &previous = samples.at(i - 1);
        const InkSample &current = samples.at(i);
        pen.setWidthF(widthFor(stroke.brush, 0.5F * (previous.pressure + current.pressure)));
        painter->setPen(pen);
        painter->drawLine(sampleScreenPosition(previous), sampleScreenPosition(current));
    }
    painter->restore();
}

void CanvasItem::invalidateRenderCache()
{
    m_renderCacheDirty = true;
}

void CanvasItem::drawDocumentToCache(QPainter &painter)
{
    // Embedded images sit above the paper and below both highlighter and ink, so
    // every pen can annotate directly over a pasted picture.
    for (const ImageObject &image : m_controller->document().images()) {
        if (m_imageDragMode != ImageDragMode::None && image.id == m_dragImageId)
            continue;
        drawEmbeddedImage(&painter, image);
    }

    const QVector<Stroke> &strokes = m_controller->document().strokes();
    for (const Stroke &stroke : strokes) {
        if (stroke.brush.highlighter)
            drawStroke(&painter, stroke, false);
    }
    for (const Stroke &stroke : strokes) {
        if (!stroke.brush.highlighter)
            drawStroke(&painter, stroke, false);
    }
}

void CanvasItem::ensureRenderCache()
{
    if (!m_controller || width() <= 0 || height() <= 0)
        return;
    const qreal dpr = m_window ? m_window->effectiveDevicePixelRatio() : 1.0;
    const QSize pixelSize(qMax(1, qCeil(width() * dpr)), qMax(1, qCeil(height() * dpr)));
    if (!m_renderCacheDirty && m_renderCache.size() == pixelSize
        && qFuzzyCompare(m_renderCacheDpr, dpr))
        return;

    QImage cache(pixelSize, QImage::Format_ARGB32_Premultiplied);
    cache.setDevicePixelRatio(dpr);
    cache.fill(Qt::transparent);
    QPainter cachePainter(&cache);
    cachePainter.setRenderHint(QPainter::Antialiasing, true);
    drawDocumentToCache(cachePainter);
    cachePainter.end();

    m_renderCache = std::move(cache);
    m_renderCacheDpr = dpr;
    m_renderCacheDirty = false;
    ++m_renderCacheBuilds;
}

void CanvasItem::appendCommittedStrokeToCache(const Stroke &stroke)
{
    if (stroke.brush.highlighter) {
        // A new highlighter may belong underneath existing ink, so rebuild layers.
        invalidateRenderCache();
        return;
    }
    if (!renderCacheReady() || m_renderCacheDirty || m_renderCache.isNull())
        return;
    QPainter cachePainter(&m_renderCache);
    cachePainter.setRenderHint(QPainter::Antialiasing, true);
    drawStroke(&cachePainter, stroke, false);
    cachePainter.end();
    ++m_cachedStrokeAppends;
}

void CanvasItem::paint(QPainter *painter)
{
    if (!m_controller)
        return;

    // The interactive path only blits one committed-page texture and renders the
    // current stroke. Expensive Catmull sampling is never repeated for history.
    ensureRenderCache();
    if (!m_renderCache.isNull())
        painter->drawImage(QPointF(0, 0), m_renderCache);

    // During image transforms the cache omits the moving image; draw its preview above it.
    if (m_imageDragMode != ImageDragMode::None)
        drawEmbeddedImage(painter, m_dragPreview);

    if (m_drawing)
        drawStroke(painter, m_activeStroke, true);
    if (m_controller->selectionTool() && m_controller->hasSelectedImage())
        drawImageSelection(painter);
}

void CanvasItem::beginStroke(const QPointF &position, float pressure, qint64 timestampMs)
{
    if (!m_controller || m_controller->eraser() || m_controller->selectionTool())
        return;
    m_activeStroke = {};
    m_activeStroke.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_activeStroke.brush = m_controller->currentBrush();
    m_strokeStartTimestamp = timestampMs;
    m_lastRawScreenPosition = position;
    m_lastRawPressure = qBound(0.0F, pressure, 1.0F);
    m_inputFilter.begin(position, timestampMs, m_lastRawPressure);
    m_lastFilteredScreenPosition = position;
    m_lastInputTimestamp = timestampMs;
    m_activeStroke.origin = screenToWorld(position);
    m_activeStroke.samples.append({QPointF(0, 0), static_cast<float>(m_inputFilter.filteredPressure()), 0});
    m_drawing = true;
    setDrawingState(true);
    update();
}

void CanvasItem::extendStroke(const QPointF &position, float pressure, qint64 timestampMs)
{
    if (!m_drawing || m_activeStroke.samples.isEmpty())
        return;
    const qreal rawDistance = QLineF(position, m_lastRawScreenPosition).length();
    if (rawDistance < 0.38)
        return;
    m_lastRawScreenPosition = position;
    m_lastRawPressure = qBound(0.0F, pressure, 1.0F);
    const float filteredPressure = m_inputFilter.filterPressure(m_lastRawPressure, timestampMs);
    const QPointF filteredScreenPosition = m_inputFilter.filter(position, timestampMs);
    m_lastFilteredScreenPosition = filteredScreenPosition;
    m_lastInputTimestamp = timestampMs;
    if (QLineF(filteredScreenPosition, worldToScreen(m_activeStroke.origin + m_activeStroke.samples.constLast().offset)).length() < 0.06)
        return;
    const QPointF world = screenToWorld(filteredScreenPosition);
    const QPointF offset = world - m_activeStroke.origin;
    const qint64 relativeTimestamp = qMax<qint64>(0, timestampMs - m_strokeStartTimestamp);
    m_activeStroke.samples.append({offset, filteredPressure, relativeTimestamp});
    update();
}

void CanvasItem::finishStroke()
{
    if (!m_drawing)
        return;
    m_drawing = false;
    // The adaptive filter intentionally trades a little lag for stability. Rejoin the
    // lifted nib to the true endpoint so fast endings do not finish short of the pen.
    if (m_activeStroke.samples.size() > 1 && !m_activeStroke.samples.isEmpty()) {
        const qreal unfinished = QLineF(m_lastRawScreenPosition, m_lastFilteredScreenPosition).length();
        if (unfinished > 0.18) {
            const QPointF rawOffset = screenToWorld(m_lastRawScreenPosition) - m_activeStroke.origin;
            const QPointF previousOffset = m_activeStroke.samples.constLast().offset;
            if (QLineF(rawOffset, previousOffset).length() * m_zoom > 0.12) {
                const qint64 relativeTimestamp = qMax<qint64>(0, m_lastInputTimestamp - m_strokeStartTimestamp);
                m_activeStroke.samples.append({rawOffset, static_cast<float>(m_inputFilter.filteredPressure()), relativeTimestamp});
            }
        }
    }
    if (m_controller && !m_activeStroke.samples.isEmpty())
        m_controller->commitStroke(m_activeStroke);
    m_activeStroke = {};
    setDrawingState(false);
    update();
}

void CanvasItem::beginErase(const QPointF &position)
{
    m_erasing = true;
    setDrawingState(true);
    continueErase(position);
}

void CanvasItem::continueErase(const QPointF &position)
{
    if (!m_controller || !m_erasing)
        return;
    const qreal radius = 10.0 / m_zoom;
    m_controller->eraseAt(screenToWorld(position), radius);
}

void CanvasItem::finishErase()
{
    if (!m_erasing)
        return;
    m_erasing = false;
    setDrawingState(false);
}

void CanvasItem::mousePressEvent(QMouseEvent *event)
{
    setFocus(true);
    if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_lastPointerPosition = event->position();
        setKeepMouseGrab(true);
        setCursor(QCursor(Qt::ClosedHandCursor));
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton || !m_controller) {
        event->ignore();
        return;
    }
    if (m_tabletGuard.isValid() && m_tabletGuard.elapsed() < 80) {
        event->accept();
        return;
    }
    if (m_controller->selectionTool())
        beginImageInteraction(event->position());
    else if (m_controller->eraser())
        beginErase(event->position());
    else
        beginStroke(event->position(), 0.72F, m_mouseClock.restart());
    event->accept();
}

void CanvasItem::mouseMoveEvent(QMouseEvent *event)
{
    if (m_panning) {
        const QPointF delta = event->position() - m_lastPointerPosition;
        m_lastPointerPosition = event->position();
        m_center -= delta / m_zoom;
        emit viewChanged();
        notifySelectionOverlay();
        update();
        event->accept();
        return;
    }
    if (m_controller && m_controller->selectionTool()) {
        if (m_imageDragMode != ImageDragMode::None)
            continueImageInteraction(event->position());
    } else if (m_controller && m_controller->eraser()) {
        if (m_erasing)
            continueErase(event->position());
    } else if (m_drawing) {
        extendStroke(event->position(), 0.72F, m_mouseClock.elapsed());
    }
    event->accept();
}

void CanvasItem::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton && m_panning) {
        m_panning = false;
        setKeepMouseGrab(false);
        updateCursor();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton) {
        if (m_controller && m_controller->selectionTool())
            finishImageInteraction();
        else if (m_controller && m_controller->eraser())
            finishErase();
        else
            finishStroke();
        event->accept();
        return;
    }
    event->ignore();
}

void CanvasItem::hoverEnterEvent(QHoverEvent *event)
{
    // Reassert the canvas cursor whenever the pointer returns from QML chrome.
    // This prevents a cached hand or arrow from surviving a tool switch.
    updateCursor();
    QQuickPaintedItem::hoverEnterEvent(event);
}

void CanvasItem::hoverMoveEvent(QHoverEvent *event)
{
    updateCursor();
    QQuickPaintedItem::hoverMoveEvent(event);
}

bool CanvasItem::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        QQuickItem *focused = m_window ? m_window->activeFocusItem() : nullptr;
        const bool canvasHasShortcutContext = !focused || focused == this;
        if (canvasHasShortcutContext && m_controller) {
            if (keyEvent->matches(QKeySequence::Undo)) {
                m_controller->undo();
                keyEvent->accept();
                return true;
            }
            if (keyEvent->matches(QKeySequence::Redo)) {
                m_controller->redo();
                keyEvent->accept();
                return true;
            }
            if (keyEvent->matches(QKeySequence::Paste)) {
                pasteFromClipboard();
                keyEvent->accept();
                return true;
            }
        }
    }
    if (event->type() == QEvent::TabletPress || event->type() == QEvent::TabletMove
        || event->type() == QEvent::TabletRelease) {
        auto *tabletEvent = static_cast<QTabletEvent *>(event);
        if (m_tabletForwardedToUi) {
            forwardTabletAsMouse(tabletEvent);
            if (tabletEvent->type() == QEvent::TabletRelease)
                m_tabletForwardedToUi = false;
            return true;
        }
        if (tabletEvent->type() == QEvent::TabletPress && isOverInteractiveChrome(tabletEvent->position())) {
            m_tabletForwardedToUi = true;
            forwardTabletAsMouse(tabletEvent);
            return true;
        }
        handleTabletEvent(tabletEvent);
        return true;
    }
    return QQuickPaintedItem::eventFilter(watched, event);
}

bool CanvasItem::isOverInteractiveChrome(const QPointF &scenePosition) const
{
    if (!m_window)
        return false;
    QQuickItem *chrome = m_window->findChild<QQuickItem *>(QStringLiteral("interactiveChrome"));
    if (!chrome || !chrome->isVisible())
        return false;
    const QPointF chromePosition = chrome->mapFromScene(scenePosition);
    return chrome->contains(chromePosition) && chrome->childAt(chromePosition.x(), chromePosition.y()) != nullptr;
}

void CanvasItem::forwardTabletAsMouse(QTabletEvent *event)
{
    if (!m_window)
        return;
    // Qt Quick controls consume pointer events, not raw tablet events. Forward a
    // stylus contact over our chrome as a left-button contact so Wacom nibs can
    // operate pens, the page sidebar and every other control like a mouse.
    m_tabletGuard.start();
    const QEvent::Type type = event->type() == QEvent::TabletPress ? QEvent::MouseButtonPress
                              : event->type() == QEvent::TabletMove ? QEvent::MouseMove
                              : QEvent::MouseButtonRelease;
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent mouseEvent(type, event->position(), event->position(), event->globalPosition(),
                           Qt::LeftButton, buttons, event->modifiers());
    QCoreApplication::sendEvent(m_window.data(), &mouseEvent);
}

void CanvasItem::handleTabletEvent(QTabletEvent *event)
{
    m_tabletGuard.start();
    if (!m_controller) {
        event->ignore();
        return;
    }
    const QPointF localPosition = mapFromScene(event->position());
    if (event->type() == QEvent::TabletPress && !contains(localPosition)) {
        event->ignore();
        return;
    }
    const float pressure = qBound(0.0F, static_cast<float>(event->pressure()), 1.0F);
    const bool eraserTip = event->pointerType() == QPointingDevice::PointerType::Eraser;
    const bool imageInteraction = m_controller->selectionTool() && !eraserTip;
    switch (event->type()) {
    case QEvent::TabletPress:
        if (imageInteraction)
            beginImageInteraction(localPosition);
        else if (eraserTip || m_controller->eraser())
            beginErase(localPosition);
        else
            beginStroke(localPosition, pressure, event->timestamp());
        break;
    case QEvent::TabletMove:
        if (imageInteraction)
            continueImageInteraction(localPosition);
        else if (eraserTip || m_controller->eraser())
            continueErase(localPosition);
        else
            extendStroke(localPosition, pressure, event->timestamp());
        break;
    case QEvent::TabletRelease:
        if (imageInteraction)
            finishImageInteraction();
        else if (eraserTip || m_controller->eraser())
            finishErase();
        else
            finishStroke();
        break;
    default:
        break;
    }
    event->accept();
}

void CanvasItem::wheelEvent(QWheelEvent *event)
{
    const QPoint angle = event->angleDelta();
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        const qreal steps = angle.y() / 120.0;
        zoomAt(event->position(), std::pow(1.12, steps));
    } else if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        m_center.rx() -= angle.y() / 120.0 * 52.0 / m_zoom;
        emit viewChanged();
        notifySelectionOverlay();
        update();
    } else {
        m_center.ry() -= angle.y() / 120.0 * 52.0 / m_zoom;
        emit viewChanged();
        notifySelectionOverlay();
        update();
    }
    event->accept();
}

void CanvasItem::setZoom(qreal zoom, const QPointF &anchor)
{
    const qreal bounded = qBound(0.1, zoom, 8.0);
    if (qFuzzyCompare(bounded, m_zoom))
        return;
    const QPointF worldAtAnchor = screenToWorld(anchor);
    m_zoom = bounded;
    m_center = worldAtAnchor - (anchor - QPointF(width() * 0.5, height() * 0.5)) / m_zoom;
    emit viewChanged();
    notifySelectionOverlay();
    update();
}

void CanvasItem::zoomAt(const QPointF &anchor, qreal factor)
{
    setZoom(m_zoom * factor, anchor);
}

void CanvasItem::zoomIn()
{
    setZoom(m_zoom * 1.2, QPointF(width() * 0.5, height() * 0.5));
}

void CanvasItem::zoomOut()
{
    setZoom(m_zoom / 1.2, QPointF(width() * 0.5, height() * 0.5));
}

void CanvasItem::resetView()
{
    m_center = QPointF(0, 0);
    m_zoom = 1.0;
    emit viewChanged();
    notifySelectionOverlay();
    update();
}

void CanvasItem::updateCursor()
{
    if (m_panning)
        return;
    if (m_controller && m_controller->selectionTool())
        setCursor(QCursor(Qt::ArrowCursor));
    else if (m_controller && m_controller->eraser())
        setCursor(QCursor(Qt::PointingHandCursor));
    else
        setCursor(m_fineCrossCursor);
}

void CanvasItem::setDrawingState(bool drawing)
{
    if (m_signaledDrawing == drawing)
        return;
    m_signaledDrawing = drawing;
    emit isDrawingChanged();
}
