#include "inputeffects.h"
#include "ui_inputeffects.h"

InputEffects::InputEffects(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::InputEffects)
{
    ui->setupUi(this);
}

InputEffects::~InputEffects()
{
    delete ui;
}

QPushButton* InputEffects::hpfButton() const
{
    return ui->hpf;
}

QPushButton* InputEffects::phaseButton() const
{
    return ui->phase;
}

QPushButton* InputEffects::fxRecButton() const
{
    return ui->fxRec;
}

StreamingEffects* InputEffects::standardEffect() const
{
    return ui->standardEffect;
}

StreamingEffects* InputEffects::secondStandardEffect() const
{
    return ui->secondStandardEffect;
}

StreamingEffects* InputEffects::streamingEffect() const
{
    return ui->streamingEffect;
}

void InputEffects::setStreamingVisible(bool visible)
{
    ui->streamingEffect->setVisible(visible);
}
