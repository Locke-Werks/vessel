import QtQuick

Page {
    eyebrow: "TelePresence"
    title: "Camera"

    Rectangle {
        width: parent ? parent.width : 0
        height: 120
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.border
        Column {
            anchors.fill: parent; anchors.margins: 20; spacing: 8
            Text { text: "NOT YET EXPOSED BY THE HOST"; color: Theme.warning; font.family: Theme.heading; font.pixelSize: 11; font.letterSpacing: Theme.eyebrowTracking }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: "Camera forwarding status arrives with the named-pipe control channel. The HTTPS config API has no camera endpoint, so this page stays empty until then."
                color: Theme.fg2; font.family: Theme.body; font.pixelSize: 14
            }
        }
    }
}
