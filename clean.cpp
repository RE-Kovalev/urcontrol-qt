#include "clean.h"
#include "ui_clean.h"

Clean::Clean(uint8_t channel, const QString& channelName, QWidget* parent)
    : StandardEffectEditor("clean", channel, parent)
    , ui(new Ui::Clean)
{
    ui->setupUi(this);
    setWindowTitle(tr("Clean - %1").arg(channelName));

    bindDial(ui->Volume, ui->VolumeValue, "Volume", ampValue);
    bindDial(ui->Distortion, ui->DistortionValue, "Distortion", ampValue);
    bindDial(ui->Blend, ui->BlendValue, "Blend", ampValue);
    bindDial(ui->Treble, ui->TrebleValue, "Treble", ampValue);
    bindDial(ui->Middle, ui->MiddleValue, "Middle", ampValue);
    bindDial(ui->Bass, ui->BassValue, "Bass", ampValue);
    bindDial(ui->Presence, ui->PresenceValue, "Presence", ampValue);
    bindToggle(ui->GateEnabled, "GateEnabled");
    bindDial(ui->GateLevel, ui->GateLevelValue, "GateLevel", ampValue);
    bindChoice(ui->SpeakerType, "SpeakerType");
    bindChoice(ui->MicPosition, "MicPosition");
    bindDial(ui->Output, ui->OutputValue, "Output");
    bindChoice(ui->Modulation, "Modulation");
    bindDial(ui->VibrationSpeed, ui->VibrationSpeedValue, "VibrationSpeed", ampValue);
    bindDial(ui->VibrationDepth, ui->VibrationDepthValue, "VibrationDepth", ampValue);

    requireValue(ui->VibrationSpeed, "Modulation", 2);
    requireValue(ui->VibrationDepth, "Modulation", 2);

    requestInitialValues();
}

Clean::~Clean()
{
    delete ui;
}
