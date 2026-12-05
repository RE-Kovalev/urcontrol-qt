#include "standardeffecteditor.h"
#include "device.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QComboBox>
#include <QDebug>
#include <QLabel>
#include <QSignalBlocker>
#include <QStringList>

#include <algorithm>
#include <cstring>

StandardEffectEditor::StandardEffectEditor(const char* unit, uint8_t channel, QWidget* parent)
    : EffectEditor(channel, parent)
    , unit(unit)
{

}

QString StandardEffectEditor::ampValue(int value)
{
    return QString::number(value / 10.0, 'f', 1);
}

QString StandardEffectEditor::gainValue(int value)
{
    return QStringLiteral("%1 dB").arg(QString::number((value - 180) / 10.0, 'f', 1));
}

QString StandardEffectEditor::driveValue(int value)
{
    return QString::number(value / 20.0, 'f', 2);
}

QString StandardEffectEditor::pitchValue(int value)
{
    return QStringLiteral("%1 cents (%2 st)").arg(value).arg(QString::number(value / 100.0, 'f', 2));
}

QString StandardEffectEditor::formantValue(int value)
{
    return QString::number(value - 64);
}

QString StandardEffectEditor::noteValue(int value)
{
    const QStringList notes = {QStringLiteral("C"), QStringLiteral("C#"), QStringLiteral("D"), QStringLiteral("D#"), QStringLiteral("E"), QStringLiteral("F"), QStringLiteral("F#"), QStringLiteral("G"), QStringLiteral("G#"), QStringLiteral("A"), QStringLiteral("A#"), QStringLiteral("B")};
    return QStringLiteral("%1%2").arg(notes.at(value % 12)).arg(value / 12 - 2);
}

QString StandardEffectEditor::integerValue(int value)
{
    return QString::number(value);
}

const urc_parameter* StandardEffectEditor::findParameter(const char* name) const
{
    if (const urc_parameter* parameter = urc_find_parameter(unit, name))
        return parameter;

    // Confirmed protocol parameters not yet present in the urcontrol-c catalog.
    static const urc_parameter pitchFixParameters[] = {
        {"pitchfix", "Speed", 357, 0, 100, URC_NO_DEFAULT, "Correction speed", ""},
        {"pitchfix", "Tolerance", 358, 0, 100, URC_NO_DEFAULT, "Pitch change sensitivity", ""},
        {"pitchfix", "Correction", 359, 0, 1, URC_NO_DEFAULT, "0:Off; 1:On", ""}
    };

    for (const urc_parameter& parameter : pitchFixParameters)
        if (std::strcmp(parameter.unit, unit) == 0
        &&  std::strcmp(parameter.name, name) == 0)
            return &parameter;

    return nullptr;
}

void StandardEffectEditor::bindDial(QAbstractSlider* control, QLabel* label, const char* name, Formatter formatter)
{
    const urc_parameter* parameter = findParameter(name);
    control->setEnabled(false);
    if (!parameter)
    {
        label->setText(tr("Unknown ID"));
        return;
    }

    control->setRange(parameter->minimum, parameter->maximum);
    control->setToolTip(QString::fromUtf8(parameter->description));
    const std::size_t index = bindings.size();
    bindings.push_back({parameter, control, [control, label, formatter](int value)
    {
        const QSignalBlocker blocker(control);
        control->setValue(value);
        label->setText(formatter ? formatter(value) : QStringLiteral("raw %1").arg(value));
    }});
    connect(control, &QAbstractSlider::valueChanged, this, [this, index](int value)
    {
        send(index, value);
    });
}

void StandardEffectEditor::bindChoice(QComboBox* control, const char* name)
{
    const urc_parameter* parameter = findParameter(name);
    control->setEnabled(false);
    if (!parameter || control->count() != parameter->maximum - parameter->minimum + 1)
    {
        control->setToolTip(tr("Unknown parameter or invalid choices"));
        return;
    }

    for (int i = 0; i < control->count(); ++i)
        control->setItemData(i, parameter->minimum + i);
    control->setCurrentIndex(-1);
    control->setToolTip(QString::fromUtf8(parameter->description));
    const std::size_t index = bindings.size();
    bindings.push_back({parameter, control, [control](int value)
    {
        const QSignalBlocker blocker(control);
        control->setCurrentIndex(control->findData(value));
    }});
    connect(control, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, index, control](int current)
    {
        if (current >= 0)
            send(index, control->itemData(current).toInt());
    });
}

