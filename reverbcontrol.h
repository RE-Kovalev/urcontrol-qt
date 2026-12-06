#ifndef REVERBCONTROL_H
#define REVERBCONTROL_H

#include <QWidget>

class AudioKnob;
class QComboBox;
class QLabel;
class QPushButton;

// REV-X type selector and TIME knob, as in the REV-X strip of dspMixFx.
// Device values come in through the set*() methods, which never emit the
// *Edited signals; the signals fire only for user interaction.
class ReverbControl : public QWidget
{
    Q_OBJECT
public:
    explicit ReverbControl(QWidget* parent = nullptr);

    void setSendState(bool checked, bool enabled);

    void setTypeRange(int minimum, int maximum);
    void setTimeRange(int minimum, int maximum);

    void setType(int type);
    void setTime(int raw);
    void setRoomSize(int raw);
    void setEditorOpen(bool open);
    void setBusy(bool busy, bool blockHeader = true);
    void invalidateTime();
    bool detailsKnown() const;
    void reset();

    int type() const { return currentType; }

signals:
    void sendToggled(bool checked);
    void typeEdited(int type);
    void timeEdited(int raw);
    void editToggled(bool open);

private:
    void updateState();

    QComboBox* typeBox;
    AudioKnob* timeKnob;
    QLabel* timeLabel;
    QPushButton* sendButton;
    QPushButton* editButton;

    bool busy = false;
    bool headerBusy = false;
    int currentType = -1;
    int currentTime = -1;
    int currentRoomSize = -1;
};

#endif // REVERBCONTROL_H
