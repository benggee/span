#pragma once

#include "boardtypes.h"

#include <QPointF>
#include <QVector>

// Adaptive low-pass filter for stylus and mouse input. Slow handwriting is
// stabilised more strongly; fast motion raises the cutoff so the nib keeps up.
class InkInputFilter
{
public:
    void begin(const QPointF &position, qint64 timestampMs, float pressure);
    QPointF filter(const QPointF &position, qint64 timestampMs);
    float filterPressure(float pressure, qint64 timestampMs);
    qreal filteredPressure() const { return m_filteredPressure; }

private:
    static qreal alpha(qreal cutoff, qreal dtSeconds);

    bool m_started = false;
    qint64 m_lastTimestampMs = 0;
    qint64 m_lastPressureTimestampMs = 0;
    QPointF m_lastRawPosition;
    QPointF m_filteredPosition;
    QPointF m_filteredDerivative;
    qreal m_filteredPressure = 0.5;
};

// Produces a dense, pressure-aware Catmull-Rom sampling of committed input.
// Spacing is measured on screen so the curve has similar smoothness at any zoom.
QVector<InkSample> smoothInkSamples(const QVector<InkSample> &input, qreal pixelsPerWorldUnit);

// Produces the dense samples for one Catmull-Rom segment (input[segment] to
// input[segment + 1]) and includes its starting sample. The final input sample
// is always included, so callers can render segments incrementally without
// re-sampling the complete stroke.
QVector<InkSample> smoothInkSegment(const QVector<InkSample> &input, int segment, qreal pixelsPerWorldUnit);
