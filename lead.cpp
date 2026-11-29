#include "lead.h"
#include "ui_lead.h"

Lead::Lead(uint8_t channel, const QString& channelName, QWidget* parent)
    : StandardEffectEditor("lead", channel, parent)
    , ui(new Ui::Lead)
{
    ui->setupUi(this);
    setWindowTitle(tr("Lead - %1").arg(channelName));

    bindChoice(ui->AmpType, "AmpType");
    bindDial(ui->Gain, ui->GainValue, "Gain", ampValue);
    bindDial(ui->Master, ui->MasterValue, "Master", ampValue);
    bindDial(ui->Treble, ui->TrebleValue, "Treble", ampValue);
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

Lead::~Lead()
{
    delete ui;
}
