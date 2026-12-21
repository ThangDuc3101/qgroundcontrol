import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtCore

import QtLocation
import QtPositioning
import QtQuick.Window
import QtQml.Models

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView
import QGroundControl.FlightMap

// To implement a custom overlay copy this code to your own control in your custom code source. Then override the
// FlyViewCustomLayer.qml resource with your own qml. See the custom example and documentation for details.
Item {
    id: _root

    property var parentToolInsets               // These insets tell you what screen real estate is available for positioning the controls in your overlay
    property var totalToolInsets:   _toolInsets // These are the insets for your custom overlay additions
    property var mapControl

    property var _request: null
    property bool _connected: false
    property bool _requestedEnabled: false
    property var _active: null

    function cancelRequest() {
        if (_request) {
            const request = _request
            _request = null
            requestTimeout.stop()
            request.abort()
        }
    }

    function sendDetectionRequest(method, enabled) {
        if (_request) {
            return
        }

        const request = new XMLHttpRequest()
        _request = request
        request.open(method, "http://" + detectionSettings.serverAddress + "/api/detection")
        request.onreadystatechange = function() {
            if (request.readyState !== XMLHttpRequest.DONE || _request !== request) {
                return
            }
            requestTimeout.stop()
            _request = null
            if (request.status !== 200) {
                _connected = false
                _active = null
                return
            }
            try {
                const state = JSON.parse(request.responseText)
                if (typeof state.enabled !== "boolean" || (state.active !== null && typeof state.active !== "boolean")) {
                    throw new Error("Invalid detection state")
                }
                _requestedEnabled = state.enabled
                _active = state.active
                _connected = true
            } catch (error) {
                _connected = false
                _active = null
            }
        }
        requestTimeout.restart()
        if (method === "PUT") {
            request.setRequestHeader("Content-Type", "application/json")
            request.send(JSON.stringify({ enabled: enabled }))
        } else {
            request.send()
        }
    }

    Settings {
        id: detectionSettings
        category: "JetsonDetection"
        property string serverAddress: "192.168.144.30:8093"
    }

    Timer {
        id: statusPoll
        interval: 1000
        repeat: true
        running: _root.visible
        triggeredOnStart: true
        onTriggered: _root.sendDetectionRequest("GET", false)
    }

    Timer {
        id: requestTimeout
        interval: 3500
        onTriggered: {
            _root.cancelRequest()
            _root._connected = false
            _root._active = null
        }
    }

    RowLayout {
        id: detectionControls
        anchors.top: parent.top
        anchors.topMargin: ScreenTools.defaultFontPixelHeight / 2
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: ScreenTools.defaultFontPixelWidth / 2

        QGCButton {
            id: detectionButton
            objectName: "jetsonDetectionButton"
            text: !_root._connected ? qsTr("Detection: Offline") :
                  _root._active === null ? (_root._requestedEnabled ? qsTr("Detection: ON (no camera)") : qsTr("Detection: OFF (no camera)")) :
                  _root._active !== _root._requestedEnabled ? qsTr("Detection: Applying") :
                  _root._active ? qsTr("Detection: ON") : qsTr("Detection: OFF")
            enabled: _root._connected && !_root._request
            primary: _root._connected && _root._active === true
            onClicked: _root.sendDetectionRequest("PUT", !_root._requestedEnabled)
        }

        QGCButton {
            text: qsTr("Jetson")
            onClicked: {
                serverField.text = detectionSettings.serverAddress
                serverPopup.open()
            }
        }
    }

    Popup {
        id: serverPopup
        x: Math.max(0, (parent.width - width) / 2)
        y: detectionControls.y + detectionControls.height + ScreenTools.defaultFontPixelHeight / 2
        modal: true
        padding: ScreenTools.defaultFontPixelHeight
        width: Math.min(parent.width, ScreenTools.defaultFontPixelWidth * 38)

        background: Rectangle {
            color: QGroundControl.globalPalette.window
            radius: ScreenTools.defaultBorderRadius
            border.color: QGroundControl.globalPalette.buttonBorder
            border.width: 1
        }

        ColumnLayout {
            anchors.fill: parent
            QGCLabel { text: qsTr("Jetson IP and HTTP port") }
            QGCTextField {
                id: serverField
                Layout.fillWidth: true
                placeholderText: "192.168.144.30:8093"
                validator: RegularExpressionValidator { regularExpression: /^[A-Za-z0-9.-]+:[0-9]{1,5}$/ }
            }
            QGCButton {
                text: qsTr("Apply")
                enabled: serverField.acceptableInput && Number(serverField.text.split(":")[1]) > 0 && Number(serverField.text.split(":")[1]) <= 65535
                onClicked: {
                    _root.cancelRequest()
                    detectionSettings.serverAddress = serverField.text
                    _root._connected = false
                    _root._active = null
                    serverPopup.close()
                    _root.sendDetectionRequest("GET", false)
                }
            }
        }
    }

    // since this file is a placeholder for the custom layer in a standard build, we will just pass through the parent insets
    QGCToolInsets {
        id:                     _toolInsets
        leftEdgeTopInset:       parentToolInsets.leftEdgeTopInset
        leftEdgeCenterInset:    parentToolInsets.leftEdgeCenterInset
        leftEdgeBottomInset:    parentToolInsets.leftEdgeBottomInset
        rightEdgeTopInset:      parentToolInsets.rightEdgeTopInset
        rightEdgeCenterInset:   parentToolInsets.rightEdgeCenterInset
        rightEdgeBottomInset:   parentToolInsets.rightEdgeBottomInset
        topEdgeLeftInset:       parentToolInsets.topEdgeLeftInset
        topEdgeCenterInset:     Math.max(parentToolInsets.topEdgeCenterInset, detectionControls.y + detectionControls.height)
        topEdgeRightInset:      parentToolInsets.topEdgeRightInset
        bottomEdgeLeftInset:    parentToolInsets.bottomEdgeLeftInset
        bottomEdgeCenterInset:  parentToolInsets.bottomEdgeCenterInset
        bottomEdgeRightInset:   parentToolInsets.bottomEdgeRightInset
    }
}
