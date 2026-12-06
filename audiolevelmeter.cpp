#include "audiolevelmeter.h"

#include <QPainter>
#include <QPaintEvent>
#include <QEvent>
#include <QResizeEvent>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPalette>
#include <QSizePolicy>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace
{
constexpr int MinFontPixels = 9;
constexpr int Ticks[] = {0, -3, -6, -12, -20, -30, -40, -60};
constexpr qreal LabelGap = 2.0;
constexpr qreal TrackLeft = 4.5;
constexpr qreal TrackWidth = 11.0;

}

qreal AudioLevelMeter::TextLayout::scaleLeft() const
{
    return 2.0 * channelWidth + 14.0;
}

qreal AudioLevelMeter::TextLayout::topMargin() const
{
    return 2.0 + headerHeight + LabelGap + tickBounds.height() / 2.0;
}

qreal AudioLevelMeter::TextLayout::bottomMargin() const
{
    return LabelGap + tickBounds.height() / 2.0;
}

QSize AudioLevelMeter::TextLayout::minimumSize() const
{
    // The closest ticks are 3 dB apart on a 60 dB linear scale.
    const qreal meterHeight = (tickBounds.height() + LabelGap) * 60.0 / 3.0;
    return QSize(std::max(74, qCeil(scaleLeft() + tickBounds.width() + LabelGap)),
                 qCeil(topMargin() + meterHeight + bottomMargin()));
}

AudioLevelMeter::TextLayout AudioLevelMeter::textLayout(int pixelSize) const
{
    QFont scaleFont(font());
    scaleFont.setPixelSize(pixelSize);
    const QFontMetricsF metrics(scaleFont, this);
    QRectF bounds = metrics.tightBoundingRect(QString::number(Ticks[0]));
    for (const int tick : Ticks)
        bounds = bounds.united(metrics.tightBoundingRect(QString::number(tick)));

    const qreal channelWidth = std::max({14.0,
        metrics.horizontalAdvance(QStringLiteral("L")) + LabelGap,
        metrics.horizontalAdvance(QStringLiteral("R")) + LabelGap,
        (metrics.horizontalAdvance(QStringLiteral("M")) + LabelGap) / 2.0});
    return {scaleFont, bounds, metrics.height(), channelWidth};
}

void AudioLevelMeter::updateTextLayout()
{
    // Select the largest font that fits both dimensions of the meter.
    // There is no upper limit tied to the system font size.
    m_text = textLayout(MinFontPixels);
    for (int pixelSize = MinFontPixels + 1; pixelSize <= height(); ++pixelSize)
    {
        const TextLayout candidate = textLayout(pixelSize);
        const QSize required = candidate.minimumSize();
        if (required.height() > height() || required.width() > width())
            break;
        m_text = candidate;
    }
}

AudioLevelMeter::AudioLevelMeter(QWidget* parent)
: QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(minimumSizeHint());
    updateTextLayout();
}

void AudioLevelMeter::setLevel(float amplitude)
{
    setLevels(amplitude, amplitude, amplitude, amplitude);
}

void AudioLevelMeter::setLevels(float left, float right, float leftPeak, float rightPeak)
{
    const auto normalize = [](float value)
    {
        if (!std::isfinite(value))
            return 0.0f;

        return std::clamp(value, 0.0f, 1.0f);
    };

    left = normalize(left);
    right = normalize(right);
    leftPeak = normalize(leftPeak);
    rightPeak = normalize(rightPeak);

    if (m_leftLevel == left
    &&  m_rightLevel == right
    &&  m_leftPeak == leftPeak
    &&  m_rightPeak == rightPeak)
        return;

    m_leftLevel = left;
    m_rightLevel = right;
    m_leftPeak = leftPeak;
    m_rightPeak = rightPeak;

    update();
}

void AudioLevelMeter::setMono(bool mono)
{
    if (m_mono == mono)
        return;

    m_mono = mono;
    update();
}

float AudioLevelMeter::level() const noexcept
{
    return std::max(m_leftLevel, m_rightLevel);
}

float AudioLevelMeter::levelDb() const noexcept
{
    const float amplitude = level();

    if (amplitude <= 0.0f)
        return -INFINITY;

    return 20.0f * std::log10(amplitude);
}

QSize AudioLevelMeter::sizeHint() const
{
    return QSize(80, 240).expandedTo(minimumSizeHint());
}

