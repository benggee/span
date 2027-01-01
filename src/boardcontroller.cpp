#include "boardcontroller.h"
#include "autosaveworker.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <cmath>

namespace {
// Coalesce rapid edits (a stroke, an eraser sweep, repeated nudges) into one
// background write. Normal exit and page changes still flush synchronously.
constexpr int AutoSaveCoalesceMs = 200;

qreal pointSegmentDistance(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const qreal lengthSquared = QPointF::dotProduct(ab, ab);
    if (lengthSquared <= 0.000001)
        return std::hypot(p.x() - a.x(), p.y() - a.y());
    const qreal t = qBound<qreal>(0.0, QPointF::dotProduct(p - a, ab) / lengthSquared, 1.0);
    const QPointF closest = a + t * ab;
    return std::hypot(p.x() - closest.x(), p.y() - closest.y());
}

bool strokeTouches(const Stroke &stroke, const QPointF &position, qreal radius)
{
    if (stroke.samples.isEmpty())
        return false;
    auto worldPoint = [&stroke](const InkSample &sample) {
        return stroke.origin + sample.offset;
    };
    auto threshold = [&stroke, radius](const InkSample &sample) {
        const qreal pressureFactor = stroke.brush.highlighter ? 1.0 : 0.38 + 0.62 * sample.pressure;
        return radius + stroke.brush.width * pressureFactor * 0.5;
    };

    if (stroke.samples.size() == 1) {
        const QPointF point = worldPoint(stroke.samples.constFirst());
        return std::hypot(position.x() - point.x(), position.y() - point.y()) <= threshold(stroke.samples.constFirst());
    }
    for (int i = 1; i < stroke.samples.size(); ++i) {
        const InkSample &previous = stroke.samples.at(i - 1);
        const InkSample &current = stroke.samples.at(i);
        const qreal distance = pointSegmentDistance(position, worldPoint(previous), worldPoint(current));
        if (distance <= qMax(threshold(previous), threshold(current)))
            return true;
    }
    return false;
}
}

QString BoardController::defaultDatabasePath()
{
    QString directory = qEnvironmentVariable("SPAN_DATA_DIR");
    if (!directory.isEmpty())
        return QDir(directory).filePath(QStringLiteral("notebook.sqlite"));

    directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString currentPath = QDir(directory).filePath(QStringLiteral("notebook.sqlite"));
    if (QFileInfo::exists(currentPath))
        return currentPath;

    // Preserve notes created before the public name changed to span. SQLite may
    // still need the WAL and shared-memory sidecars to replay its latest commits.
    const QString legacyDirectory = QDir(qEnvironmentVariable("APPDATA"))
                                        .filePath(QStringLiteral("NoteBoard/NoteBoard"));
    const QString legacyPath = QDir(legacyDirectory).filePath(QStringLiteral("notebook.sqlite"));
    if (QFileInfo::exists(legacyPath) && QDir().mkpath(directory)) {
        for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")}) {
            const QString source = legacyPath + suffix;
            if (QFileInfo::exists(source))
                QFile::copy(source, currentPath + suffix);
        }
    }
    return currentPath;
}

BoardController::BoardController(const QString &databasePath, QObject *parent)
    : QObject(parent)
    , m_store(databasePath.isEmpty() ? defaultDatabasePath() : databasePath)
    , m_document()
{
    m_autoSaveTimer = new QTimer(this);
    m_autoSaveTimer->setSingleShot(true);
    m_autoSaveTimer->setInterval(AutoSaveCoalesceMs);
    m_autoSaveDelayMs = AutoSaveCoalesceMs;
    connect(m_autoSaveTimer, &QTimer::timeout, this, &BoardController::submitAutoSave);

    if (!m_store.isOpen()) {
        m_saveStatus = QStringLiteral("保存不可用");
        m_saveFailed = true;
        return;
    }
    startAutoSave();

    const QVector<DocumentSummary> existing = m_store.listDocuments();
    if (existing.isEmpty()) {
        if (saveNow())
            refreshPages();
        return;
    }

    if (auto loaded = m_store.load(existing.constFirst().id)) {
        m_document = std::move(*loaded);
        m_saveStatus = QStringLiteral("已保存");
        m_saveFailed = false;
    } else {
        m_saveStatus = QStringLiteral("读取失败");
        m_saveFailed = true;
    }
    refreshPages();
}

