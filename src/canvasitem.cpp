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
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
constexpr int TilePhysicalSize = 512;

quint64 tileKey(qint32 kx, qint32 ky)
{
    return (static_cast<quint64>(static_cast<quint32>(kx)) << 32)
           | static_cast<quint64>(static_cast<quint32>(ky));
}

qint32 tileKeyX(quint64 key)
{
    return static_cast<qint32>(key >> 32);
}

qint32 tileKeyY(quint64 key)
{
    return static_cast<qint32>(key & 0xFFFFFFFFULL);
}
}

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
    connect(this, &CanvasItem::viewChanged, this, [this]() {
        // Panning keeps every page tile: tiles are aligned to world space, not to
        // the viewport. Zooming changes the tile grid and is detected in paint.
        if (m_drawing && !m_activeStroke.brush.highlighter && !m_activeLayer.isNull()) {
            m_activeLayer.fill(Qt::transparent);
            m_activeLayerZoom = m_zoom;
            m_activeBakedSegments = 0;
            bakeActiveSegments();
        }
    });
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
        connect(m_controller, &BoardController::strokePresenceChanged, this, [this](const Stroke &stroke) {
            m_cacheAppendPending = true;
            invalidateTilesUnderWorldRect(strokeWorldBounds(stroke));
            update();
        });
        connect(m_controller, &BoardController::strokesChanged, this, [this]() {
            if (m_cacheAppendPending)
                m_cacheAppendPending = false;
            else
                clearPageTiles();
            update();
        });
        connect(m_controller, &BoardController::eraserChanged, this, &CanvasItem::updateCursor);
        connect(m_controller, &BoardController::imagesChanged, this, [this]() {
            clearPageTiles();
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
            m_strokeBoundsCache.clear();
            m_imageDragMode = ImageDragMode::None;
            m_activeLayer = QImage();
            m_activeBakedSegments = 0;
            clearPageTiles();
            update();
            notifySelectionOverlay();
        });
    }
    m_cacheAppendPending = false;
    m_strokeBoundsCache.clear();
    m_activeLayer = QImage();
    m_activeBakedSegments = 0;
    clearPageTiles();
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

void CanvasItem::drawEmbeddedImageMapped(QPainter *painter, const ImageObject &image,
                                        const QPointF &worldToPainter, qreal scale)
{
    const QImage decoded = decodedImage(image);
    if (decoded.isNull())
        return;
    const QPointF center = image.center * scale + worldToPainter;
    const QSizeF displaySize = image.size * scale;
    const QRectF target(center.x() - displaySize.width() * 0.5, center.y() - displaySize.height() * 0.5,
                        displaySize.width(), displaySize.height());
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->translate(center);
    painter->scale(image.flipHorizontal ? -1.0 : 1.0, image.flipVertical ? -1.0 : 1.0);
    painter->translate(-center);
    painter->drawImage(target, decoded);
    painter->restore();
}

void CanvasItem::drawEmbeddedImage(QPainter *painter, const ImageObject &image)
{
    drawEmbeddedImageMapped(painter, image, viewportWorldOrigin(), m_zoom);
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
                clearPageTiles();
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
    clearPageTiles();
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
    clearPageTiles();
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

QPointF CanvasItem::viewportWorldOrigin() const
{
    return QPointF(width() * 0.5 - m_center.x() * m_zoom, height() * 0.5 - m_center.y() * m_zoom);
}

void CanvasItem::drawStroke(QPainter *painter, const Stroke &stroke, bool preview) const
{
    drawStrokeMapped(painter, stroke, preview, viewportWorldOrigin(), m_zoom);
}

void CanvasItem::drawStrokeMapped(QPainter *painter, const Stroke &stroke, bool preview,
                                  const QPointF &worldToPainter, qreal scale) const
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
    auto mapped = [&stroke, &worldToPainter, scale](const InkSample &sample) {
        return (stroke.origin + sample.offset) * scale + worldToPainter;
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
        painter->drawEllipse(mapped(sample), diameter * 0.5, diameter * 0.5);
        painter->restore();
        return;
    }

    // A highlighter is one translucent shape. Drawing it segment by segment would
    // compound alpha at every joint and leave visible dark beads along a smooth stroke.
    if (stroke.brush.highlighter) {
        QPainterPath path(mapped(samples.constFirst()));
        for (int i = 1; i < samples.size(); ++i)
            path.lineTo(mapped(samples.at(i)));
        pen.setWidthF(widthFor(stroke.brush, 1.0F));
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(path);
        painter->restore();
        return;
    }

    painter->restore();
    drawDenseFineStroke(painter, stroke, samples, worldToPainter, scale);
}

