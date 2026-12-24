import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView

ColumnLayout {
    spacing: ScreenTools.defaultFontPixelHeight / 2

    TerrainProgress {
        Layout.fillWidth: true
    }

    Rectangle {
        id: gpsTestPanel
        objectName: "gpsTestPanel"
        Layout.alignment: Qt.AlignRight
        Layout.topMargin: ScreenTools.defaultFontPixelHeight / 2
        Layout.rightMargin: ScreenTools.defaultFontPixelHeight / 2
        implicitWidth: Math.max(_expanded ? ScreenTools.defaultFontPixelWidth * 23 : 0, gpsTestContents.implicitWidth + _padding * 2)
        implicitHeight: gpsTestContents.implicitHeight + _padding * 2
        color: gpsPalette.window
        border.color: gpsPalette.groupBorder
        border.width: 1
        radius: ScreenTools.defaultBorderRadius

        readonly property real _padding: ScreenTools.defaultFontPixelHeight * 0.65
        readonly property var activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
        readonly property string _expandedSettingsKey: "GPSTestPanelExpanded"
        // The buttons that end a running test must stay reachable
        readonly property bool _testRunning: gpsBenchController.gpsOff || gpsBenchController.gpsBenchBusy || vehicleManager.datalinkTestActive
        readonly property bool _expanded: _userExpanded || _testRunning
        property bool _userExpanded: QGroundControl.loadBoolGlobalSetting(_expandedSettingsKey, false)

        function toggleExpanded() {
            if (!_testRunning) {
                _userExpanded = !_userExpanded
                QGroundControl.saveBoolGlobalSetting(_expandedSettingsKey, _userExpanded)
            }
        }

        QGCPalette { id: gpsPalette }
        MAVLinkConsoleController { id: gpsBenchController }
        FailsafeTestSetup {
            id: failsafeTestSetup
            onApplyFinished: (failed) => {
                if (failed.length) {
                    QGroundControl.showMessageDialog(gpsTestPanel, qsTr("Test Parameters"),
                                                     qsTr("NOT changed, the vehicle did not confirm: %1. Check the connection and try again.").arg(failed.join(", ")))
                } else {
                    gpsTestPanel.checkTestParameters()
                }
            }
        }

        readonly property var vehicleManager: QGroundControl.multiVehicleManager

        function warningText(warning) {
            return warning.length ? "\n\n" + qsTr("NOTE: %1").arg(warning) : ""
        }

        function checkTestParameters() {
            const title = qsTr("Test Parameters")
            const checkBlocked = failsafeTestSetup.checkBlockReason()
            if (checkBlocked.length) {
                QGroundControl.showMessageDialog(gpsTestPanel, title, checkBlocked)
                return
            }
            const wrong = failsafeTestSetup.wrongParameters()
            const notes = failsafeTestSetup.notes()
            const notesText = notes.length ? "\n\n" + notes.join("\n") : ""
            if (wrong.length === 0) {
                QGroundControl.showMessageDialog(gpsTestPanel, title, qsTr("All test parameters are correct.") + notesText)
                return
            }
            const applyBlocked = failsafeTestSetup.applyBlockReason()
            if (applyBlocked.length) {
                QGroundControl.showMessageDialog(gpsTestPanel, title, wrong.join("\n") + notesText + "\n\n" + applyBlocked)
                return
            }
            QGroundControl.showMessageDialog(gpsTestPanel, title,
                                             qsTr("Change these parameters on the vehicle?") + "\n\n" + wrong.join("\n") + notesText,
                                             Dialog.Cancel | Dialog.Ok,
                                             function() { failsafeTestSetup.apply() })
        }

        function startDatalinkTest() {
            const reason = vehicleManager.datalinkTestBlockReason()
            if (reason.length) {
                QGroundControl.showMessageDialog(gpsTestPanel, qsTr("Datalink Test"), reason)
                return
            }
            QGroundControl.showMessageDialog(gpsTestPanel,
                                             qsTr("Datalink Test"),
                                             qsTr("Turn the datalink OFF until you turn it on again? The vehicle should enter failsafe after about %1 seconds, hold for %2 seconds and then perform: %3. Keep the RC transmitter in hand, close other ground stations, and be ready to switch flight modes.")
                                                 .arg(vehicleManager.datalinkTestDetectSecs()).arg(vehicleManager.datalinkTestHoldSecs()).arg(vehicleManager.datalinkTestAction())
                                                 + warningText(vehicleManager.datalinkTestWarning()),
                                             Dialog.Cancel | Dialog.Ok,
                                             function() { gpsTestPanel.vehicleManager.startDatalinkTest() })
        }

        function startGpsTest() {
            QGroundControl.showMessageDialog(gpsTestPanel,
                                             qsTr("GPS Test"),
                                             (activeVehicle && activeVehicle.armed
                                                 ? qsTr("VEHICLE IS ARMED. Turn GPS OFF? After 10 seconds you are asked to turn it on again, after 15 seconds it is turned on automatically. Position, Hold and Return will not be available and the vehicle may drift or descend. If the radio link is lost, GPS STAYS OFF until the link is back. Keep the RC transmitter in hand and be ready to fly in Altitude or Stabilized mode.")
                                                 : qsTr("Turn GPS OFF? After 10 seconds you are asked to turn it on again, after 15 seconds it is turned on automatically. Keep propellers removed until GPS recovery is confirmed."))
                                                 + warningText(gpsBenchController.gpsOffWarning()),
                                             Dialog.Cancel | Dialog.Ok,
                                             function() { gpsBenchController.turnGpsOff() })
        }

        // Keeps clicks away from the map, and makes the whole header clickable
        MouseArea {
            anchors.fill: parent
            onClicked: (mouse) => {
                if (mouse.y < gpsTestPanel._padding * 2 + gpsTestHeader.height) {
                    gpsTestPanel.toggleExpanded()
                }
            }
        }

        ColumnLayout {
            id: gpsTestContents
            anchors.fill: parent
            anchors.margins: gpsTestPanel._padding
            spacing: ScreenTools.defaultFontPixelHeight / 3

            RowLayout {
                id: gpsTestHeader
                objectName: "gpsTestHeader"
                Layout.fillWidth: true
                spacing: ScreenTools.defaultFontPixelWidth

                QGCLabel {
                    text: qsTr("GPS Test")
                    font.bold: true
                    Layout.fillWidth: true
                }
                Rectangle {
                    Layout.alignment: Qt.AlignVCenter
                    implicitWidth: ScreenTools.defaultFontPixelHeight * 0.55
                    implicitHeight: implicitWidth
                    radius: implicitWidth / 2
                    color: gpsBenchController.gpsOff ? gpsPalette.colorRed
                           : gpsBenchController.gpsBenchBusy ? gpsPalette.colorYellow
                           : (gpsBenchController.gpsBenchAvailable ? gpsPalette.colorGreen : gpsPalette.text)
                }
                QGCColoredImage {
                    Layout.alignment: Qt.AlignVCenter
                    implicitWidth: ScreenTools.defaultFontPixelHeight
                    implicitHeight: implicitWidth
                    sourceSize.height: height
                    source: gpsTestPanel._expanded ? "/InstrumentValueIcons/cheveron-up.svg" : "/InstrumentValueIcons/cheveron-down.svg"
                    color: gpsPalette.text
                    opacity: gpsTestPanel._testRunning ? 0.3 : 1
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: gpsTestContents.spacing
                visible: gpsTestPanel._expanded

                QGCLabel {
                    Layout.fillWidth: true
                    text: gpsTestPanel.activeVehicle && gpsTestPanel.activeVehicle.armed
                          ? qsTr("ARMED · in-flight test")
                          : qsTr("DISARMED · bench test")
                    opacity: 0.75
                    font.pointSize: ScreenTools.smallFontPointSize
                }

                QGCButton {
                    objectName: "testParametersButton"
                    Layout.fillWidth: true
                    text: qsTr("CHECK PARAMETERS")
                    enabled: gpsTestPanel.vehicleManager.parameterReadyVehicleAvailable
                    onClicked: gpsTestPanel.checkTestParameters()
                }

                Rectangle {
                    objectName: "gpsOnRequest"
                    Layout.fillWidth: true
                    implicitHeight: gpsOnRequestLabel.implicitHeight + ScreenTools.defaultFontPixelHeight / 2
                    color: gpsPalette.colorRed
                    radius: ScreenTools.defaultBorderRadius
                    visible: gpsBenchController.gpsOnRequested

                    QGCLabel {
                        id: gpsOnRequestLabel
                        anchors.centerIn: parent
                        width: parent.width - ScreenTools.defaultFontPixelWidth
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        font.bold: true
                        color: "white"
                        text: qsTr("Turn GPS on now! Automatic in %1 s").arg(gpsBenchController.gpsAutoOnSecs)
                    }
                }

                QGCButton {
                    id: gpsTestButton
                    objectName: "gpsTestButton"
                    Layout.fillWidth: true
                    text: gpsBenchController.gpsOnRequested ? qsTr("TURN GPS ON NOW (%1)").arg(gpsBenchController.gpsAutoOnSecs)
                          : gpsBenchController.gpsOff ? qsTr("TURN GPS ON (%1)").arg(gpsBenchController.gpsAutoOnSecs)
                          : (gpsBenchController.gpsBenchBusy ? qsTr("Please wait…") : qsTr("TURN GPS OFF"))
                    enabled: gpsBenchController.gpsOff
                             || (gpsBenchController.gpsBenchAvailable && !gpsBenchController.gpsBenchBusy)
                    primary: gpsBenchController.gpsOff
                    onClicked: gpsBenchController.gpsOff ? gpsBenchController.turnGpsOn() : gpsTestPanel.startGpsTest()
                }

                QGCButton {
                    objectName: "datalinkTestButton"
                    Layout.fillWidth: true
                    text: gpsTestPanel.vehicleManager.datalinkTestActive
                          ? qsTr("TURN DATALINK ON")
                          : qsTr("TURN DATALINK OFF")
                    enabled: gpsTestPanel.vehicleManager.datalinkTestActive
                             || gpsTestPanel.vehicleManager.parameterReadyVehicleAvailable
                    primary: gpsTestPanel.vehicleManager.datalinkTestActive
                    onClicked: {
                        if (gpsTestPanel.vehicleManager.datalinkTestActive) {
                            gpsTestPanel.vehicleManager.stopDatalinkTest()
                        } else {
                            gpsTestPanel.startDatalinkTest()
                        }
                    }
                }

                QGCLabel {
                    Layout.fillWidth: true
                    Layout.maximumWidth: ScreenTools.defaultFontPixelWidth * 24
                    wrapMode: Text.WordWrap
                    font.pointSize: ScreenTools.smallFontPointSize
                    visible: text.length > 0
                    text: gpsTestPanel.vehicleManager.datalinkTestStatus
                }

                QGCLabel {
                    Layout.fillWidth: true
                    Layout.maximumWidth: ScreenTools.defaultFontPixelWidth * 24
                    wrapMode: Text.WordWrap
                    font.pointSize: ScreenTools.smallFontPointSize
                    text: gpsBenchController.gpsBenchStatus.length ? gpsBenchController.gpsBenchStatus
                          : (gpsBenchController.gpsBenchAvailable ? qsTr("Ready to check GPS")
                                                                : gpsBenchController.gpsBenchBlockReason)
                }

                GridLayout {
                    columns: 2
                    Layout.fillWidth: true
                    columnSpacing: ScreenTools.defaultFontPixelWidth
                    rowSpacing: ScreenTools.defaultFontPixelHeight / 4

                    QGCLabel { text: qsTr("GPS fix") }
                    QGCLabel {
                        Layout.alignment: Qt.AlignRight
                        text: gpsTestPanel.activeVehicle ? gpsTestPanel.activeVehicle.gps.lock.enumStringValue
                              : qsTr("—")
                    }
                    QGCLabel { text: qsTr("Satellites") }
                    QGCLabel {
                        Layout.alignment: Qt.AlignRight
                        text: gpsTestPanel.activeVehicle ? gpsTestPanel.activeVehicle.gps.count.valueString
                              : qsTr("—")
                    }
                    QGCLabel { text: qsTr("Flight mode") }
                    QGCLabel {
                        Layout.alignment: Qt.AlignRight
                        text: gpsTestPanel.activeVehicle ? gpsTestPanel.activeVehicle.flightMode : qsTr("—")
                    }
                }
            }
        }
    }
}
