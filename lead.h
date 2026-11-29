#ifndef LEAD_H
#define LEAD_H

#include "standardeffecteditor.h"

namespace Ui { class Lead; }

class Lead : public StandardEffectEditor
{
    Q_OBJECT
public:
    explicit Lead(uint8_t channel, const QString& channelName, QWidget* parent = nullptr);
    ~Lead() override;

private:
    Ui::Lead* ui;
};

#endif // LEAD_H
