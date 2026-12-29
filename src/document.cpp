#include "document.h"

#include <QJsonArray>
#include <QJsonParseError>
#include <QUuid>

namespace {
QJsonObject brushToJson(const StrokeBrush &brush)
{
    return {
        {QStringLiteral("color"), brush.color.name(QColor::HexArgb)},
        {QStringLiteral("width"), brush.width},
        {QStringLiteral("opacity"), brush.opacity},
        {QStringLiteral("highlighter"), brush.highlighter},
    };
}

StrokeBrush brushFromJson(const QJsonObject &object)
{
    StrokeBrush brush;
    brush.color = QColor(object.value(QStringLiteral("color")).toString());
    if (!brush.color.isValid())
        brush.color = QColor(Qt::black);
    brush.width = qBound(0.1, object.value(QStringLiteral("width")).toDouble(3.0), 256.0);
    brush.opacity = qBound(0.01, object.value(QStringLiteral("opacity")).toDouble(1.0), 1.0);
    brush.highlighter = object.value(QStringLiteral("highlighter")).toBool(false);
    return brush;
}
}

Document::Document(QString id, QString title)
    : m_id(id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : std::move(id))
    , m_title(title.isEmpty() ? QStringLiteral("未命名笔记") : std::move(title))
{
}

void Document::setTitle(const QString &title)
{
    const QString cleaned = title.trimmed();
    m_title = cleaned.isEmpty() ? QStringLiteral("未命名笔记") : cleaned;
}

void Document::appendStroke(Stroke stroke)
{
    if (stroke.id.isEmpty())
        stroke.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_strokes.append(std::move(stroke));
}

void Document::insertStroke(int index, Stroke stroke)
{
    if (stroke.id.isEmpty())
        stroke.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_strokes.insert(qBound(0, index, m_strokes.size()), std::move(stroke));
}

std::optional<Stroke> Document::removeStrokeAt(int index)
{
    if (index < 0 || index >= m_strokes.size())
        return std::nullopt;
    return m_strokes.takeAt(index);
}

int Document::indexOfStroke(const QString &id) const
{
    for (int i = 0; i < m_strokes.size(); ++i) {
        if (m_strokes.at(i).id == id)
            return i;
    }
    return -1;
}

const ImageObject *Document::imageById(const QString &id) const
{
    for (const ImageObject &image : m_images) {
        if (image.id == id)
            return &image;
    }
    return nullptr;
}

int Document::indexOfImage(const QString &id) const
{
    for (int i = 0; i < m_images.size(); ++i) {
        if (m_images.at(i).id == id)
            return i;
    }
    return -1;
}

void Document::appendImage(ImageObject image)
{
    if (image.id.isEmpty())
        image.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_images.append(std::move(image));
}

void Document::insertImage(int index, ImageObject image)
{
    if (image.id.isEmpty())
        image.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_images.insert(qBound(0, index, m_images.size()), std::move(image));
}

bool Document::replaceImage(const ImageObject &image)
{
    const int index = indexOfImage(image.id);
    if (index < 0)
        return false;
    m_images[index] = image;
    return true;
}

std::optional<ImageObject> Document::removeImageAt(int index)
{
    if (index < 0 || index >= m_images.size())
        return std::nullopt;
    return m_images.takeAt(index);
}

QJsonObject Document::toJson() const
{
    QJsonArray strokesArray;
    for (const Stroke &stroke : m_strokes) {
        QJsonArray samplesArray;
        for (const InkSample &sample : stroke.samples) {
            samplesArray.append(QJsonObject{
                {QStringLiteral("x"), sample.offset.x()},
                {QStringLiteral("y"), sample.offset.y()},
                {QStringLiteral("pressure"), sample.pressure},
                {QStringLiteral("timestampMs"), sample.timestampMs},
            });
        }
        strokesArray.append(QJsonObject{
            {QStringLiteral("id"), stroke.id},
            {QStringLiteral("origin"), QJsonObject{
                {QStringLiteral("x"), stroke.origin.x()},
                {QStringLiteral("y"), stroke.origin.y()},
            }},
            {QStringLiteral("brush"), brushToJson(stroke.brush)},
            {QStringLiteral("samples"), samplesArray},
        });
    }

    QJsonArray imagesArray;
    for (const ImageObject &image : m_images) {
        imagesArray.append(QJsonObject{
            {QStringLiteral("id"), image.id},
            {QStringLiteral("center"), QJsonObject{
                {QStringLiteral("x"), image.center.x()},
                {QStringLiteral("y"), image.center.y()},
            }},
            {QStringLiteral("width"), image.size.width()},
            {QStringLiteral("height"), image.size.height()},
            {QStringLiteral("flipHorizontal"), image.flipHorizontal},
            {QStringLiteral("flipVertical"), image.flipVertical},
            {QStringLiteral("format"), image.format},
            {QStringLiteral("data"), QString::fromLatin1(image.encodedData.toBase64())},
        });
    }

    return QJsonObject{
        {QStringLiteral("schemaVersion"), CurrentSchemaVersion},
        {QStringLiteral("id"), m_id},
        {QStringLiteral("title"), m_title},
        {QStringLiteral("strokes"), strokesArray},
        {QStringLiteral("images"), imagesArray},
    };
}

