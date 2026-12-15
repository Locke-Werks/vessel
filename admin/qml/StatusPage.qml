import QtQuick

Page {
    eyebrow: "Host"
    title: "Sessions and status"

    readonly property var live: host.clients.filter(c => c.connected)

    Grid {
        columns: 3
        spacing: 12
        Repeater {
            model: [
                ["Version", host.config.version || "unknown"],
                ["Platform", host.config.platform || "unknown"],
                ["Active streams", String(live.length)],
            ]
            delegate: Rectangle {
                required property var modelData
                width: 220; height: 76
                radius: Theme.radius
                color: Theme.surface
                border.color: Theme.border
                Column {
                    anchors.fill: parent; anchors.margins: 14; spacing: 6
                    Text { text: modelData[0].toUpperCase(); color: Theme.fg3; font.family: Theme.heading; font.pixelSize: 11; font.letterSpacing: Theme.eyebrowTracking }
                    Text { text: modelData[1]; color: Theme.white; font.family: Theme.heading; font.pixelSize: 20 }
                }
            }
        }
    }

    Text { text: "STREAMING NOW"; color: Theme.fg3; font.family: Theme.heading; font.pixelSize: 11; font.letterSpacing: Theme.eyebrowTracking }
    Text { visible: live.length === 0; text: "No client is streaming."; color: Theme.fg3; font.family: Theme.body }
    Repeater {
        model: live
        delegate: Text { required property var modelData; text: modelData.name; color: Theme.white; font.family: Theme.body; font.pixelSize: 15 }
    }

    Text { text: "APPLICATIONS"; color: Theme.fg3; font.family: Theme.heading; font.pixelSize: 11; font.letterSpacing: Theme.eyebrowTracking }
    Repeater {
        model: host.apps
        delegate: Rectangle {
            required property var modelData
            readonly property bool running: modelData.uuid === host.currentApp
            width: parent ? parent.width : 0
            height: 48
            radius: Theme.radius
            color: running ? Theme.redSubtle : Theme.surface
            border.color: running ? Theme.red : Theme.border
            Text {
                anchors.left: parent.left; anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.name; color: Theme.white; font.family: Theme.body; font.pixelSize: 14
            }
            Btn {
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: running ? "Close" : "Launch"
                onClicked: running ? host.closeApp() : host.launchApp(modelData.uuid)
            }
        }
    }

    Btn { text: "Restart host"; onClicked: host.restartHost() }
}
