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
constexpr int kPortProbeTimeoutMs = 500;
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
    connect(&controlPollTimer, &QTimer::timeout, this, &MainWindow::pollSoloMute);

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

    bindReverbOutput();
    setupReverbControls();
    updateHeadphonesMix();

    configureStaticStreamingEffects();

    ui->DAW1->setFaderDisabled(hasMix1Knob()); // Disable fader for mix1

    hideRetainSizeW(ui->REV_XSE3); // Disable Streaming effets for REV-X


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

    if (reader)
        reader->requestInterruption();

    if (controlPollReader)
        controlPollReader->requestInterruption();

    if (reader
    || controlPollReader)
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

    if (reader || controlPollReader)
        return;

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
            [this, parameter, i](int value)
            {
                urc_device* device = Device::get();

                if (!device
                ||  disconnectRequested
                ||  reader)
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
        anyActive |= duckerSelected[i] && duckerEnabled[i];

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
                if (!target)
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
                if (!target)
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

    // REV-X is not a Streaming Effect. It is hidden by the existing constructor.
    ui->REV_XSE3->setVariants({tr("No Effect")});
    ui->REV_XSE3->setEffectAvailable(false);
}

void MainWindow::alignInputColumns(QHBoxLayout* effects, QHBoxLayout* reverb, QHBoxLayout* mixer)
{
    // Keep the three existing mixer rows aligned with the new input controls.
    if (effects->count() != reverb->count() || effects->count() != mixer->count())
        return;

    reverb->setSpacing(effects->spacing());
    mixer->setSpacing(effects->spacing());
    for (int i = 0; i < effects->count(); ++i)
    {
        QWidget* widgets[] = {effects->itemAt(i)->widget(), reverb->itemAt(i)->widget(), mixer->itemAt(i)->widget()};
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
                if (device && !disconnectRequested && !reader)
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
        block->setStreamingVisible(mix == 3);
        area->addWidget(block);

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

        auto* effect = block->streamingEffect();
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
                        [guarded, control](int32_t value)
                        {
                            if (guarded)
                                guarded->applyParameterValue(control, value);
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
        readSucceeded++;
        if (binding.target)
            binding.applyValue(value);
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

    // Connecting must never change the hardware. If the initial read is
    // incomplete, some controls show unread defaults: moving one would
    // overwrite the real value, so keep the mixer locked until reconnect.
    if (readFailed > 0)
    {
        statusBar()->showMessage(tr("Initial read incomplete: %1 of %2 parameters failed")
                                     .arg(readFailed).arg(readFailed + readSucceeded));
        QMessageBox::warning(this, tr("Initial read incomplete"),
                             tr("%1 parameters could not be read from the device.\n\n"
                                "The mixer stays locked so that controls showing unread values "
                                "cannot overwrite your settings. Disconnect and connect again to retry.")
                                 .arg(readFailed));
        return;
    }

    // PCFX3Type/Enabled do not report which source got which Ducker DSP slot.
    // Resetting them here would discard the user's settings, so instead keep
    // the Ducker editors blocked while any Ducker is active; the mapping
    // becomes certain again once all Duckers have been switched off.
    bool duckerActive = false;
    for (size_t source = 0; source < duckerSlots.size(); source++)
        duckerActive |= duckerSelected[source] && duckerEnabled[source];
    duckerMappingUncertain = duckerActive;

    ui->mixerTabs->setEnabled(true);
    statusBar()->showMessage(duckerActive
                                 ? tr("Connected. Ducker editing is unavailable until all Duckers are switched off once.")
                                 : tr("Connected"));

    controlPollTimer.start();
    pollSoloMute();

    if (urc_device* device = Device::get())
        urc_set_callback(device, &MainWindow::midiCallback, this);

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
        ||  reader)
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

        qInfo() << "MIDI parameter:"
                << "type" << message->type
                << "id" << id
                << "channel" << channel
                << "value" << value;

        QMetaObject::invokeMethod(window, [window, id, channel, value]()
            {
                if (!Device::get()
                ||  window->disconnectRequested)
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

    if (revxEditor && channel == 0)
        revxEditor->applyIncomingParameter(id, value);

    for (const ParameterBinding& binding : bindings)
    {
        if (binding.id != id
        ||  binding.channel != channel
        ||  !binding.target)
            continue;

        binding.applyValue(value);
    }
}
 
void MainWindow::pollSoloMute()
{
    if (!Device::get()
    ||  disconnectRequested
    ||  reader
    ||  controlPollReader)
        return;

    QVector<ParameterReadRequest> requests;
    QVector<int> bindingIndices;

    for (int i = 0; i < bindings.size(); ++i)
    {
        const ParameterBinding& binding = bindings.at(i);

        if (!binding.target
        ||  binding.unit != "mixer")
            continue;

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
        [this, bindingIndices](int index, int result, int value)
        {
            if (disconnectRequested
            ||  index < 0
            ||  index >= bindingIndices.size())
                return;

            const ParameterBinding& binding = bindings.at(bindingIndices.at(index));

            if (result != URC_OK)
            {
                qWarning() << "Solo/Mute poll failed:"
                           << binding.name
                           << "channel" << binding.channel
                           << "result" << result;
                return;
            }

            if (!binding.target)
                return;

            binding.applyValue(value);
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

    const QSignalBlocker block1(ui->REV_X1Send);
    const QSignalBlocker block3(ui->REV_X3Send);

    ui->REV_X1Send->setChecked(value == 0);
    ui->REV_X3Send->setChecked(value == 4);

    updateReverbKnobsEnabled();
}

void MainWindow::bindReverbOutput()
{
    const urc_parameter* parameter = urc_find_parameter("mixer", "ReverbOutput");

    if (!parameter)
    {
        ui->REV_X1Send->setEnabled(false);
        ui->REV_X3Send->setEnabled(false);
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

    const auto selectOutput =
        [this, parameter](int output, bool checked)
    {
        if (!checked)
        {
            setReverbOutputValue(reverbOutputValue);
            return;
        }

        urc_device* device = Device::get();

        if (!device
        ||  disconnectRequested
        ||  reader)
        {
            setReverbOutputValue(reverbOutputValue);
            return;
        }

        const int result = urc_change_parameter(device, parameter->id, output, 0);

        if (result != URC_OK)
        {
            qWarning() << "ReverbOutput error:"
                       << urc_strerror(result);

            setReverbOutputValue(reverbOutputValue);
            return;
        }

        setReverbOutputValue(output);
    };

    connect(
        ui->REV_X1Send,
        &QCheckBox::clicked,
        this,
        [selectOutput](bool checked)
        {
            selectOutput(0, checked);
        }
    );

    connect(
        ui->REV_X3Send,
        &QCheckBox::clicked,
        this,
        [selectOutput](bool checked)
        {
            selectOutput(4, checked);
        }
    );
}

void MainWindow::setupReverbControls()
{
    const urc_parameter* typeParam = urc_find_parameter("mixer", "ReverbType");
    const urc_parameter* timeParam = urc_find_parameter("mixer", "ReverbTime");
    // Hall, Room and Plate share one RoomSize parameter (same ID).
    const urc_parameter* roomSizeParam = urc_find_parameter("room", "RoomSize");

    // Put the controls in the REV-X column, above the "REV-X Send" switch.
    const std::pair<QHBoxLayout*, QCheckBox*> anchors[] = {
        {ui->otherRev1, ui->REV_X1Send},
        {ui->otherRev3, ui->REV_X3Send},
    };
    for (size_t i = 0; i < reverbControls.size(); i++)
    {
        auto [row, sendSwitch] = anchors[i];
        const int index = row->indexOf(sendSwitch);
        row->removeWidget(sendSwitch);

        auto* column = new QVBoxLayout();
        auto* control = new ReverbControl();
        column->addWidget(control);
        column->addWidget(sendSwitch);
        row->insertLayout(index, column);

        reverbControls[i] = control;
        if (typeParam)
            control->setTypeRange(typeParam->minimum, typeParam->maximum);
        if (timeParam)
            control->setTimeRange(timeParam->minimum, timeParam->maximum);
        control->setEnabled(typeParam && timeParam && roomSizeParam);

        connect(control, &ReverbControl::typeEdited, this, [this, typeParam](int type)
        {
            if (!writeParameter(typeParam, type))
                return;
            // The device now loads the type's preset into the shared
            // TIME/size/filter parameters: read them back.
            queryReverbDetails(type);
        });
        connect(control, &ReverbControl::timeEdited, this, [this, timeParam](int raw)
        {
            writeParameter(timeParam, raw);
        });
        connect(control, &ReverbControl::editToggled, this, &MainWindow::setRevXEditorOpen);
    }

    if (!typeParam || !timeParam || !roomSizeParam)
        return;

    const auto forEachControl = [this](auto apply)
    {
        for (const QPointer<ReverbControl>& control : reverbControls)
            if (control)
                apply(control.data());
    };
    registerBinding(typeParam, 0, this, [this, forEachControl](int32_t value)
    {
        if (revxEditor && revxEditor->reverbType() != value)
            revxEditor->close();
        forEachControl([value](ReverbControl* control) { control->setType(value); });
    });
    registerBinding(timeParam, 0, this, [forEachControl](int32_t value)
    {
        forEachControl([value](ReverbControl* control) { control->setTime(value); });
    });
    registerBinding(roomSizeParam, 0, this, [forEachControl](int32_t value)
    {
        forEachControl([value](ReverbControl* control) { control->setRoomSize(value); });
    });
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

    const int type = reverbControls[0] ? reverbControls[0]->type() : -1;
    if (revxEditor || type < 0 || !Device::get() || disconnectRequested || reader)
    {
        syncButtons(static_cast<bool>(revxEditor));
        return;
    }

    auto* editor = new RevXEditor(type, this);
    revxEditor = editor;
    editor->setAttribute(Qt::WA_DeleteOnClose);
    editor->setModal(false);
    // Keep the strip's TIME knob in step with edits made in the editor.
    connect(editor, &StandardEffectEditor::parameterChanged, this, &MainWindow::applyIncomingParameter);
    connect(editor, &QDialog::finished, this, [syncButtons]() { syncButtons(false); });
    syncButtons(true);
    editor->show();
}

bool MainWindow::writeParameter(const urc_parameter* parameter, int32_t value, uint8_t channel)
{
    urc_device* device = Device::get();
    if (!parameter || !device || disconnectRequested || reader)
        return false;

    // The device clamps out-of-range values silently; never rely on that.
    if (value < parameter->minimum || value > parameter->maximum)
    {
        qWarning() << "Refusing out-of-range write:" << parameter->name << value;
        urc_query_parameter(device, parameter->id, channel);
        return false;
    }

    const int result = urc_change_parameter(device, parameter->id, value, channel);
    if (result != URC_OK)
    {
        qWarning() << "Write failed:" << parameter->name << urc_strerror(result);
        // Restore the display from the device.
        urc_query_parameter(device, parameter->id, channel);
        return false;
    }

    // Changes are not acknowledged: update every view of this value locally.
    applyIncomingParameter(parameter->id, channel, value);
    return true;
}

void MainWindow::queryReverbDetails(int type)
{
    urc_device* device = Device::get();
    if (!device)
        return;

    const char* unit = type == ParamConvert::Delay ? "delay" : "room";
    static const char* const reverbNames[] = {"ReverbTime", "InitialDelay", "Decay", "RoomSize", "Diffusion",
                                              "HPF", "LPF", "HiRatio", "LowRatio", "LowFreq"};
    static const char* const delayNames[] = {"Stereo", "DelayTime", "HighRatio", "Feedback"};

    const auto query = [device, unit](const char* name)
    {
        if (const urc_parameter* parameter = urc_find_parameter(unit, name))
            urc_query_parameter(device, parameter->id, 0);
    };
    if (type == ParamConvert::Delay)
        for (const char* name : delayNames)
            query(name);
    else
        for (const char* name : reverbNames)
            query(name);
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
    const bool mix1Enabled = reverbOutputValue == 0;
    const bool mix3Enabled = reverbOutputValue == 4;

    for (const auto& knob : reverbKnobs[0])
        if (knob)
            knob->setEnabled(mix1Enabled);

    for (const auto& knob : reverbKnobs[1])
        if (knob)
            knob->setEnabled(mix3Enabled);

    for (const auto& knob : reverbKnobs[2])
        if (knob)
            knob->setEnabled(mix3Enabled);
}

void MainWindow::hideRetainSizeW(QWidget* widget)
{
    QSizePolicy policy = widget->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    widget->setSizePolicy(policy);
    widget->setVisible(false);
}
