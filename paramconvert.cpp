#include "paramconvert.h"

#include <QCoreApplication>
#include <array>

namespace ParamConvert
{

namespace
{

// Measured Hall TIME values (ID 66), indexed by raw 0..69.
// Reference ROOM SIZE = 29 (TIME raw 69 displays 29.0 s).
constexpr int kReferenceRoomSize = 29;
constexpr auto kHallTimeSeconds = std::array{
    0.289, 0.386, 0.482, 0.579, 0.675, 0.772, 0.868, 0.965, 1.06, 1.16,
    1.25, 1.35, 1.45, 1.54, 1.64, 1.74, 1.83, 1.93, 2.03, 2.12,
    2.22, 2.32, 2.41, 2.51, 2.61, 2.70, 2.80, 2.89, 2.99, 3.09,
    3.18, 3.28, 3.38, 3.47, 3.57, 3.67, 3.76, 3.86, 3.96, 4.05,
    4.15, 4.25, 4.34, 4.44, 4.53, 4.63, 4.73, 4.82, 5.31, 5.79,
    6.27, 6.76, 7.24, 7.72, 8.20, 8.69, 9.17, 9.65, 10.6, 11.6,
    12.5, 13.5, 14.5, 15.4, 16.4, 17.4, 18.3, 19.3, 24.1, 29.0
};
static_assert(kHallTimeSeconds.size() == 70);

// Hall at TIME raw 69, indexed by ROOM SIZE (ID 71).
// Zero marks room sizes not measured yet, not a physical time.
constexpr std::array<double, 32> kHallMaxTimeByRoomSize = {
    10.3, 10.7, 11.1, 11.5, 11.9, 0.0, 0.0, 0.0, 0.0, 0.0,
    14.7, 15.2, 15.8, 16.4, 17.0, 17.6, 18.2, 18.9, 19.6, 20.3,
    21.0, 21.8, 22.6, 23.4, 24.2, 25.1, 26.0, 27.0, 27.9, 29.0,
    0.0, 31.0
};

// Interpolate only the omitted room-size points, using the reported linear
// progression in those intervals. Other room-size anchors are measured.
std::optional<double> hallMaxTimeForRoomSize(int roomSize)
{
    const int count = static_cast<int>(kHallMaxTimeByRoomSize.size());
    if (roomSize < 0 || roomSize >= count)
        return std::nullopt;

    const double measured = kHallMaxTimeByRoomSize[roomSize];
    if (measured > 0.0)
        return measured;

    int lower = roomSize - 1;
    int upper = roomSize + 1;
    while (lower >= 0 && kHallMaxTimeByRoomSize[lower] == 0.0)
        --lower;
    while (upper < count && kHallMaxTimeByRoomSize[upper] == 0.0)
        ++upper;
    if (lower < 0 || upper >= count)
        return std::nullopt;

    const double fraction = static_cast<double>(roomSize - lower) / (upper - lower);
    const double start = kHallMaxTimeByRoomSize[lower];
    const double end = kHallMaxTimeByRoomSize[upper];
    return start + (end - start) * fraction;
}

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
    // Measured at ROOM SIZE = 29.
    {Room,  29,  0, 0.423},
    {Room,  29, 10, 1.83},
    {Room,  29, 23, 3.67},
    {Room,  29, 47, 7.05},
    {Room,  29, 57, 14.1},
    {Room,  29, 69, 42.3},
    {Plate, 29,  0, 0.486},
    {Plate, 29, 10, 2.10},
    {Plate, 29, 23, 4.21},
    {Plate, 29, 47, 8.09},
    {Plate, 29, 57, 16.2},
    {Plate, 29, 69, 48.6},
};

// Shared TIME curve at ROOM SIZE = 29, scaled by the measured maximum
// for the selected type. The exact reference anchors take precedence.
// The Hall room-size multiplier for other types/raw values remains an
// estimate until additional combinations have been measured.
std::optional<double> estimatedReverbTimeSeconds(int type, int raw, int roomSize)
{
    if (raw < 0 || raw >= static_cast<int>(kHallTimeSeconds.size()))
        return std::nullopt;

    const auto hallMax = hallMaxTimeForRoomSize(roomSize);
    if (!hallMax)
        return std::nullopt;

    const auto referenceMax = reverbTimeSeconds(type, 69, kReferenceRoomSize);
    if (!referenceMax)
        return std::nullopt;

    const auto reference = reverbTimeSeconds(type, raw, kReferenceRoomSize);
    const double seconds = reference.value_or(
        kHallTimeSeconds[raw] * *referenceMax / kHallTimeSeconds.back());
    return seconds * *hallMax / kHallTimeSeconds.back();
}

} // namespace

