#include "reverbcontrol.h"

#include "audioknob.h"
#include "paramconvert.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

ReverbControl::ReverbControl(QWidget* typeContainer, QWidget* parent)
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

    typeBox->setToolTip(tr("REV-X type. Changing it loads the type's preset on the device."));
    timeKnob->setToolTip(tr("REV-X reverb time. Seconds are shown only for calibrated values; "
                            "otherwise the raw step is shown."));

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
    typeLayout->addWidget(editButton);
    typeLayout->addWidget(typeBox);
    layout->addWidget(caption);
    layout->addWidget(timeKnob, 0, Qt::AlignHCenter);
    layout->addWidget(timeLabel);

    connect(typeBox, QOverload<int>::of(&QComboBox::activated), this, [this](int index)
    {
        const int type = typeBox->itemData(index).toInt();
        if (type != currentType)
            emit typeEdited(type);
    });
    connect(editButton, &QPushButton::clicked, this, &ReverbControl::editToggled);
    connect(timeKnob, &QDial::valueChanged, this, [this](int value)
    {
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

void ReverbControl::reset()
{
    currentType = currentTime = currentRoomSize = -1;
    const QSignalBlocker blocker(typeBox);
    typeBox->setCurrentIndex(-1);
    updateState();
}

void ReverbControl::updateState()
{
    // A control is editable only once its device value is known.
    typeBox->setEnabled(currentType >= 0);
    editButton->setEnabled(currentType >= 0);

    // TIME does not apply to Delay (its time lives in the editor).
    const bool timeApplies = currentType >= 0 && currentType != ParamConvert::Delay;
    timeKnob->setEnabled(timeApplies && currentTime >= 0);

    if (!timeApplies || currentTime < 0)
        timeLabel->setText(QStringLiteral("—"));
    else
        timeLabel->setText(ParamConvert::reverbTimeText(currentType, currentTime, currentRoomSize));
}