BoardController::~BoardController()
{
    stopAutoSave();
}

void BoardController::startAutoSave()
{
    if (m_saveThread || m_store.databasePath() == QStringLiteral(":memory:"))
        return;
    m_saveThread = new QThread(this);
    m_saveWorker = new AutoSaveWorker(m_store.databasePath());
    m_saveWorker->moveToThread(m_saveThread);
    connect(m_saveThread, &QThread::finished, m_saveWorker, &QObject::deleteLater);
    connect(m_saveWorker, &AutoSaveWorker::saved, this, &BoardController::handleSaveResult,
            Qt::QueuedConnection);
    m_saveThread->start();
}

void BoardController::stopAutoSave()
{
    if (m_autoSaveTimer)
        m_autoSaveTimer->stop();
    if (!m_saveThread)
        return;
    if (m_store.isOpen())
        flushDocumentSynchronously();
    m_saveThread->quit();
    m_saveThread->wait();
    // The worker deletes itself on QThread::finished. The thread itself is a
    // child of this controller and is destroyed with it.
    m_saveThread = nullptr;
    m_saveWorker = nullptr;
}

void BoardController::scheduleAutoSave()
{
    if (!m_store.isOpen() || !m_autoSaveTimer)
        return;
    ++m_changeSerial;
    // A prior failure stays visible until a write actually succeeds; starting
    // another edit must not make the page look safely saved.
    if (!m_saveFailed && m_saveStatus != QStringLiteral("保存中")) {
        m_saveStatus = QStringLiteral("保存中");
        emit saveStatusChanged();
    }
    m_autoSaveDelayMs = AutoSaveCoalesceMs;
    m_autoSaveTimer->start();
}

void BoardController::submitAutoSave()
{
    if (!m_store.isOpen() || m_changeSerial <= m_persistedSerial)
        return;
    if (!m_saveWorker) {
        // In-memory stores and other fallbacks live on the UI thread.
        saveNow();
        return;
    }
    if (m_saveInFlight)
        return;

    m_saveInFlight = true;
    m_inFlightSerial = m_changeSerial;
    m_inFlightPageId = m_document.id();
    const quint64 serial = static_cast<quint64>(m_inFlightSerial);
    const QString pageId = m_inFlightPageId;
    Document snapshot = m_document;
    AutoSaveWorker *worker = m_saveWorker;
    const bool queued = QMetaObject::invokeMethod(
        worker,
        [worker, serial, pageId, snapshot = std::move(snapshot)]() mutable {
            worker->saveAsync(serial, pageId, std::move(snapshot));
        },
        Qt::QueuedConnection);
    if (!queued) {
        m_saveInFlight = false;
        m_saveFailed = true;
        m_saveStatus = QStringLiteral("保存失败");
        emit saveStatusChanged();
    }
}

void BoardController::handleSaveResult(quint64 serial, const QString &pageId, bool ok,
                                       const QString &error, qint64 elapsedNs)
{
    Q_UNUSED(error);
    recordSaveTiming(elapsedNs);
    if (serial == static_cast<quint64>(m_inFlightSerial) && pageId == m_inFlightPageId) {
        m_saveInFlight = false;
        m_inFlightSerial = 0;
        m_inFlightPageId.clear();
    }

    const bool currentPage = pageId == m_document.id();
    if (currentPage && serial >= static_cast<quint64>(m_persistedSerial)) {
        if (ok) {
            m_persistedSerial = qMax(m_persistedSerial, static_cast<qint64>(serial));
            if (static_cast<qint64>(serial) == m_changeSerial) {
                m_saveFailed = false;
                m_saveStatus = QStringLiteral("已保存");
                emit saveStatusChanged();
            }
        } else if (static_cast<qint64>(serial) > m_persistedSerial) {
            m_saveFailed = true;
            m_saveStatus = QStringLiteral("保存失败");
            emit saveStatusChanged();
        }
    }

    if (ok)
        m_autoSaveDelayMs = AutoSaveCoalesceMs;
    else
        m_autoSaveDelayMs = qMin(5000, qMax(AutoSaveCoalesceMs, m_autoSaveDelayMs * 2));
    if (m_changeSerial > m_persistedSerial && m_autoSaveTimer && !m_autoSaveTimer->isActive())
        m_autoSaveTimer->start(m_autoSaveDelayMs);
}

