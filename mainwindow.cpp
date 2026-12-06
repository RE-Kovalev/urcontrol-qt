#include "mainwindow.h"
#include "streamingeffects.h"
#include "inputeffects.h"
#include "gate.h"
#include "compressor.h"
#include "ducker.h"
#include "mbcompressor.h"
#include "standardeffecteditor.h"
#include "channelstrip.h"
#include "clean.h"
#include "crunch.h"
#include "lead.h"
#include "drive.h"
#include "pitchfix.h"
#include "reverbcontrol.h"
#include "revxeditor.h"
#include "paramconvert.h"
#include "./ui_mainwindow.h"

#include <QSettings>
#include <QFileInfo>
#include <QStandardPaths>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QMetaObject>
#include <QDebug>
#include <algorithm>
#include <QCheckBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVariant>
#include <memory>

#include "midiport.h"
#include "device.h"

enum MeterGroup
{
    MeterDAW,
    MeterMusic,
    MeterVoice,
    MeterRevX,
    MeterMain,
    MeterGroupCount
};

struct MeterRoute
{
    int left;
    int right;
};

// -1 означает, что индекс ещё не определён.
// Строки соответствуют Mix 1, Mix 2, Mix 3.
// Столбцы: DAW, Music, Voice, REV-X, Main.

constexpr MeterRoute kMeterRouting[2][MeterGroupCount] = {
    {
        { 6,  7},  // Mix 1: DAW
        {54, 55},  // Mix 1: Music
        {56, 57},  // Mix 1: Voice
        {30, 31},  // Mix 1: REV-X
        {10, 11}   // Mix 1: Main
    },
    {
        { 6,  7},  // Mix 3: DAW
        {54, 55},  // Mix 3: Music
        {56, 57},  // Mix 3: Voice
        {30, 31},  // Mix 3: REV-X
        {52, 53}   // Mix 3: Main
    }
};

static QString userConfigPath(const QString &fileName)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
            + QStringLiteral("/urcontrol-qt/") + fileName;
}

static QString devicesConfigPath()
{
    const QString path = userConfigPath(QStringLiteral("devices.ini"));
    if (QFileInfo::exists(path))
        return path;

    return QStringLiteral(":/devices.ini");
}
constexpr int kMaxInputs = 6;
constexpr int kInitialReadTimeoutMs = 700;
constexpr int kReverbTimeoutRetries = 2;
constexpr int kPortProbeTimeoutMs = 500;

// The shared REV-X addresses and Delay are global, channel zero.
constexpr uint16_t kReverbOutput = 37;
constexpr int kReverbOutputMix1 = 0;
constexpr int kReverbOutputMix3 = 3;
constexpr uint16_t kReverbMix1Mute = 77;
constexpr uint16_t kReverbMix3Mute = 235;

static bool isReverbSwitchParameter(uint16_t id)
{
    return id == kReverbOutput || id == kReverbMix1Mute || id == kReverbMix3Mute;
}
constexpr uint16_t kReverbType = 65;
constexpr uint16_t kReverbTime = 66;
constexpr uint16_t kRoomSize = 71;
constexpr uint16_t kDelayStereo = 258;
constexpr uint16_t kDelayTime = 259;

static bool isReverbParameter(uint16_t id)
{
    return (id >= 65 && id <= 76 && id != 75) || (id >= 258 && id <= 261);
}

static const urc_parameter* reverbParameter(uint16_t id)
{
    if (!isReverbParameter(id))
        return nullptr;
    for (size_t i = 0; i < urc_parameter_count(); ++i)
    {
        const urc_parameter* parameter = urc_parameter_at(i);
        if (parameter && parameter->id == id)
            return parameter;
    }
    return nullptr;
}

static quint32 parameterKey(uint16_t id, uint8_t channel)
{
    return (quint32(id) << 8) | channel;
}
constexpr int kMix1KnobRole = Qt::UserRole + 1;

// Pending verification of streaming-effect level slots on UR22C
constexpr int kInputGateMeters[kMaxInputs] = {74, 75, 76, 77, -1, -1};
constexpr int kInputCompressorMeters[kMaxInputs] = {78, 79, 80, 81, -1, -1};
constexpr MeterRoute kDuckerMeters[2] = {{68, 70}, {69, 71}};
constexpr MeterRoute kMbCompressorMeters = {82, 83};

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    meterKeepaliveTimer.setInterval(2000);
    connect(&meterKeepaliveTimer, &QTimer::timeout,
            this, [this]()
            {
                if (!metersStarted)
                    return;

                urc_device* device = Device::get();

                if (!device)
                    return;

                const int result = urc_send_keepalive(device);

                if (result != URC_OK)
                {
                    qWarning() << "Meter keepalive error:"
                               << urc_strerror(result);

                    stopMeters();
                }
            });

    controlPollTimer.setInterval(500);
    connect(&controlPollTimer, &QTimer::timeout, this, &MainWindow::pollMixerControls);

    statusBar()->showMessage(tr("Disconnected"));

    bool result = loadModels();
    restoreLastSelection();
    refreshPorts();

    bind("DAWMix", ui->DAW1, 1);
    bind("MusicMix", ui->Music1, 1, 0);
    bind("MusicMix", ui->Voice1, 1, 1); // Voice on channel 2 (1 in lib - zero based) for MusicMMixI
    bind("ReverbMix", ui->REV_X1, 1);
    bind("MainMix", ui->Main1, 1);
    bind("DAWMix", ui->DAW3, 3);
    bind("MusicMix", ui->Music3, 3, 0);
    bind("MusicMix", ui->Voice3, 3, 1); // Voice on channel 2 (1 in lib - zero based) for MusicMMixI
    bind("ReverbMix", ui->REV_X3, 3);
    bind("MainMix", ui->Main3, 3);

    setupReverbControls();
    bindReverbOutput();
    updateHeadphonesMix();

    configureStaticStreamingEffects();

    ui->DAW1->setFaderDisabled(hasMix1Knob()); // Disable fader for mix1

    initialization = false;
    if (!result)
        ui->connectButton->setDisabled(true);
    else
    {
        updateMixerInputs(ui->inputChannels1, 1);
        updateMixerInputs(ui->inputChannels3, 3);
        updateInputEffects(ui->inputEffects1, 1);
        updateInputEffects(ui->inputEffects3, 3);
        updateMixerRevs(ui->inputRev1, 1);
        updateMixerRevs(ui->inputRev3, 3);
        alignInputColumns(ui->inputEffects1, ui->inputRev1, ui->inputChannels1);
        alignInputColumns(ui->inputEffects3, ui->inputRev3, ui->inputChannels3);
        if (ui->autoconnect->isChecked())
            connectDevice();
    }

}

MainWindow::~MainWindow()
{
    controlPollTimer.stop();

    if (reader)
    {
        reader->requestInterruption();
        reader->wait();
    }

    if (controlPollReader)
    {
        controlPollReader->requestInterruption();
        controlPollReader->wait();
    }

    if (revxReader)
    {
        revxReader->requestInterruption();
        revxReader->wait();
    }

    stopMeters();
    Device::close();

    delete ui;
}

bool MainWindow::loadModels()
{
    const QString configPath = devicesConfigPath();
    QSettings settings(configPath, QSettings::IniFormat);
    if (!QFileInfo::exists(configPath))
    {
        QMessageBox::warning(this, tr("Devices configuration"), tr("File ./devices.ini don't exists").replace(QStringLiteral("./devices.ini"), configPath));
        return false;
    }
    if (!settings.childGroups().size())
    {
        QMessageBox::warning(this, tr("Devices configuration"), tr("Devices is not found in ./devices.ini").replace(QStringLiteral("./devices.ini"), configPath));
        return false;
    }
    for (size_t i = 0; i < settings.childGroups().size(); i++)
    {
        settings.beginGroup(settings.childGroups().at(i));
        bool valid = false;
        const int inputs = settings.value("Inputs").toInt(&valid);
        const bool mix1Knob = settings.value("Mix1Knob", false).toBool();

        settings.endGroup();

        if (valid && inputs > 0 && inputs <= kMaxInputs)
        {
            const QString model = settings.childGroups().at(i);

            ui->modelComboBox->addItem(model, inputs);

            const int index = ui->modelComboBox->count() - 1;

            ui->modelComboBox->setItemData(index, mix1Knob, kMix1KnobRole);
        }

    }

    return true;
}

void MainWindow::restoreLastSelection()
{
    QSettings lasts(userConfigPath(QStringLiteral("lasts")), QSettings::IniFormat);
    const QString model = lasts.value("Device").toString();
    const int index = ui->modelComboBox->findText(model);
    if (index >= 0)
        ui->modelComboBox->setCurrentIndex(index);

    const bool autoconnect = lasts.value("AutoConnect").toBool();
    ui->autoconnect->setChecked(autoconnect);

    const int lastMix = lasts.value("Mix", 1).toInt();
    const int mixIndex = qBound(0, lastMix - 1, ui->mixerTabs->count() - 1);

    ui->mixerTabs->setCurrentIndex(mixIndex);
}

void MainWindow::refreshPorts()
{
    const QString selected = ui->midiPortComboBox->currentData().toString();
    QSettings lasts(userConfigPath(QStringLiteral("lasts")), QSettings::IniFormat);
    const QString last = lasts.value("Port").toString();
    const QSignalBlocker blocker(ui->midiPortComboBox);
    ui->midiPortComboBox->clear();
    QVector<MidiPort> ports = enumerateMidiPorts();
    for (size_t i = 0; i < ports.size(); i++)
        ui->midiPortComboBox->addItem(ports.at(i).label, ports.at(i).id);

    int index = ui->midiPortComboBox->findData(selected);
    if (index < 0)
        index = ui->midiPortComboBox->findData(last);

    // Nothing saved yet: prefer the UR-C mixer control port over the DIN port,
    // which is listed first and never answers mixer queries.
    for (int i = 0; index < 0 && i < ports.size(); i++)
        if (ports.at(i).label.contains(QStringLiteral("Steinberg"))
        &&  ports.at(i).label.endsWith(QStringLiteral("MIDI 2")))
            index = i;

    if (index >= 0)
        ui->midiPortComboBox->setCurrentIndex(index);

    saveLastSelection();
}