std::optional<Document> Document::fromJson(const QJsonObject &object, QString *error)
{
    const int version = object.value(QStringLiteral("schemaVersion")).toInt(-1);
    if (version < 1 || version > CurrentSchemaVersion) {
        if (error)
            *error = QStringLiteral("不支持的文档版本：%1").arg(version);
        return std::nullopt;
    }

    const QString id = object.value(QStringLiteral("id")).toString();
    if (id.isEmpty()) {
        if (error)
            *error = QStringLiteral("文档缺少标识");
        return std::nullopt;
    }

    Document document(id, object.value(QStringLiteral("title")).toString());
    const QJsonArray strokesArray = object.value(QStringLiteral("strokes")).toArray();
    for (const QJsonValue &strokeValue : strokesArray) {
        const QJsonObject strokeObject = strokeValue.toObject();
        Stroke stroke;
        stroke.id = strokeObject.value(QStringLiteral("id")).toString();
        const QJsonObject origin = strokeObject.value(QStringLiteral("origin")).toObject();
        stroke.origin = QPointF(origin.value(QStringLiteral("x")).toDouble(),
                                origin.value(QStringLiteral("y")).toDouble());
        stroke.brush = brushFromJson(strokeObject.value(QStringLiteral("brush")).toObject());
        const QJsonArray samplesArray = strokeObject.value(QStringLiteral("samples")).toArray();
        stroke.samples.reserve(samplesArray.size());
        for (const QJsonValue &sampleValue : samplesArray) {
            const QJsonObject sampleObject = sampleValue.toObject();
            InkSample sample;
            sample.offset = QPointF(sampleObject.value(QStringLiteral("x")).toDouble(),
                                    sampleObject.value(QStringLiteral("y")).toDouble());
            sample.pressure = static_cast<float>(qBound(0.0, sampleObject.value(QStringLiteral("pressure")).toDouble(0.5), 1.0));
            sample.timestampMs = static_cast<qint64>(sampleObject.value(QStringLiteral("timestampMs")).toDouble());
            stroke.samples.append(sample);
        }
        if (!stroke.id.isEmpty() && !stroke.samples.isEmpty())
            document.appendStroke(std::move(stroke));
    }

    const QJsonArray imagesArray = object.value(QStringLiteral("images")).toArray();
    for (const QJsonValue &imageValue : imagesArray) {
        const QJsonObject imageObject = imageValue.toObject();
        ImageObject image;
        image.id = imageObject.value(QStringLiteral("id")).toString();
        const QJsonObject center = imageObject.value(QStringLiteral("center")).toObject();
        image.center = QPointF(center.value(QStringLiteral("x")).toDouble(),
                               center.value(QStringLiteral("y")).toDouble());
        image.size = QSizeF(imageObject.value(QStringLiteral("width")).toDouble(),
                            imageObject.value(QStringLiteral("height")).toDouble());
        image.flipHorizontal = imageObject.value(QStringLiteral("flipHorizontal")).toBool(false);
        image.flipVertical = imageObject.value(QStringLiteral("flipVertical")).toBool(false);
        image.format = imageObject.value(QStringLiteral("format")).toString();
        image.encodedData = QByteArray::fromBase64(imageObject.value(QStringLiteral("data")).toString().toLatin1());
        if (!image.id.isEmpty() && image.size.width() > 0 && image.size.height() > 0
            && !image.encodedData.isEmpty())
            document.appendImage(std::move(image));
    }
    return document;
}