bool BoardController::flushDocumentSynchronously()
{
    if (!m_store.isOpen())
        return false;
    if (m_autoSaveTimer)
        m_autoSaveTimer->stop();

    QElapsedTimer timer;
    timer.start();
    bool ok = false;
    QString error;
    if (m_saveWorker) {
        Document snapshot = m_document;
        AutoSaveWorker *worker = m_saveWorker;
        const bool invoked = QMetaObject::invokeMethod(
            worker,
            [worker, &snapshot, &ok, &error]() { ok = worker->saveDocument(snapshot, &error); },
            Qt::BlockingQueuedConnection);
        if (!invoked)
            ok = false;
    } else {
        ok = m_store.save(m_document);
        if (!ok)
            error = m_store.lastError();
    }
    recordSaveTiming(timer.nsecsElapsed());

    m_saveInFlight = false;
    m_inFlightSerial = 0;
    m_inFlightPageId.clear();
    if (ok)
        m_persistedSerial = m_changeSerial;
    return ok;
}

void BoardController::recordSaveTiming(qint64 elapsedNs)
{
    ++m_saveCount;
    m_saveTotalNs += elapsedNs;
    m_saveMaxNs = qMax(m_saveMaxNs, elapsedNs);
}

void BoardController::refreshPages()
{
    QVariantList updated;
    const QVector<DocumentSummary> documents = m_store.listDocuments();
    updated.reserve(documents.size());
    for (const DocumentSummary &document : documents) {
        updated.append(QVariantMap{
            {QStringLiteral("id"), document.id},
            {QStringLiteral("title"), document.title},
            {QStringLiteral("updatedAt"), document.updatedAt},
        });
    }
    if (updated == m_pages)
        return;
    m_pages = std::move(updated);
    emit pagesChanged();
}

void BoardController::clearHistory()
{
    m_undo.clear();
    m_redo.clear();
}

bool BoardController::assignDocument(Document document)
{
    m_document = std::move(document);
    if (m_autoSaveTimer)
        m_autoSaveTimer->stop();
    m_persistedSerial = m_changeSerial;
    m_saveInFlight = false;
    m_inFlightSerial = 0;
    m_inFlightPageId.clear();
    clearHistory();
    if (!m_selectedImageId.isEmpty()) {
        m_selectedImageId.clear();
        emit selectionChanged();
    }
    emit titleChanged();
    emit currentPageChanged();
    emit strokesChanged();
    emit imagesChanged();
    emit undoStateChanged();
    return true;
}

void BoardController::createPage()
{
    saveNow();
    Document created;
    assignDocument(std::move(created));
    const bool saved = saveNow();
    refreshPages();
    if (!saved)
        return;
}

bool BoardController::switchPage(const QString &documentId)
{
    if (documentId == m_document.id())
        return true;
    saveNow();
    auto loaded = m_store.load(documentId);
    if (!loaded) {
        m_saveStatus = QStringLiteral("打开失败");
        m_saveFailed = true;
        emit saveStatusChanged();
        return false;
    }
    assignDocument(std::move(*loaded));
    m_saveStatus = QStringLiteral("已保存");
    m_saveFailed = false;
    emit saveStatusChanged();
    return true;
}

bool BoardController::deletePage(const QString &documentId)
{
    if (m_pages.size() <= 1)
        return false;
    int deletedIndex = -1;
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pages.at(i).toMap().value(QStringLiteral("id")).toString() == documentId) {
            deletedIndex = i;
            break;
        }
    }
    if (deletedIndex < 0)
        return false;

    // Drain any coalesced write before changing the database, so a delayed
    // autosave cannot recreate a page that is about to be deleted.
    saveNow();

    QString nextId;
    if (documentId == m_document.id()) {
        const int nextIndex = deletedIndex + 1 < m_pages.size() ? deletedIndex + 1 : deletedIndex - 1;
        nextId = m_pages.at(nextIndex).toMap().value(QStringLiteral("id")).toString();
    }

    if (!m_store.deleteDocument(documentId)) {
        m_saveStatus = QStringLiteral("删除失败");
        m_saveFailed = true;
        emit saveStatusChanged();
        return false;
    }

    if (!nextId.isEmpty()) {
        auto loaded = m_store.load(nextId);
        if (!loaded) {
            refreshPages();
            m_saveStatus = QStringLiteral("打开失败");
            m_saveFailed = true;
            emit saveStatusChanged();
            return false;
        }
        assignDocument(std::move(*loaded));
        m_saveStatus = QStringLiteral("已保存");
        m_saveFailed = false;
        emit saveStatusChanged();
    }
    refreshPages();
    return true;
}

