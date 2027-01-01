#pragma once

#include "boardcontroller.h"
#include "inksmoothing.h"

#include <QElapsedTimer>
#include <QCursor>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>
#include <atomic>

class QPainter;
class QQuickWindow;

class CanvasItem : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(BoardController *controller READ controller WRITE setController NOTIFY controllerChanged)
    Q_PROPERTY(qreal zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(QPointF viewCenter READ viewCenter NOTIFY viewChanged)
    Q_PROPERTY(bool isDrawing READ isDrawing NOTIFY isDrawingChanged)
    Q_PROPERTY(QRectF selectedImageScreenRect READ selectedImageScreenRect NOTIFY selectionOverlayChanged)

public:
    explicit CanvasItem(QQuickItem *parent = nullptr);

    BoardController *controller() const { return m_controller; }
    void setController(BoardController *controller);
    qreal zoom() const { return m_zoom; }
    QPointF viewCenter() const { return m_center; }
    bool isDrawing() const { return m_drawing || m_erasing; }
    QRectF selectedImageScreenRect() const;
    int renderCacheBuilds() const { return m_tileBuilds; }
    int cachedStrokeAppends() const { return m_cachedStrokeAppends; }
    bool renderCacheReady() const;
    int tileBuilds() const { return m_tileBuilds; }
    int tileHits() const { return m_tileHits; }
    int tileEvictions() const { return m_tileEvictions; }
    int tileCount() const { return m_tiles.size(); }
    void resetRenderStats();
    qint64 paintFrames() const { return m_paintCount.load(std::memory_order_relaxed); }
    qint64 paintTotalNanoseconds() const { return m_paintTotalNs.load(std::memory_order_relaxed); }
    qint64 paintMaxNanoseconds() const { return m_paintMaxNs.load(std::memory_order_relaxed); }
    qint64 cacheBuildNanoseconds() const { return m_cacheBuildNs.load(std::memory_order_relaxed); }

    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void resetView();
    Q_INVOKABLE void pasteFromClipboard();
    bool insertImage(const QImage &image);

signals:
    void controllerChanged();
    void viewChanged();
    void isDrawingChanged();
    void selectionOverlayChanged();

protected:
    void paint(QPainter *painter) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPointF screenToWorld(const QPointF &position) const;
    QPointF worldToScreen(const QPointF &position) const;
    qreal widthFor(const StrokeBrush &brush, float pressure) const;
    void beginStroke(const QPointF &position, float pressure, qint64 timestampMs);
    void extendStroke(const QPointF &position, float pressure, qint64 timestampMs);
    void finishStroke();
    void beginErase(const QPointF &position);
    void continueErase(const QPointF &position);
    void finishErase();
    void zoomAt(const QPointF &anchor, qreal factor);
    void setZoom(qreal zoom, const QPointF &anchor);
    QPointF viewportWorldOrigin() const;
    void drawStroke(QPainter *painter, const Stroke &stroke, bool preview) const;
    void drawStrokeMapped(QPainter *painter, const Stroke &stroke, bool preview,
                          const QPointF &worldToPainter, qreal scale) const;
    void drawDenseFineStroke(QPainter *painter, const Stroke &stroke, const QVector<InkSample> &dense,
                             const QPointF &worldToPainter, qreal scale) const;
    void drawLiveSegment(QPainter *painter, int segmentIndex) const;
    void handleTabletEvent(QTabletEvent *event);
    void forwardTabletAsMouse(QTabletEvent *event);
    bool isOverInteractiveChrome(const QPointF &scenePosition) const;
    void updateCursor();
    void setDrawingState(bool drawing);
    static QCursor createFineCrossCursor();
    void drawEmbeddedImage(QPainter *painter, const ImageObject &image);
    void drawEmbeddedImageMapped(QPainter *painter, const ImageObject &image,
                                 const QPointF &worldToPainter, qreal scale);
    void drawImageSelection(QPainter *painter) const;
    QImage decodedImage(const ImageObject &image);
    QRectF imageScreenRect(const ImageObject &image) const;
    const ImageObject *displayedImage(const QString &id) const;
    QString imageAt(const QPointF &position) const;
    int resizeHandleAt(const QPointF &position, const ImageObject &image) const;
    void beginImageInteraction(const QPointF &position);
    void continueImageInteraction(const QPointF &position);
    void finishImageInteraction();
    void notifySelectionOverlay();
    void clearPageTiles();
    void invalidateTilesUnderWorldRect(const QRectF &worldRect);
    void ensureRenderTiles();
    void drawTile(QPainter *painter, quint64 key, qint32 kx, qint32 ky);
    void drawDocumentToTile(QPainter &painter, qint32 kx, qint32 ky);
    void appendCommittedStrokeToCache(const Stroke &stroke);
    QRectF strokeWorldBounds(const Stroke &stroke) const;
    QRectF tileWorldRect(qint32 kx, qint32 ky) const;
    QPointF tilePainterOrigin(qint32 kx, qint32 ky) const;
    QPointF tileScreenShift() const;
    void ensureActiveLayer();
    void clearActiveLayer();
    void bakeActiveSegments();
    struct PageTile
    {
        QImage image;
        quint64 lastUsed = 0;
    };

    BoardController *m_controller = nullptr;
    QPointF m_center;
    qreal m_zoom = 1.0;
    Stroke m_activeStroke;
    qint64 m_strokeStartTimestamp = 0;
    bool m_drawing = false;
    bool m_signaledDrawing = false;
    bool m_panning = false;
    bool m_erasing = false;
    QPointF m_lastPointerPosition;
    QElapsedTimer m_tabletGuard;
    QElapsedTimer m_mouseClock;
    QPointer<QQuickWindow> m_window;
    InkInputFilter m_inputFilter;
    QPointF m_lastRawScreenPosition;
    QPointF m_lastFilteredScreenPosition;
    float m_lastRawPressure = 0.5F;
    qint64 m_lastInputTimestamp = 0;
    bool m_tabletForwardedToUi = false;
    QCursor m_fineCrossCursor;
    QHash<QString, QImage> m_imageCache;
    QHash<quint64, PageTile> m_tiles;
    mutable QHash<QString, QRectF> m_strokeBoundsCache;
    qreal m_tileZoom = 0.0;
    qreal m_tileDpr = 0.0;
    quint64 m_tileClock = 0;
    int m_tileBuilds = 0;
    int m_tileHits = 0;
    int m_tileEvictions = 0;
    int m_cachedStrokeAppends = 0;
    bool m_cacheAppendPending = false;
    QImage m_activeLayer;
    int m_activeBakedSegments = 0;
    qreal m_activeLayerZoom = 0.0;
    qreal m_activeLayerDpr = 0.0;
    std::atomic<qint64> m_paintCount{0};
    std::atomic<qint64> m_paintTotalNs{0};
    std::atomic<qint64> m_paintMaxNs{0};
    std::atomic<qint64> m_cacheBuildNs{0};
    enum class ImageDragMode { None, Move, Resize };
    ImageDragMode m_imageDragMode = ImageDragMode::None;
    QString m_dragImageId;
    ImageObject m_dragOriginal;
    ImageObject m_dragPreview;
    int m_dragHandle = -1;
    QPointF m_imageDragStartWorld;
};
