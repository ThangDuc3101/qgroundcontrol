import QtQml

QtObject {
    id: root

    property bool connected: true
    property bool activeEnabled: true
    property bool requestedEnabled: true
    property bool pending: false
    property bool requestFailed: false

    function requestEnabled(enabled: bool): void {
        if (!connected || pending) {
            return
        }
        requestedEnabled = enabled
        pending = true
        requestFailed = false
    }

    function acknowledge(): void {
        if (connected && pending) {
            activeEnabled = requestedEnabled
            pending = false
        }
    }

    function fail(): void {
        if (pending) {
            requestedEnabled = activeEnabled
            pending = false
            requestFailed = true
        }
    }

    onConnectedChanged: {
        if (!connected) {
            fail()
        }
    }
}
