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
        property bool pendingTest: false

        onActiveVehicleChanged: pendingTest = false

        QGCPalette { id: gpsPalette }
        MAVLinkConsoleController { id: gpsBenchController }

        readonly property var vehicleManager: QGroundControl.multiVehicleManager

        function startDatalinkTest() {
            const reason = vehicleManager.datalinkTestBlockReason()
            if (reason.length) {
                QGroundControl.showMessageDialog(gpsTestPanel, qsTr("Datalink Test"), reason)
                return
            }
            QGroundControl.showMessageDialog(gpsTestPanel,
                                             qsTr("Datalink Test"),
                                             qsTr("Simulate a datalink loss for %1 seconds? The vehicle will perform: %2. Keep the RC transmitter in hand, close other ground stations, and be ready to switch flight modes.")
                                                 .arg(vehicleManager.datalinkTestDurationSecs()).arg(vehicleManager.datalinkTestAction()),
                                             Dialog.Cancel | Dialog.Ok,
                                             function() { gpsTestPanel.vehicleManager.startDatalinkTest() })
        }

        function startGpsTest() {
            QGroundControl.showMessageDialog(gpsTestPanel,
                                             qsTr("GPS Test"),
                                             activeVehicle && activeVehicle.armed
                                                 ? qsTr("VEHICLE IS ARMED. Stop GPS for 10 seconds? Position, Hold and Return will not be available and the vehicle may drift or descend. GPS cannot be restored early and might not recover. Keep the RC transmitter in hand and be ready to fly in Altitude or Stabilized mode.")
                                                 : qsTr("Run a 10-second GPS bench test? Keep propellers removed until GPS recovery is confirmed."),
                                             Dialog.Cancel | Dialog.Ok,
                                             function() {
                                                 if (gpsBenchController.gpsBenchAvailable) {
                                                     gpsTestPanel.pendingTest = true
                                                     gpsBenchController.checkGpsBenchStatus()
                                                 }
                                             })
        }

        Connections {
            target: gpsBenchController
            function onGpsBenchChanged() {
                if (gpsTestPanel.pendingTest && !gpsBenchController.gpsBenchBusy) {
                    gpsTestPanel.pendingTest = false
                    if (gpsBenchController.gpsBenchPrepared) {
                        gpsBenchController.runGpsBenchTest()
                    }
                }
            }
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
                    color: gpsBenchController.gpsBenchBusy ? gpsPalette.colorYellow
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
                text: gpsBenchController.gpsBenchBusy ? qsTr("GPS test running…") : qsTr("GPS OFF · 10 s")
                enabled: gpsBenchController.gpsBenchAvailable && !gpsBenchController.gpsBenchBusy && !gpsTestPanel.pendingTest
                         && !gpsTestPanel.vehicleManager.datalinkTestActive
                primary: enabled
                onClicked: gpsTestPanel.startGpsTest()
            }

            QGCButton {
                objectName: "datalinkTestButton"
                Layout.fillWidth: true
                text: gpsTestPanel.vehicleManager.datalinkTestActive
                      ? qsTr("RESTORE DATALINK · %1 s").arg(gpsTestPanel.vehicleManager.datalinkTestSecsRemaining)
                      : qsTr("DATALINK OFF")
                enabled: gpsTestPanel.vehicleManager.datalinkTestActive
                         || (gpsTestPanel.vehicleManager.parameterReadyVehicleAvailable && !gpsBenchController.gpsBenchBusy && !gpsTestPanel.pendingTest)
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
