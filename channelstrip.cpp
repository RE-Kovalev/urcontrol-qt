#include "channelstrip.h"
#include "ui_channelstrip.h"

ChannelStrip::ChannelStrip(uint8_t channel, const QString& channelName, QWidget* parent)
    : StandardEffectEditor("chstrip", channel, parent)
    , ui(new Ui::ChannelStrip)
{
    ui->setupUi(this);
    setWindowTitle(tr("Channel Strip - %1").arg(channelName));

    bindDial(ui->Morphing, ui->MorphingValue, "Morphing", driveValue);
    bindDial(ui->OutputLevel, ui->OutputLevelValue, "OutputLevel", gainValue);
    bindToggle(ui->CompEnabled, "CompEnabled", true);
    bindChoice(ui->CompKnee, "CompKnee");
    bindDial(ui->CompAttack, ui->CompAttackValue, "CompAttack");
    bindDial(ui->CompRelease, ui->CompReleaseValue, "CompRelease");
    bindDial(ui->CompRatio, ui->CompRatioValue, "CompRatio");
    bindDial(ui->CompDrive, ui->CompDriveValue, "CompDrive", driveValue);
    bindToggle(ui->CompSideChEnabled, "CompSideChEnabled");
    bindDial(ui->CompSideChQ, ui->CompSideChQValue, "CompSideChQ");
    bindDial(ui->CompSideChFreq, ui->CompSideChFreqValue, "CompSideChFreq");
    bindDial(ui->CompSideChGain, ui->CompSideChGainValue, "CompSideChGain", gainValue);
    bindToggle(ui->EQEnabled, "EQEnabled", true);
    bindToggle(ui->EQLowEnabled, "EQLowEnabled");
    bindToggle(ui->EQMidEnabled, "EQMidEnabled");
    bindToggle(ui->EQHighEnabled, "EQHighEnabled");
    bindDial(ui->EQLowFreq, ui->EQLowFreqValue, "EQLowFreq");
    bindDial(ui->EQMidFreq, ui->EQMidFreqValue, "EQMidFreq");
    bindDial(ui->EQHighFreq, ui->EQHighFreqValue, "EQHighFreq");
    bindDial(ui->EQLowGain, ui->EQLowGainValue, "EQLowGain", gainValue);
    bindDial(ui->EQMidGain, ui->EQMidGainValue, "EQMidGain", gainValue);
    bindDial(ui->EQHighGain, ui->EQHighGainValue, "EQHighGain", gainValue);
    bindDial(ui->EQMidQ, ui->EQMidQValue, "EQMidQ");

    requestInitialValues();
}

ChannelStrip::~ChannelStrip()
{
    delete ui;
}
