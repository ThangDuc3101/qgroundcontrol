#include "MultiVehicleManagerTest.h"

#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

void MultiVehicleManagerTest::_testDuplicateAllLinksRemoved()
{
    // The duplicate delivery must hit the not-found guard and warn instead of
    // double-scheduling vehicle deletion.
    expectLogMessage("Vehicle.MultiVehicleManager", QtWarningMsg,
                     QRegularExpression("Vehicle not found in map!"));

    // The forced deletion below bypasses the normal closeVehicle link-release path, so
    // the MockLink teardown warns about a leftover vehicle reference.
    ignoreLogMessage("Comms.LinkInterface", QtWarningMsg,
                     QRegularExpression("still have vehicle references:"));

    Vehicle* vehicle = this->vehicle();
    QVERIFY(vehicle);

    // Stop heartbeats so a new vehicle isn't created after this one is removed
    simulateCommLoss(true);

    QSignalSpy destroyedSpy(vehicle, &QObject::destroyed);
    QVERIFY(destroyedSpy.isValid());

    // Simulate the race from issue #13251 crash 2: allLinksRemoved delivered twice for
    // the same vehicle.
    VehicleLinkManager* vehicleLinkManager = vehicle->vehicleLinkManager();
    QVERIFY(vehicleLinkManager);
    emit vehicleLinkManager->allLinksRemoved(vehicle);
    emit vehicleLinkManager->allLinksRemoved(vehicle);

    // The duplicate delivery must have hit the not-found guard
    verifyExpectedLogMessage();

    QTRY_COMPARE_WITH_TIMEOUT(destroyedSpy.count(), 1, TestTimeout::longMs());
    QVERIFY(!MultiVehicleManager::instance()->activeVehicle());

    // The vehicle is already gone but the MockLink is still connected. Disconnect it
    // ourselves so the base class cleanup (which waits for a vehicle removal) doesn't
    // time out.
    _vehicle = nullptr;
    if (_mockLink) {
        _mockLink->disconnect();
        _mockLink = nullptr;
    }
    settleEventLoopForCleanup();
}

void MultiVehicleManagerTest::_testDatalinkStaysOffUntilTurnedOn()
{
    MultiVehicleManager *const manager = MultiVehicleManager::instance();
    QVERIFY(waitForParametersReady());

    // While disarmed there is no failsafe, and PX4 would refuse to arm without a datalink
    QVERIFY(manager->datalinkTestBlockReason().contains(QStringLiteral("Arm the vehicle first")));
    manager->startDatalinkTest();
    QVERIFY(!manager->datalinkTestActive());

    mockLink()->setArmed(true);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->armed(), TestTimeout::mediumMs());
    QVERIFY2(manager->datalinkTestBlockReason().isEmpty(), qPrintable(manager->datalinkTestBlockReason()));
    // Armed on the ground, PX4 disarms before COM_DL_LOSS_T has passed
    QVERIFY(manager->datalinkTestWarning().contains(QStringLiteral("COM_DISARM_PRFLT")));

    manager->startDatalinkTest();
    QVERIFY(manager->datalinkTestActive());
    QTRY_VERIFY_WITH_TIMEOUT(manager->datalinkTestStatus().contains(QStringLiteral("OFF for 1 s")), TestTimeout::mediumMs());
    mockLink()->clearReceivedMavlinkMessageCounts();
    QTRY_VERIFY_WITH_TIMEOUT(manager->datalinkTestStatus().contains(QStringLiteral("OFF for 4 s")), TestTimeout::longMs());
    QCOMPARE(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_HEARTBEAT), 0);
    QVERIFY(manager->datalinkTestActive());

    manager->stopDatalinkTest();
    QVERIFY(!manager->datalinkTestActive());
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_HEARTBEAT) > 0, TestTimeout::mediumMs());
}

void MultiVehicleManagerTest::_testDatalinkFailsafeReported()
{
    MultiVehicleManager *const manager = MultiVehicleManager::instance();
    QVERIFY(waitForParametersReady());
    mockLink()->setArmed(true);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->armed(), TestTimeout::mediumMs());

    manager->startDatalinkTest();
    QTRY_VERIFY_WITH_TIMEOUT(manager->datalinkTestStatus().contains(QStringLiteral("OFF for")), TestTimeout::mediumMs());

    mavlink_message_t msg{};
    (void) mavlink_msg_heartbeat_pack_chan(vehicle()->id(), vehicle()->defaultComponentId(),
                                           mockLink()->outgoingMavlinkChannel(), &msg, MAV_TYPE_QUADROTOR,
                                           MAV_AUTOPILOT_PX4,
                                           MAV_MODE_FLAG_SAFETY_ARMED | MAV_MODE_FLAG_CUSTOM_MODE_ENABLED, 0,
                                           MAV_STATE_CRITICAL);
    mockLink()->respondWithMavlinkMessage(msg);
    QTRY_VERIFY_WITH_TIMEOUT(manager->datalinkTestStatus().contains(QStringLiteral("FAILSAFE reported")), TestTimeout::mediumMs());
    QVERIFY(manager->datalinkTestActive());
    manager->stopDatalinkTest();
}

UT_REGISTER_TEST(MultiVehicleManagerTest, TestLabel::Integration, TestLabel::Vehicle)
