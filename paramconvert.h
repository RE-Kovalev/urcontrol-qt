#ifndef PARAMCONVERT_H
#define PARAMCONVERT_H

// Raw protocol value to display value conversions for REV-X.
//
// Reverb seconds are backed by calibration points read from dspMixFx.
// DelayTime uses the documented catalog resolution of 0.1 ms per step.
// reverbTimeSeconds returns measured values only. reverbTimeText may
// display calculated Hall, Room and Plate estimates.

#include <QString>
#include <optional>

namespace ParamConvert
{

QString reverbFrequencyText(int raw);
QString reverbRatioText(int raw);

// REV-X types as stored in mixer/ReverbType (id 65). The UR22C accepts 0..3.
enum ReverbType
{
    Hall = 0,
    Room = 1,
    Plate = 2,
    Delay = 3
};

QString initialDelayText(int raw);
QString reverbTypeName(int type);
QString delayTimeText(int raw);
QString delayFeedbackText(int raw);

// REV-X TIME (id 66, 0..69). The displayed seconds depend on the reverb type
// AND on ROOM SIZE (id 71). Hall has a full reference table and measured
// room-size anchors at raw 69. Room and Plate have measured reference
// points at room size 29; other combinations are sparse.
// Unknown combinations return std::nullopt.
std::optional<double> reverbTimeSeconds(int type, int raw, int roomSize);
QString reverbTimeText(int type, int raw, int roomSize);   // "1.21 s" or "? s"

} // namespace ParamConvert

#endif // PARAMCONVERT_H
