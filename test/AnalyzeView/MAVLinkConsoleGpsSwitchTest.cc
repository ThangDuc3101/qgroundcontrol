#include "MAVLinkConsoleGpsSwitchTest.h"

#include "MAVLinkConsoleController.h"
#include "MockLink.h"
#include "Vehicle.h"

#include <QtCore/QElapsedTimer>

namespace {
const QString kHealthy = QStringLiteral(
    "INFO  [gps] Main GPS\nINFO  [gps] protocol: UBX\nINFO  [gps] status: OK, port: /dev/ttyS0, baudrate: 115200\n");
const QString kNotHealthy = QStringLiteral(
    "INFO  [gps] Main GPS\nINFO  [gps] protocol: UBX\nINFO  [gps] status: NOT OK, port: /dev/ttyS0, baudrate: "
    "115200\n");
const QString kStopped = QStringLiteral("INFO  [module] not running\n");
}  // namespace

void MAVLinkConsoleGpsSwitchTest::init()
{
    VehicleTest::init();
    QVERIFY(vehicle());
    // The GPS switch only supports the PX4 releases it was checked against
    vehicle()->setFirmwareVersion(1, 15, 4);
}

QStringList MAVLinkConsoleGpsSwitchTest::_lastCommands(MAVLinkConsoleController& controller, int count)
{
    QStringList commands;
    for (int i = 0; i < count; ++i) {
        commands.prepend(controller.historyUp(QString()));
    }
    for (int i = 0; i < count; ++i) {
        (void) controller.historyDown(QString());
    }
    return commands;
}

void MAVLinkConsoleGpsSwitchTest::_reply(MAVLinkConsoleController& controller, const QString& output)
{
    // NSH skips the rest of a ";" line after a failed command, so the marker needs a line of its own
    const QString command = _lastCommands(controller, 1).constFirst();
    QVERIFY2(command.startsWith(QStringLiteral("echo ")), qPrintable(command));
    const QString marker = command.section(QStringLiteral("echo "), 1).trimmed();
    QVERIFY2(!marker.isEmpty(), qPrintable(command));
    const QString response =
        QStringLiteral("nsh> ") + command + QLatin1Char('\n') + output + marker + QLatin1Char('\n');
    Vehicle* const currentVehicle = vehicle();
    emit currentVehicle->mavlinkSerialControl(SERIAL_CONTROL_DEV_SHELL, 0, 0, 0, response.toUtf8());
}

void MAVLinkConsoleGpsSwitchTest::_turnOff(MAVLinkConsoleController& controller)
{
    QTRY_VERIFY_WITH_TIMEOUT(controller.gpsBenchAvailable(), TestTimeout::mediumMs());
    controller.turnGpsOff();
    QVERIFY(controller.gpsBenchBusy());
    _reply(controller, kHealthy);
    QVERIFY(controller.gpsOff());
    QCOMPARE(_lastCommands(controller, 3).first(2), QStringList({QStringLiteral("gps stop"), QStringLiteral("gps status")}));
    _reply(controller, kStopped);
    QVERIFY(controller.gpsOff());
    QVERIFY2(controller.gpsBenchStatus().contains(QStringLiteral("GPS is OFF")), qPrintable(controller.gpsBenchStatus()));
}

void MAVLinkConsoleGpsSwitchTest::_sendFailsafeHeartbeat()
{
    mavlink_message_t msg{};
    (void) mavlink_msg_heartbeat_pack_chan(
        vehicle()->id(), vehicle()->defaultComponentId(), mockLink()->outgoingMavlinkChannel(), &msg,
        MAV_TYPE_QUADROTOR, MAV_AUTOPILOT_PX4, MAV_MODE_FLAG_SAFETY_ARMED | MAV_MODE_FLAG_CUSTOM_MODE_ENABLED, 0,
        MAV_STATE_CRITICAL);
    mockLink()->respondWithMavlinkMessage(msg);
}

void MAVLinkConsoleGpsSwitchTest::_turnOnByUserTest()
{
    MAVLinkConsoleController controller;
    _turnOff(controller);

    // GPS is not restarted right away, neither onboard nor from here
    const QString lastCommands = _lastCommands(controller, 5).join(QLatin1Char('\n'));
    QVERIFY(!lastCommands.contains(QStringLiteral("gps start")));
    QVERIFY(!lastCommands.contains(QStringLiteral("sleep")));

    controller.turnGpsOn();
    QVERIFY(controller.gpsBenchBusy());
    _reply(controller, kHealthy);
    QVERIFY(!controller.gpsBenchBusy());
    QVERIFY(!controller.gpsOff());
    // The restart uses the port and baud rate read before the driver was stopped
    QCOMPARE(_lastCommands(controller, 3).constFirst(), QStringLiteral("gps start -d /dev/ttyS0 -b 115200 -p ubx"));
}

void MAVLinkConsoleGpsSwitchTest::_turnsOnAutomaticallyTest()
{
    MAVLinkConsoleController controller;
    QElapsedTimer elapsed;
    elapsed.start();
    _turnOff(controller);
    QVERIFY(!controller.gpsOnRequested());

    // First the user is asked, GPS is still off
    QTRY_VERIFY_WITH_TIMEOUT(controller.gpsOnRequested(), 13000);
    QVERIFY2(elapsed.elapsed() >= 9000, qPrintable(QString::number(elapsed.elapsed())));
    QVERIFY(controller.gpsOff());
    QCOMPARE(controller.gpsAutoOnSecs(), 5);
    QVERIFY(!_lastCommands(controller, 3).join(QLatin1Char('\n')).contains(QStringLiteral("gps start")));

    // Without a reaction GPS is turned on
    QTRY_VERIFY_WITH_TIMEOUT(!controller.gpsOff(), 8000);
    QVERIFY2(elapsed.elapsed() >= 14000, qPrintable(QString::number(elapsed.elapsed())));
    QVERIFY(controller.gpsBenchBusy());
    QVERIFY(!controller.gpsOnRequested());
    QVERIFY2(controller.gpsBenchStatus().contains(QStringLiteral("automatically")), qPrintable(controller.gpsBenchStatus()));
    QCOMPARE(_lastCommands(controller, 3).constFirst(), QStringLiteral("gps start -d /dev/ttyS0 -b 115200 -p ubx"));
    _reply(controller, kHealthy);
    QVERIFY(!controller.gpsBenchBusy());
}

