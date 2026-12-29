#pragma once

#include "boardcontroller.h"
#include "inksmoothing.h"

#include <QElapsedTimer>
#include <QCursor>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>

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
    int renderCacheBuilds() const { return m_renderCacheBuilds; }
    int cachedStrokeAppends() const { return m_cachedStrokeAppends; }
    bool renderCacheReady() const { return !m_renderCache.isNull() && !m_renderCacheDirty; }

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
    void drawStroke(QPainter *painter, const Stroke &stroke, bool preview) const;
    void handleTabletEvent(QTabletEvent *event);
    void forwardTabletAsMouse(QTabletEvent *event);
    bool isOverInteractiveChrome(const QPointF &scenePosition) const;
    void updateCursor();
    void setDrawingState(bool drawing);
    static QCursor createFineCrossCursor();
    void drawEmbeddedImage(QPainter *painter, const ImageObject &image);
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
    void invalidateRenderCache();
    void ensureRenderCache();
    void appendCommittedStrokeToCache(const Stroke &stroke);
    void drawDocumentToCache(QPainter &painter);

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
    QImage m_renderCache;
    bool m_renderCacheDirty = true;
    bool m_cacheAppendPending = false;
    int m_renderCacheBuilds = 0;
    int m_cachedStrokeAppends = 0;
    qreal m_renderCacheDpr = 1.0;
    enum class ImageDragMode { None, Move, Resize };
    ImageDragMode m_imageDragMode = ImageDragMode::None;
    QString m_dragImageId;
    ImageObject m_dragOriginal;
    ImageObject m_dragPreview;
    int m_dragHandle = -1;
    QPointF m_imageDragStartWorld;
};
