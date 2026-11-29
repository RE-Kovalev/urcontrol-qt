#ifndef PITCHFIX_H
#define PITCHFIX_H

#include "standardeffecteditor.h"

namespace Ui { class PitchFix; }

class PitchFix : public StandardEffectEditor
{
    Q_OBJECT
public:
    explicit PitchFix(uint8_t channel, const QString& channelName, QWidget* parent = nullptr);
    ~PitchFix() override;

private:
    Ui::PitchFix* ui;
};

#endif // PITCHFIX_H