void MainWindow::saveLastSelection()
{
    if (!initialization)
    {
        QSettings lasts(userConfigPath(QStringLiteral("lasts")), QSettings::IniFormat);
        lasts.setValue("Device", ui->modelComboBox->currentText());
        lasts.setValue("Port", ui->midiPortComboBox->currentData().toString());
        lasts.setValue("AutoConnect", ui->autoconnect->isChecked());
        lasts.setValue("Mix", ui->mixerTabs->currentIndex() + 1);
        lasts.sync();
    }
}

void MainWindow::on_updateButton_clicked()
{
    refreshPorts();
}


void MainWindow::on_modelComboBox_currentTextChanged(const QString &arg1)
{
    updateMixerInputs(ui->inputChannels1, 1);
    updateMixerInputs(ui->inputChannels3, 3);
    updateInputEffects(ui->inputEffects1, 1);
    updateInputEffects(ui->inputEffects3, 3);
    updateMixerRevs(ui->inputRev1, 1);
    updateMixerRevs(ui->inputRev3, 3);
    alignInputColumns(ui->inputEffects1, ui->inputRev1, ui->inputChannels1);
    alignInputColumns(ui->inputEffects3, ui->inputRev3, ui->inputChannels3);

    ui->DAW1->setFaderDisabled(hasMix1Knob());

    saveLastSelection();
}


void MainWindow::on_midiPortComboBox_currentIndexChanged(int index)
{
    saveLastSelection();
}


void MainWindow::on_autoconnect_stateChanged(int arg1)
{
    saveLastSelection();
}

void MainWindow::connectDevice()
{
    if (Device::get()
    || ui->modelComboBox->currentIndex() < 0
    || ui->midiPortComboBox->currentIndex() < 0)
        return;

    const QByteArray port = ui->midiPortComboBox->currentData().toString().toUtf8();
    const int result = Device::open(port.constData());
    if (result != URC_OK)
    {
        Device::close();

        QMessageBox::warning(this, tr("Connection error"), QString::fromUtf8(urc_strerror(result)));
        statusBar()->showMessage(tr("Connection error"));
        return;
    }

    // UR-C interfaces expose two MIDI ports. Only the internal mixer port
    // answers queries; the other is the DIN port, where queries vanish and
    // writes would reach external gear. Prove the port before anything else.
    if (!verifyControlPort())
    {
        Device::close();

        QMessageBox::warning(this, tr("Connection error"),
                             tr("%1 did not answer a mixer query.\n\n"
                                "Select the mixer control port (usually \"… MIDI 2\"), "
                                "not the DIN MIDI port, and make sure no other program "
                                "is using it.").arg(QString::fromUtf8(port)));
        statusBar()->showMessage(tr("No reply from mixer control port"));
        return;
    }

    ui->modelComboBox->setEnabled(false);
    ui->midiPortComboBox->setEnabled(false);
    ui->updateButton->setEnabled(false);
    ui->mixerTabs->setEnabled(false);
    ui->connectButton->setText(tr("Disconnect"));
    statusBar()->showMessage(tr("Connected: ") + QString::fromUtf8(port));
    readInitialParameters();
}

bool MainWindow::verifyControlPort()
{
    const urc_parameter* parameter = urc_find_parameter("mixer", "InputMix1Volume");
    urc_device* device = Device::get();
    if (!parameter || !device)
        return false;

    int32_t value = 0;
    return urc_get_parameter(device, parameter->id, 0, kPortProbeTimeoutMs, &value) == URC_OK;
}

void MainWindow::disconnectDevice()
{
    controlPollTimer.stop();
    for (StreamingEffects* effect : findChildren<StreamingEffects*>())
        effect->closeEditor();
    setRevXEditorOpen(false);

    disconnectRequested = true;
    ui->mixerTabs->setEnabled(false);

    if (revxReader)
        revxReader->requestInterruption();

    if (reader)
        reader->requestInterruption();

    if (controlPollReader)
        controlPollReader->requestInterruption();

    if (reader
    || controlPollReader || revxReader)
    {
        ui->connectButton->setEnabled(false);
        statusBar()->showMessage(tr("Stopping parameter read..."));
        return;
    }

    finishDisconnect();
}

void MainWindow::finishDisconnect()
{
    controlPollTimer.stop();

    for (const QPointer<ReverbControl>& control : reverbControls)
        if (control)
            control->reset();

    if (reader || controlPollReader || revxReader)
        return;

    revxType = -1;
    revxValues.clear();
    revxPendingReads.clear();
    revxWrite.reset();
    revxRefreshRequested = false;
    knownParameters.clear();
    pendingReverbSwitch.reset();
    reverbSwitchFollowup.reset();
    reverbReturnEnabled.fill(false);
    setReverbOutputValue(-1);

    stopMeters();
    if (urc_device* device = Device::get())
        urc_set_callback(device, nullptr, nullptr);
    Device::close();
    duckerSlots.fill(-1);
    duckerSelected.fill(false);
    duckerEnabled.fill(false);
    duckerMappingUncertain = false;
    disconnectRequested = false;
    ui->modelComboBox->setEnabled(true);
    ui->midiPortComboBox->setEnabled(true);
    ui->updateButton->setEnabled(true);
    ui->mixerTabs->setEnabled(false);
    ui->connectButton->setEnabled(true);
    ui->connectButton->setText(tr("Connect"));
    statusBar()->showMessage(tr("Disconnected"));
}

void MainWindow::on_connectButton_released()
{
    if (Device::get())
        disconnectDevice();
    else
        connectDevice();
}

void MainWindow::updateMixerRevs(QHBoxLayout* inputChannels, int mix)
{
    if (initialization
    || !inputChannels)
        return;

    if (mix < 1 || mix > 3)
        return;

    const int inputsCount = ui->modelComboBox->currentData().toInt();

    auto& knobs = reverbKnobs[mix - 1];

    knobs.clear();

    while (QLayoutItem* item = inputChannels->takeAt(0))
    {
        delete item->widget();
        delete item;
    }

    const urc_parameter* parameter = urc_find_parameter("mixer", "InputReverbSend");

    // Only one binding per physical input is required,
    // even though the knob appears on two tabs.
    if (mix == 1)
        bindings.erase(
            std::remove_if(
                bindings.begin(),
                bindings.end(),
                [](const ParameterBinding& binding)
                {
                    return binding.unit == "mixer" && binding.name == "InputReverbSend";
                }
                ),
            bindings.end()
        );

    for (int i = 0; i < inputsCount; ++i)
    {
        QWidget* inputWidget = new QWidget();

        QHBoxLayout* inputGroup = new QHBoxLayout(inputWidget);

        inputGroup->setContentsMargins(0, 0, 0, 0);
        inputGroup->setSpacing(0);

        AudioKnob* knob = new AudioKnob(inputWidget);
        // Keep the send knobs independent of the height of the TIME control.
        knob->setFixedSize(96, 96);

        knobs.append(knob);

        inputGroup->addWidget(knob, 0, Qt::AlignHCenter);

        inputChannels->addWidget(inputWidget);

        if (!parameter)
        {
            knob->setEnabled(false);
            continue;
        }

        knob->setRange(parameter->minimum, parameter->maximum);

        // GUI -> MIDI
        connect(
            knob,
            &QDial::valueChanged,
            this,
            [this, parameter, i, mix](int value)
            {
                urc_device* device = Device::get();

                if (!device
                ||  disconnectRequested
                ||  reader || pendingReverbSwitch || !parameterKnown(parameter->id, i)
                ||  !parameterKnown("ReverbOutput")
                ||  reverbOutputValue != (mix == 1 ? kReverbOutputMix1 : kReverbOutputMix3)
                ||  !parameterKnown(mix == 1 ? kReverbMix1Mute : kReverbMix3Mute, 0)
                ||  !reverbReturnEnabled[mix == 1 ? 0 : 1])
                    return;

                const int result = urc_change_parameter(
                    device,
                    parameter->id,
                    value,
                    static_cast<uint8_t>(i)
                    );

                if (result != URC_OK)
                {
                    qWarning() << "InputReverbSend error:"
                               << "input" << i + 1
                               << urc_strerror(result);
                    return;
                }

                // Keep both tabs synchronized.
                setInputReverbSendValue(i, value);
            }
        );

        // MIDI -> GUI
        // Register only once for each physical input.
        if (mix == 1)
            registerBinding(
                parameter,
                static_cast<uint8_t>(i),
                this,
                [this, i](int32_t value)
                {
                    setInputReverbSendValue(i, value);
                }
            );
    }

    updateReverbKnobsEnabled();
}
int MainWindow::assignDuckerSlot(int source)
{
    if (source < 0 
    ||  source >= static_cast<int>(duckerSlots.size()))
        return -1;

    if (duckerSlots[source] >= 0)
        return duckerSlots[source];

    for (int slot = 0; slot < 2; slot++)
        if (std::find(duckerSlots.begin(), duckerSlots.end(), slot) == duckerSlots.end())
        {
            duckerSlots[source] = slot;
            return slot;
        }

    return -1;
}

