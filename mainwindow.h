#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QPointer>
#include <QHBoxLayout>
#include <QTimer>
#include <QVector>
#include <array>

#include <urcontrol.h>
#include "mixerchannel.h"
#include "parameterreader.h"
#include "audioknob.h"

class StreamingEffects;
class ReverbControl;
class RevXEditor;
class QPushButton;

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    void on_updateButton_clicked();

    void on_modelComboBox_currentTextChanged(const QString &arg1);

    void on_midiPortComboBox_currentIndexChanged(int index);

    void on_autoconnect_stateChanged(int arg1);

    void on_connectButton_released();

    void on_mixerTabs_currentChanged(int index);

private:
    Ui::MainWindow *ui;
    bool initialization = true;

    using MeterFrame = std::array<urc_meter_level, URC_METER_SLOTS>;

    // This registry is independent of the actual Qt widget type and is easily
    // extendable: additional parameter groups can reuse the same read engine.
    struct ParameterBinding
    {
        QString unit;
        QString name;
        uint16_t id;
        uint8_t channel;
        QPointer<QObject> target;
        std::function<void(int32_t)> applyValue;
    };

    QVector<ParameterBinding> bindings;
    QPointer<ParameterReader> reader;
    bool disconnectRequested = false;
    int readSucceeded = 0;
    int readFailed = 0;

    QTimer meterKeepaliveTimer;
    bool metersStarted = false;

    QTimer controlPollTimer;
    QPointer<ParameterReader> controlPollReader;

    void pollSoloMute();

    QVector<QPointer<MixerChannel>> meterChannels[3];

    QVector<QPointer<AudioKnob>> reverbKnobs[3];

    // Two shared Ducker DSP slots for DAW, Music and Voice.
    std::array<int, 3> duckerSlots{{-1, -1, -1}};
    std::array<bool, 3> duckerSelected{{false, false, false}};
    std::array<bool, 3> duckerEnabled{{false, false, false}};
    bool duckerMappingUncertain = false;
    int assignDuckerSlot(int source);
    void releaseDuckerSlot(int source);
    void updateDuckerState(int source);

    int reverbOutputValue = -1;

    // REV-X type/TIME controls, one per mixer tab, bound to the same device values.
    std::array<QPointer<ReverbControl>, 2> reverbControls;
    QPointer<RevXEditor> revxEditor;
    void setupReverbControls();
    void setRevXEditorOpen(bool open);
    bool writeParameter(const urc_parameter* parameter, int32_t value, uint8_t channel = 0);
    void queryReverbDetails(int type);

    void setReverbOutputValue(int32_t value);
    void setInputReverbSendValue(int input, int32_t value);
    void bindReverbOutput();

    bool loadModels();
    bool hasMix1Knob() const;
    void restoreLastSelection();
    void loadAutoConnect(const QString& model);
    void refreshPorts();
    void saveLastSelection();
    void connectDevice();
    bool verifyControlPort();
    void disconnectDevice();
    void updateMixerInputs(QHBoxLayout* inputChannels, int mix);
    void updateMixerRevs(QHBoxLayout* inputChannels, int mix);
    void updateInputEffects(QHBoxLayout* inputChannels, int mix);
    void alignInputColumns(QHBoxLayout* effects, QHBoxLayout* reverb, QHBoxLayout* mixer);
    void bindInputSwitch(QPushButton* button, const char* name, uint8_t channel);
    void configureStaticStreamingEffects();
    void bindStreamingEffect(StreamingEffects* effect, const char* enabledName, const char* typeName, uint8_t channel);
    void bind(const char* paramGroupName, MixerChannel* mixerChannel, int mix = 1, int channel = 0);

    bool bindParameter(MixerChannel* mixerChannel, const QString &name, MixerChannel::Control control, uint8_t channel);
    void registerBinding(const urc_parameter *parameter, uint8_t channel, QObject* target, std::function<void(int32_t)> applyValue);
    void readInitialParameters();
    void onParameterRead(int index, int result, int value);
    void onInitialReadFinished();
    void finishDisconnect();
    void updateHeadphonesMix();
    void updateReverbKnobsEnabled();

    void startMeters();
    void stopMeters();

    void showMeterLevels(const MeterFrame& levels);
    void showMeterLevel(int index, const urc_meter_level& level);
    static void midiCallback(const urc_message* message, const uint8_t* raw, size_t length, void* userData);

    void applyIncomingParameter(uint16_t id, uint8_t channel, int32_t value);

    void hideRetainSizeW(QWidget* widget);
};
#endif // MAINWINDOW_H
