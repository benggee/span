#pragma once

#include "boardtypes.h"

#include <QJsonObject>
#include <optional>

class Document
{
public:
    static constexpr int CurrentSchemaVersion = 2;

    explicit Document(QString id = {}, QString title = {});

    const QString &id() const { return m_id; }
    const QString &title() const { return m_title; }
    void setTitle(const QString &title);

    const QVector<Stroke> &strokes() const { return m_strokes; }
    int strokeCount() const { return m_strokes.size(); }
    const Stroke &strokeAt(int index) const { return m_strokes.at(index); }

    void appendStroke(Stroke stroke);
    void insertStroke(int index, Stroke stroke);
    std::optional<Stroke> removeStrokeAt(int index);
    int indexOfStroke(const QString &id) const;

    const QVector<ImageObject> &images() const { return m_images; }
    int imageCount() const { return m_images.size(); }
    const ImageObject &imageAt(int index) const { return m_images.at(index); }
    const ImageObject *imageById(const QString &id) const;
    int indexOfImage(const QString &id) const;
    void appendImage(ImageObject image);
    void insertImage(int index, ImageObject image);
    bool replaceImage(const ImageObject &image);
    std::optional<ImageObject> removeImageAt(int index);

    QJsonObject toJson() const;
    static std::optional<Document> fromJson(const QJsonObject &object, QString *error = nullptr);

private:
    QString m_id;
    QString m_title;
    QVector<Stroke> m_strokes;
    QVector<ImageObject> m_images;
};
