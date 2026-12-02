#include "paramconvert.h"

#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace ParamConvert
{

namespace
{

// Readings taken from dspMixFx UR-C (macOS) and urcontrol-cli on the same
// UR22C state, 2026-12-01. See docs/PROTOCOL.md.
const std::vector<CalibrationPoint> kVolumePoints = {
    {47, -18.00},   // Input 2 REV-X send
    {59, -12.00},   // REV-X return, Mix 1
    {79,  -6.00},   // Input 1 REV-X send
    {80,  -5.75},   // Voice fader, Mix 1
    {88,  -3.75},   // Music fader, Mix 1
    {103,  0.00},   // unity (dspMixFx default, library anchor)
};

// Piecewise model of the V table. Segment slopes and break points:
//   63..127 : 0.25 dB/step  (pinned by 79, 80, 88, 103; 127 = +6 dB library anchor)
//   43..63  : 0.50 dB/step  (pinned by 47, 59; break at 63 = -10 dB is the only
//                            integer break consistent with both slopes)
//   below 47: UNVERIFIED model (1 dB/step to -50 dB, 2 dB/step to 1 = -74 dB),
//             chosen to meet the library anchor 1 = -74 dB. Needs calibration.
struct Segment
{
    int from;       // inclusive
    int to;         // inclusive
    double dbAtFrom;
    double step;
};

const Segment kVolumeSegments[] = {
    {1,  13,  -74.0, 2.0},
    {13, 43,  -50.0, 1.0},
    {43, 63,  -20.0, 0.5},
    {63, 127, -10.0, 0.25},
};

constexpr int kVolumeLowestInferred = 47;

struct TimePoint
{
    int type;
    int roomSize;
    int raw;
    double seconds;
};

// Only (type, room size, raw) triples observed in dspMixFx.
const TimePoint kReverbTimePoints[] = {
    {Room, 15, 6,  0.780},  // Room preset default (device-loaded preset; dspMixFx screenshot)
    {Room, 15, 11, 1.21},   // user setting, dspMixFx 2026-12-01
};

} // namespace

const std::vector<CalibrationPoint>& volumeCalibration()
{
    return kVolumePoints;
}

Level volumeLevel(int raw)
{
    Level level;
    raw = std::clamp(raw, kVolumeMin, kVolumeMax);

    if (raw == 0)
    {
        level.minusInfinity = true;
        level.confidence = Confidence::Inferred;   // library + Yamaha convention; not yet seen in dspMixFx
        return level;
    }

    for (const Segment& segment : kVolumeSegments)
        if (raw >= segment.from && raw <= segment.to)
        {
            level.db = segment.dbAtFrom + (raw - segment.from) * segment.step;
            break;
        }

    const bool verified = std::any_of(kVolumePoints.begin(), kVolumePoints.end(),
                                      [raw](const CalibrationPoint& point) { return point.raw == raw; });
    if (verified)
        level.confidence = Confidence::Verified;
    else if (raw >= kVolumeLowestInferred)
        level.confidence = Confidence::Inferred;
    else
        level.confidence = Confidence::Unverified;

    return level;
}

QString volumeText(int raw)
{
    const Level level = volumeLevel(raw);
    if (level.minusInfinity)
        return QStringLiteral("-inf dB");

    // Avoid "-0.00".
    const double db = std::abs(level.db) < 0.005 ? 0.0 : level.db;
    const QString text = QStringLiteral("%1 dB").arg(QString::number(db, 'f', 2));
    return level.confidence == Confidence::Unverified ? QStringLiteral("~") + text : text;
}

QString reverbTypeName(int type)
{
    switch (type)
    {
    case Hall:  return QCoreApplication::translate("ParamConvert", "Hall");
    case Room:  return QCoreApplication::translate("ParamConvert", "Room");
    case Plate: return QCoreApplication::translate("ParamConvert", "Plate");
    case Delay: return QCoreApplication::translate("ParamConvert", "Delay");
    default:    return QCoreApplication::translate("ParamConvert", "Type %1").arg(type);
    }
}

std::optional<double> reverbTimeSeconds(int type, int raw, int roomSize)
{
    for (const TimePoint& point : kReverbTimePoints)
        if (point.type == type && point.roomSize == roomSize && point.raw == raw)
            return point.seconds;

    return std::nullopt;
}

QString reverbTimeText(int type, int raw, int roomSize)
{
    if (const std::optional<double> seconds = reverbTimeSeconds(type, raw, roomSize))
    {
        // dspMixFx shows three significant digits ("0.780", "1.21").
        const int decimals = *seconds < 1.0 ? 3 : (*seconds < 10.0 ? 2 : 1);
        return QStringLiteral("%1 s").arg(QString::number(*seconds, 'f', decimals));
    }

    return QCoreApplication::translate("ParamConvert", "step %1").arg(raw);
}

QString panText(int raw)
{
    if (raw == 0)
        return QStringLiteral("C");

    return raw < 0 ? QStringLiteral("L%1").arg(-raw) : QStringLiteral("R%1").arg(raw);
}

} // namespace ParamConvert
