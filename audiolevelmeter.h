#ifndef AUDIOLEVELMETER_H
#define AUDIOLEVELMETER_H

#include <QWidget>
#include <QFont>
#include <QRectF>

class AudioLevelMeter: public QWidget
{
    Q_OBJECT
public:
    explicit AudioLevelMeter(QWidget* parent = nullptr);

    // Linear peak amplitude: 0.0 (silence) ... 1.0 (0 dBFS).
    void setLevel(float amplitude);
    void setLevels(float left, float right, float leftPeak, float rightPeak);
    float level() const noexcept;
    float levelDb() const noexcept;

    void setMono(bool mono);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    struct TextLayout
    {
        QFont font;
        QRectF tickBounds;
        qreal headerHeight = 0.0;
        qreal channelWidth = 0.0;

        qreal scaleLeft() const;
        qreal topMargin() const;
        qreal bottomMargin() const;
        QSize minimumSize() const;
    };

    TextLayout textLayout(int pixelSize) const;
    void updateTextLayout();
    TextLayout m_text;

    float m_leftLevel = 0.0f;
    float m_rightLevel = 0.0f;
    float m_leftPeak = 0.0f;
    float m_rightPeak = 0.0f;
    bool m_mono = false;
    static constexpr float MinDb = -60.0f;
    static constexpr float MaxDb = 0.0f;
signals:
};

#endif // AUDIOLEVELMETER_H