QVariantList BoardController::presets() const
{
    return {
        QVariantMap{{QStringLiteral("name"), QStringLiteral("墨黑")},
                    {QStringLiteral("color"), QStringLiteral("#25272B")},
                    {QStringLiteral("width"), 4.0},
                    {QStringLiteral("opacity"), 1.0},
                    {QStringLiteral("highlighter"), false}},
        QVariantMap{{QStringLiteral("name"), QStringLiteral("靛蓝")},
                    {QStringLiteral("color"), QStringLiteral("#2E63D9")},
                    {QStringLiteral("width"), 4.4},
                    {QStringLiteral("opacity"), 1.0},
                    {QStringLiteral("highlighter"), false}},
        QVariantMap{{QStringLiteral("name"), QStringLiteral("朱砂")},
                    {QStringLiteral("color"), QStringLiteral("#D64F49")},
                    {QStringLiteral("width"), 4.8},
                    {QStringLiteral("opacity"), 1.0},
                    {QStringLiteral("highlighter"), false}},
        QVariantMap{{QStringLiteral("name"), QStringLiteral("荧光")},
                    {QStringLiteral("color"), QStringLiteral("#F4CC36")},
                    {QStringLiteral("width"), 24.0},
                    {QStringLiteral("opacity"), 0.34},
                    {QStringLiteral("highlighter"), true}},
    };
}

StrokeBrush BoardController::brushForPreset(int index) const
{
    static const StrokeBrush presets[] = {
        {QColor(QStringLiteral("#25272B")), 4.0, 1.0, false},
        {QColor(QStringLiteral("#2E63D9")), 4.4, 1.0, false},
        {QColor(QStringLiteral("#D64F49")), 4.8, 1.0, false},
        {QColor(QStringLiteral("#F4CC36")), 24.0, 0.34, true},
    };
    return presets[qBound(0, index, 3)];
}

StrokeBrush BoardController::currentBrush() const
{
    return brushForPreset(m_activePreset);
}

void BoardController::selectPreset(int index)
{
    const int bounded = qBound(0, index, presets().size() - 1);
    const bool presetChanged = m_activePreset != bounded;
    const bool eraserChangedBefore = m_eraser;
    const bool selectionChangedBefore = m_selectionTool;
    m_activePreset = bounded;
    m_eraser = false;
    m_selectionTool = false;
    clearSelection();
    if (presetChanged)
        emit activePresetChanged();
    if (eraserChangedBefore)
        emit eraserChanged();
    if (selectionChangedBefore)
        emit selectionToolChanged();
}

void BoardController::selectEraser()
{
    if (m_eraser && !m_selectionTool)
        return;
    const bool selectionChangedBefore = m_selectionTool;
    m_eraser = true;
    m_selectionTool = false;
    clearSelection();
    emit eraserChanged();
    if (selectionChangedBefore)
        emit selectionToolChanged();
}

void BoardController::selectSelectionTool()
{
    const bool eraserChangedBefore = m_eraser;
    m_eraser = false;
    if (m_selectionTool) {
        if (eraserChangedBefore)
            emit eraserChanged();
        return;
    }
    m_selectionTool = true;
    if (eraserChangedBefore)
        emit eraserChanged();
    emit selectionToolChanged();
}

void BoardController::clearSelection()
{
    if (m_selectedImageId.isEmpty())
        return;
    m_selectedImageId.clear();
    emit selectionChanged();
}

void BoardController::commitStroke(Stroke stroke)
{
    if (stroke.samples.isEmpty() || m_eraser || m_selectionTool)
        return;
    if (stroke.id.isEmpty())
        stroke.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const int index = m_document.strokeCount();
    const Stroke stored = stroke;
    m_document.appendStroke(std::move(stroke));
    Edit edit;
    edit.kind = Edit::Kind::AddStroke;
    edit.stroke = stored;
    edit.index = index;
    m_undo.push_back(std::move(edit));
    m_redo.clear();
    emit strokeCommitted(stored);
    notifyDocumentChanged(false);
}

