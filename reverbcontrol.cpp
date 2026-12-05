#include "reverbcontrol.h"

#include "audioknob.h"
#include "paramconvert.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QHBoxLayout>

ReverbControl::ReverbControl(QWidget* typeContainer, QPushButton* sendButton, QWidget* parent)
    : QWidget(parent)
    , typeBox(new QComboBox(typeContainer))
    , timeKnob(new AudioKnob(this))
    , timeLabel(new QLabel(this))
    , editButton(new QPushButton(QStringLiteral("E"), typeContainer))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    auto* caption = new QLabel(tr("TIME"), this);
    caption->setAlignment(Qt::AlignCenter);
    timeLabel->setAlignment(Qt::AlignCenter);
    timeKnob->setMinimumSize(56, 56);
    timeKnob->setTracking(false);

    typeBox->setToolTip(tr("REV-X type. Changing it loads the type's preset on the device."));
    timeKnob->setToolTip(tr("REV-X time. Delay is shown in milliseconds; reverb seconds are shown only for calibrated values."));

    editButton->setCheckable(true);
    // Match the two rows of the adjacent streaming effect controls.
    typeBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    editButton->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    editButton->setMinimumWidth(32);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    setFixedWidth(124);
    editButton->setToolTip(tr("Edit REV-X parameters"));

    auto* typeLayout = new QVBoxLayout(typeContainer);
    typeLayout->setContentsMargins(0, 0, 0, 0);
    typeLayout->setSpacing(2);
    auto* buttonRow = new QHBoxLayout();
    buttonRow->setSpacing(2);
    buttonRow->addWidget(sendButton, 1);
    buttonRow->addWidget(editButton, 1);
    typeLayout->addLayout(buttonRow);
    typeLayout->addWidget(typeBox);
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
    connect(editButton, &QPushButton::clicked, this, &ReverbControl::editToggled);
    connect(timeKnob, &QDial::valueChanged, this, [this](int value)
    {
        if (!busy && detailsKnown())
            emit timeEdited(value);
    });

    reset();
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
