#ifndef STANDARDEFFECTEDITOR_H
#define STANDARDEFFECTEDITOR_H

#include "effecteditor.h"

#include <functional>
#include <vector>

class QAbstractButton;
class QAbstractSlider;
class QComboBox;
class QLabel;
class QWidget;

// Common transport and parameter binding only. Layouts belong to the .ui files.
class StandardEffectEditor : public EffectEditor
{
    Q_OBJECT
public:
    void applyIncomingParameter(uint16_t id, int32_t value) override;
    void setMeterLevels(const urc_meter_level&) override {}
    void resetMeter() override {}

signals:
    void parameterChanged(uint16_t id, uint8_t channel, int32_t value);

protected:
    using Formatter = std::function<QString(int)>;

    explicit StandardEffectEditor(const char* unit, uint8_t channel, QWidget* parent = nullptr);

    void bindDial(QAbstractSlider* control, QLabel* label, const char* name, Formatter formatter = {});
    void bindChoice(QComboBox* control, const char* name);
    void bindToggle(QAbstractButton* control, const char* name, bool inverted = false);
    void requireValue(QWidget* control, const char* name, int value);
    void requestInitialValues();

    static QString ampValue(int value);
    static QString gainValue(int value);
    static QString driveValue(int value);
    static QString pitchValue(int value);
    static QString formantValue(int value);
    static QString noteValue(int value);
    static QString integerValue(int value);

private:
    struct Binding
    {
        const urc_parameter* parameter;
        QWidget* control;
        std::function<void(int)> apply;
        bool initialized = false;
        int confirmed = 0;
    };

    struct Dependency
    {
        QWidget* control;
        const urc_parameter* parameter;
        int value;
    };

    const char* unit;
    std::vector<Binding> bindings;
    std::vector<Dependency> dependencies;
    const urc_parameter* findParameter(const char* name) const;
    void send(std::size_t index, int value);
    void refreshAvailability();
};

#endif // STANDARDEFFECTEDITOR_H