void CanvasItem::drawDenseFineStroke(QPainter *painter, const Stroke &stroke, const QVector<InkSample> &dense,
                                     const QPointF &worldToPainter, qreal scale) const
{
    if (dense.size() < 2)
        return;
    painter->save();
    painter->setOpacity(stroke.brush.opacity);
    painter->setRenderHint(QPainter::Antialiasing, true);
    QPen pen(stroke.brush.color);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    auto mapped = [&stroke, &worldToPainter, scale](const InkSample &sample) {
        return (stroke.origin + sample.offset) * scale + worldToPainter;
    };
    for (int i = 1; i < dense.size(); ++i) {
        const InkSample &previous = dense.at(i - 1);
        const InkSample &current = dense.at(i);
        pen.setWidthF(widthFor(stroke.brush, 0.5F * (previous.pressure + current.pressure)));
        painter->setPen(pen);
        painter->drawLine(mapped(previous), mapped(current));
    }
    painter->restore();
}

void CanvasItem::drawLiveSegment(QPainter *painter, int segmentIndex) const
{
    if (segmentIndex < 0 || segmentIndex + 1 >= m_activeStroke.samples.size())
        return;
    const QVector<InkSample> dense = smoothInkSegment(m_activeStroke.samples, segmentIndex, m_zoom);
    drawDenseFineStroke(painter, m_activeStroke, dense, viewportWorldOrigin(), m_zoom);
}

void CanvasItem::resetRenderStats()
{
    m_paintCount.store(0, std::memory_order_relaxed);
    m_paintTotalNs.store(0, std::memory_order_relaxed);
    m_paintMaxNs.store(0, std::memory_order_relaxed);
    m_cacheBuildNs.store(0, std::memory_order_relaxed);
}

void CanvasItem::clearPageTiles()
{
    m_tiles.clear();
}

QRectF CanvasItem::strokeWorldBounds(const Stroke &stroke) const
{
    if (stroke.samples.isEmpty())
        return {};
    const auto cached = m_strokeBoundsCache.constFind(stroke.id);
    if (cached != m_strokeBoundsCache.constEnd())
        return *cached;

    qreal left = std::numeric_limits<qreal>::max();
    qreal top = std::numeric_limits<qreal>::max();
    qreal right = std::numeric_limits<qreal>::lowest();
    qreal bottom = std::numeric_limits<qreal>::lowest();
    for (const InkSample &sample : stroke.samples) {
        const QPointF point = stroke.origin + sample.offset;
        left = qMin(left, point.x());
        top = qMin(top, point.y());
        right = qMax(right, point.x());
        bottom = qMax(bottom, point.y());
    }
    // Wide enough for the largest pressure width and the minimum visible dot even
    // when the zoom is near its lower bound.
    const qreal margin = stroke.brush.width * 0.5 + 8.0;
    const QRectF bounds(left - margin, top - margin, right - left + 2.0 * margin,
                        bottom - top + 2.0 * margin);
    if (!stroke.id.isEmpty())
        m_strokeBoundsCache.insert(stroke.id, bounds);
    return bounds;
}

QRectF CanvasItem::tileWorldRect(qint32 kx, qint32 ky) const
{
    const qreal dpr = m_tileDpr > 0.0 ? m_tileDpr : 1.0;
    const qreal tileWorld = TilePhysicalSize / (m_zoom * dpr);
    return QRectF(kx * tileWorld, ky * tileWorld, tileWorld, tileWorld);
}

QPointF CanvasItem::tilePainterOrigin(qint32 kx, qint32 ky) const
{
    const qreal dpr = m_tileDpr > 0.0 ? m_tileDpr : 1.0;
    // Tile bitmaps are world-anchored. Their local coordinates therefore do not
    // contain any view translation; panning only moves the tile on screen.
    return QPointF(-kx * TilePhysicalSize / dpr, -ky * TilePhysicalSize / dpr);
}

