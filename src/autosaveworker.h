#pragma once

#include "document.h"

#include <QObject>
#include <QString>
#include <memory>

class ProjectStore;

// Owns a SQLite connection on a background thread. Document snapshots are
// serialized and compressed there, so autosave never blocks stylus input.
class AutoSaveWorker : public QObject
{
    Q_OBJECT

public:
    explicit AutoSaveWorker(QString databasePath, QObject *parent = nullptr);
    ~AutoSaveWorker() override;

    // Both methods must run on the worker thread. saveAsync reports completion
    // through the saved() signal; saveDocument is used for blocking flushes.
    void saveAsync(quint64 serial, const QString &pageId, Document document);
    bool saveDocument(const Document &document, QString *error = nullptr);

signals:
    void saved(quint64 serial, const QString &pageId, bool ok, const QString &error, qint64 elapsedNs);

private:
    bool ensureStore(QString *error);

    QString m_databasePath;
    std::unique_ptr<ProjectStore> m_store;
};
