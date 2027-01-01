#include "autosaveworker.h"
#include "projectstore.h"

#include <QElapsedTimer>
#include <utility>

AutoSaveWorker::AutoSaveWorker(QString databasePath, QObject *parent)
    : QObject(parent)
    , m_databasePath(std::move(databasePath))
{
}

AutoSaveWorker::~AutoSaveWorker() = default;

bool AutoSaveWorker::ensureStore(QString *error)
{
    if (!m_store)
        m_store = std::make_unique<ProjectStore>(m_databasePath);
    if (!m_store->isOpen()) {
        if (error)
            *error = m_store->lastError();
        return false;
    }
    return true;
}

bool AutoSaveWorker::saveDocument(const Document &document, QString *error)
{
    if (!ensureStore(error))
        return false;
    if (!m_store->save(document)) {
        if (error)
            *error = m_store->lastError();
        return false;
    }
    return true;
}

void AutoSaveWorker::saveAsync(quint64 serial, const QString &pageId, Document document)
{
    QElapsedTimer timer;
    timer.start();
    QString error;
    const bool ok = saveDocument(document, &error);
    emit saved(serial, pageId, ok, error, timer.nsecsElapsed());
}
