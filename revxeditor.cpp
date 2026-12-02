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
    auto* grid = new QGridLayout();
    layout->addLayout(grid);

    if (type == ParamConvert::Delay)
    {
        auto* stereo = new QCheckBox(tr("Stereo"), this);
        grid->addWidget(stereo, 0, 0);
        bindToggle(stereo, "Stereo");
        // Display only: dspMixFx offers no Stereo control on the UR22C and never writes ID 258.
        stereo->setAttribute(Qt::WA_TransparentForMouseEvents);
        stereo->setFocusPolicy(Qt::NoFocus);
        addDial(grid, 1, 0, "DelayTime", tr("DELAY TIME"));
        addDial(grid, 1, 1, "Feedback", tr("FEEDBACK"));
        addDial(grid, 1, 2, "HighRatio", tr("HIGH RATIO"));
    }
    else
    {
        addDial(grid, 0, 0, "ReverbTime", tr("TIME"), [this](int raw) { return timeText(raw); });
        addDial(grid, 0, 1, "InitialDelay", tr("INITIAL DELAY"));
        addDial(grid, 0, 2, "Decay", tr("DECAY"));
        addDial(grid, 0, 3, "RoomSize", tr("ROOM SIZE"));
        addDial(grid, 0, 4, "Diffusion", tr("DIFFUSION"));
        addDial(grid, 1, 0, "HPF", tr("HPF"));
        addDial(grid, 1, 1, "LPF", tr("LPF"));
        addDial(grid, 1, 2, "HiRatio", tr("HI RATIO"));
        addDial(grid, 1, 3, "LowRatio", tr("LOW RATIO"));
        addDial(grid, 1, 4, "LowFreq", tr("LOW FREQ"));
    }

    auto* note = new QLabel(tr("Values are shown as raw protocol steps until they are calibrated "
                               "against dspMixFx (see docs/PROTOCOL.md)."), this);
    note->setWordWrap(true);
    layout->addWidget(note);

    requestInitialValues();
}

void RevXEditor::addDial(QGridLayout* grid, int row, int column, const char* name, const QString& caption,
                         Formatter formatter)
{
    auto* cell = new QVBoxLayout();
    auto* title = new QLabel(caption, this);
    auto* dial = new AudioKnob(this);
    auto* value = new QLabel(QStringLiteral("?"), this);
    title->setAlignment(Qt::AlignCenter);
    value->setAlignment(Qt::AlignCenter);
    dial->setMinimumSize(56, 56);
    cell->addWidget(title);
    cell->addWidget(dial, 0, Qt::AlignHCenter);
    cell->addWidget(value);
    grid->addLayout(cell, row, column);

    if (qstrcmp(name, "ReverbTime") == 0)
        timeValue = value;

    bindDial(dial, value, name, std::move(formatter));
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
