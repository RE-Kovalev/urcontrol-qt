#ifndef CHANNELSTRIP_H
#define CHANNELSTRIP_H

#include "standardeffecteditor.h"

namespace Ui { class ChannelStrip; }

class ChannelStrip : public StandardEffectEditor
{
    Q_OBJECT
public:
    explicit ChannelStrip(uint8_t channel, const QString& channelName, QWidget* parent = nullptr);
    ~ChannelStrip() override;

private:
    Ui::ChannelStrip* ui;
};

#endif // CHANNELSTRIP_H
