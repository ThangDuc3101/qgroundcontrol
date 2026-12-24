#pragma once

#include "BaseClasses/VehicleTest.h"

class MAVLinkConsoleController;

/// Tests the GPS off/on switch and its automatic turn on against a scripted PX4 shell
class MAVLinkConsoleGpsSwitchTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void init() override;
    void _turnOnByUserTest();
    void _turnsOnAutomaticallyTest();
    void _countdownStopsWhenTurnedOnTest();
    void _reconnectAfterTimeoutTest();
    void _unhealthyGpsIsNotTurnedOffTest();
    void _onRetriesUntilHealthyTest();
    void _failsafeReportedTest();
    void _supportedVersionsTest();
    void _warnsWhenModeDoesNotNeedGpsTest();

private:
    /// @return The last count shell commands, oldest first
    QStringList _lastCommands(MAVLinkConsoleController& controller, int count);
    /// Answers the last shell command with the given output followed by the command's marker
    void _reply(MAVLinkConsoleController& controller, const QString& output);
    void _turnOff(MAVLinkConsoleController& controller);
    void _sendFailsafeHeartbeat();
};
