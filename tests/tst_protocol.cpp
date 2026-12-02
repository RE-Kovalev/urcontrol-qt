// Unit tests for urcontrol-c protocol encoding/decoding and the parameter
// catalog. Byte strings marked "captured" were recorded from a UR22C on
// 2026-12-01 (strace of the GUI and urc_set_callback raw dumps); ranges were
// measured by writing min, max, max+1 and min-1 and reading back.
// See docs/PROTOCOL.md.

#include <QtTest>

#include <urcontrol.h>

#include <cstring>
#include <vector>

namespace
{
QByteArray bytes(std::initializer_list<int> list)
{
    QByteArray result;
    for (int b : list)
        result.append(static_cast<char>(b));
    return result;
}

QByteArray raw(const uint8_t* data, size_t length)
{
    return QByteArray(reinterpret_cast<const char*>(data), static_cast<qsizetype>(length));
}

urc_message decode(const QByteArray& data)
{
    urc_message message{};
    const int result = urc_decode(reinterpret_cast<const uint8_t*>(data.constData()),
                                  static_cast<size_t>(data.size()), &message);
    if (result != URC_OK)
        message.type = URC_MSG_UNKNOWN;
    return message;
}
} // namespace

class TestProtocol : public QObject
{
    Q_OBJECT

private slots:
    void encodeQueryCaptured();
    void encodeChange();
    void decodeReplyCaptured_data();
    void decodeReplyCaptured();
    void valueRoundTrip_data();
    void valueRoundTrip();
    void keepalive();
    void meterHeader();
    void rejectsMalformed();
    void rejectsOutOfRangeAddresses();
    void catalogRangesMatchDevice_data();
    void catalogRangesMatchDevice();
    void catalogDefaultsMatchDevicePresets_data();
    void catalogDefaultsMatchDevicePresets();
};

void TestProtocol::encodeQueryCaptured()
{
    uint8_t out[URC_LENGTH_QUERY];

    // captured: GUI query for DAWMix1Volume (id 21, ch 0)
    QCOMPARE(urc_encode_query(21, 0, out), int(URC_OK));
    QCOMPARE(raw(out, sizeof out),
             bytes({0xF0, 0x43, 0x30, 0x3E, 0x14, 0x01, 0x04, 0x02, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0xF7}));

    // captured: MusicMix1Volume for Voice (id 250 = 0x01 0x7A, ch 1)
    QCOMPARE(urc_encode_query(250, 1, out), int(URC_OK));
    QCOMPARE(raw(out, sizeof out),
             bytes({0xF0, 0x43, 0x30, 0x3E, 0x14, 0x01, 0x04, 0x02, 0x00, 0x01, 0x7A, 0x00, 0x00, 0x01, 0xF7}));
}

void TestProtocol::encodeChange()
{
    // ReverbType := Room. Verified on hardware: this write switches REV-X type.
    uint8_t out[URC_LENGTH_CHANGE];
    QCOMPARE(urc_encode_change(65, 1, 0, out), int(URC_OK));
    QCOMPARE(raw(out, sizeof out),
             bytes({0xF0, 0x43, 0x10, 0x3E, 0x14, 0x01, 0x01, 0x00, 0x00, 0x41,
                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xF7}));

    const urc_message message = decode(raw(out, sizeof out));
    QCOMPARE(message.type, URC_MSG_CHANGE);
    QCOMPARE(message.parameter, uint16_t(65));
    QCOMPARE(message.channel, uint8_t(0));
    QCOMPARE(message.value, int32_t(1));
}

void TestProtocol::decodeReplyCaptured_data()
{
    QTest::addColumn<QByteArray>("packet");
    QTest::addColumn<int>("parameter");
    QTest::addColumn<int>("channel");
    QTest::addColumn<int>("value");

    QTest::newRow("Voice fader = 80") << bytes({0xF0, 0x43, 0x10, 0x3E, 0x14, 0x01, 0x04, 0x02, 0x00, 0x01, 0x7A,
                                                0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x50, 0xF7}) << 250 << 1 << 80;
    QTest::newRow("REV-X return = 59") << bytes({0xF0, 0x43, 0x10, 0x3E, 0x14, 0x01, 0x04, 0x02, 0x00, 0x00, 0x4F,
                                                 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3B, 0xF7}) << 79 << 0 << 59;
    QTest::newRow("ReverbTime = 11") << bytes({0xF0, 0x43, 0x10, 0x3E, 0x14, 0x01, 0x04, 0x02, 0x00, 0x00, 0x42,
                                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0B, 0xF7}) << 66 << 0 << 11;
}

void TestProtocol::decodeReplyCaptured()
{
    QFETCH(QByteArray, packet);
    QFETCH(int, parameter);
    QFETCH(int, channel);
    QFETCH(int, value);

    QCOMPARE(packet.size(), URC_LENGTH_REPLY);
    const urc_message message = decode(packet);
    QCOMPARE(message.type, URC_MSG_REPLY);
    QCOMPARE(int(message.parameter), parameter);
    QCOMPARE(int(message.channel), channel);
    QCOMPARE(int(message.value), value);
}