void MainWindow::releaseDuckerSlot(int source)
{
    if (source >= 0 
    &&  source < static_cast<int>(duckerSlots.size()))
        duckerSlots[source] = -1;
}

void MainWindow::updateDuckerState(int source)
{
    if (source < 0 
    ||  source >= static_cast<int>(duckerSlots.size()))
        return;

    if (duckerSelected[source] 
    &&  duckerEnabled[source])
        assignDuckerSlot(source);
    else
        releaseDuckerSlot(source);

    bool anyActive = false;
    for (int i = 0; i < static_cast<int>(duckerSlots.size()); i++)
    {
        if (!parameterKnown("PCFX3Type", i) || !parameterKnown("PCFX3Enabled", i))
            return;
        anyActive |= duckerSelected[i] && duckerEnabled[i];
    }

    if (!anyActive)
    {
        duckerMappingUncertain = false;
        duckerSlots.fill(-1);
    }
}

void MainWindow::bindStreamingEffect(StreamingEffects* effect, const char* enabledName, const char* typeName, uint8_t channel)
{
    if (!effect)
        return;

    const urc_parameter* enabledParam = urc_find_parameter("mixer", enabledName);
    const urc_parameter* typeParam = urc_find_parameter("mixer", typeName);
    const bool isDucker = QString::fromLatin1(typeName) == QStringLiteral("PCFX3Type");
    const bool available = enabledParam && typeParam;
    effect->setEffectAvailable(available);
    if (!available)
        return;

    const QPointer<StreamingEffects> target(effect);

    registerBinding(enabledParam, channel, effect,
                    [this, target, isDucker, channel](int32_t value)
                    {
                        if (isDucker)
                        {
                            duckerEnabled[channel] = value != 0;
                            updateDuckerState(channel);
                        }
                        if (target)
                        {
                            target->setEffectEnabled(value != 0);
                            if (isDucker 
                            &&  value == 0)
                                target->closeEditor();
                        }
                    }
                );
    registerBinding(typeParam, channel, effect,
                    [this, target, isDucker, channel](int32_t value)
                    {
                        if (isDucker)
                        {
                            duckerSelected[channel] = value == 1;
                            updateDuckerState(channel);
                        }
                        if (target)
                            target->setEffectType(value);
                    }
                );

    connect(effect, &StreamingEffects::effectEnabledChanged, this,
            [this, target, enabledParam, channel, isDucker](bool checked)
            {
                if (!target || !parameterKnown(enabledParam->id, channel))
                    return;
                if (isDucker 
                &&  checked 
                &&  duckerSlots[channel] < 0
                &&  std::count_if(duckerSlots.begin(), duckerSlots.end(), [](int slot) { return slot >= 0; }) >= 2)
                {
                    target->setEffectEnabled(target->confirmedEffectEnabled());
                    QMessageBox::warning(this, tr("Ducker"), tr("Both Ducker DSP slots are already in use."));
                    return;
                }
                urc_device* device = Device::get();
                if (!device
                ||  disconnectRequested
                ||  reader)
                {
                    target->setEffectEnabled(target->confirmedEffectEnabled());
                    return;
                }

                const int result = urc_change_parameter(device, enabledParam->id, checked ? 1 : 0, channel);
                if (result != URC_OK)
                {
                    qWarning() << "Streaming effect Enable:" << enabledParam->name
                               << "channel" << channel << urc_strerror(result);

                    target->setEffectEnabled(target->confirmedEffectEnabled());
                    return;
                }

                applyIncomingParameter(enabledParam->id, channel, checked ? 1 : 0);
            }
        );

    connect(effect, &StreamingEffects::effectTypeChanged, this,
            [this, target, typeParam, enabledName, channel, isDucker](int type)
            {
                if (!target || !parameterKnown(typeParam->id, channel))
                    return;
                if (isDucker 
                &&  type == 1 
                &&  !duckerSelected[channel]
                &&  std::count(duckerSelected.begin(), duckerSelected.end(), true) >= 2)
                {
                    target->setEffectType(target->confirmedEffectType());
                    QMessageBox::warning(this, tr("Ducker"), tr("Only two of DAW, Music and Voice can use Ducker simultaneously."));
                    return;
                }
                urc_device* device = Device::get();
                if (!device
                ||  disconnectRequested
                ||  reader)
                {
                    target->setEffectType(target->confirmedEffectType());
                    return;
                }

                const int result = urc_change_parameter(device, typeParam->id, type, channel);
                if (result != URC_OK)
                {
                    qWarning() << "Streaming effect Type:" << typeParam->name
                               << "channel" << channel << urc_strerror(result);
                    target->setEffectType(target->confirmedEffectType());
                    return;
                }

                applyIncomingParameter(typeParam->id, channel, type);

                const urc_parameter* param = urc_find_parameter("mixer", enabledName);
                if (param)
                {
                    const int queryResult = urc_query_parameter(device, param->id, channel);
                    if (queryResult != URC_OK)
                        qWarning() << "Streaming Enable readback:"
                                   << urc_strerror(queryResult);
                }
            }
        );
}

void MainWindow::configureStaticStreamingEffects()
{
    // PCFX3: channel 0 = DAW, 1 = Music, 2 = Voice.
    const QStringList pcVariants = {tr("No Effect"), tr("Ducker")};
    StreamingEffects* pcMix3[] = {ui->DAWSE3, ui->MusicSE3, ui->VoiceSE3};
    const QStringList channelNames = {tr("DAW"), tr("Music"), tr("Voice")};
    for (uint8_t ch = 0; ch < 3; ++ch)
    {
        pcMix3[ch]->setVariants(pcVariants);
        pcMix3[ch]->setChannel(ch, channelNames.at(ch));
        pcMix3[ch]->setEditRequiresEnabled(true);
        pcMix3[ch]->setEditorFactory([this, ch](int type, uint8_t, const QString& title, QWidget* parent) -> EffectEditor*
        {
            if (type != 1 
            ||  duckerSlots[ch] < 0)
                return nullptr;
            if (duckerMappingUncertain)
                return nullptr;
            return new ducker(static_cast<uint8_t>(duckerSlots[ch]), title, parent);
        });
        bindStreamingEffect(pcMix3[ch], "PCFX3Enabled", "PCFX3Type", ch);
    }

    // Final streaming-mix output: M.B.Comp.
    ui->MainSE3->setVariants({tr("No Effect"), tr("M.B.Comp")});
    ui->MainSE3->setChannel(0, tr("Main"));
    ui->MainSE3->setEditorFactory([](int type, uint8_t channel, const QString& title, QWidget* parent) -> EffectEditor*
    {
        if (type != 1)
            return nullptr;

        return new mbcompressor(channel, title, parent);
    });
    bindStreamingEffect(ui->MainSE3, "MainMix3FXEnabled", "MainMix3FXType", 0);

}

void MainWindow::alignInputColumns(QHBoxLayout* effects, QHBoxLayout* reverb, QHBoxLayout* mixer)
{
    // Keep the three existing mixer rows aligned with the new input controls.
    if (effects->count() != reverb->count() || effects->count() != mixer->count())
        return;

    reverb->setSpacing(effects->spacing());
    mixer->setSpacing(effects->spacing());
    QHBoxLayout* streaming = effects == ui->inputEffects3 ? ui->inputStreamingEffects3 : nullptr;
    if (streaming)
    {
        streaming->setContentsMargins(0, 0, 0, 0);
        streaming->setSpacing(effects->spacing());
    }
    // Leave the HPF/phase and FX REC rows empty in the REV-X column.
    // Use the input layout's preferred row heights instead of theme-specific pixels.
    if (effects->count() > 0)
    {
        QWidget* input = effects->itemAt(0)->widget();
        QLayout* rows = input ? input->layout() : nullptr;
        QWidget* container = effects == ui->inputEffects1 ? ui->REV_XType1 : ui->REV_XType3;
        if (rows && rows->count() >= 2 && container->layout())
        {
            const int top = rows->itemAt(0)->sizeHint().height()
                          + rows->itemAt(1)->sizeHint().height()
                          + 2 * rows->spacing();
            container->layout()->setContentsMargins(0, top, 0, 0);
        }
    }
    for (int i = 0; i < effects->count(); ++i)
    {
        QLayoutItem* streamingItem = streaming ? streaming->itemAt(i) : nullptr;
        QWidget* widgets[] = {effects->itemAt(i)->widget(), reverb->itemAt(i)->widget(),
                              mixer->itemAt(i)->widget(), streamingItem ? streamingItem->widget() : nullptr};
        int width = 0;
        for (QWidget* widget : widgets)
            if (widget)
                width = std::max(width, std::max(widget->sizeHint().width(), widget->minimumSizeHint().width()));

        for (QWidget* widget : widgets)
            if (widget)
                widget->setFixedWidth(width);
    }
}

void MainWindow::bindInputSwitch(QPushButton* button, const char* name, uint8_t channel)
{
    const urc_parameter* parameter = urc_find_parameter("mixer", name);
    button->setEnabled(false);
    if (!parameter)
        return;

    const QPointer<QPushButton> target(button);
    // A switch stays disabled until the device reports its actual value.
    registerBinding(parameter, channel, button,
                    [target](int32_t value)
                    {
                        if (!target)
                            return;

                        const QSignalBlocker blocker(target.data());
                        target->setChecked(value != 0);
                        target->setProperty("confirmedValue", value != 0);
                        target->setEnabled(true);
                    });

    connect(button, &QPushButton::toggled, this,
            [this, target, parameter, channel](bool checked)
            {
                if (!target)
                    return;

                urc_device* device = Device::get();
                if (device && !disconnectRequested && !reader && parameterKnown(parameter->id, channel))
                {
                    const int result = urc_change_parameter(device, parameter->id, checked ? 1 : 0, channel);
                    if (result == URC_OK)
                    {
                        applyIncomingParameter(parameter->id, channel, checked ? 1 : 0);
                        return;
                    }

                    qWarning() << "Input switch:" << parameter->name
                               << "channel" << channel << urc_strerror(result);
                }

                const QSignalBlocker blocker(target.data());
                target->setChecked(target->property("confirmedValue").toBool());
            });
}

