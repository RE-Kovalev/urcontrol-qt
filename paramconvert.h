#ifndef PARAMCONVERT_H
#define PARAMCONVERT_H

// Raw protocol value <-> display value conversions for UR-C parameters.
//
// Every conversion here is backed by calibration points read from the
// official dspMixFx application against the same hardware state. See
// docs/PROTOCOL.md ("Value conversions") for the evidence and the open
// calibration list. Do not add a formula that is not backed by data:
// return std::nullopt / an "unknown" confidence instead.

#include <QString>
#include <optional>
#include <vector>

namespace ParamConvert
{

enum class Confidence
{
    Verified,   // the raw value itself was read against dspMixFx
    Inferred,   // inside a segment whose slope and ends are pinned by verified points
    Unverified  // outside the calibrated range; best current model only
};

struct Level
{
    bool minusInfinity = false;
    double db = 0.0;
    Confidence confidence = Confidence::Unverified;
};

struct CalibrationPoint
{
    int raw;
    double value;
};

// Volume-style parameters ("V" table: mix faders, input REV-X send,
// REV-X return). Range 0..127, 0 = -inf, 103 = 0 dB.
constexpr int kVolumeMin = 0;
constexpr int kVolumeMax = 127;
constexpr int kVolumeUnity = 103;

Level volumeLevel(int raw);
QString volumeText(int raw);                // "-6.00 dB", "-inf dB", "~-30.00 dB"
const std::vector<CalibrationPoint>& volumeCalibration();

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

// Pan (-16..16). dspMixFx shows "C" at 0; the L/R labelling is unverified.
QString panText(int raw);

} // namespace ParamConvert

#endif // PARAMCONVERT_H