void TestProtocol::valueRoundTrip_data()
{
    QTest::addColumn<int>("parameter");
    QTest::addColumn<int>("value");

    QTest::newRow("zero") << 21 << 0;
    QTest::newRow("7-bit max") << 21 << 127;
    QTest::newRow("DelayTime 2400 (device default, two digits)") << 259 << 2400;
    QTest::newRow("DelayTime 13000 (max)") << 259 << 13000;
    QTest::newRow("negative pan -16") << 15 << -16;
    QTest::newRow("hardware MIX -63") << 352 << -63;
    QTest::newRow("int32 max") << 1 << 2147483647;
    QTest::newRow("int32 min") << 1 << int(-2147483647 - 1);
    QTest::newRow("highest id") << 0x3fff << 5;
}

void TestProtocol::valueRoundTrip()
{
    QFETCH(int, parameter);
    QFETCH(int, value);

    uint8_t out[URC_LENGTH_CHANGE];
    QCOMPARE(urc_encode_change(uint16_t(parameter), value, 3, out), int(URC_OK));
    for (size_t i = 1; i + 1 < sizeof out; ++i)
        QVERIFY2((out[i] & 0x80) == 0, "data byte with bit 7 set");

    const urc_message message = decode(raw(out, sizeof out));
    QCOMPARE(message.type, URC_MSG_CHANGE);
    QCOMPARE(int(message.parameter), parameter);
    QCOMPARE(int(message.channel), 3);
    QCOMPARE(int(message.value), value);
}

void TestProtocol::keepalive()
{
    uint8_t out[URC_LENGTH_KEEPALIVE];
    urc_encode_keepalive(out);
    QCOMPARE(raw(out, sizeof out), bytes({0xF0, 0x43, 0x10, 0x3E, 0x14, 0x00, 0x04, 0x02, 0xF7}));
    QCOMPARE(decode(raw(out, sizeof out)).type, URC_MSG_KEEPALIVE);
}

void TestProtocol::meterHeader()
{
    QByteArray packet = bytes({0xF0, 0x43, 0x10, 0x3E, 0x14, 0x02, 0x03});
    packet.append(QByteArray(URC_LENGTH_METER - packet.size() - 1, '\0'));
    packet.append(static_cast<char>(0xF7));
    QCOMPARE(decode(packet).type, URC_MSG_METER);

    urc_meter_level level{};
    QCOMPARE(urc_meter_decode(reinterpret_cast<const uint8_t*>(packet.constData()), size_t(packet.size()), 0, &level), int(URC_OK));
    QCOMPARE(level.current, int16_t(0));
    QCOMPARE(urc_meter_decode(reinterpret_cast<const uint8_t*>(packet.constData()), size_t(packet.size()) - 1, 0, &level), int(URC_ERR_ARGUMENT));
}

void TestProtocol::rejectsMalformed()
{
    const QByteArray good = bytes({0xF0, 0x43, 0x10, 0x3E, 0x14, 0x01, 0x04, 0x02, 0x00, 0x00, 0x42,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0B, 0xF7});
    QCOMPARE(decode(good).type, URC_MSG_REPLY);

    QByteArray highBit = good;
    highBit[18] = char(0x8B);
    QCOMPARE(decode(highBit).type, URC_MSG_UNKNOWN);

    QByteArray truncated = good.left(19);
    truncated.append(char(0xF7));
    QCOMPARE(decode(truncated.left(19)).type, URC_MSG_UNKNOWN);

    QByteArray noEnd = good;
    noEnd[19] = 0x00;
    QCOMPARE(decode(noEnd).type, URC_MSG_UNKNOWN);

    QByteArray otherManufacturer = good;
    otherManufacturer[1] = 0x41;
    QCOMPARE(decode(otherManufacturer).type, URC_MSG_UNKNOWN);

    // The top value digit may only carry 4 bits (32-bit value).
    QByteArray overflow = good;
    overflow[14] = 0x10;
    QCOMPARE(decode(overflow).type, URC_MSG_UNKNOWN);

    // A query is not a reply even with the same address.
    uint8_t query[URC_LENGTH_QUERY];
    urc_encode_query(66, 0, query);
    QCOMPARE(decode(raw(query, sizeof query)).type, URC_MSG_QUERY);
}

void TestProtocol::rejectsOutOfRangeAddresses()
{
    uint8_t change[URC_LENGTH_CHANGE];
    uint8_t query[URC_LENGTH_QUERY];
    QCOMPARE(urc_encode_change(0x4000, 0, 0, change), int(URC_ERR_RANGE));
    QCOMPARE(urc_encode_change(1, 0, 6, change), int(URC_ERR_RANGE));
    QCOMPARE(urc_encode_query(0x4000, 0, query), int(URC_ERR_RANGE));
    QCOMPARE(urc_encode_query(1, 6, query), int(URC_ERR_RANGE));
}

