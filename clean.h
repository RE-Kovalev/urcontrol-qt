#ifndef CLEAN_H
#define CLEAN_H

#include "standardeffecteditor.h"

namespace Ui { class Clean; }

class Clean : public StandardEffectEditor
{
    Q_OBJECT
public:
    explicit Clean(uint8_t channel, const QString& channelName, QWidget* parent = nullptr);
    ~Clean() override;

private:
    Ui::Clean* ui;
};

#endif // CLEAN_H
