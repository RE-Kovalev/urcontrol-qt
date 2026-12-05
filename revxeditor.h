#ifndef REVXEDITOR_H
#define REVXEDITOR_H

#include "standardeffecteditor.h"

class QLabel;

// Detailed REV-X parameters (the dspMixFx pencil button). Hall, Room and
// Plate share one parameter set (IDs 66-76); Delay has its own (258-261).
// The editor is bound to the type that was active when it opened and must be
// closed when the type changes, because the device then loads new presets.
class RevXEditor : public StandardEffectEditor
{
    Q_OBJECT
public:
    explicit RevXEditor(int type, QWidget* parent = nullptr);

    int reverbType() const { return type; }
    void applyIncomingParameter(uint16_t id, int32_t value) override;
    void invalidateParameter(uint16_t id) override;

protected:
    bool usesConfirmedTransport() const override { return true; }

private:
    void addDial(class QGridLayout* grid, int row, int column, const char* name, const QString& caption,
                 Formatter formatter = {});
    QString timeText(int raw);

    int type;
    int time = -1;
    int roomSize = -1;
    QLabel* timeValue = nullptr;
};

#endif // REVXEDITOR_H