void MainWindow::updateInputEffects(QHBoxLayout* area, int mix)
{
    if (initialization || !area || (mix != 1 && mix != 3))
        return;

    if (mix == 3)
    {
        while (QLayoutItem* item = ui->inputStreamingEffects3->takeAt(0))
        {
            delete item->widget();
            delete item;
        }
    }

    while (QLayoutItem* item = area->takeAt(0))
    {
        delete item->widget();
        delete item;
    }

    bindings.erase(std::remove_if(bindings.begin(), bindings.end(),
                                  [](const ParameterBinding& binding)
                                  {
                                      return binding.target.isNull();
                                  }),
                   bindings.end());

    const QStringList standardVariants = {tr("No Effect"), tr("Ch.Strip"), tr("Clean"), tr("Crunch"), tr("Lead"), tr("Drive"), tr("Pitch Fix")};
    const QStringList streamingVariants = {tr("No Effect"), tr("Gate"), tr("Comp")};
    const int inputCount = ui->modelComboBox->currentData().toInt();
    for (int input = 0; input < inputCount; ++input)
    {
        auto* block = new InputEffects(area->parentWidget());
        block->setObjectName(QStringLiteral("InputEffects%1_%2").arg(mix).arg(input + 1));
        block->setToolTip(tr("Input %1").arg(input + 1));
        area->addWidget(block, 0, Qt::AlignTop);

        const uint8_t channel = static_cast<uint8_t>(input);
        const QString title = tr("Input %1").arg(input + 1);

        // InputHPF is only supported on the first four inputs.
        if (input < 4)
            bindInputSwitch(block->hpfButton(), "InputHPF", channel);
        else
            block->hpfButton()->setToolTip(tr("High-pass filter is unavailable on this input"));
        bindInputSwitch(block->phaseButton(), "InputInvertPhase", channel);
        bindInputSwitch(block->fxRecButton(), "InputFXRec", channel);

        const StreamingEffects::EditorFactory standardFactory = [this](int type, uint8_t channel, const QString& title, QWidget* parent) -> EffectEditor*
        {
            StandardEffectEditor* editor = nullptr;
            switch (type)
            {
            case 1: editor = new ChannelStrip(channel, title, parent); break;
            case 2: editor = new Clean(channel, title, parent); break;
            case 3: editor = new Crunch(channel, title, parent); break;
            case 4: editor = new Lead(channel, title, parent); break;
            case 5: editor = new Drive(channel, title, parent); break;
            case 6: editor = new PitchFix(channel, title, parent); break;
            default: return nullptr;
            }
            connect(editor, &StandardEffectEditor::parameterChanged, this, &MainWindow::applyIncomingParameter);
            return editor;
        };

        // Both standard input slots are shared by Mix 1 and Mix 3.
        StreamingEffects* standardEffects[] = {block->standardEffect(), block->secondStandardEffect()};
        const char* enabledNames[] = {"InputFX1Enabled", "InputFX2Enabled"};
        const char* typeNames[] = {"InputFX1Type", "InputFX2Type"};
        for (int slot = 0; slot < 2; ++slot)
        {
            auto* effect = standardEffects[slot];
            effect->setObjectName(QStringLiteral("InputFX%1_Mix%2_%3").arg(slot + 1).arg(mix).arg(input + 1));
            const QString slotTitle = tr("%1 (FX %2)").arg(title).arg(slot + 1);
            effect->setChannel(channel, slotTitle);
            effect->setToolTip(tr("Standard effect %1 - Input %2").arg(slot + 1).arg(input + 1));
            effect->setEditorFactory(standardFactory);
            effect->setVariants(standardVariants);
            bindStreamingEffect(effect, enabledNames[slot], typeNames[slot], channel);
        }

        if (mix != 3)
            continue;

        auto* effect = new StreamingEffects(ui->inputStreamingEffects3->parentWidget());
        ui->inputStreamingEffects3->addWidget(effect, 0, Qt::AlignBottom);
        effect->setObjectName(QStringLiteral("InputSE%1_%2").arg(mix).arg(input + 1));
        effect->setChannel(channel, title);
        effect->setToolTip(tr("Streaming effect - Input %1").arg(input + 1));
        effect->setMeterSlot(1, input < kMaxInputs ? kInputGateMeters[input] : -1);
        effect->setMeterSlot(2, input < kMaxInputs ? kInputCompressorMeters[input] : -1);
        effect->setEditorFactory([](int type, uint8_t channel, const QString& title, QWidget* parent) -> EffectEditor*
        {
            switch (type)
            {
            case 1:
                return new Gate(channel, title, parent);
            case 2:
                return new Compressor(channel, title, parent);
            default:
                return nullptr;
            }
        });
        effect->setVariants(streamingVariants);
        bindStreamingEffect(effect, "InputFX3Enabled", "InputFX3Type", channel);
    }
}

void MainWindow::updateMixerInputs(QHBoxLayout* inputChannels, int mix)
{
    if (!initialization)
    {
        const int inputsCount = ui->modelComboBox->currentData().toInt();

        if (mix < 1 || mix > 3)
            return;

        auto& channels = meterChannels[mix - 1];
        channels.clear();

        // Remove olds
        while(QLayoutItem* item = inputChannels->takeAt(0))
        {
            if(QWidget* widget = item->widget())
            {
                delete widget;
            }

            delete item;
        }

        bindings.erase(
            std::remove_if(
                bindings.begin(),
                bindings.end(),
                [](const ParameterBinding& binding)
                {
                    return binding.target.isNull();
                }
                ),
            bindings.end()
        );

        // Create new
        for (size_t i = 0; i < inputsCount; i++)
        {
            QWidget* inputWidget = new QWidget();
            QVBoxLayout* inputGroup = new QVBoxLayout(inputWidget);

            MixerChannel* input = new MixerChannel(inputWidget);
            bind("InputMix", input, mix, i); // i channel (Zero based)
            input->setMono(true);
            channels.append(input);
            inputGroup->addWidget(input, 1);

            QLabel* inputLabel = new QLabel(tr("Input %1").arg(i + 1), inputWidget);
            inputLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
            inputGroup->addWidget(inputLabel, 0);

            inputGroup->setContentsMargins(0, 0, 0, 0);
            inputGroup->setSpacing(0);

            inputChannels->addWidget(inputWidget);

            if (mix == 1)
                input->setFaderDisabled(hasMix1Knob()); // Disable fader for physical mix 1 knob
        }
    }
}

void MainWindow::registerBinding(const urc_parameter *parameter, uint8_t channel, QObject *target, std::function<void(int32_t)> applyValue)
{
    if (!parameter
    ||  !target
    ||  !applyValue)
        return;

    bindings.push_back({QString::fromLatin1(parameter->unit), QString::fromLatin1(parameter->name), parameter->id, channel, QPointer<QObject>(target), std::move(applyValue)});
}

bool MainWindow::bindParameter(MixerChannel* mixerChannel, const QString& name, MixerChannel::Control control, uint8_t channel)
{
    const QByteArray encodedName = name.toUtf8();
    const urc_parameter* parameter = urc_find_parameter("mixer", encodedName.constData());
    if (!parameter)
        return false;

    bool bound = false;
    switch (control)
    {
    case MixerChannel::Control::Fader:
        bound = mixerChannel->bindFaderParameter(parameter);
        break;
    case MixerChannel::Control::Mute:
        bound = mixerChannel->bindMuteParameter(parameter);
        break;
    case MixerChannel::Control::Solo:
        bound = mixerChannel->bindSoloParameter(parameter);
        break;
    case MixerChannel::Control::Pan:
        bound = mixerChannel->bindPANParameter(parameter);
        break;
    }
    if (bound)
    {
        // Only this binding needs to know the widget type and its setter.
        // The read engine itself works with protocol addresses + callbacks.
        const QPointer<MixerChannel> guarded(mixerChannel);
        registerBinding(parameter, channel, mixerChannel,
                        [this, guarded, control, id = parameter->id, channel](int32_t value)
                        {
                            if (guarded)
                                guarded->applyParameterValue(control, value);
                            if (channel == 0 && (id == kReverbMix1Mute || id == kReverbMix3Mute))
                            {
                                reverbReturnEnabled[id == kReverbMix1Mute ? 0 : 1] = value == 1;
                                updateReverbKnobsEnabled();
                            }
                        });
    }
    return bound;
}

void MainWindow::bind(const char* paramGroupName, MixerChannel* mixerChannel, int mix, int channel)
{

    const QString prefix = QString::fromLatin1(paramGroupName) + QString::number(mix);
    const uint8_t protocolChannel = static_cast<uint8_t>(channel);

    mixerChannel->bind_channel(channel);

    const bool fader = bindParameter(mixerChannel, prefix + "Volume", MixerChannel::Control::Fader, protocolChannel);
    const bool mute = bindParameter(mixerChannel, prefix + "Mute", MixerChannel::Control::Mute, protocolChannel);
    const bool solo = bindParameter(mixerChannel, prefix + "Solo", MixerChannel::Control::Solo, protocolChannel);
    const bool pan = bindParameter(mixerChannel, prefix + "Pan", MixerChannel::Control::Pan, protocolChannel);
    mixerChannel->setSoloVisible(solo);
    mixerChannel->setPANVisible(pan);
    mixerChannel->setDisabled(!fader || !mute);
}