bool BoardController::eraseAt(const QPointF &worldPosition, qreal radius)
{
    auto eraseFirstMatch = [this, &worldPosition, radius](bool highlighter) {
        for (int i = m_document.strokeCount() - 1; i >= 0; --i) {
            const Stroke &candidate = m_document.strokeAt(i);
            if (candidate.brush.highlighter != highlighter)
                continue;
            if (!strokeTouches(candidate, worldPosition, radius))
                continue;
            auto removed = m_document.removeStrokeAt(i);
            if (!removed)
                continue;
            Edit edit;
            edit.kind = Edit::Kind::RemoveStroke;
            edit.stroke = *removed;
            edit.index = i;
            m_undo.push_back(edit);
            m_redo.clear();
            // Let the canvas invalidate only the tiles this stroke touched
            // instead of rebuilding the entire visible page for each eraser move.
            emit strokePresenceChanged(edit.stroke);
            notifyDocumentChanged(false);
            return true;
        }
        return false;
    };

    // Ink is drawn above highlighters, so it is also the first layer the eraser meets.
    if (eraseFirstMatch(false))
        return true;
    if (eraseFirstMatch(true))
        return true;
    return false;
}

QString BoardController::addImage(ImageObject image)
{
    if (image.encodedData.isEmpty() || image.size.width() <= 0 || image.size.height() <= 0)
        return {};
    if (image.id.isEmpty())
        image.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (image.format.isEmpty())
        image.format = QStringLiteral("png");

    const bool toolChanged = !m_selectionTool || m_eraser;
    m_eraser = false;
    m_selectionTool = true;
    if (toolChanged) {
        emit eraserChanged();
        emit selectionToolChanged();
    }

    const int index = m_document.imageCount();
    const QString id = image.id;
    const ImageObject stored = image;
    m_document.appendImage(std::move(image));
    Edit edit;
    edit.kind = Edit::Kind::AddImage;
    edit.image = stored;
    edit.index = index;
    m_undo.push_back(std::move(edit));
    m_redo.clear();
    m_selectedImageId = id;
    emit selectionChanged();
    notifyDocumentChanged(true);
    return id;
}

bool BoardController::updateImageTransform(const QString &imageId, const QPointF &center, const QSizeF &size)
{
    const ImageObject *current = m_document.imageById(imageId);
    if (!current || size.width() < 8.0 || size.height() < 8.0)
        return false;
    ImageObject updated = *current;
    updated.center = center;
    updated.size = size;
    if (updated.center == current->center && updated.size == current->size)
        return false;
    Edit edit;
    edit.kind = Edit::Kind::UpdateImage;
    edit.beforeImage = *current;
    edit.afterImage = updated;
    m_document.replaceImage(updated);
    m_undo.push_back(std::move(edit));
    m_redo.clear();
    notifyDocumentChanged(true);
    return true;
}

bool BoardController::selectImage(const QString &imageId)
{
    if (!m_document.imageById(imageId))
        return false;
    if (m_selectedImageId == imageId)
        return true;
    m_selectedImageId = imageId;
    emit selectionChanged();
    return true;
}

bool BoardController::flipSelectedImage(bool horizontal)
{
    const ImageObject *current = m_document.imageById(m_selectedImageId);
    if (!current)
        return false;
    Edit edit;
    edit.kind = Edit::Kind::UpdateImage;
    edit.beforeImage = *current;
    edit.afterImage = *current;
    if (horizontal)
        edit.afterImage.flipHorizontal = !edit.afterImage.flipHorizontal;
    else
        edit.afterImage.flipVertical = !edit.afterImage.flipVertical;
    m_document.replaceImage(edit.afterImage);
    m_undo.push_back(std::move(edit));
    m_redo.clear();
    notifyDocumentChanged(true);
    return true;
}

bool BoardController::deleteSelectedImage()
{
    const int index = m_document.indexOfImage(m_selectedImageId);
    if (index < 0)
        return false;
    auto removed = m_document.removeImageAt(index);
    if (!removed)
        return false;
    Edit edit;
    edit.kind = Edit::Kind::RemoveImage;
    edit.image = *removed;
    edit.index = index;
    m_undo.push_back(std::move(edit));
    m_redo.clear();
    clearSelection();
    notifyDocumentChanged(true);
    return true;
}