QPointF CanvasItem::tileScreenShift() const
{
    const qreal dpr = m_tileDpr > 0.0 ? m_tileDpr : 1.0;
    const qreal scale = m_zoom * dpr;
    // Physical-pixel position of world origin under the current view. The
    // viewport centre is width*dpr/2; it must not be multiplied by zoom.
    return QPointF(std::round(width() * dpr * 0.5 - m_center.x() * scale),
                   std::round(height() * dpr * 0.5 - m_center.y() * scale));
}

bool CanvasItem::renderCacheReady() const
{
    if (!m_controller || m_tiles.isEmpty() || width() <= 0 || height() <= 0)
        return false;
    const qreal dpr = m_window ? m_window->effectiveDevicePixelRatio() : 1.0;
    if (!qFuzzyCompare(m_tileZoom, m_zoom) || !qFuzzyCompare(m_tileDpr, dpr))
        return false;
    const QPointF shift = tileScreenShift();
    const int minKx = qFloor((0.0 - shift.x()) / TilePhysicalSize);
    const int maxKx = qCeil((width() * dpr - shift.x()) / TilePhysicalSize) - 1;
    const int minKy = qFloor((0.0 - shift.y()) / TilePhysicalSize);
    const int maxKy = qCeil((height() * dpr - shift.y()) / TilePhysicalSize) - 1;
    for (int ky = minKy; ky <= maxKy; ++ky) {
        for (int kx = minKx; kx <= maxKx; ++kx) {
            if (!m_tiles.contains(tileKey(kx, ky)))
                return false;
        }
    }
    return true;
}

void CanvasItem::invalidateTilesUnderWorldRect(const QRectF &worldRect)
{
    if (worldRect.isEmpty())
        return;
    const qreal dpr = m_window ? m_window->effectiveDevicePixelRatio() : 1.0;
    if (!qFuzzyCompare(m_tileZoom, m_zoom) || !qFuzzyCompare(m_tileDpr, dpr)) {
        clearPageTiles();
        return;
    }
    for (auto it = m_tiles.begin(); it != m_tiles.end();) {
        if (tileWorldRect(tileKeyX(it.key()), tileKeyY(it.key())).intersects(worldRect))
            it = m_tiles.erase(it);
        else
            ++it;
    }
}

void CanvasItem::ensureRenderTiles()
{
    if (!m_controller || width() <= 0 || height() <= 0)
        return;
    const qreal dpr = m_window ? m_window->effectiveDevicePixelRatio() : 1.0;
    if (!qFuzzyCompare(m_tileZoom, m_zoom) || !qFuzzyCompare(m_tileDpr, dpr)) {
        m_tiles.clear();
        m_tileZoom = m_zoom;
        m_tileDpr = dpr;
    }
}

void CanvasItem::drawDocumentToTile(QPainter &painter, qint32 kx, qint32 ky)
{
    const QRectF tileRect = tileWorldRect(kx, ky);
    const QPointF origin = tilePainterOrigin(kx, ky);

    // Embedded images sit above the paper and below both highlighter and ink, so
    // every pen can annotate directly over a pasted picture.
    for (const ImageObject &image : m_controller->document().images()) {
        if (m_imageDragMode != ImageDragMode::None && image.id == m_dragImageId)
            continue;
        const QRectF imageRect(image.center.x() - image.size.width() * 0.5,
                               image.center.y() - image.size.height() * 0.5,
                               image.size.width(), image.size.height());
        if (!imageRect.intersects(tileRect))
            continue;
        drawEmbeddedImageMapped(&painter, image, origin, m_zoom);
    }

    const QVector<Stroke> &strokes = m_controller->document().strokes();
    for (const Stroke &stroke : strokes) {
        if (!stroke.brush.highlighter)
            continue;
        if (!strokeWorldBounds(stroke).intersects(tileRect))
            continue;
        drawStrokeMapped(&painter, stroke, false, origin, m_zoom);
    }
    for (const Stroke &stroke : strokes) {
        if (stroke.brush.highlighter)
            continue;
        if (!strokeWorldBounds(stroke).intersects(tileRect))
            continue;
        drawStrokeMapped(&painter, stroke, false, origin, m_zoom);
    }
}

