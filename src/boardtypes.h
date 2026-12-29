#pragma once

#include <QColor>
#include <QByteArray>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QVector>

struct InkSample
{
    QPointF offset;
    float pressure = 0.5F;
    qint64 timestampMs = 0;
};

struct StrokeBrush
{
    QColor color = QColor(Qt::black);
    qreal width = 3.0;
    qreal opacity = 1.0;
    bool highlighter = false;
};

struct Stroke
{
    QString id;
    QPointF origin;
    QVector<InkSample> samples;
    StrokeBrush brush;
};

struct ImageObject
{
    QString id;
    QPointF center;
    QSizeF size;
    bool flipHorizontal = false;
    bool flipVertical = false;
    QString format;
    QByteArray encodedData;
};