void MAVLinkConsoleGpsSwitchTest::_countdownStopsWhenTurnedOnTest()
{
    MAVLinkConsoleController controller;
    _turnOff(controller);
    QTRY_VERIFY_WITH_TIMEOUT(controller.gpsAutoOnSecs() <= 13, TestTimeout::mediumMs());
    controller.turnGpsOn();
    _reply(controller, kHealthy);
    QVERIFY(!controller.gpsBenchBusy());

    // The next test starts with the full time again
    _turnOff(controller);
    QVERIFY2(controller.gpsAutoOnSecs() >= 14, qPrintable(QString::number(controller.gpsAutoOnSecs())));
    QVERIFY(!controller.gpsOnRequested());
}

void MAVLinkConsoleGpsSwitchTest::_reconnectAfterTimeoutTest()
{
    MAVLinkConsoleController controller;
    _turnOff(controller);
    Vehicle* const lostVehicle = vehicle();

    // The time expires while the vehicle is gone
    QVERIFY(QMetaObject::invokeMethod(&controller, "_setActiveVehicle", Q_ARG(Vehicle*, nullptr)));
    QTRY_VERIFY_WITH_TIMEOUT(!controller.gpsOff(), 18000);
    QVERIFY(controller.gpsBenchBusy());

    // The command is sent without a click once the vehicle is back
    const int sent = mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SERIAL_CONTROL);
    QVERIFY(QMetaObject::invokeMethod(&controller, "_setActiveVehicle", Q_ARG(Vehicle*, lostVehicle)));
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SERIAL_CONTROL) >= sent + 2,
                             TestTimeout::longMs());
    _reply(controller, kHealthy);
    QVERIFY(!controller.gpsBenchBusy());
}

void MAVLinkConsoleGpsSwitchTest::_unhealthyGpsIsNotTurnedOffTest()
{
    MAVLinkConsoleController controller;
    QTRY_VERIFY_WITH_TIMEOUT(controller.gpsBenchAvailable(), TestTimeout::mediumMs());
    controller.turnGpsOff();
    _reply(controller, kNotHealthy);
    QVERIFY(!controller.gpsOff());
    QVERIFY(!controller.gpsBenchBusy());
    QVERIFY(!_lastCommands(controller, 2).contains(QStringLiteral("gps stop")));
}

void MAVLinkConsoleGpsSwitchTest::_onRetriesUntilHealthyTest()
{
    MAVLinkConsoleController controller;
    _turnOff(controller);
    controller.turnGpsOn();

    _reply(controller, kNotHealthy);
    QVERIFY(controller.gpsBenchBusy());

    // The command is repeated without another click
    const int sent = mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SERIAL_CONTROL);
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SERIAL_CONTROL) >= sent + 2,
                             TestTimeout::longMs());
    _reply(controller, kHealthy);
    QVERIFY(!controller.gpsBenchBusy());
}

void MAVLinkConsoleGpsSwitchTest::_failsafeReportedTest()
{
    mockLink()->setArmed(true);
    MAVLinkConsoleController controller;
    _turnOff(controller);
    QTRY_VERIFY_WITH_TIMEOUT(controller.gpsBenchStatus().contains(QStringLiteral("no failsafe yet")),
                             TestTimeout::mediumMs());
    _sendFailsafeHeartbeat();
    QTRY_VERIFY_WITH_TIMEOUT(controller.gpsBenchStatus().contains(QStringLiteral("FAILSAFE reported")),
                             TestTimeout::mediumMs());
    QVERIFY(controller.gpsOff());
}

void MAVLinkConsoleGpsSwitchTest::_supportedVersionsTest()
{
    MAVLinkConsoleController controller;
    QTRY_VERIFY_WITH_TIMEOUT(controller.gpsBenchAvailable(), TestTimeout::mediumMs());
    vehicle()->setFirmwareVersion(1, 17, 0);
    QVERIFY(controller.gpsBenchAvailable());
    vehicle()->setFirmwareVersion(1, 16, 0);
    QVERIFY(controller.gpsBenchBlockReason().contains(QStringLiteral("1.16")));
}

void MAVLinkConsoleGpsSwitchTest::_warnsWhenModeDoesNotNeedGpsTest()
{
    MAVLinkConsoleController controller;
    QTRY_VERIFY_WITH_TIMEOUT(controller.gpsBenchAvailable(), TestTimeout::mediumMs());
    QVERIFY(controller.gpsOffWarning().contains(QStringLiteral("disarmed")));

    // MockLink starts in Manual mode
    mockLink()->setArmed(true);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->armed(), TestTimeout::mediumMs());
    QVERIFY2(controller.gpsOffWarning().contains(QStringLiteral("does not need GPS")),
             qPrintable(controller.gpsOffWarning()));
}

UT_REGISTER_TEST(MAVLinkConsoleGpsSwitchTest, TestLabel::Integration, TestLabel::AnalyzeView, TestLabel::Vehicle)