bool MainWindow::parameterKnown(uint16_t id, uint8_t channel) const
{
    return knownParameters.contains(parameterKey(id, channel));
}

bool MainWindow::parameterKnown(const char* name, uint8_t channel) const
{
    const urc_parameter* parameter = urc_find_parameter("mixer", name);
    return parameter && parameterKnown(parameter->id, channel);
}

void MainWindow::refreshReadAvailability()
{
    QHash<StreamingEffects*, bool> effects;
    bool duckerComplete = true;
    for (uint8_t channel = 0; channel < duckerSlots.size(); ++channel)
        duckerComplete &= parameterKnown("PCFX3Type", channel) && parameterKnown("PCFX3Enabled", channel);

    for (const ParameterBinding& binding : bindings)
    {
        if (!binding.target)
            continue;
        const bool known = parameterKnown(binding.id, binding.channel);
        if (auto* mixer = qobject_cast<MixerChannel*>(binding.target.data()))
        {
            if (binding.name.endsWith("Volume"))
                mixer->setParameterKnown(MixerChannel::Control::Fader, known);
            else if (binding.name.endsWith("Mute"))
                mixer->setParameterKnown(MixerChannel::Control::Mute, known);
            else if (binding.name.endsWith("Solo"))
                mixer->setParameterKnown(MixerChannel::Control::Solo, known);
            else if (binding.name.endsWith("Pan"))
                mixer->setParameterKnown(MixerChannel::Control::Pan, known);
        }
        else if (auto* effect = qobject_cast<StreamingEffects*>(binding.target.data()))
        {
            // Type and Enable are coupled. All three Ducker sources share slots.
            const bool available = known && (!binding.name.startsWith("PCFX3") || duckerComplete);
            effects[effect] = effects.value(effect, true) && available;
        }
        else if (auto* button = qobject_cast<QPushButton*>(binding.target.data()))
            button->setEnabled(known);
    }
    for (auto it = effects.cbegin(); it != effects.cend(); ++it)
        it.key()->setEffectAvailable(it.value());

    const bool headphonesKnown = parameterKnown("Headphones2Input");
    ui->headphones1->setEnabled(headphonesKnown);
    ui->headphones3->setEnabled(headphonesKnown);
    updateReverbKnobsEnabled();
}

void MainWindow::readInitialParameters()
{
    if (!Device::get()
    ||  reader)
        return;

    for (InputEffects* block : findChildren<InputEffects*>())
        for (QPushButton* button : {block->hpfButton(), block->phaseButton(), block->fxRecButton()})
        {
            const QSignalBlocker blocker(button);
            button->setChecked(false);
            button->setEnabled(false);
        }

    knownParameters.clear();
    pendingReverbSwitch.reset();
    reverbSwitchFollowup.reset();
    reverbReturnEnabled.fill(false);
    setReverbOutputValue(-1);
    refreshReadAvailability();
    QVector<ParameterReadRequest> requests;
    requests.reserve(bindings.size());
    for (size_t i = 0; i < bindings.size(); i++)
        requests.push_back({bindings.at(i).id, bindings.at(i).channel});

    readSucceeded = 0;
    readFailed = 0;
    disconnectRequested = false;

    if (requests.isEmpty())
    {
        ui->mixerTabs->setEnabled(true);
        statusBar()->showMessage(tr("Connected: no parameters to read"));
        return;
    }

    // Hardware MIX knob: UR22C
    if (hasMix1Knob())
        requests.push_back({352, 0});

    reader = new ParameterReader(requests, kInitialReadTimeoutMs, this);
    connect(reader, &ParameterReader::parameterRead, this, &MainWindow::onParameterRead);
    connect(reader, &QThread::finished, this, &MainWindow::onInitialReadFinished);
    connect(reader, &QThread::finished, reader, &QObject::deleteLater);

    reader->start();
}

void MainWindow::onParameterRead(int index, int result, int value)
{
    // All values arrive in the GUI thread via queued Qt signals.
    if (index < 0
    ||  disconnectRequested)
        return;

    if (hasMix1Knob()  && index == bindings.size())
    {
        if (result == URC_OK)
        {
            readSucceeded++;
            applyIncomingParameter(352, 0, value);

            qDebug() << "Initial hardware MIX:" << value;
        }
        else
        {
            readFailed++;
            qWarning() << "Unable to read hardware MIX:"
                       << urc_strerror(result);

            if (result == URC_ERR_CLOSED)
                disconnectRequested = true;
        }

        return;
    }

    if (index >= bindings.size())
        return;

    const ParameterBinding &binding = bindings.at(index);
    if (result == URC_OK)
    {
        const urc_parameter* parameter = urc_find_parameter(binding.unit.toLatin1().constData(),
                                                           binding.name.toLatin1().constData());
        if (parameter && value >= parameter->minimum && value <= parameter->maximum)
        {
            readSucceeded++;
            knownParameters.insert(parameterKey(binding.id, binding.channel));
            // Duplicate bindings are two views of the same physical address.
            for (const ParameterBinding& other : bindings)
                if (other.target && other.id == binding.id && other.channel == binding.channel)
                    other.applyValue(value);
        }
        else
        {
            readFailed++;
            qWarning() << "Invalid initial parameter value:" << binding.id << value;
        }
    }
    else
    {
        readFailed++;
        if (result == URC_ERR_CLOSED)
            disconnectRequested = true;

        qWarning().noquote() << "Unable to read"
                             << binding.unit + "/" + binding.name
                             << "channel" << static_cast<int>(binding.channel)
                             << "error" << result << urc_strerror(result);
    }

}

void MainWindow::onInitialReadFinished()
{
    // The thread has terminated: the device can now be closed safely.
    reader = nullptr;

    if (disconnectRequested)
    {
        finishDisconnect();
        return;
    }

    // PCFX3Type/Enabled do not report historical Ducker DSP slot order.
    // Disable all three channels before allowing new Ducker assignments.
    const urc_parameter* duckerEnabledParam = urc_find_parameter("mixer", "PCFX3Enabled");
    const urc_parameter* duckerTypeParam = urc_find_parameter("mixer", "PCFX3Type");
    bool duckerResetSucceeded = duckerEnabledParam != nullptr && duckerTypeParam != nullptr;
    if (urc_device* device = Device::get())
    {
        if (duckerEnabledParam)
            for (uint8_t channel = 0; channel < duckerSlots.size(); channel++)
            {
                const int result = urc_change_parameter(device, duckerEnabledParam->id, 0, channel);
                if (result == URC_OK)
                    applyIncomingParameter(duckerEnabledParam->id, channel, 0);
                else
                    duckerResetSucceeded = false;
            }

        if (duckerTypeParam)
            for (uint8_t channel = 0; channel < duckerSlots.size(); channel++)
            {
                const int result = urc_change_parameter(device, duckerTypeParam->id, 0, channel);
                if (result == URC_OK)
                    applyIncomingParameter(duckerTypeParam->id, channel, 0);
                else
                    duckerResetSucceeded = false;
            }
    }
    else
        duckerResetSucceeded = false;

    duckerMappingUncertain = !duckerResetSucceeded;
    refreshReadAvailability();

    ui->mixerTabs->setEnabled(true);
    if (readFailed > 0)
        statusBar()->showMessage(tr("Initial read incomplete: %1 of %2 parameters failed. Unread controls are disabled.")
                                 .arg(readFailed).arg(readFailed + readSucceeded));
    else
        statusBar()->showMessage(tr("Connected"));

    if (urc_device* device = Device::get())
        urc_set_callback(device, &MainWindow::midiCallback, this);

    refreshReverbType();
    controlPollTimer.start();
    startMeters();
}

void MainWindow::on_mixerTabs_currentChanged(int index)
{
    if (!initialization
    &&  index >= 0)
    {
        saveLastSelection();
    }
}

void MainWindow::updateHeadphonesMix()
{
    QCheckBox* headphones1 = ui->headphones1;
    QCheckBox* headphones3 = ui->headphones3;

    const urc_parameter* parameter = urc_find_parameter("mixer", "Headphones2Input");
    if (!parameter)
    {
        headphones1->setEnabled(false);
        headphones3->setEnabled(false);
        return;
    }

    // Keep the last confirmed device value, including Mix 2 (1).
    const auto confirmedValue = std::make_shared<int32_t>(-1);
    const auto applyValue = [headphones1, headphones3, confirmedValue](int32_t value)
    {
        *confirmedValue = value;
        const QSignalBlocker block1(headphones1);
        const QSignalBlocker block3(headphones3);
        headphones1->setChecked(value == 0);
        headphones3->setChecked(value == 3);
    };

    applyValue(-1);
    registerBinding(parameter, 0, this, applyValue);

    const auto selectMix = [this, parameter, confirmedValue, applyValue](int value, bool checked)
    {
        if (!checked)
        {
            applyValue(*confirmedValue);
            return;
        }

        urc_device* device = Device::get();
        if (!device 
        ||  disconnectRequested 
        ||  reader || !parameterKnown(parameter->id, 0))
        {
            applyValue(*confirmedValue);
            return;
        }

        const int result = urc_change_parameter(device, parameter->id, value, 0);
        if (result != URC_OK)
        {
            qWarning() << "Headphones2Input error:" << urc_strerror(result);
            applyValue(*confirmedValue);
            return;
        }

        applyValue(value);
    };

    connect(headphones1, &QCheckBox::clicked, this, [selectMix](bool checked)
    {
        selectMix(0, checked);
    });

    connect(headphones3, &QCheckBox::clicked, this, [selectMix](bool checked)
    {
        selectMix(3, checked);
    });
}

