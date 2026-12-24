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
        implicitWidth: Math.max(ScreenTools.defaultFontPixelWidth * 23, gpsTestContents.implicitWidth + _padding * 2)
        implicitHeight: gpsTestContents.implicitHeight + _padding * 2
        color: gpsPalette.window
        border.color: gpsPalette.groupBorder
        border.width: 1
        radius: ScreenTools.defaultBorderRadius

        readonly property real _padding: ScreenTools.defaultFontPixelHeight * 0.65
        readonly property var activeVehicle: QGroundControl.multiVehicleManager.activeVehicle

        QGCPalette { id: gpsPalette }
        MAVLinkConsoleController { id: gpsBenchController }

        readonly property var vehicleManager: QGroundControl.multiVehicleManager

        function warningText(warning) {
            return warning.length ? "\n\n" + qsTr("NOTE: %1").arg(warning) : ""
        }

        function startDatalinkTest() {
            const reason = vehicleManager.datalinkTestBlockReason()
            if (reason.length) {
                QGroundControl.showMessageDialog(gpsTestPanel, qsTr("Datalink Test"), reason)
                return
            }
            QGroundControl.showMessageDialog(gpsTestPanel,
                                             qsTr("Datalink Test"),
                                             qsTr("Turn the datalink OFF until you turn it on again? The vehicle should enter failsafe after about %1 seconds and then perform: %2. Keep the RC transmitter in hand, close other ground stations, and be ready to switch flight modes.")
                                                 .arg(vehicleManager.datalinkTestDetectSecs()).arg(vehicleManager.datalinkTestAction())
                                                 + warningText(vehicleManager.datalinkTestWarning()),
                                             Dialog.Cancel | Dialog.Ok,
                                             function() { gpsTestPanel.vehicleManager.startDatalinkTest() })
        }

        function startGpsTest() {
            QGroundControl.showMessageDialog(gpsTestPanel,
                                             qsTr("GPS Test"),
                                             (activeVehicle && activeVehicle.armed
                                                 ? qsTr("VEHICLE IS ARMED. Turn GPS OFF until you turn it on again? Position, Hold and Return will not be available and the vehicle may drift or descend. If the radio link is lost, GPS STAYS OFF. Keep the RC transmitter in hand and be ready to fly in Altitude or Stabilized mode.")
                                                 : qsTr("Turn GPS OFF until you turn it on again? Keep propellers removed until GPS recovery is confirmed."))
                                                 + warningText(gpsBenchController.gpsOffWarning()),
                                             Dialog.Cancel | Dialog.Ok,
                                             function() { gpsBenchController.turnGpsOff() })
        }

        ColumnLayout {
            id: gpsTestContents
            anchors.fill: parent
            anchors.margins: gpsTestPanel._padding
            spacing: ScreenTools.defaultFontPixelHeight / 3

            RowLayout {
                Layout.fillWidth: true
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
            }

            QGCLabel {
                Layout.fillWidth: true
                text: gpsTestPanel.activeVehicle && gpsTestPanel.activeVehicle.armed
                      ? qsTr("ARMED · in-flight test")
                      : qsTr("DISARMED · bench test")
                opacity: 0.75
                font.pointSize: ScreenTools.smallFontPointSize
            }

            QGCButton {
                id: gpsTestButton
                objectName: "gpsTestButton"
                Layout.fillWidth: true
                text: gpsBenchController.gpsOff ? qsTr("TURN GPS ON")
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
                                                            : qsTr("Connect one vehicle running PX4 1.14/1.15."))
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
