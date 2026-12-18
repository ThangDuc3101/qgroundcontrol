import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root

    width: 480
    height: 330
    visible: true
    title: qsTr("Detection UI Bench")

    MockDetectionController {
        id: mockController
    }

    Timer {
        interval: 400
        running: mockController.pending
        onTriggered: mockController.acknowledge()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 12

        Label {
            font.bold: true
            text: qsTr("Offline simulation")
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: root.palette.mid

            Label {
                anchors.centerIn: parent
                text: qsTr("Simulated camera preview")
            }
        }

        DetectionToggle {
            Layout.fillWidth: true
            controller: mockController
        }

        Switch {
            text: qsTr("Simulated connection")
            checked: mockController.connected
            onToggled: mockController.connected = checked
        }
    }
}
