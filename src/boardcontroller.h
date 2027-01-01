#pragma once

#include "document.h"
#include "projectstore.h"

#include <QObject>
#include <QVariantList>
#include <vector>

class AutoSaveWorker;
class QThread;
class QTimer;

class BoardController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int activePreset READ activePreset NOTIFY activePresetChanged)
    Q_PROPERTY(bool eraser READ eraser NOTIFY eraserChanged)
    Q_PROPERTY(QVariantList presets READ presets CONSTANT)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoStateChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoStateChanged)
    Q_PROPERTY(int strokeCount READ strokeCount NOTIFY strokesChanged)
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY titleChanged)
    Q_PROPERTY(QString saveStatus READ saveStatus NOTIFY saveStatusChanged)
    Q_PROPERTY(bool saveFailed READ saveFailed NOTIFY saveStatusChanged)
    Q_PROPERTY(QVariantList pages READ pages NOTIFY pagesChanged)
    Q_PROPERTY(QString currentPageId READ currentPageId NOTIFY currentPageChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pagesChanged)
    Q_PROPERTY(bool selectionTool READ selectionTool NOTIFY selectionToolChanged)
    Q_PROPERTY(QString selectedImageId READ selectedImageId NOTIFY selectionChanged)
    Q_PROPERTY(bool hasSelectedImage READ hasSelectedImage NOTIFY selectionChanged)
    Q_PROPERTY(int imageCount READ imageCount NOTIFY imagesChanged)

public:
    explicit BoardController(const QString &databasePath = {}, QObject *parent = nullptr);
    ~BoardController() override;

    int activePreset() const { return m_activePreset; }
    bool eraser() const { return m_eraser; }
    QVariantList presets() const;
    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }
    int strokeCount() const { return m_document.strokeCount(); }
    QString title() const { return m_document.title(); }
    QString saveStatus() const { return m_saveStatus; }
    bool saveFailed() const { return m_saveFailed; }
    QVariantList pages() const { return m_pages; }
    QString currentPageId() const { return m_document.id(); }
    int pageCount() const { return m_pages.size(); }
    bool selectionTool() const { return m_selectionTool; }
    QString selectedImageId() const { return m_selectedImageId; }
    bool hasSelectedImage() const { return !m_selectedImageId.isEmpty(); }
    int imageCount() const { return m_document.imageCount(); }
    qint64 saveCount() const { return m_saveCount; }
    qint64 saveTotalNanoseconds() const { return m_saveTotalNs; }
    qint64 saveMaxNanoseconds() const { return m_saveMaxNs; }
    void resetSaveStats() { m_saveCount = 0; m_saveTotalNs = 0; m_saveMaxNs = 0; }

    const Document &document() const { return m_document; }
    StrokeBrush currentBrush() const;

    Q_INVOKABLE void selectPreset(int index);
    Q_INVOKABLE void selectEraser();
    Q_INVOKABLE void selectSelectionTool();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE bool saveNow();
    Q_INVOKABLE void setTitle(const QString &title);
    Q_INVOKABLE void createPage();
    Q_INVOKABLE bool switchPage(const QString &documentId);
    Q_INVOKABLE bool deletePage(const QString &documentId);
    Q_INVOKABLE bool flipSelectedImage(bool horizontal);
    Q_INVOKABLE bool deleteSelectedImage();

    void commitStroke(Stroke stroke);
    bool eraseAt(const QPointF &worldPosition, qreal radius);
    QString addImage(ImageObject image);
    bool updateImageTransform(const QString &imageId, const QPointF &center, const QSizeF &size);
    bool selectImage(const QString &imageId);
    void clearSelection();

signals:
    void activePresetChanged();
    void eraserChanged();
    void undoStateChanged();
    void strokesChanged();
    void titleChanged();
    void saveStatusChanged();
    void pagesChanged();
    void currentPageChanged();
    void selectionToolChanged();
    void imagesChanged();
    void selectionChanged();
    void strokeCommitted(const Stroke &stroke);
    void strokePresenceChanged(const Stroke &stroke);

private:
    struct Edit
    {
        enum class Kind { AddStroke, RemoveStroke, AddImage, RemoveImage, UpdateImage };
        Kind kind;
        Stroke stroke;
        ImageObject image;
        ImageObject beforeImage;
        ImageObject afterImage;
        int index = -1;
    };

    static QString defaultDatabasePath();
    StrokeBrush brushForPreset(int index) const;
    void applyUndo(Edit edit);
    void applyRedo(Edit edit);
    void notifyDocumentChanged(bool imagesWereChanged = false);
    void refreshPages();
    void clearHistory();
    bool assignDocument(Document document);
    void startAutoSave();
    void stopAutoSave();
    void scheduleAutoSave();
    void submitAutoSave();
    void handleSaveResult(quint64 serial, const QString &pageId, bool ok, const QString &error, qint64 elapsedNs);
    bool flushDocumentSynchronously();
    void recordSaveTiming(qint64 elapsedNs);

    ProjectStore m_store;
    Document m_document;
    int m_activePreset = 0;
    bool m_eraser = false;
    bool m_selectionTool = false;
    QString m_selectedImageId;
    QString m_saveStatus = QStringLiteral("准备中");
    bool m_saveFailed = false;
    QVariantList m_pages;
    std::vector<Edit> m_undo;
    std::vector<Edit> m_redo;
    qint64 m_saveCount = 0;
    qint64 m_saveTotalNs = 0;
    qint64 m_saveMaxNs = 0;
    QTimer *m_autoSaveTimer = nullptr;
    QThread *m_saveThread = nullptr;
    AutoSaveWorker *m_saveWorker = nullptr;
    bool m_saveInFlight = false;
    qint64 m_changeSerial = 0;
    qint64 m_persistedSerial = 0;
    qint64 m_inFlightSerial = 0;
    QString m_inFlightPageId;
    int m_autoSaveDelayMs = 0;
};
