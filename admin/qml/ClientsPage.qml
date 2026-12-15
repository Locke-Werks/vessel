import QtQuick

Page {
    eyebrow: "Pairing"
    title: "Clients"

    Text {
        text: "PAIRING PIN"
        color: Theme.fg3
        font.family: Theme.heading
        font.pixelSize: 11
        font.letterSpacing: Theme.eyebrowTracking
    }
    Row {
        spacing: 12
        Field { id: pin; width: 140; placeholder: "4-digit PIN" }
        Field { id: devName; width: 220; placeholder: "Device name" }
        Btn {
            text: "Pair"
            primary: true
            enabledState: pin.text.length >= 4
            onClicked: { host.submitPin(pin.text, devName.text); pin.text = "" }
        }
    }

    Row {
        spacing: 12
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: host.clients.length + " paired"
            color: Theme.fg3
            font.family: Theme.body
        }
        Btn { text: "Unpair all"; enabledState: host.clients.length > 0; onClicked: host.unpairAll() }
    }

    Repeater {
        model: host.clients
        delegate: Rectangle {
            required property var modelData
            width: parent ? parent.width : 0
            height: 56
            radius: Theme.radius
            color: Theme.surface
            border.color: Theme.border

            Rectangle {
                id: dot
                width: 8; height: 8; radius: 4
                anchors.left: parent.left; anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                color: modelData.connected ? Theme.success : Theme.fg4
            }
            Column {
                anchors.left: dot.right; anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                Text { text: modelData.name || "Unnamed"; color: Theme.white; font.family: Theme.body; font.pixelSize: 15 }
                Text { text: modelData.uuid; color: Theme.fg4; font.family: Theme.mono; font.pixelSize: 11 }
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Btn { text: "Disconnect"; visible: !!modelData.connected; onClicked: host.disconnectClient(modelData.uuid) }
                Btn { text: "Unpair"; onClicked: host.unpair(modelData.uuid) }
            }
        }
    }
}
