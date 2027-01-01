#include "inksmoothing.h"

#include <QLineF>
#include <QtMath>
#include <cmath>
#include <numbers>

namespace {
// Responsive stylus defaults: keep slow-motion stabilisation while allowing fast
// strokes to raise the cutoff quickly enough to avoid perceptible nib lag.
constexpr qreal MinCutoff = 3.2;
constexpr qreal Beta = 0.045;
constexpr qreal DerivativeCutoff = 1.4;
constexpr qreal PressureTimeConstant = 0.012;
constexpr qreal ScreenSampleSpacing = 3.0;

QPointF catmullRom(const QPointF &p0, const QPointF &p1, const QPointF &p2, const QPointF &p3, qreal t)
{
    const qreal t2 = t * t;
    const qreal t3 = t2 * t;
    return 0.5 * ((2.0 * p1)
                  + (-p0 + p2) * t
                  + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2
                  + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3);
}

float catmullRom(float p0, float p1, float p2, float p3, qreal t)
{
    const qreal t2 = t * t;
    const qreal t3 = t2 * t;
    const qreal value = 0.5 * ((2.0 * p1)
                               + (-p0 + p2) * t
                               + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2
                               + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3);
    return static_cast<float>(qBound(0.0, value, 1.0));
}
}

qreal InkInputFilter::alpha(qreal cutoff, qreal dtSeconds)
{
    const qreal tau = 1.0 / (2.0 * std::numbers::pi_v<qreal> * cutoff);
    return 1.0 / (1.0 + tau / qMax(0.0001, dtSeconds));
}

void InkInputFilter::begin(const QPointF &position, qint64 timestampMs, float pressure)
{
    m_started = true;
    m_lastTimestampMs = timestampMs;
    m_lastPressureTimestampMs = timestampMs;
    m_lastRawPosition = position;
    m_filteredPosition = position;
    m_filteredDerivative = QPointF(0, 0);
    m_filteredPressure = qBound(0.0F, pressure, 1.0F);
}

QPointF InkInputFilter::filter(const QPointF &position, qint64 timestampMs)
{
    if (!m_started) {
        begin(position, timestampMs, m_filteredPressure);
        return position;
    }
    qreal dt = (timestampMs - m_lastTimestampMs) / 1000.0;
    if (dt <= 0.0 || dt > 0.25)
        dt = 1.0 / 120.0;

    const QPointF rawDerivative = (position - m_lastRawPosition) / dt;
    const qreal derivativeAlpha = alpha(DerivativeCutoff, dt);
    m_filteredDerivative += derivativeAlpha * (rawDerivative - m_filteredDerivative);

    const qreal cutoffX = MinCutoff + Beta * qAbs(m_filteredDerivative.x());
    const qreal cutoffY = MinCutoff + Beta * qAbs(m_filteredDerivative.y());
    const QPointF filtered(alpha(cutoffX, dt) * position.x() + (1.0 - alpha(cutoffX, dt)) * m_filteredPosition.x(),
                           alpha(cutoffY, dt) * position.y() + (1.0 - alpha(cutoffY, dt)) * m_filteredPosition.y());

    m_lastRawPosition = position;
    m_filteredPosition = filtered;
    m_lastTimestampMs = timestampMs;
    return filtered;
}

float InkInputFilter::filterPressure(float pressure, qint64 timestampMs)
{
    const float bounded = qBound(0.0F, pressure, 1.0F);
    if (!m_started) {
        m_filteredPressure = bounded;
        return m_filteredPressure;
    }
    qreal dt = (timestampMs - m_lastPressureTimestampMs) / 1000.0;
    if (dt <= 0.0 || dt > 0.25)
        dt = 1.0 / 120.0;
    const qreal pressureAlpha = 1.0 - std::exp(-dt / PressureTimeConstant);
    m_filteredPressure = static_cast<float>((1.0 - pressureAlpha) * m_filteredPressure + pressureAlpha * bounded);
    m_lastPressureTimestampMs = timestampMs;
    return m_filteredPressure;
}

namespace {
void appendSmoothedSegment(QVector<InkSample> &result, const QVector<InkSample> &input, int segment,
                           qreal pixelsPerWorldUnit, bool includeStart)
{
    const InkSample &p1 = input.at(segment);
    const InkSample &p2 = input.at(segment + 1);
    const InkSample &p0 = segment > 0 ? input.at(segment - 1) : p1;
    const InkSample &p3 = segment + 2 < input.size() ? input.at(segment + 2) : p2;
    const qreal screenDistance = QLineF(p1.offset, p2.offset).length() * qMax<qreal>(0.01, pixelsPerWorldUnit);
    const int steps = qBound(2, static_cast<int>(std::ceil(screenDistance / ScreenSampleSpacing)), 18);

    if (includeStart)
        result.append(p1);
    for (int step = 1; step <= steps; ++step) {
        const qreal t = static_cast<qreal>(step) / steps;
        InkSample rendered;
        rendered.offset = catmullRom(p0.offset, p1.offset, p2.offset, p3.offset, t);
        rendered.pressure = catmullRom(p0.pressure, p1.pressure, p2.pressure, p3.pressure, t);
        rendered.timestampMs = static_cast<qint64>(p1.timestampMs + (p2.timestampMs - p1.timestampMs) * t);
        result.append(rendered);
    }
}
}

QVector<InkSample> smoothInkSamples(const QVector<InkSample> &input, qreal pixelsPerWorldUnit)
{
    if (input.size() <= 1)
        return input;

    QVector<InkSample> result;
    result.reserve(input.size() * 3);
    result.append(input.constFirst());

    for (int i = 0; i + 1 < input.size(); ++i)
        appendSmoothedSegment(result, input, i, pixelsPerWorldUnit, false);
    return result;
}

QVector<InkSample> smoothInkSegment(const QVector<InkSample> &input, int segment, qreal pixelsPerWorldUnit)
{
    if (segment < 0 || segment + 1 >= input.size())
        return {};
    QVector<InkSample> result;
    result.reserve(20);
    appendSmoothedSegment(result, input, segment, pixelsPerWorldUnit, true);
    return result;
}