void StandardEffectEditor::bindToggle(QAbstractButton* control, const char* name, bool inverted, bool readOnly)
{
    const urc_parameter* parameter = findParameter(name);
    control->setEnabled(false);
    if (!parameter)
        return;

    control->setToolTip(QString::fromUtf8(parameter->description));
    const std::size_t index = bindings.size();
    bindings.push_back({parameter, control, [control, inverted](int value)
    {
        const QSignalBlocker blocker(control);
        control->setChecked((value != 0) != inverted);
    }});
    bindings.back().readOnly = readOnly;
    if (!readOnly)
        connect(control, &QAbstractButton::toggled, this, [this, index, inverted](bool checked)
        {
            send(index, (checked != inverted) ? 1 : 0);
        });
}

void StandardEffectEditor::requireValue(QWidget* control, const char* name, int value)
{
    dependencies.push_back({control, findParameter(name), value});
}

void StandardEffectEditor::requireKnown(QWidget* control, const char* name)
{
    dependencies.push_back({control, findParameter(name), std::nullopt});
}

void StandardEffectEditor::requestInitialValues()
{
    if (urc_device* device = Device::get())
        for (const Binding& binding : bindings)
        {
            const int result = urc_query_parameter(device, binding.parameter->id, protocolChannel());
            if (result != URC_OK)
                qWarning() << "Effect parameter request failed:" << binding.parameter->id << urc_strerror(result);
        }

    refreshAvailability();
}

void StandardEffectEditor::send(std::size_t index, int value)
{
    Binding& binding = bindings.at(index);
    if (!binding.initialized || binding.readOnly)
        return;

    urc_device* device = Device::get();
    if (!device || !binding.control->isEnabled() || value < binding.parameter->minimum || value > binding.parameter->maximum)
    {
        binding.apply(binding.confirmed);
        return;
    }

    if (usesConfirmedTransport())
    {
        binding.apply(binding.confirmed);
        emit parameterWriteRequested(binding.parameter->id, value);
        return;
    }

    const int result = urc_change_parameter(device, binding.parameter->id, value, protocolChannel());
    if (result != URC_OK)
    {
        binding.apply(binding.confirmed);
        qWarning() << "Effect parameter change failed:" << binding.parameter->id << urc_strerror(result);
        return;
    }

    applyIncomingParameter(binding.parameter->id, value);
    emit parameterChanged(binding.parameter->id, protocolChannel(), value);
}

void StandardEffectEditor::applyIncomingParameter(uint16_t id, int32_t value)
{
    bool matched = false;
    bool invalid = false;
    for (Binding& binding : bindings)
    {
        if (binding.parameter->id != id)
            continue;

        matched = true;
        if (value < binding.parameter->minimum || value > binding.parameter->maximum)
        {
            binding.initialized = false;
            invalid = true;
            continue;
        }
        binding.confirmed = value;
        binding.initialized = true;
        binding.apply(value);
    }

    if (matched)
        refreshAvailability();
    if (invalid)
        qWarning() << "Unexpected effect parameter value:" << id << value;
}

void StandardEffectEditor::invalidateParameter(uint16_t id)
{
    for (Binding& binding : bindings)
        if (binding.parameter->id == id)
            binding.initialized = false;
    refreshAvailability();
}

void StandardEffectEditor::refreshAvailability()
{
    for (const Binding& binding : bindings)
    {
        bool enabled = binding.initialized && !binding.readOnly && Device::get();
        for (const Dependency& dependency : dependencies)
        {
            if (dependency.control != binding.control)
                continue;

            const auto source = std::find_if(bindings.begin(), bindings.end(), [&dependency](const Binding& candidate)
            {
                return candidate.parameter == dependency.parameter;
            });
            enabled = enabled && source != bindings.end() && source->initialized
                && (!dependency.value || source->confirmed == *dependency.value);
        }
        binding.control->setEnabled(enabled);
    }
}