void MainWindow::midiCallback(const urc_message* message, const uint8_t* raw, size_t length, void* userData)
{
    if (!message
    ||  !userData)
        return;

    MainWindow* window = static_cast<MainWindow*>(userData);

    // Входящие изменения параметров
    if (message->type == URC_MSG_CHANGE
    ||  message->type == URC_MSG_REPLY)
    {
        const uint16_t id = message->parameter;
        const uint8_t channel = message->channel;
        const int32_t value = message->value;
        const bool reply = message->type == URC_MSG_REPLY;

        qInfo() << "MIDI parameter:"
                << "type" << message->type
                << "id" << id
                << "channel" << channel
                << "value" << value;

        QMetaObject::invokeMethod(window, [window, id, channel, value, reply]()
            {
                if (!Device::get()
                ||  window->disconnectRequested)
                    return;

                if (channel == 0 && isReverbParameter(id))
                {
                    // The REV-X reader owns Query/Reply; the callback only
                    // observes unsolicited Changes, not duplicate replies.
                    if (!reply)
                        window->onReverbChange(id, value);
                    return;
                }
                // The control poller owns route and return-mute readbacks.
                // Ignore echoes of the outstanding Change until Query confirms it.
                if (channel == 0 && isReverbSwitchParameter(id)
                    && (reply || (window->pendingReverbSwitch && window->pendingReverbSwitch->id == id)))
                    return;
                window->applyIncomingParameter(id, channel, value);
            },
            Qt::QueuedConnection
        );

        return;
    }

    if (message->type == URC_MSG_UNKNOWN)
    {
        if (raw && length > 0
        &&  length <= 64)
            qInfo().noquote()
            << "Unknown MIDI:"
            << QByteArray(
                   reinterpret_cast<const char*>(raw),
                   static_cast<qsizetype>(length)
                   ).toHex(' ');

        return;
    }

    if (message->type != URC_MSG_METER
    ||  !raw)
        return;

    MeterFrame levels{};

    for (size_t i = 0; i < levels.size(); ++i)
        if (urc_meter_decode(raw, length, i, &levels[i]) != URC_OK)
            return;

    QMetaObject::invokeMethod(
        window,
        [window, levels]()
        {
            if (!window->metersStarted)
                return;

            window->showMeterLevels(levels);
        },
        Qt::QueuedConnection
    );
}

void MainWindow::showMeterLevel(int index, const urc_meter_level& level)
{
    for (auto& channels : meterChannels)
    {
        if (index < 0 || index >= channels.size())
            continue;

        if (channels[index])
            channels[index]->setMeterLevels(level);
    }
}

void MainWindow::startMeters()
{
    if (metersStarted || !Device::get())
        return;

    if (ui->modelComboBox->currentText() != QStringLiteral("UR22C"))
        return;

    urc_device* device = Device::get();

    const int result = urc_meters_start(device);

    if (result != URC_OK)
    {
        qWarning() << "Unable to start meters:"
                   << urc_strerror(result);
        return;
    }

    metersStarted = true;
    meterKeepaliveTimer.start();
}

void MainWindow::stopMeters()
{
    meterKeepaliveTimer.stop();

    const bool wasStarted = metersStarted;
    metersStarted = false;

    urc_device* device = Device::get();

    if (device)
    {
        if (wasStarted)
        {
            const int result = urc_meters_stop(device);

            if (result != URC_OK)
                qWarning() << "Unable to stop meters:"
                           << urc_strerror(result);
        }
    }

    for (auto& channels : meterChannels)
        for (const auto& channel : channels)
            if (channel)
                channel->resetMeter();

    for (StreamingEffects* effect : findChildren<StreamingEffects*>())
        effect->resetMeter();

    MixerChannel* channels[] = {
        ui->DAW1, ui->DAW3,
        ui->Music1, ui->Music3,
        ui->Voice1, ui->Voice3,
        ui->REV_X1, ui->REV_X3,
        ui->Main1, ui->Main3
    };

    for (MixerChannel* channel : channels)
    {
        if (channel)
            channel->resetMeter();
    }
}

void MainWindow::showMeterLevels(const MeterFrame& levels)
{
    showMeterLevel(0, levels[0]);
    showMeterLevel(1, levels[1]);

    MixerChannel* channels[3][MeterGroupCount] = {
        {
            ui->DAW1,
            ui->Music1,
            ui->Voice1,
            ui->REV_X1,
            ui->Main1
        },
        {
            ui->DAW3,
            ui->Music3,
            ui->Voice3,
            ui->REV_X3,
            ui->Main3
        }
    };

    for (int mix = 0; mix < 2; mix++)
    {
        for (int group = 0; group < MeterGroupCount; group++)
        {
            MixerChannel* channel = channels[mix][group];

            if (!channel)
                continue;

            const MeterRoute& route = kMeterRouting[mix][group];

            if (route.left < 0
            ||  route.left >= URC_METER_SLOTS)
                continue;

            urc_meter_level level = levels[route.left];

            if (route.right >= 0
            &&  route.right < URC_METER_SLOTS)
            {
                const urc_meter_level& right = levels[route.right];

                level.current = std::max(level.current, right.current);

                level.peak = std::max(level.peak, right.peak);
            }

            channel->setMeterLevels(level);
        }
    }

    for (StreamingEffects* effect : findChildren<StreamingEffects*>())
    {
        const int slot = effect->effectMeterSlot();
        if (slot >= 0 
        &&  slot < URC_METER_SLOTS)
            effect->setMeterLevels(levels[slot]);
    }

    StreamingEffects* duckerEffects[] = {ui->DAWSE3, ui->MusicSE3, ui->VoiceSE3};
    for (int source = 0; source < 3; source++)
    {
        const int slot = duckerSlots[source];
        if (slot < 0
        ||  slot >= 2
        ||  !duckerSelected[source]
        ||  !duckerEnabled[source]
        ||  duckerMappingUncertain)
        {
            duckerEffects[source]->resetMeter();
            continue;
        }

        const MeterRoute& route = kDuckerMeters[slot];
        duckerEffects[source]->setStereoMeterLevels(levels[route.left], levels[route.right]);
    }

    if (ui->MainSE3->confirmedEffectType() == 1
    &&  ui->MainSE3->confirmedEffectEnabled())
        ui->MainSE3->setStereoMeterLevels(levels[kMbCompressorMeters.left], levels[kMbCompressorMeters.right]);
    else
        ui->MainSE3->resetMeter();
}

void MainWindow::applyIncomingParameter(uint16_t id, uint8_t channel, int32_t value)
{
    // Physical mix knob on device
    if (id == 352
    &&  channel == 0)
    {
        // Ignore hardware MIX for devices without Mix1Knob
        if (!hasMix1Knob())
            return;

        const int mix = std::clamp<int>(value, -63, 63);

        // 103 = 0 dB, 0 = -inf dB.
        constexpr int maxVolume = 103;

        int inputVolume = maxVolume;
        int dawVolume = maxVolume;

        if (mix < 0)
            dawVolume = std::lround(maxVolume * (mix + 63) / 63.0);
        else if (mix > 0)
            inputVolume = std::lround(maxVolume * (63 - mix) / 63.0);

        for (const ParameterBinding& binding : bindings)
        {
            if (!binding.target || binding.unit != "mixer")
                continue;

            if (binding.id == 12)
                // InputMix1Volume
                binding.applyValue(inputVolume);
            else
            if (binding.id == 21 && binding.channel == 0)
                // DAWMix1Volume.
                binding.applyValue(dawVolume);
        }

        return;
    }

    for (StreamingEffects* effect : findChildren<StreamingEffects*>())
        effect->applyIncomingParameter(id, channel, value);

    bool newlyKnown = false;
    for (const ParameterBinding& binding : bindings)
    {
        if (binding.id != id
        ||  binding.channel != channel
        ||  !binding.target)
            continue;

        const urc_parameter* parameter = urc_find_parameter(binding.unit.toLatin1().constData(),
                                                           binding.name.toLatin1().constData());
        if (!parameter || value < parameter->minimum || value > parameter->maximum)
            continue;
        if (!parameterKnown(id, channel))
        {
            knownParameters.insert(parameterKey(id, channel));
            newlyKnown = true;
        }
        binding.applyValue(value);
    }
    if (newlyKnown && !reader)
        refreshReadAvailability();
}
 
