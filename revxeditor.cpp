#include "revxeditor.h"

#include "audioknob.h"
#include "paramconvert.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace
{
const char* unitFor(int type)
{
    switch (type)
    {
    case ParamConvert::Hall:  return "hall";
    case ParamConvert::Plate: return "plate";
    case ParamConvert::Delay: return "delay";
    default:                  return "room";
    }
}
} // namespace

RevXEditor::RevXEditor(int type, QWidget* parent)
    : StandardEffectEditor(unitFor(type), 0, parent)
    , type(type)
{
    setWindowTitle(tr("REV-X - %1").arg(ParamConvert::reverbTypeName(type)));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->setSpacing(3);
    auto* grid = new QGridLayout();
    grid->setSpacing(3);
    layout->addLayout(grid);

    if (type == ParamConvert::Delay)
    {
        auto* stereo = new QCheckBox(tr("Stereo"), this);
        grid->addWidget(stereo, 0, 0);
        bindToggle(stereo, "Stereo");
        addDial(grid, 1, 0, "DelayTime", tr("DELAY TIME"), ParamConvert::delayTimeText);
        addDial(grid, 1, 1, "Feedback", tr("FEEDBACK"), ParamConvert::delayFeedbackText);
        addDial(grid, 1, 2, "HighRatio", tr("HIGH RATIO"), ParamConvert::reverbRatioText);
    }
    else
    {
        addDial(grid, 0, 0, "ReverbTime", tr("TIME"), [this](int raw) { return timeText(raw); });
        addDial(grid, 0, 1, "InitialDelay", tr("INITIAL DELAY"), ParamConvert::initialDelayText);
        addDial(grid, 0, 2, "Decay", tr("DECAY"), integerValue);
        addDial(grid, 0, 3, "RoomSize", tr("ROOM SIZE"), integerValue);
        addDial(grid, 0, 4, "Diffusion", tr("DIFFUSION"), integerValue);
        addDial(grid, 1, 0, "HPF", tr("HPF"), ParamConvert::reverbFrequencyText);
        addDial(grid, 1, 1, "LPF", tr("LPF"), ParamConvert::reverbFrequencyText);
        addDial(grid, 1, 2, "HiRatio", tr("HI RATIO"), ParamConvert::reverbRatioText);
        addDial(grid, 1, 3, "LowRatio", tr("LOW RATIO"), ParamConvert::reverbRatioText);
        addDial(grid, 1, 4, "LowFreq", tr("LOW FREQ"), ParamConvert::reverbFrequencyText);
    }

    // MainWindow supplies confirmed values and owns the REV-X transport.
}

void RevXEditor::addDial(QGridLayout* grid, int row, int column, const char* name, const QString& caption,
                         Formatter formatter)
{
    auto* cell = new QVBoxLayout();
    cell->setSpacing(3);
    auto* title = new QLabel(caption, this);
    auto* dial = new AudioKnob(this);
    auto* value = new QLabel(QStringLiteral("?"), this);
    title->setAlignment(Qt::AlignCenter);
    value->setAlignment(Qt::AlignCenter);
    dial->setMinimumSize(56, 56);
    dial->setTracking(false);
    cell->addWidget(title);
    cell->addWidget(dial, 0, Qt::AlignHCenter);
    cell->addWidget(value);
    grid->addLayout(cell, row, column);

    bindDial(dial, value, name, std::move(formatter));
    // The catalog's Feedback description has an incorrect midpoint (80:15).
    if (type == ParamConvert::Delay && qstrcmp(name, "Feedback") == 0)
        dial->setToolTip(QStringLiteral("64:0; 80:16; 127:63"));
    if (qstrcmp(name, "ReverbTime") == 0)
    {
        // The catalog's fixed time examples ignore ROOM SIZE.
        dial->setToolTip(caption);
        timeValue = value;
        requireKnown(dial, "RoomSize");
    }
}

QString RevXEditor::timeText(int raw)
{
    time = raw;
    return ParamConvert::reverbTimeText(type, raw, roomSize);
}

void RevXEditor::applyIncomingParameter(uint16_t id, int32_t value)
{
    static const urc_parameter* roomSizeParameter = urc_find_parameter("room", "RoomSize");
    if (roomSizeParameter && id == roomSizeParameter->id)
        roomSize = value;

    StandardEffectEditor::applyIncomingParameter(id, value);

    // The seconds shown for TIME depend on ROOM SIZE.
    if (timeValue && time >= 0 && roomSizeParameter && id == roomSizeParameter->id)
        timeValue->setText(timeText(time));
}

void RevXEditor::invalidateParameter(uint16_t id)
{
    StandardEffectEditor::invalidateParameter(id);
    const urc_parameter* sizeParameter = urc_find_parameter("room", "RoomSize");
    const urc_parameter* timeParameter = urc_find_parameter("room", "ReverbTime");
    if (sizeParameter && id == sizeParameter->id)
    {
        roomSize = -1;
        if (timeValue && time >= 0)
            timeValue->setText(timeText(time));
    }
    if (timeParameter && id == timeParameter->id)
    {
        time = -1;
        if (timeValue)
            timeValue->setText(QStringLiteral("?"));
    }
}
