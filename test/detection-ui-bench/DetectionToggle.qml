import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root

    required property MockDetectionController controller

    spacing: 6

    Button {
        id: toggleButton
        objectName: "detectionToggleButton"
        Layout.fillWidth: true
        enabled: root.controller.connected && !root.controller.pending
        text: root.controller.activeEnabled ? qsTr("Detection ON") : qsTr("Detection OFF")
        onClicked: root.controller.requestEnabled(!root.controller.activeEnabled)
    }

    Label {
        objectName: "detectionStatusLabel"
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: {
            if (!root.controller.connected) {
                return qsTr("Disconnected")
            }
            if (root.controller.pending) {
                return qsTr("Waiting for confirmation…")
            }
            if (root.controller.requestFailed) {
                return qsTr("Request failed")
            }
            return root.controller.activeEnabled ? qsTr("Detection enabled") : qsTr("Detection disabled")
        }
    }
}
