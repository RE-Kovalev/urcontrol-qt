#include "crunch.h"
#include "ui_crunch.h"

Crunch::Crunch(uint8_t channel, const QString& channelName, QWidget* parent)
    : StandardEffectEditor("crunch", channel, parent)
    , ui(new Ui::Crunch)
{
    ui->setupUi(this);
    setWindowTitle(tr("Crunch - %1").arg(channelName));

    bindChoice(ui->AmpType, "AmpType");
    bindDial(ui->Gain, ui->GainValue, "Gain", ampValue);
    bindDial(ui->Treble, ui->TrebleValue, "Trebble", ampValue);
    bindDial(ui->Middle, ui->MiddleValue, "Middle", ampValue);
    bindDial(ui->Bass, ui->BassValue, "Bass", ampValue);
    bindDial(ui->Presence, ui->PresenceValue, "Presence", ampValue);
    bindToggle(ui->GateEnabled, "GateEnabled");
    bindDial(ui->GateLevel, ui->GateLevelValue, "GateLevel", ampValue);
    bindChoice(ui->SpeakerType, "SpeakerType");
    bindChoice(ui->MicPosition, "MicPosition");
    bindDial(ui->Output, ui->OutputValue, "Output");

    requestInitialValues();
}

Crunch::~Crunch()
{
    delete ui;
}