QSize AudioLevelMeter::minimumSizeHint() const
{
    return textLayout(MinFontPixels).minimumSize();
}

void AudioLevelMeter::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange)
    {
        setMinimumSize(minimumSizeHint());
        updateTextLayout();
        updateGeometry();
        update();
    }
}

void AudioLevelMeter::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateTextLayout();
}

void AudioLevelMeter::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event)

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    painter.setFont(m_text.font);
    const qreal top = m_text.topMargin();
    const qreal bottom = height() - m_text.bottomMargin();
    const qreal meterHeight = std::max<qreal>(1.0, bottom - top);

    const auto yForDb = [&](float db) -> qreal
    {
        const float fraction = std::clamp((db - MinDb) / (MaxDb - MinDb), 0.0f, 1.0f);

        return bottom - fraction * meterHeight;
    };

    const auto drawMeter = [&](const QRectF& track, float amplitude, float peakAmplitude)
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().midlight());
        painter.drawRoundedRect(track, 3, 3);

        if (amplitude > 0.0f)
        {

            const float db = 20.0f * std::log10(amplitude);

            if (db >= MinDb)
            {
                const qreal fillTop = yForDb(db);

                const QRectF fill(track.left(), fillTop, track.width(), bottom - fillTop);

                QLinearGradient gradient(track.bottomLeft(), track.topLeft());

                gradient.setColorAt(0.00, QColor(48, 188, 91));
                gradient.setColorAt(0.49, QColor(48, 188, 91));
                gradient.setColorAt(0.51, QColor(240, 194, 55));
                gradient.setColorAt(0.95, QColor(240, 194, 55));
                gradient.setColorAt(0.96, QColor(225, 65, 65));
                gradient.setColorAt(0.96, QColor(225, 0, 0));

                painter.save();
                painter.setClipRect(fill);
                painter.setBrush(gradient);
                painter.drawRoundedRect(track, 3, 3);
                painter.restore();
            }
        }
        if (peakAmplitude > 0.0f)
        {
            const float peakDb =
                20.0f * std::log10(peakAmplitude);

            if (peakDb >= MinDb)
            {
                const qreal y = yForDb(peakDb);

                painter.save();
                painter.setPen(QPen(palette().windowText().color(), 1.5));

                painter.drawLine(QPointF(track.left() + 0.5, y), QPointF(track.right() - 0.5, y));

                painter.restore();
            }
        }
    };

    painter.setPen(palette().windowText().color());

    const qreal channelWidth = m_text.channelWidth;
    const qreal trackOffset = (channelWidth - TrackWidth) / 2.0;
    if (m_mono)
    {
        const QRectF track(TrackLeft + channelWidth - TrackWidth / 2.0,
                           top, TrackWidth, meterHeight);

        drawMeter(track, std::max(m_leftLevel, m_rightLevel), std::max(m_leftPeak, m_rightPeak));

        painter.setPen(palette().windowText().color());
        painter.drawText(QRectF(TrackLeft, 2.0, 2.0 * channelWidth, m_text.headerHeight), Qt::AlignCenter, QStringLiteral("M"));
    }
    else
    {
        const QRectF leftTrack(TrackLeft + trackOffset, top, TrackWidth, meterHeight);
        const QRectF rightTrack(TrackLeft + channelWidth + trackOffset, top, TrackWidth, meterHeight);

        drawMeter(leftTrack, m_leftLevel, m_leftPeak);
        drawMeter(rightTrack, m_rightLevel, m_rightPeak);

        painter.setPen(palette().windowText().color());

        painter.drawText(QRectF(TrackLeft, 2.0, channelWidth, m_text.headerHeight), Qt::AlignCenter, QStringLiteral("L"));

        painter.drawText(QRectF(TrackLeft + channelWidth, 2.0, channelWidth, m_text.headerHeight), Qt::AlignCenter, QStringLiteral("R"));
    }

    painter.setPen(palette().windowText().color());

    for (const int tick : Ticks)
    {
        const qreal y = yForDb(static_cast<float>(tick));

        const qreal scaleLeft = m_text.scaleLeft();
        painter.drawLine(QPointF(scaleLeft - 8.0, y), QPointF(scaleLeft - 3.0, y));
        painter.drawText(QPointF(scaleLeft - m_text.tickBounds.left(),
                                y - m_text.tickBounds.center().y()), QString::number(tick));
    }
}
