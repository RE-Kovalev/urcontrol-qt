#ifndef PARAMCONVERT_H
#define PARAMCONVERT_H

// Raw protocol value to display value conversions for REV-X.
//
// Every conversion here is backed by calibration points read from the
// official dspMixFx application against the same hardware state. See
// docs/PROTOCOL.md ("Value conversions") for the evidence and the open
// calibration list. Do not add a formula that is not backed by data:
// return std::nullopt instead.

#include <QString>
#include <optional>

namespace ParamConvert
{

// REV-X types as stored in mixer/ReverbType (id 65). The UR22C accepts 0..3.
enum ReverbType
{
    Hall = 0,
    Room = 1,
    Plate = 2,
    Delay = 3
};

QString reverbTypeName(int type);

// REV-X TIME (id 66, 0..69). The displayed seconds depend on the reverb type
// AND on ROOM SIZE (id 71), so the conversion is a sparse table of verified
// (type, roomSize, raw) points. Unknown combinations return std::nullopt.
std::optional<double> reverbTimeSeconds(int type, int raw, int roomSize);
QString reverbTimeText(int type, int raw, int roomSize);   // "1.21 s" or "step 11"

} // namespace ParamConvert

#endif // PARAMCONVERT_H
