#ifndef DRIVE_H
#define DRIVE_H

#include "standardeffecteditor.h"

namespace Ui { class Drive; }

class Drive : public StandardEffectEditor
{
    Q_OBJECT
public:
    explicit Drive(uint8_t channel, const QString& channelName, QWidget* parent = nullptr);
    ~Drive() override;

private:
    Ui::Drive* ui;
};

#endif // DRIVE_H
