#ifndef CRUNCH_H
#define CRUNCH_H

#include "standardeffecteditor.h"

namespace Ui { class Crunch; }

class Crunch : public StandardEffectEditor
{
    Q_OBJECT
public:
    explicit Crunch(uint8_t channel, const QString& channelName, QWidget* parent = nullptr);
    ~Crunch() override;

private:
    Ui::Crunch* ui;
};

#endif // CRUNCH_H
