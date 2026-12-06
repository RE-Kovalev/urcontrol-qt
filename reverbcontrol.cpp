#include "reverbcontrol.h"

#include "audioknob.h"
#include "paramconvert.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QHBoxLayout>

ReverbControl::ReverbControl(QWidget* parent)
    : QWidget(parent)
    , typeBox(new QComboBox(this))
    , timeKnob(new AudioKnob(this))
    , timeLabel(new QLabel(this))
    , sendButton(new QPushButton(QStringLiteral("⏻"), this))
    , editButton(new QPushButton(QStringLiteral("E"), this))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    auto* caption = new QLabel(tr("TIME"), this);
    caption->setAlignment(Qt::AlignCenter);
    timeLabel->setAlignment(Qt::AlignCenter);
    // Keep TIME compact so the two empty header rows do not inflate the effects area.
    timeKnob->setFixedSize(64, 64);
    timeKnob->setTracking(false);

    typeBox->setToolTip(tr("REV-X type. Changing it loads the type's preset on the device."));
    timeKnob->setToolTip(caption->text());

    sendButton->setCheckable(true);
    sendButton->setEnabled(false);
    sendButton->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    sendButton->setMinimumWidth(32);
    sendButton->setToolTip(tr("REV-X: enable selects this MIX; disable mutes the return without changing the route."));
    editButton->setCheckable(true);
    // Match the two rows of the adjacent streaming effect controls.
    typeBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    editButton->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    editButton->setMinimumWidth(32);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    editButton->setToolTip(tr("Edit REV-X parameters"));

    auto* buttonRow = new QHBoxLayout();
    buttonRow->setSpacing(2);
    buttonRow->addWidget(sendButton, 1);
    buttonRow->addWidget(editButton, 1);
    layout->addLayout(buttonRow);
    layout->addWidget(typeBox);
    layout->addWidget(caption);
    layout->addWidget(timeKnob, 0, Qt::AlignHCenter);
    layout->addWidget(timeLabel);

    connect(typeBox, QOverload<int>::of(&QComboBox::activated), this, [this](int index)
    {
        const int type = typeBox->itemData(index).toInt();
        if (busy)
        {
            // Keep the header stable during a parameter transaction, but
            // never leave an unsubmitted effect type selected.
            const QSignalBlocker blocker(typeBox);
            typeBox->setCurrentIndex(typeBox->findData(currentType));
            return;
        }
        if (currentType >= 0 && type != currentType)
            emit typeEdited(type);
    });
    connect(sendButton, &QPushButton::clicked, this, &ReverbControl::sendToggled);
    connect(editButton, &QPushButton::clicked, this, &ReverbControl::editToggled);
    connect(timeKnob, &QDial::valueChanged, this, [this](int value)
    {
        if (!busy && detailsKnown())
            emit timeEdited(value);
    });

    reset();
}

void ReverbControl::setSendState(bool checked, bool enabled)
{
    const QSignalBlocker blocker(sendButton);
    sendButton->setChecked(checked);
    sendButton->setEnabled(enabled);
}

void ReverbControl::setTypeRange(int minimum, int maximum)
{
    const QSignalBlocker blocker(typeBox);
    typeBox->clear();
    for (int type = minimum; type <= maximum; ++type)
        typeBox->addItem(ParamConvert::reverbTypeName(type), type);
    typeBox->setCurrentIndex(-1);
}

void ReverbControl::setTimeRange(int minimum, int maximum)
{
    const QSignalBlocker blocker(timeKnob);
    timeKnob->setRange(minimum, maximum);
}

void ReverbControl::setType(int type)
{
    if (currentType != type)
        invalidateTime();
    currentType = type;
    const QSignalBlocker blocker(typeBox);
    typeBox->setCurrentIndex(typeBox->findData(type));
    updateState();
}

void ReverbControl::setTime(int raw)
{
    currentTime = raw;
    const QSignalBlocker blocker(timeKnob);
    timeKnob->setValue(raw);
    updateState();
}

void ReverbControl::setRoomSize(int raw)
{
    currentRoomSize = raw;
    updateState();
}

void ReverbControl::setEditorOpen(bool open)
{
    const QSignalBlocker blocker(editButton);
    editButton->setChecked(open);
}

void ReverbControl::setBusy(bool value, bool blockHeader)
{
    busy = value;
    headerBusy = value && blockHeader;
    updateState();
}

void ReverbControl::invalidateTime()
{
    currentTime = currentRoomSize = -1;
    updateState();
}

bool ReverbControl::detailsKnown() const
{
    return currentType >= 0 && currentTime >= 0
        && (currentType == ParamConvert::Delay || currentRoomSize >= 0);
}

void ReverbControl::reset()
{
    busy = false;
    headerBusy = false;
    currentType = currentTime = currentRoomSize = -1;
    const QSignalBlocker blocker(typeBox);
    typeBox->setCurrentIndex(-1);
    updateState();
}

void ReverbControl::updateState()
{
    typeBox->setEnabled(!headerBusy && currentType >= 0);
    editButton->setEnabled(!headerBusy && detailsKnown());
    timeKnob->setEnabled(!busy && detailsKnown());

    if (!detailsKnown())
        timeLabel->setText(QStringLiteral("?"));
    else if (currentType == ParamConvert::Delay)
        timeLabel->setText(ParamConvert::delayTimeText(currentTime));
    else
        timeLabel->setText(ParamConvert::reverbTimeText(currentType, currentTime, currentRoomSize));
}
