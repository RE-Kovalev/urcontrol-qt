#include "parameterreader.h"

#include "device.h"
#include <QDebug>

ParameterReader::ParameterReader(const QVector<ParameterReadRequest>& request, int timeoutMs, QObject *parent,
                                 int timeoutRetries)
: QThread(parent)
, request(request)
, timeoutMs(timeoutMs)
, timeoutRetries(timeoutRetries)
{

}

void ParameterReader::run()
{
    for (int index = 0; index < request.size(); index++)
    {
        if (isInterruptionRequested())
            break;

        const ParameterReadRequest &req = request.at(index);
        if (req.writeValue)
        {
            const int result = urc_change_parameter(Device::get(), req.id, *req.writeValue, req.channel);
            if (result != URC_OK)
                qWarning() << "Parameter write failed:" << req.id << urc_strerror(result);
            // Even after a failed send, try to recover the actual hardware value.
        }
        int32_t value = 0;
        int result = URC_ERR_TIMEOUT;
        // Retry Query only, never repeat the preceding Change.
        for (int attempt = 0; attempt <= timeoutRetries && !isInterruptionRequested(); ++attempt)
        {
            result = urc_get_parameter(Device::get(), req.id, req.channel, timeoutMs, &value);
            if (result != URC_ERR_TIMEOUT)
                break;
        }

        if (isInterruptionRequested())
            break;

        emit parameterRead(index, result, value);

        if (result == URC_ERR_CLOSED)
            break;
    }
}
