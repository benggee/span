#include "projectstore.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

ProjectStore::ProjectStore(QString databasePath)
    : m_databasePath(std::move(databasePath))
    , m_connectionName(QStringLiteral("span-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
    m_open = initialize();
}

ProjectStore::~ProjectStore()
{
    {
        QSqlDatabase database = QSqlDatabase::database(m_connectionName, false);
        if (database.isOpen())
            database.close();
    }
    if (QSqlDatabase::contains(m_connectionName))
        QSqlDatabase::removeDatabase(m_connectionName);
}

bool ProjectStore::initialize()
{
    if (m_databasePath != QStringLiteral(":memory:")) {
        const QFileInfo info(m_databasePath);
        if (!QDir().mkpath(info.absolutePath())) {
            m_lastError = QStringLiteral("无法创建存储目录");
            return false;
        }
    }

    QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    database.setDatabaseName(m_databasePath);
    if (!database.open()) {
        m_lastError = database.lastError().text();
        return false;
    }

    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("PRAGMA journal_mode=WAL"))
        || !query.exec(QStringLiteral("PRAGMA synchronous=FULL"))
        || !query.exec(QStringLiteral("PRAGMA busy_timeout=5000"))
        || !query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS documents ("
            "id TEXT PRIMARY KEY NOT NULL, "
            "schema_version INTEGER NOT NULL, "
            "title TEXT NOT NULL, "
            "payload BLOB NOT NULL, "
            "updated_at INTEGER NOT NULL)"))) {
        m_lastError = query.lastError().text();
        return false;
    }
    return true;
}

bool ProjectStore::save(const Document &document)
{
    if (!m_open) {
        if (m_lastError.isEmpty())
            m_lastError = QStringLiteral("存储尚未打开");
        return false;
    }

    QSqlDatabase database = QSqlDatabase::database(m_connectionName, false);
    if (!database.transaction()) {
        m_lastError = database.lastError().text();
        return false;
    }

    const QByteArray json = QJsonDocument(document.toJson()).toJson(QJsonDocument::Compact);
    const QByteArray compressed = qCompress(json, 4);
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO documents (id, schema_version, title, payload, updated_at) "
        "VALUES (?, ?, ?, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET schema_version=excluded.schema_version, "
        "title=excluded.title, payload=excluded.payload, updated_at=excluded.updated_at"));
    query.addBindValue(document.id());
    query.addBindValue(Document::CurrentSchemaVersion);
    query.addBindValue(document.title());
    query.addBindValue(compressed);
    query.addBindValue(QDateTime::currentMSecsSinceEpoch());
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        database.rollback();
        return false;
    }
    if (!database.commit()) {
        m_lastError = database.lastError().text();
        database.rollback();
        return false;
    }
    m_lastError.clear();
    return true;
}

std::optional<Document> ProjectStore::load(const QString &documentId)
{
    if (!m_open)
        return std::nullopt;
    QSqlQuery query(QSqlDatabase::database(m_connectionName, false));
    query.prepare(QStringLiteral("SELECT payload FROM documents WHERE id = ?"));
    query.addBindValue(documentId);
    if (!query.exec()) {
        m_lastError = query.lastError().text();
        return std::nullopt;
    }
    if (!query.next())
        return std::nullopt;

    const QByteArray compressed = query.value(0).toByteArray();
    const QByteArray json = qUncompress(compressed);
    if (json.isEmpty()) {
        m_lastError = QStringLiteral("文档数据损坏，无法解压");
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument parsed = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !parsed.isObject()) {
        m_lastError = QStringLiteral("文档数据损坏：%1").arg(parseError.errorString());
        return std::nullopt;
    }
    QString decodeError;
    auto document = Document::fromJson(parsed.object(), &decodeError);
    if (!document)
        m_lastError = decodeError;
    return document;
}

QVector<DocumentSummary> ProjectStore::listDocuments()
{
    QVector<DocumentSummary> documents;
    if (!m_open)
        return documents;
    QSqlQuery query(QSqlDatabase::database(m_connectionName, false));
    if (!query.exec(QStringLiteral("SELECT id, title, updated_at FROM documents ORDER BY rowid ASC"))) {
        m_lastError = query.lastError().text();
        return documents;
    }
    while (query.next())
        documents.append({query.value(0).toString(), query.value(1).toString(), query.value(2).toLongLong()});
    return documents;
}

bool ProjectStore::deleteDocument(const QString &documentId)
{
    if (!m_open)
        return false;
    QSqlDatabase database = QSqlDatabase::database(m_connectionName, false);
    if (!database.transaction()) {
        m_lastError = database.lastError().text();
        return false;
    }
    QSqlQuery query(database);
    query.prepare(QStringLiteral("DELETE FROM documents WHERE id = ?"));
    query.addBindValue(documentId);
    if (!query.exec() || query.numRowsAffected() != 1) {
        m_lastError = query.lastError().text().isEmpty() ? QStringLiteral("找不到要删除的白板") : query.lastError().text();
        database.rollback();
        return false;
    }
    if (!database.commit()) {
        m_lastError = database.lastError().text();
        database.rollback();
        return false;
    }
    m_lastError.clear();
    return true;
}