QString reverbFrequencyText(int raw)
{
    // Shared REV-X frequency scale in Hz (HPF: 0..52, LPF: 34..60).
    // LPF overlap follows HPF; measured LPF anchors match the scale.
    constexpr int frequencies[] = {
        20, 22, 25, 28, 32, 36, 40, 45, 50, 56,
        63, 70, 80, 90, 100, 110, 125, 140, 160, 180,
        200, 225, 250, 280, 315, 355, 400, 450, 500, 560,
        630, 700, 800, 900, 1000, 1100, 1200, 1400, 1600, 1800,
        2000, 2200, 2500, 2800, 3200, 3600, 4000, 4500, 5000, 5600,
        6300, 7000, 8000, 9000, 10000, 11000, 12000, 14000,
        16000, 18000, 20000
    };
    constexpr int count = sizeof(frequencies) / sizeof(frequencies[0]);
    static_assert(count == 61);
    if (raw < 0 || raw >= count)
        return QStringLiteral("? Hz");

    const int hz = frequencies[raw];
    if (hz >= 1000)
        return QStringLiteral("%1 kHz").arg(QString::number(hz / 1000.0, 'f', 1));
    return QStringLiteral("%1 Hz").arg(hz);
}

QString reverbRatioText(int raw)
{
    if (raw < 1 || raw > 14)
        return QStringLiteral("?");

    return QString::number(raw / 10.0, 'f', 1);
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

QString initialDelayText(int raw)
{
    if (raw < 0 || raw > 127)
        return QStringLiteral("? ms");

    // ID 68: measured linear scale from 0.1 to 200.0 ms.
    constexpr double minimumMs = 0.1;
    constexpr double maximumMs = 200.0;
    const double milliseconds = minimumMs + raw * (maximumMs - minimumMs) / 127.0;
    return QStringLiteral("%1 ms").arg(QString::number(milliseconds, 'f', 1));
}

QString delayTimeText(int raw)
{
    if (raw < 1 || raw > 13000)
        return QStringLiteral("? ms");

    return QStringLiteral("%1 ms").arg(QString::number(raw / 10.0, 'f', 1));
}

QString delayFeedbackText(int raw)
{
    if (raw < 64 || raw > 127)
        return QStringLiteral("?");

    return QString::number(raw - 64);
}

std::optional<double> reverbTimeSeconds(int type, int raw, int roomSize)
{
    if (type == Hall && roomSize == kReferenceRoomSize
        && raw >= 0 && raw < static_cast<int>(kHallTimeSeconds.size()))
        return kHallTimeSeconds[raw];

    if (type == Hall && raw == 69 && roomSize >= 0
        && roomSize < static_cast<int>(kHallMaxTimeByRoomSize.size()))
    {
        const double seconds = kHallMaxTimeByRoomSize[roomSize];
        if (seconds > 0.0)
            return seconds;
    }

    for (const TimePoint& point : kReverbTimePoints)
        if (point.type == type && point.roomSize == roomSize && point.raw == raw)
            return point.seconds;

    return std::nullopt;
}

QString reverbTimeText(int type, int raw, int roomSize)
{
    auto seconds = reverbTimeSeconds(type, raw, roomSize);
    if (!seconds)
        seconds = estimatedReverbTimeSeconds(type, raw, roomSize);

    if (seconds)
    {
        // dspMixFx shows three significant digits ("0.780", "1.21").
        const int decimals = *seconds < 1.0 ? 3 : (*seconds < 10.0 ? 2 : 1);
        return QStringLiteral("%1 s").arg(QString::number(*seconds, 'f', decimals));
    }

    return QStringLiteral("? s");
}

} // namespace ParamConvert
