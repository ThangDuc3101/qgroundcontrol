#include "FailsafeTestSetupTest.h"

#include "Fact.h"
#include "FailsafeTestSetup.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "Vehicle.h"

#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

double FailsafeTestSetupTest::_value(const QString& name)
{
    return vehicle()->parameterManager()->getParameter(ParameterManager::defaultComponentId, name)->rawValue().toDouble();
}

void FailsafeTestSetupTest::_set(const QString& name, double value)
{
    QSignalSpy written(vehicle()->parameterManager(), &ParameterManager::_paramSetSuccess);
    vehicle()->parameterManager()->getParameter(ParameterManager::defaultComponentId, name)->setRawValue(value);
    QVERIFY(written.wait(TestTimeout::mediumMs()));
}

void FailsafeTestSetupTest::_wrongParametersAreCorrectedTest()
{
    FailsafeTestSetup setup;
    QVERIFY2(setup.applyBlockReason().isEmpty(), qPrintable(setup.applyBlockReason()));

    // MockLink starts with the PX4 defaults
    const QString wrong = setup.wrongParameters().join(QLatin1Char('\n'));
    QVERIFY2(wrong.contains(QStringLiteral("EKF2_NOAID_TOUT: 5000000 → 20000000")), qPrintable(wrong));
    QVERIFY(wrong.contains(QStringLiteral("COM_POS_FS_EPH: 5 → 20")));
    QVERIFY(wrong.contains(QStringLiteral("NAV_DLL_ACT")));
    // MockLink has no GPS loss orbit
    QVERIFY(setup.notes().join(QString()).contains(QStringLiteral("no GPS loss orbit")));

    QSignalSpy finished(&setup, &FailsafeTestSetup::applyFinished);
    const int sent = mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_PARAM_SET);
    const int count = setup.apply();
    QCOMPARE(count, static_cast<int>(wrong.count(QLatin1Char('\n')) + 1));
    // Not reported as correct before the vehicle has confirmed
    QVERIFY(!setup.checkBlockReason().isEmpty());
    QVERIFY(finished.wait(TestTimeout::mediumMs()));
    QVERIFY(finished.constFirst().constFirst().toStringList().isEmpty());
    QVERIFY(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_PARAM_SET) >= sent + count);
    QVERIFY(setup.checkBlockReason().isEmpty());
    QVERIFY(setup.wrongParameters().isEmpty());
    QCOMPARE(_value(QStringLiteral("EKF2_NOAID_TOUT")), 20000000.0);
    QCOMPARE(_value(QStringLiteral("COM_POS_FS_EPH")), 20.0);
    QCOMPARE(_value(QStringLiteral("NAV_DLL_ACT")), 2.0);
    QCOMPARE(_value(QStringLiteral("NAV_RCL_ACT")), 2.0);
    QCOMPARE(_value(QStringLiteral("COM_DISARM_PRFLT")), 60.0);
}

void FailsafeTestSetupTest::_acceptedValuesAreKeptTest()
{
    // Higher limits and disabled features do not prevent the tests
    _set(QStringLiteral("COM_POS_FS_EPH"), 50);
    _set(QStringLiteral("COM_DISARM_PRFLT"), -1);

    FailsafeTestSetup setup;
    QSignalSpy finished(&setup, &FailsafeTestSetup::applyFinished);
    (void) setup.apply();
    QVERIFY(finished.wait(TestTimeout::mediumMs()));
    QCOMPARE(_value(QStringLiteral("COM_POS_FS_EPH")), 50.0);
    QCOMPARE(_value(QStringLiteral("COM_DISARM_PRFLT")), -1.0);
}

void FailsafeTestSetupTest::_armedVehicleIsNotChangedTest()
{
    mockLink()->setArmed(true);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->armed(), TestTimeout::mediumMs());

    FailsafeTestSetup setup;
    QVERIFY(!setup.wrongParameters().isEmpty());
    QVERIFY(!setup.applyBlockReason().isEmpty());
    QCOMPARE(setup.apply(), 0);
    QCOMPARE(_value(QStringLiteral("COM_POS_FS_EPH")), 5.0);
}

void FailsafeTestSetupTest::_unconfirmedWriteIsReportedTest()
{
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("Parameter write failed"));
    mockLink()->setParamSetFailureMode(MockLink::FailParamSetNoAck);

    FailsafeTestSetup setup;
    QSignalSpy finished(&setup, &FailsafeTestSetup::applyFinished);
    QSignalSpy reread(vehicle()->parameterManager(), &ParameterManager::_paramRequestReadSuccess);
    const int count = setup.apply();
    QVERIFY(count > 0);
    QVERIFY(finished.wait(TestTimeout::longMs()));
    QCOMPARE(static_cast<int>(finished.constFirst().constFirst().toStringList().size()), count);
    // A failed write is followed by reading the parameter again
    QTRY_VERIFY_WITH_TIMEOUT(reread.size() >= count, TestTimeout::longMs());
}

UT_REGISTER_TEST(FailsafeTestSetupTest, TestLabel::Integration, TestLabel::AnalyzeView, TestLabel::Vehicle)
