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
        property bool previewGpsOn: true

        onActiveVehicleChanged: previewGpsOn = true

        QGCPalette { id: gpsPalette }

        function togglePreviewGps() {
            if (activeVehicle) {
                return
            }
            if (!previewGpsOn) {
                previewGpsOn = true
                return
            }
            QGroundControl.showMessageDialog(gpsTestPanel,
                                             qsTr("GPS Test"),
                                             qsTr("Simulate loss of GPS in this preview?"),
                                             Dialog.Cancel | Dialog.Ok,
                                             function() {
                                                 if (!gpsTestPanel.activeVehicle) {
                                                     gpsTestPanel.previewGpsOn = false
                                                 }
                                             })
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
                    color: gpsTestPanel.activeVehicle ? gpsPalette.text
                           : (gpsTestPanel.previewGpsOn ? gpsPalette.colorGreen : gpsPalette.colorRed)
                }
            }

            QGCLabel {
                Layout.fillWidth: true
                text: gpsTestPanel.activeVehicle ? qsTr("Live telemetry") : qsTr("Preview · simulated")
                opacity: 0.75
                font.pointSize: ScreenTools.smallFontPointSize
            }

            QGCButton {
                id: gpsTestButton
                objectName: "gpsTestButton"
                Layout.fillWidth: true
                text: gpsTestPanel.activeVehicle ? qsTr("GPS control unavailable")
                      : (gpsTestPanel.previewGpsOn ? qsTr("GPS ON · turn off") : qsTr("GPS OFF · turn on"))
                enabled: !gpsTestPanel.activeVehicle
                primary: !gpsTestPanel.activeVehicle && !gpsTestPanel.previewGpsOn
                onClicked: gpsTestPanel.togglePreviewGps()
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
                          : (gpsTestPanel.previewGpsOn ? qsTr("3D fix") : qsTr("No fix"))
                }
                QGCLabel { text: qsTr("Satellites") }
                QGCLabel {
                    Layout.alignment: Qt.AlignRight
                    text: gpsTestPanel.activeVehicle ? gpsTestPanel.activeVehicle.gps.count.valueString
                          : (gpsTestPanel.previewGpsOn ? "12" : "0")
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