void CanvasItem::drawTile(QPainter *painter, quint64 key, qint32 kx, qint32 ky)
{
    auto it = m_tiles.find(key);
    if (it == m_tiles.end()) {
        QElapsedTimer buildTimer;
        buildTimer.start();
        QImage image(TilePhysicalSize, TilePhysicalSize, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(m_tileDpr > 0.0 ? m_tileDpr : 1.0);
        image.fill(Qt::transparent);
        QPainter tilePainter(&image);
        tilePainter.setRenderHint(QPainter::Antialiasing, true);
        drawDocumentToTile(tilePainter, kx, ky);
        tilePainter.end();
        PageTile tile;
        tile.image = std::move(image);
        tile.lastUsed = ++m_tileClock;
        it = m_tiles.insert(key, std::move(tile));
        ++m_tileBuilds;
        m_cacheBuildNs.fetch_add(buildTimer.nsecsElapsed(), std::memory_order_relaxed);
    } else {
        ++m_tileHits;
        it->lastUsed = ++m_tileClock;
    }

    const qreal dpr = m_tileDpr > 0.0 ? m_tileDpr : 1.0;
    const QPointF shift = tileScreenShift();
    const QPointF destination((kx * TilePhysicalSize + shift.x()) / dpr,
                              (ky * TilePhysicalSize + shift.y()) / dpr);
    painter->drawImage(destination, it->image);
}

void CanvasItem::ensureActiveLayer()
{
    if (width() <= 0 || height() <= 0)
        return;
    const qreal dpr = m_window ? m_window->effectiveDevicePixelRatio() : 1.0;
    const QSize pixelSize(qMax(1, qCeil(width() * dpr)), qMax(1, qCeil(height() * dpr)));
    if (m_activeLayer.isNull() || m_activeLayer.size() != pixelSize
        || !qFuzzyCompare(m_activeLayerDpr, dpr)) {
        m_activeLayer = QImage(pixelSize, QImage::Format_ARGB32_Premultiplied);
        m_activeLayer.setDevicePixelRatio(dpr);
        m_activeLayer.fill(Qt::transparent);
        m_activeLayerDpr = dpr;
        m_activeLayerZoom = m_zoom;
        m_activeBakedSegments = 0;
        if (m_drawing && !m_activeStroke.brush.highlighter)
            bakeActiveSegments();
        return;
    }
    if (!qFuzzyCompare(m_activeLayerZoom, m_zoom)) {
        m_activeLayer.fill(Qt::transparent);
        m_activeLayerZoom = m_zoom;
        m_activeBakedSegments = 0;
        if (m_drawing && !m_activeStroke.brush.highlighter)
            bakeActiveSegments();
    }
}

void CanvasItem::clearActiveLayer()
{
    if (!m_activeLayer.isNull())
        m_activeLayer.fill(Qt::transparent);
    m_activeBakedSegments = 0;
}

void CanvasItem::bakeActiveSegments()
{
    if (!m_drawing || m_activeStroke.brush.highlighter || m_activeStroke.samples.size() < 3
        || m_activeLayer.isNull())
        return;
    // A Catmull-Rom segment becomes final once the sample after its endpoint is
    // known. Everything except the last segment is therefore immutable and can
    // be baked into the overlay once.
    const int finalSegments = m_activeStroke.samples.size() - 2;
    if (finalSegments <= m_activeBakedSegments)
        return;
    QPainter layerPainter(&m_activeLayer);
    layerPainter.setRenderHint(QPainter::Antialiasing, true);
    for (int segment = m_activeBakedSegments; segment < finalSegments; ++segment)
        drawLiveSegment(&layerPainter, segment);
    layerPainter.end();
    m_activeBakedSegments = finalSegments;
}

void CanvasItem::appendCommittedStrokeToCache(const Stroke &stroke)
{
    const qreal dpr = m_window ? m_window->effectiveDevicePixelRatio() : 1.0;
    if (m_tiles.isEmpty() || m_tileDpr <= 0.0 || !qFuzzyCompare(m_tileZoom, m_zoom)
        || !qFuzzyCompare(m_tileDpr, dpr))
        return;

    const QRectF bounds = strokeWorldBounds(stroke);
    if (stroke.brush.highlighter) {
        // A highlighter lives underneath every ink stroke, so cached tiles it
        // touches must be rebuilt in layer order rather than appended to.
        invalidateTilesUnderWorldRect(bounds);
        return;
    }
    for (auto it = m_tiles.begin(); it != m_tiles.end(); ++it) {
        const qint32 kx = tileKeyX(it.key());
        const qint32 ky = tileKeyY(it.key());
        if (!tileWorldRect(kx, ky).intersects(bounds))
            continue;
        QPainter tilePainter(&it->image);
        tilePainter.setRenderHint(QPainter::Antialiasing, true);
        drawStrokeMapped(&tilePainter, stroke, false, tilePainterOrigin(kx, ky), m_zoom);
        tilePainter.end();
        ++m_cachedStrokeAppends;
    }
}

void CanvasItem::paint(QPainter *painter)
{
    if (!m_controller)
        return;

    QElapsedTimer paintTimer;
    paintTimer.start();

    // Only tiles overlapping the viewport are built or blitted. Tiles are
    // anchored in world space, so panning reuses them instead of re-rendering
    // committed strokes.
    ensureRenderTiles();
    const qreal dpr = m_tileDpr > 0.0 ? m_tileDpr : 1.0;
    const QPointF shift = tileScreenShift();
    const int minKx = qFloor((0.0 - shift.x()) / TilePhysicalSize);
    const int maxKx = qCeil((width() * dpr - shift.x()) / TilePhysicalSize) - 1;
    const int minKy = qFloor((0.0 - shift.y()) / TilePhysicalSize);
    const int maxKy = qCeil((height() * dpr - shift.y()) / TilePhysicalSize) - 1;
    for (int ky = minKy; ky <= maxKy; ++ky) {
        for (int kx = minKx; kx <= maxKx; ++kx)
            drawTile(painter, tileKey(kx, ky), kx, ky);
    }

    // Keep recently visible neighbours for a short pan back, but bound memory
    // to the current viewport plus a small ring.
    const int visibleTiles = qMax(1, maxKx - minKx + 1) * qMax(1, maxKy - minKy + 1);
    const int tileLimit = qMax(16, visibleTiles + 8);
    if (m_tiles.size() > tileLimit) {
        QVector<QPair<quint64, quint64>> evictable;
        evictable.reserve(m_tiles.size());
        for (auto it = m_tiles.constBegin(); it != m_tiles.constEnd(); ++it) {
            const qint32 kx = tileKeyX(it.key());
            const qint32 ky = tileKeyY(it.key());
            if (kx < minKx || kx > maxKx || ky < minKy || ky > maxKy)
                evictable.append({it.key(), it->lastUsed});
        }
        std::sort(evictable.begin(), evictable.end(),
                  [](const QPair<quint64, quint64> &a, const QPair<quint64, quint64> &b) {
                      return a.second < b.second;
                  });
        int removeCount = m_tiles.size() - tileLimit;
        for (const auto &entry : evictable) {
            if (removeCount <= 0)
                break;
            if (m_tiles.remove(entry.first) > 0) {
                --removeCount;
                ++m_tileEvictions;
            }
        }
    }

    // During image transforms the cache omits the moving image; draw its preview above it.
    if (m_imageDragMode != ImageDragMode::None)
        drawEmbeddedImage(painter, m_dragPreview);

    if (m_drawing) {
        if (m_activeStroke.brush.highlighter) {
            // A translucent highlighter must be one path to avoid dark joints.
            drawStroke(painter, m_activeStroke, true);
        } else {
            ensureActiveLayer();
            // Finalized curve segments live in the overlay; only the current
            // tail segment (at most 18 short lines) is re-sampled each frame.
            if (!m_activeLayer.isNull() && m_activeBakedSegments > 0)
                painter->drawImage(QPointF(0, 0), m_activeLayer);
            if (m_activeStroke.samples.size() >= 2)
                drawLiveSegment(painter, m_activeStroke.samples.size() - 2);
        }
    }
    if (m_controller->selectionTool() && m_controller->hasSelectedImage())
        drawImageSelection(painter);

    const qint64 elapsed = paintTimer.nsecsElapsed();
    m_paintCount.fetch_add(1, std::memory_order_relaxed);
    m_paintTotalNs.fetch_add(elapsed, std::memory_order_relaxed);
    qint64 previousMax = m_paintMaxNs.load(std::memory_order_relaxed);
    while (elapsed > previousMax
           && !m_paintMaxNs.compare_exchange_weak(previousMax, elapsed, std::memory_order_relaxed)) {
    }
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
    if (!m_activeStroke.brush.highlighter) {
        ensureActiveLayer();
        clearActiveLayer();
    }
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
    if (!m_activeStroke.brush.highlighter) {
        ensureActiveLayer();
        bakeActiveSegments();
    }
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
    clearActiveLayer();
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
