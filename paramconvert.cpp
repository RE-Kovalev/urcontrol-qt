#include "paramconvert.h"

#include <QCoreApplication>

namespace ParamConvert
{

namespace
{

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

} // namespace ParamConvert
