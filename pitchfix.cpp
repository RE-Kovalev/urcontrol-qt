#include "pitchfix.h"
#include "ui_pitchfix.h"

PitchFix::PitchFix(uint8_t channel, const QString& channelName, QWidget* parent)
    : StandardEffectEditor("pitchfix", channel, parent)
    , ui(new Ui::PitchFix)
{
    ui->setupUi(this);
    setWindowTitle(tr("Pitch Fix - %1").arg(channelName));

    bindToggle(ui->NoteC, "NoteC");
    bindToggle(ui->NoteCsharp, "NoteCsharp");
    bindToggle(ui->NoteD, "NoteD");
    bindToggle(ui->NoteDsharp, "NoteDsharp");
    bindToggle(ui->NoteE, "NoteE");
    bindToggle(ui->NoteF, "NoteF");
    bindToggle(ui->NoteFsharp, "NoteFsharp");
    bindToggle(ui->NoteG, "NoteG");
    bindToggle(ui->NoteGsharp, "NoteGsharp");
    bindToggle(ui->NoteA, "NoteA");
    bindToggle(ui->NoteAsharp, "NoteAsharp");
    bindToggle(ui->NoteB, "NoteB");
    bindDial(ui->Pitch, ui->PitchValue, "Pitch", pitchValue);
    bindDial(ui->Formant, ui->FormantValue, "Formant", formantValue);
    bindToggle(ui->Correction, "Correction");
    bindToggle(ui->MidiControl, "MidiControl");
    bindToggle(ui->MidiRealTimeControl, "MidiRealTimeControl");
    bindChoice(ui->Key, "Key");
    bindChoice(ui->Scale, "Scale");
    bindDial(ui->NoteLowLimit, ui->NoteLowLimitValue, "NoteLowLimit", noteValue);
    bindDial(ui->NoteHighLimit, ui->NoteHighLimitValue, "NoteHighLimit", noteValue);
    bindDial(ui->Mix, ui->MixValue, "Mix", integerValue);
    bindDial(ui->Speed, ui->SpeedValue, "Speed", integerValue);
    bindDial(ui->Tolerance, ui->ToleranceValue, "Tolerance", integerValue);

    QWidget* const correctionControls[] = {
        ui->MidiControl, ui->MidiRealTimeControl, ui->Key, ui->Scale,
        ui->NoteLowLimit, ui->NoteHighLimit, ui->Mix, ui->Speed, ui->Tolerance,
        ui->NoteC, ui->NoteCsharp, ui->NoteD, ui->NoteDsharp, ui->NoteE, ui->NoteF,
        ui->NoteFsharp, ui->NoteG, ui->NoteGsharp, ui->NoteA, ui->NoteAsharp, ui->NoteB
    };

    for (QWidget* control : correctionControls)
        requireValue(control, "Correction", 1);

    requireValue(ui->NoteC, "MidiControl", 0);
    requireValue(ui->NoteC, "MidiRealTimeControl", 0);
    requireValue(ui->NoteCsharp, "MidiControl", 0);
    requireValue(ui->NoteCsharp, "MidiRealTimeControl", 0);
    requireValue(ui->NoteD, "MidiControl", 0);
    requireValue(ui->NoteD, "MidiRealTimeControl", 0);
    requireValue(ui->NoteDsharp, "MidiControl", 0);
    requireValue(ui->NoteDsharp, "MidiRealTimeControl", 0);
    requireValue(ui->NoteE, "MidiControl", 0);
    requireValue(ui->NoteE, "MidiRealTimeControl", 0);
    requireValue(ui->NoteF, "MidiControl", 0);
    requireValue(ui->NoteF, "MidiRealTimeControl", 0);
    requireValue(ui->NoteFsharp, "MidiControl", 0);
    requireValue(ui->NoteFsharp, "MidiRealTimeControl", 0);
    requireValue(ui->NoteG, "MidiControl", 0);
    requireValue(ui->NoteG, "MidiRealTimeControl", 0);
    requireValue(ui->NoteGsharp, "MidiControl", 0);
    requireValue(ui->NoteGsharp, "MidiRealTimeControl", 0);
    requireValue(ui->NoteA, "MidiControl", 0);
    requireValue(ui->NoteA, "MidiRealTimeControl", 0);
    requireValue(ui->NoteAsharp, "MidiControl", 0);
    requireValue(ui->NoteAsharp, "MidiRealTimeControl", 0);
    requireValue(ui->NoteB, "MidiControl", 0);
    requireValue(ui->NoteB, "MidiRealTimeControl", 0);

    requestInitialValues();
}

PitchFix::~PitchFix()
{
    delete ui;
}
