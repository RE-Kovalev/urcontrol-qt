#ifndef MIXERCHANNEL_H
#define MIXERCHANNEL_H

#include <QWidget>

#include <urcontrol.h>

#include "parameterapplier.h"

namespace Ui {
class MixerChannel;
}

class MixerChannel : public QWidget, public ParameterApplier
{
    Q_OBJECT

public:
    explicit MixerChannel(QWidget *parent = nullptr);
    ~MixerChannel();

    void bind_channel(uint8_t _channel) { channel = _channel; }

    bool bindFaderParameter(const urc_parameter* parameter);
    bool bindMuteParameter(const urc_parameter* parameter);
    bool bindSoloParameter(const urc_parameter* parameter);
    bool bindPANParameter(const urc_parameter* parameter);

    virtual void setFaderValue(int32_t value);
    virtual void setMute(bool muted);
    virtual void setSolo(bool solo);
    virtual void setPANValue(int32_t value);

    void setMono(bool mono);
    void setMeterLevels(const urc_meter_level& left, const urc_meter_level& right);
    void setMeterLevels(const urc_meter_level& mono);
    void resetMeter();

    void setSoloVisible(bool visibility);
    void setPANVisible(bool visibility);

    void setFaderDisabled(bool value);
    void setParameterKnown(Control control, bool known);
signals:
    void parameterWriteFailed(int error);

private:
    Ui::MixerChannel *ui;

    const urc_parameter* faderParameter = nullptr;
    const urc_parameter* muteParameter = nullptr;
    const urc_parameter* soloParameter = nullptr;
    const urc_parameter* PANParameter = nullptr;
    uint8_t channel = 0;
    bool faderKnown = false;
    bool faderHardwareDisabled = false;
};

#endif // MIXERCHANNEL_H