void TestProtocol::catalogRangesMatchDevice_data()
{
    QTest::addColumn<QString>("unit");
    QTest::addColumn<QString>("name");
    QTest::addColumn<int>("id");
    QTest::addColumn<int>("minimum");
    QTest::addColumn<int>("maximum");

    // Measured on UR22C: writes outside the range are clamped to these limits.
    QTest::newRow("ReverbType") << "mixer" << "ReverbType" << 65 << 0 << 3;
    QTest::newRow("ReverbTime") << "room" << "ReverbTime" << 66 << 0 << 69;
    QTest::newRow("Diffusion") << "room" << "Diffusion" << 67 << 0 << 10;
    QTest::newRow("InitialDelay") << "room" << "InitialDelay" << 68 << 0 << 127;
    QTest::newRow("HPF") << "room" << "HPF" << 69 << 0 << 52;
    QTest::newRow("LPF") << "room" << "LPF" << 70 << 34 << 60;
    QTest::newRow("RoomSize") << "room" << "RoomSize" << 71 << 0 << 31;
    QTest::newRow("HiRatio") << "room" << "HiRatio" << 72 << 1 << 10;
    QTest::newRow("LowRatio") << "room" << "LowRatio" << 73 << 1 << 14;
    QTest::newRow("Decay") << "room" << "Decay" << 74 << 0 << 63;
    QTest::newRow("LowFreq") << "room" << "LowFreq" << 76 << 1 << 59;
}

void TestProtocol::catalogRangesMatchDevice()
{
    QFETCH(QString, unit);
    QFETCH(QString, name);
    QFETCH(int, id);
    QFETCH(int, minimum);
    QFETCH(int, maximum);

    const urc_parameter* parameter = urc_find_parameter(unit.toLatin1().constData(), name.toLatin1().constData());
    QVERIFY(parameter);
    QCOMPARE(int(parameter->id), id);
    QCOMPARE(int(parameter->minimum), minimum);
    QCOMPARE(int(parameter->maximum), maximum);

    // Hall, Room and Plate address the same shared parameter.
    if (unit == QStringLiteral("room"))
        for (const char* other : {"hall", "plate"})
        {
            const urc_parameter* shared = urc_find_parameter(other, name.toLatin1().constData());
            QVERIFY(shared);
            QCOMPARE(int(shared->id), id);
        }
}

void TestProtocol::catalogDefaultsMatchDevicePresets_data()
{
    QTest::addColumn<QString>("unit");
    QTest::addColumn<QString>("name");
    QTest::addColumn<int>("deviceDefault");

    // Values the UR22C loads when ReverbType is switched to that type.
    const char* names[] = {"ReverbTime", "InitialDelay", "Decay", "RoomSize", "Diffusion",
                           "HPF", "LPF", "HiRatio", "LowRatio", "LowFreq"};
    const int hall[]  = {23, 2, 27, 29, 10, 4, 50, 8, 12, 32};
    const int room[]  = {6, 2, 15, 15, 8, 6, 47, 7, 11, 32};
    const int plate[] = {21, 2, 5, 18, 8, 12, 52, 9, 10, 32};
    for (int i = 0; i < 10; ++i)
    {
        QTest::addRow("hall %s", names[i]) << "hall" << names[i] << hall[i];
        QTest::addRow("room %s", names[i]) << "room" << names[i] << room[i];
        QTest::addRow("plate %s", names[i]) << "plate" << names[i] << plate[i];
    }
    QTest::newRow("delay Stereo") << "delay" << "Stereo" << 0;
    QTest::newRow("delay DelayTime") << "delay" << "DelayTime" << 2400;
    QTest::newRow("delay HighRatio") << "delay" << "HighRatio" << 8;
    QTest::newRow("delay Feedback") << "delay" << "Feedback" << 79;
}

void TestProtocol::catalogDefaultsMatchDevicePresets()
{
    QFETCH(QString, unit);
    QFETCH(QString, name);
    QFETCH(int, deviceDefault);

    const urc_parameter* parameter = urc_find_parameter(unit.toLatin1().constData(), name.toLatin1().constData());
    QVERIFY(parameter);

    // Known catalog discrepancies in urcontrol-c (reported upstream). The GUI
    // never writes catalog defaults, so these only affect "def" in the CLI.
    const QString tag = QString::fromLatin1(QTest::currentDataTag());
    if (tag == QStringLiteral("room HiRatio") || tag == QStringLiteral("room LowRatio"))
        QEXPECT_FAIL("", "urcontrol-c lists Room HiRatio/LowRatio defaults as 8/12; the UR22C preset loads 7/11", Continue);
    if (tag == QStringLiteral("delay Feedback"))
        QEXPECT_FAIL("", "urcontrol-c lists Delay Feedback default 80; the UR22C reads 79 (unconfirmed as preset)", Continue);

    QCOMPARE(int(parameter->default_value), deviceDefault);
}

QTEST_APPLESS_MAIN(TestProtocol)
#include "tst_protocol.moc"
