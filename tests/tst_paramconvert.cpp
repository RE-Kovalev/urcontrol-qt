// Unit tests for raw <-> display conversions (paramconvert.cpp).
// Expected values come from dspMixFx readings; see docs/PROTOCOL.md.

#include <QtTest>

#include "paramconvert.h"

using namespace ParamConvert;

class TestParamConvert : public QObject
{
    Q_OBJECT

private slots:
    void volumeMatchesEveryCalibrationPoint();
    void volumeTextFormatting_data();
    void volumeTextFormatting();
    void volumeIsNotLinear();
    void volumeIsMonotonic();
    void volumeConfidence();
    void volumeClampsOutOfRange();
    void reverbTimeKnownPoints();
    void reverbTimeDependsOnRoomSizeAndType();
    void reverbTimeUnknownShowsStep();
    void reverbTypeNames();
    void pan();
};

void TestParamConvert::volumeMatchesEveryCalibrationPoint()
{
    for (const CalibrationPoint& point : volumeCalibration())
    {
        const Level level = volumeLevel(point.raw);
        QVERIFY2(!level.minusInfinity, qPrintable(QString::number(point.raw)));
        QCOMPARE(level.db, point.value);
        QCOMPARE(level.confidence, Confidence::Verified);
    }
}

void TestParamConvert::volumeTextFormatting_data()
{
    QTest::addColumn<int>("raw");
    QTest::addColumn<QString>("text");

    // Values as dspMixFx displays them.
    QTest::newRow("Input 2 send") << 47 << "-18.00 dB";
    QTest::newRow("REV-X return") << 59 << "-12.00 dB";
    QTest::newRow("Input 1 send") << 79 << "-6.00 dB";
    QTest::newRow("Voice fader") << 80 << "-5.75 dB";
    QTest::newRow("Music fader") << 88 << "-3.75 dB";
    QTest::newRow("unity") << 103 << "0.00 dB";
    QTest::newRow("max (library anchor)") << 127 << "6.00 dB";
    QTest::newRow("break point") << 63 << "-10.00 dB";
    QTest::newRow("silence") << 0 << "-inf dB";
    QTest::newRow("unverified range is marked") << 30 << "~-33.00 dB";
    QTest::newRow("library anchor, still unverified") << 1 << "~-74.00 dB";
}

void TestParamConvert::volumeTextFormatting()
{
    QFETCH(int, raw);
    QFETCH(QString, text);
    QCOMPARE(volumeText(raw), text);
}

void TestParamConvert::volumeIsNotLinear()
{
    // A single linear fit through 79 (-6 dB) and 103 (0 dB) would put 47 at
    // -14 dB; dspMixFx shows -18 dB. Guard against regressing to linear.
    QCOMPARE(volumeLevel(47).db, -18.0);
    QVERIFY(volumeLevel(79).db - volumeLevel(78).db < volumeLevel(48).db - volumeLevel(47).db);
}

void TestParamConvert::volumeIsMonotonic()
{
    double previous = -1000.0;
    for (int raw = 1; raw <= kVolumeMax; ++raw)
    {
        const double db = volumeLevel(raw).db;
        QVERIFY2(db > previous, qPrintable(QString::number(raw)));
        previous = db;
    }
}

void TestParamConvert::volumeConfidence()
{
    QCOMPARE(volumeLevel(103).confidence, Confidence::Verified);
    QCOMPARE(volumeLevel(100).confidence, Confidence::Inferred);
    QCOMPARE(volumeLevel(50).confidence, Confidence::Inferred);
    QCOMPARE(volumeLevel(46).confidence, Confidence::Unverified);
    QCOMPARE(volumeLevel(10).confidence, Confidence::Unverified);
}

void TestParamConvert::volumeClampsOutOfRange()
{
    QCOMPARE(volumeLevel(500).db, volumeLevel(127).db);
    QVERIFY(volumeLevel(-3).minusInfinity);
}

void TestParamConvert::reverbTimeKnownPoints()
{
    QCOMPARE(reverbTimeSeconds(Room, 11, 15), std::optional<double>(1.21));
    QCOMPARE(reverbTimeSeconds(Room, 6, 15), std::optional<double>(0.780));
    QCOMPARE(reverbTimeText(Room, 11, 15), QStringLiteral("1.21 s"));
    QCOMPARE(reverbTimeText(Room, 6, 15), QStringLiteral("0.780 s"));
}

void TestParamConvert::reverbTimeDependsOnRoomSizeAndType()
{
    // Same raw TIME means different seconds for another room size or type:
    // never reuse a point across them.
    QCOMPARE(reverbTimeSeconds(Room, 11, 16), std::nullopt);
    QCOMPARE(reverbTimeSeconds(Hall, 11, 15), std::nullopt);
    QCOMPARE(reverbTimeSeconds(Plate, 6, 15), std::nullopt);
}

void TestParamConvert::reverbTimeUnknownShowsStep()
{
    QCOMPARE(reverbTimeText(Hall, 23, 29), QStringLiteral("step 23"));
}

void TestParamConvert::reverbTypeNames()
{
    QCOMPARE(reverbTypeName(Hall), QStringLiteral("Hall"));
    QCOMPARE(reverbTypeName(Room), QStringLiteral("Room"));
    QCOMPARE(reverbTypeName(Plate), QStringLiteral("Plate"));
    QCOMPARE(reverbTypeName(Delay), QStringLiteral("Delay"));
}

void TestParamConvert::pan()
{
    QCOMPARE(panText(0), QStringLiteral("C"));
    QCOMPARE(panText(-16), QStringLiteral("L16"));
    QCOMPARE(panText(5), QStringLiteral("R5"));
}

QTEST_APPLESS_MAIN(TestParamConvert)
#include "tst_paramconvert.moc"
