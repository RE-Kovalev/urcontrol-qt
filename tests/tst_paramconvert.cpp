// Unit tests for raw to display conversions (paramconvert.cpp).
// Expected values come from dspMixFx readings; see docs/PROTOCOL.md.

#include <QtTest>

#include "paramconvert.h"

using namespace ParamConvert;

class TestParamConvert : public QObject
{
    Q_OBJECT

private slots:
    void reverbTimeKnownPoints();
    void reverbTimeDependsOnRoomSizeAndType();
    void reverbTimeUnknownShowsStep();
    void reverbTypeNames();
};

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

QTEST_APPLESS_MAIN(TestParamConvert)
#include "tst_paramconvert.moc"