void MainWindow::pollMixerControls()
{
    if (!Device::get()
    ||  disconnectRequested
    ||  reader
    ||  controlPollReader || revxReader)
        return;

    QVector<ParameterReadRequest> requests;
    QVector<int> bindingIndices;

    for (int i = 0; i < bindings.size(); ++i)
    {
        const ParameterBinding& binding = bindings.at(i);

        if (!binding.target
        ||  binding.unit != "mixer")
            continue;

        // A switch transaction is serialized ahead of ordinary control polls.
        // Only one write is sent at a time; a follow-up is queued after readback.
        if (pendingReverbSwitch)
        {
            if (binding.id == pendingReverbSwitch->id && binding.channel == pendingReverbSwitch->channel)
            {
                requests.push_back(*pendingReverbSwitch);
                bindingIndices.push_back(i);
                break;
            }
            continue;
        }
        if (binding.name == "ReverbOutput")
        {
            if (!parameterKnown(binding.id, binding.channel))
            {
                requests.prepend({binding.id, binding.channel});
                bindingIndices.prepend(i);
            }
            continue;
        }
        if (binding.name == "InputReverbSend")
        {
            if (!parameterKnown(binding.id, binding.channel))
            {
                requests.push_back({binding.id, binding.channel});
                bindingIndices.push_back(i);
            }
            continue;
        }
        if (!binding.name.endsWith("Solo")
        &&  !binding.name.endsWith("Mute"))
            continue;

        if (binding.name.contains("Mix2"))
            continue;

        requests.push_back({binding.id, binding.channel});

        bindingIndices.push_back(i);
    }

    if (requests.isEmpty())
        return;

    auto* poller = new ParameterReader(requests, 150, this);

    controlPollReader = poller;

    connect(
        poller,
        &ParameterReader::parameterRead,
        this,
        [this, bindingIndices, requests](int index, int result, int value)
        {
            if (disconnectRequested
            ||  index < 0
            ||  index >= bindingIndices.size())
                return;

            const ParameterBinding& binding = bindings.at(bindingIndices.at(index));

            if (binding.channel == 0 && isReverbSwitchParameter(binding.id))
            {
                const auto requested = requests.at(index).writeValue;
                // An ordinary poll may already have been in flight when the
                // user clicked. Do not let its old value confirm the new write.
                if (!requested && pendingReverbSwitch && pendingReverbSwitch->id == binding.id)
                    return;
                const urc_parameter* parameter = urc_find_parameter("mixer", binding.name.toLatin1().constData());
                const bool valid = result == URC_OK && parameter
                    && value >= parameter->minimum && value <= parameter->maximum;
                if (requested)
                {
                    pendingReverbSwitch.reset();
                    if (valid && value == *requested && reverbSwitchFollowup)
                        pendingReverbSwitch = reverbSwitchFollowup;
                    reverbSwitchFollowup.reset();
                }
                if (!valid)
                {
                    // A failed ordinary poll is not proof that the old value
                    // changed; a failed write or unread route must be retried.
                    if (requested || binding.id == kReverbOutput)
                    {
                        knownParameters.remove(parameterKey(binding.id, binding.channel));
                        if (binding.id == kReverbOutput)
                            setReverbOutputValue(-1);
                        refreshReadAvailability();
                    }
                    if (result == URC_ERR_CLOSED)
                        disconnectDevice();
                    if (requested)
                        statusBar()->showMessage(tr("REV-X parameter %1 could not be confirmed.").arg(binding.id));
                    return;
                }
                if (requested && value != *requested)
                    statusBar()->showMessage(tr("REV-X parameter %1 differs from the requested value.").arg(binding.id));
            }

            if (result != URC_OK)
            {
                qWarning() << "Control poll failed:"
                           << binding.name
                           << "channel" << binding.channel
                           << "result" << result;
                return;
            }

            if (!binding.target)
                return;

            applyIncomingParameter(binding.id, binding.channel, value);
        }
    );

    connect(
        poller,
        &QThread::finished,
        this,
        [this, poller]()
        {
            if (controlPollReader == poller)
                controlPollReader.clear();

            if (disconnectRequested && !reader)
                finishDisconnect();
            else if (pendingReverbSwitch)
                pollMixerControls();
        }
    );

    connect(poller, &QThread::finished, poller, &QObject::deleteLater);

    poller->start();
}

bool MainWindow::hasMix1Knob() const
{
    return ui->modelComboBox->currentData(kMix1KnobRole).toBool();
}

void MainWindow::setReverbOutputValue(int32_t value)
{
    reverbOutputValue = value;
    updateReverbKnobsEnabled();
}

void MainWindow::bindReverbOutput()
{
    const urc_parameter* parameter = urc_find_parameter("mixer", "ReverbOutput");

    if (!parameter)
    {
        for (const auto& control : reverbControls)
            if (control)
                control->setSendState(false, false);
        return;
    }

    registerBinding(
        parameter,
        0,
        this,
        [this](int32_t value)
        {
            setReverbOutputValue(value);
        }
    );

    const auto selectOutput = [this, parameter](int output, bool checked)
    {
        const uint16_t muteId = output == kReverbOutputMix1 ? kReverbMix1Mute : kReverbMix3Mute;
        if (!Device::get() || disconnectRequested || reader || pendingReverbSwitch
            || !parameterKnown(parameter->id, 0) || !parameterKnown(muteId, 0))
        {
            updateReverbKnobsEnabled();
            return;
        }

        if (!checked)
        {
            // Silence only the wet return. Never select another MIX on OFF.
            if (reverbOutputValue == output)
                pendingReverbSwitch = ParameterReadRequest{muteId, 0, 0};
        }
        else if (reverbOutputValue == output)
        {
            pendingReverbSwitch = ParameterReadRequest{muteId, 0, 1};
        }
        else
        {
            // There is one shared REV-X route. A different MIX is selected
            // only on explicit ON, and unmuted only after route confirmation.
            pendingReverbSwitch = ParameterReadRequest{parameter->id, 0, output};
            reverbSwitchFollowup = ParameterReadRequest{muteId, 0, 1};
        }
        updateReverbKnobsEnabled();
        pollMixerControls();
    };

    connect(
        reverbControls[0].data(),
        &ReverbControl::sendToggled,
        this,
        [selectOutput](bool checked)
        {
            selectOutput(kReverbOutputMix1, checked);
        }
    );

    connect(
        reverbControls[1].data(),
        &ReverbControl::sendToggled,
        this,
        [selectOutput](bool checked)
        {
            selectOutput(kReverbOutputMix3, checked);
        }
    );
}

void MainWindow::setupReverbControls()
{
    const urc_parameter* typeParam = urc_find_parameter("mixer", "ReverbType");
    // Keep the entire REV-X control in the effects area, above streaming
    // effects on Mix3, as in dspMixFx. The controls are created only once.
    ui->otherEffects1Area->setAlignment(ui->REV_XType1, Qt::AlignTop);
    ui->standardEffects3Area->setAlignment(ui->REV_XType3, Qt::AlignTop);
    ui->inputEffects3->setContentsMargins(0, 0, 0, 0);
    ui->inputStreamingEffects3->setContentsMargins(0, 0, 0, 0);
    // The input and output streaming effects share the same grid row.
    for (StreamingEffects* effect : {ui->DAWSE3, ui->MusicSE3, ui->VoiceSE3, ui->MainSE3})
        ui->standardEffects3Area->setAlignment(effect, Qt::AlignBottom);
    QWidget* const containers[] = {ui->REV_XType1, ui->REV_XType3};
    for (size_t i = 0; i < reverbControls.size(); i++)
    {
        QWidget* container = containers[i];
        auto* column = new QVBoxLayout(container);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        auto* control = new ReverbControl(container);
        column->addWidget(control);

        reverbControls[i] = control;
        if (typeParam)
            control->setTypeRange(typeParam->minimum, typeParam->maximum);
        control->setEnabled(typeParam != nullptr);

        connect(control, &ReverbControl::typeEdited, this, [this, typeParam](int type)
        {
            writeParameter(typeParam, type);
        });
        connect(control, &ReverbControl::timeEdited, this, [this](int raw)
        {
            writeParameter(reverbParameter(revxType == ParamConvert::Delay ? kDelayTime : kReverbTime), raw);
        });
        connect(control, &ReverbControl::editToggled, this, &MainWindow::setRevXEditorOpen);
    }
}

void MainWindow::setRevXEditorOpen(bool open)
{
    const auto syncButtons = [this](bool checked)
    {
        for (const QPointer<ReverbControl>& control : reverbControls)
            if (control)
                control->setEditorOpen(checked);
    };

    if (!open)
    {
        if (revxEditor)
            revxEditor->close();
        syncButtons(false);
        return;
    }

    if (revxEditor || revxType < 0 || !Device::get() || disconnectRequested || reader || revxReader
        || !reverbControls[0] || !reverbControls[0]->detailsKnown())
    {
        syncButtons(static_cast<bool>(revxEditor));
        return;
    }

    auto* editor = new RevXEditor(revxType, this);
    revxEditor = editor;
    editor->setAttribute(Qt::WA_DeleteOnClose);
    editor->setModal(false);
    connect(editor, &StandardEffectEditor::parameterWriteRequested, this, [this, editor](uint16_t id, int32_t value)
    {
        if (revxEditor == editor)
            writeParameter(reverbParameter(id), value);
    });
    connect(editor, &QDialog::finished, this, [this, editor, syncButtons]()
    {
        if (revxEditor == editor)
        {
            revxEditor.clear();
            syncButtons(false);
        }
    });
    for (auto it = revxValues.cbegin(); it != revxValues.cend(); ++it)
        editor->applyIncomingParameter(it.key(), it.value());
    syncButtons(true);
    editor->show();
    queryReverbDetails(revxType);
}

void MainWindow::setReverbBusy(bool busy, bool blockHeader)
{
    for (const QPointer<ReverbControl>& control : reverbControls)
        if (control)
            control->setBusy(busy, blockHeader);
    if (revxEditor)
        revxEditor->setEnabled(!busy);
}

void MainWindow::invalidateReverbValue(uint16_t id)
{
    revxValues.remove(id);
    if (revxEditor)
        revxEditor->invalidateParameter(id);
    if (id == kReverbTime || id == kRoomSize || id == kDelayTime)
        for (const QPointer<ReverbControl>& control : reverbControls)
            if (control)
            {
                control->invalidateTime();
                const uint16_t timeId = revxType == ParamConvert::Delay ? kDelayTime : kReverbTime;
                if (revxValues.contains(timeId))
                    control->setTime(revxValues.value(timeId));
                if (revxType != ParamConvert::Delay && revxValues.contains(kRoomSize))
                    control->setRoomSize(revxValues.value(kRoomSize));
            }
}

