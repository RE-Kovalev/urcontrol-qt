#ifndef INPUTEFFECTS_H
#define INPUTEFFECTS_H

#include <QWidget>

class QPushButton;
class StreamingEffects;

namespace Ui {
class InputEffects;
}

class InputEffects : public QWidget
{
    Q_OBJECT

public:
    explicit InputEffects(QWidget *parent = nullptr);
    ~InputEffects() override;

    QPushButton* hpfButton() const;
    QPushButton* phaseButton() const;
    QPushButton* fxRecButton() const;
    StreamingEffects* standardEffect() const;
    StreamingEffects* secondStandardEffect() const;

private:
    Ui::InputEffects *ui;
};

#endif // INPUTEFFECTS_H
