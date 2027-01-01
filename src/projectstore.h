#pragma once

#include "document.h"

#include <QString>
#include <QVector>

struct DocumentSummary
{
    QString id;
    QString title;
    qint64 updatedAt = 0;
};

class ProjectStore
{
public:
    explicit ProjectStore(QString databasePath);
    ~ProjectStore();

    ProjectStore(const ProjectStore &) = delete;
    ProjectStore &operator=(const ProjectStore &) = delete;

    bool isOpen() const { return m_open; }
    const QString &databasePath() const { return m_databasePath; }
    const QString &lastError() const { return m_lastError; }

    bool save(const Document &document);
    std::optional<Document> load(const QString &documentId);
    QVector<DocumentSummary> listDocuments();
    bool deleteDocument(const QString &documentId);

private:
    bool initialize();

    QString m_databasePath;
    QString m_connectionName;
    QString m_lastError;
    bool m_open = false;
};