void BoardController::applyUndo(Edit edit)
{
    if (edit.kind == Edit::Kind::AddStroke) {
        const int index = m_document.indexOfStroke(edit.stroke.id);
        if (index >= 0)
            m_document.removeStrokeAt(index);
        edit.index = index;
        m_redo.push_back(std::move(edit));
    } else if (edit.kind == Edit::Kind::RemoveStroke) {
        m_document.insertStroke(edit.index, edit.stroke);
        m_redo.push_back(std::move(edit));
    } else if (edit.kind == Edit::Kind::AddImage) {
        const int index = m_document.indexOfImage(edit.image.id);
        if (index >= 0)
            m_document.removeImageAt(index);
        edit.index = index;
        if (m_selectedImageId == edit.image.id)
            clearSelection();
        m_redo.push_back(std::move(edit));
    } else if (edit.kind == Edit::Kind::RemoveImage) {
        m_document.insertImage(edit.index, edit.image);
        m_redo.push_back(std::move(edit));
    } else if (edit.kind == Edit::Kind::UpdateImage) {
        m_document.replaceImage(edit.beforeImage);
        m_redo.push_back(std::move(edit));
    }
}

void BoardController::applyRedo(Edit edit)
{
    if (edit.kind == Edit::Kind::AddStroke) {
        m_document.insertStroke(edit.index, edit.stroke);
        m_undo.push_back(std::move(edit));
    } else if (edit.kind == Edit::Kind::RemoveStroke) {
        m_document.removeStrokeAt(edit.index);
        m_undo.push_back(std::move(edit));
    } else if (edit.kind == Edit::Kind::AddImage) {
        m_document.insertImage(edit.index, edit.image);
        m_undo.push_back(std::move(edit));
    } else if (edit.kind == Edit::Kind::RemoveImage) {
        m_document.removeImageAt(edit.index);
        m_undo.push_back(std::move(edit));
    } else if (edit.kind == Edit::Kind::UpdateImage) {
        m_document.replaceImage(edit.afterImage);
        m_undo.push_back(std::move(edit));
    }
}

void BoardController::undo()
{
    if (m_undo.empty())
        return;
    Edit edit = m_undo.back();
    m_undo.pop_back();
    const bool imageEdit = edit.kind == Edit::Kind::AddImage || edit.kind == Edit::Kind::RemoveImage
                           || edit.kind == Edit::Kind::UpdateImage;
    applyUndo(edit);
    if (!imageEdit)
        emit strokePresenceChanged(edit.stroke);
    notifyDocumentChanged(imageEdit);
}

void BoardController::redo()
{
    if (m_redo.empty())
        return;
    Edit edit = m_redo.back();
    m_redo.pop_back();
    const bool imageEdit = edit.kind == Edit::Kind::AddImage || edit.kind == Edit::Kind::RemoveImage
                           || edit.kind == Edit::Kind::UpdateImage;
    applyRedo(edit);
    if (!imageEdit)
        emit strokePresenceChanged(edit.stroke);
    notifyDocumentChanged(imageEdit);
}

void BoardController::setTitle(const QString &title)
{
    if (m_document.title() == title.trimmed() || (title.trimmed().isEmpty() && m_document.title() == QStringLiteral("未命名笔记")))
        return;
    m_document.setTitle(title);
    emit titleChanged();
    saveNow();
    refreshPages();
}

bool BoardController::saveNow()
{
    if (!m_store.isOpen()) {
        m_saveFailed = true;
        m_saveStatus = QStringLiteral("保存失败");
        emit saveStatusChanged();
        return false;
    }
    const bool saved = flushDocumentSynchronously();
    m_saveFailed = !saved;
    m_saveStatus = saved ? QStringLiteral("已保存") : QStringLiteral("保存失败");
    emit saveStatusChanged();
    return saved;
}

void BoardController::notifyDocumentChanged(bool imagesWereChanged)
{
    emit strokesChanged();
    if (imagesWereChanged)
        emit imagesChanged();
    emit undoStateChanged();
    scheduleAutoSave();
}