void MainWindow::applyReverbValue(uint16_t id, int32_t value)
{
    if (id == kReverbType)
    {
        revxType = value;
        const urc_parameter* time = reverbParameter(value == ParamConvert::Delay ? kDelayTime : kReverbTime);
        for (const QPointer<ReverbControl>& control : reverbControls)
            if (control)
            {
                control->setType(value);
                if (time)
                    control->setTimeRange(time->minimum, time->maximum);
            }
        return;
    }

    revxValues.insert(id, value);
    if (revxEditor)
        revxEditor->applyIncomingParameter(id, value);
    // Only TIME and ROOM SIZE affect the main REV-X controls. Other
    // parameters need not redraw them.
    const uint16_t timeId = revxType == ParamConvert::Delay ? kDelayTime : kReverbTime;
    for (const QPointer<ReverbControl>& control : reverbControls)
        if (control)
        {
            if (id == timeId)
                control->setTime(value);
            else if (id == kRoomSize && revxType != ParamConvert::Delay)
                control->setRoomSize(value);
        }
}

bool MainWindow::writeParameter(const urc_parameter* parameter, int32_t value, uint8_t channel)
{
    if (!parameter || !Device::get() || disconnectRequested || reader || revxReader || channel != 0
        || revxType < 0 || !isReverbParameter(parameter->id))
        return false;

    const uint16_t id = parameter->id;
    if (value < parameter->minimum || value > parameter->maximum
        || (id != kReverbType && !revxValues.contains(id))
        || (id != kReverbType && ((revxType == ParamConvert::Delay) != (id >= kDelayStereo))))
        return false;

    if (id == kReverbType)
    {
        setRevXEditorOpen(false);
        revxValues.clear();
        for (const QPointer<ReverbControl>& control : reverbControls)
            if (control)
            {
                control->setType(revxType);
                control->invalidateTime();
            }
    }
    else
    {
        // Keep the last confirmed value displayed until the readback arrives.
        applyReverbValue(id, revxValues.value(id));
    }

    QVector<ParameterReadRequest> requests{{id, channel, value}};
    // Both reverb controls may change together on the device.
    if (id == kReverbTime)
        requests.push_back({kRoomSize, 0});
    else if (id == kRoomSize)
        requests.push_back({kReverbTime, 0});
    startReverbRead(requests, id == kReverbType);
    return true;
}

void MainWindow::refreshReverbType()
{
    if (!Device::get() || disconnectRequested || reader)
        return;
    setRevXEditorOpen(false);
    revxValues.clear();
    revxPendingReads.clear();
    for (const QPointer<ReverbControl>& control : reverbControls)
        if (control)
            control->invalidateTime();
    setReverbBusy(true);
    if (revxReader)
    {
        // An external change invalidates every result still queued for the
        // previous preset. Finish that transaction before issuing new reads.
        revxRefreshRequested = true;
        revxReader->requestInterruption();
        return;
    }
    startReverbRead({{kReverbType, 0}}, true);
}

void MainWindow::onReverbChange(uint16_t id, int32_t value)
{
    if (revxWrite && revxWrite->id == id && revxWrite->writeValue == value)
        return; // A possible echo of our own Change; Query still confirms it.

    if (id == kReverbType)
    {
        refreshReverbType();
        return;
    }

    if (revxType < 0 || revxRefreshRequested || !isReverbParameter(id)
        || ((revxType == ParamConvert::Delay) != (id >= kDelayStereo)))
        return;

    // Confirm only the affected parameters. Coalesce changes that arrive
    // while another read/write transaction is running.
    revxPendingReads.insert(id);
    if (id == kReverbTime || id == kRoomSize)
    {
        revxPendingReads.insert(kReverbTime);
        revxPendingReads.insert(kRoomSize);
    }
    readPendingReverbChanges();
}

bool MainWindow::readPendingReverbChanges()
{
    if (revxReader || reader || revxRefreshRequested || revxType < 0
        || disconnectRequested || !Device::get() || revxPendingReads.isEmpty())
        return false;

    QVector<ParameterReadRequest> requests;
    for (uint16_t id : revxPendingReads)
        if ((revxType == ParamConvert::Delay) == (id >= kDelayStereo))
            requests.push_back({id, 0});
    revxPendingReads.clear();
    if (requests.isEmpty())
        return false;

    std::sort(requests.begin(), requests.end(), [](const ParameterReadRequest& a, const ParameterReadRequest& b)
    {
        return a.id < b.id;
    });
    startReverbRead(requests, false, false);
    return true;
}

void MainWindow::queryReverbDetails(int type)
{
    if (type < 0 || type != revxType || revxReader || disconnectRequested || !Device::get())
        return;
    QVector<ParameterReadRequest> requests;
    const char* unit = type == ParamConvert::Delay ? "delay" : "room";
    static const char* const reverbNames[] = {"ReverbTime", "RoomSize", "InitialDelay", "Decay", "Diffusion",
                                              "HPF", "LPF", "HiRatio", "LowRatio", "LowFreq"};
    static const char* const delayNames[] = {"DelayTime", "Stereo", "HighRatio", "Feedback"};
    const auto append = [&requests, unit](const char* name)
    {
        if (const urc_parameter* parameter = urc_find_parameter(unit, name))
            requests.push_back({parameter->id, 0});
    };
    if (type == ParamConvert::Delay)
        for (const char* name : delayNames)
            append(name);
    else
        for (const char* name : reverbNames)
            append(name);
    // A full detail read supersedes changes queued before it starts.
    revxPendingReads.clear();
    startReverbRead(requests);
}

void MainWindow::startReverbRead(const QVector<ParameterReadRequest>& requests, bool readsType, bool blockHeader)
{
    if (revxReader || !Device::get() || disconnectRequested)
        return;
    if (requests.isEmpty())
    {
        setReverbBusy(false);
        return;
    }
    // Ordinary parameter writes must not flash the permanent type/edit row.
    // Type switches and initial detail reads still lock the header;
    // targeted external readbacks keep it stable as well.
    setReverbBusy(true, readsType || (blockHeader && !requests.first().writeValue.has_value()));
    revxWrite.reset();
    if (requests.first().writeValue)
        revxWrite = requests.first();

    auto* worker = new ParameterReader(requests, kInitialReadTimeoutMs, this, kReverbTimeoutRetries);
    revxReader = worker;
    connect(worker, &ParameterReader::parameterRead, this, [this, requests](int index, int result, int value)
    {
        if (disconnectRequested || revxRefreshRequested || index < 0 || index >= requests.size())
            return;
        const auto& request = requests.at(index);
        const urc_parameter* parameter = reverbParameter(request.id);
        if (result == URC_ERR_CLOSED)
        {
            disconnectDevice();
            return;
        }
        // A newer external Change has queued another Query for this ID.
        // Do not publish a potentially stale value from the older request.
        if (revxPendingReads.contains(request.id))
            return;
        if (result != URC_OK || !parameter || value < parameter->minimum || value > parameter->maximum)
        {
            if (request.id == kReverbType)
            {
                revxType = -1;
                revxValues.clear();
                revxPendingReads.clear();
                for (const QPointer<ReverbControl>& control : reverbControls)
                    if (control)
                        control->reset();
            }
            else
                invalidateReverbValue(request.id);
            statusBar()->showMessage(tr("REV-X parameter %1 could not be confirmed.").arg(request.id));
            return;
        }
        if (request.writeValue && value != *request.writeValue)
            statusBar()->showMessage(tr("REV-X parameter %1 differs from the requested value.").arg(request.id));
        applyReverbValue(request.id, value);
    });
    connect(worker, &QThread::finished, this, [this, readsType]()
    {
        revxReader.clear();
        revxWrite.reset();
        if (disconnectRequested)
        {
            finishDisconnect();
            return;
        }
        if (revxRefreshRequested)
        {
            revxRefreshRequested = false;
            refreshReverbType();
        }
        else if (readsType && revxType >= 0)
            queryReverbDetails(revxType);
        else if (!readPendingReverbChanges())
            setReverbBusy(false);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void MainWindow::setInputReverbSendValue(int input, int32_t value)
{
    for (auto& knobs : reverbKnobs)
    {
        if (input < 0
        ||  input >= knobs.size())
            continue;

        AudioKnob* knob = knobs[input];

        if (!knob)
            continue;

        const QSignalBlocker blocker(knob);
        knob->setValue(value);
    }
}

void MainWindow::updateReverbKnobsEnabled()
{
    const bool connected = Device::get() && !disconnectRequested && !reader;
    const bool outputKnown = connected && parameterKnown("ReverbOutput");
    const bool busy = pendingReverbSwitch.has_value();
    const bool muteKnown1 = parameterKnown(kReverbMix1Mute, 0);
    const bool muteKnown3 = parameterKnown(kReverbMix3Mute, 0);
    const bool active1 = outputKnown && muteKnown1 && reverbOutputValue == kReverbOutputMix1 && reverbReturnEnabled[0];
    const bool active3 = outputKnown && muteKnown3 && reverbOutputValue == kReverbOutputMix3 && reverbReturnEnabled[1];
    if (reverbControls[0])
        reverbControls[0]->setSendState(active1, outputKnown && muteKnown1 && !busy);
    if (reverbControls[1])
        reverbControls[1]->setSendState(active3, outputKnown && muteKnown3 && !busy);
    // The existing return Mute controls share the same parameters.
    ui->REV_X1->setParameterKnown(MixerChannel::Control::Mute, connected && muteKnown1 && !busy);
    ui->REV_X3->setParameterKnown(MixerChannel::Control::Mute, connected && muteKnown3 && !busy);
    for (size_t mix = 0; mix < 3; ++mix)
        for (int input = 0; input < reverbKnobs[mix].size(); ++input)
            if (auto* knob = reverbKnobs[mix][input].data())
                knob->setEnabled(!busy && parameterKnown("InputReverbSend", input)
                                 && (mix == 0 ? active1 : mix == 2 && active3));
}
