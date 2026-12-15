import QtQuick

Item {
    Component.onDestruction: host.followLogs = false

    Row {
        id: bar
        x: 40; y: 32
        spacing: 12
        Text { text: "Logs"; color: Theme.white; font.family: Theme.heading; font.pixelSize: 28; font.weight: Font.Bold }
        Btn { anchors.verticalCenter: parent.verticalCenter; text: "Refresh"; onClicked: host.fetchLogs() }
        Btn {
            anchors.verticalCenter: parent.verticalCenter
            text: host.followLogs ? "Following" : "Follow"
            primary: host.followLogs
            onClicked: host.followLogs = !host.followLogs
        }
    }

    Rectangle {
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom; margins: 40; topMargin: 16 }
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.border

        Flickable {
            id: flick
            anchors.fill: parent
            anchors.margins: 12
            clip: true
            contentHeight: logText.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            // Stay pinned to the tail while following, unless scrolled away.
            property bool pinned: true
            SmoothWheel { flick: flick; onScrolled: atEnd => flick.pinned = atEnd }
            onContentHeightChanged: if (pinned && host.followLogs) contentY = Math.max(0, contentHeight - height)

            TextEdit {
                id: logText
                width: flick.width
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                // The host returns the whole file; show the tail to keep layout cheap.
                text: host.logs.length > 200000 ? host.logs.slice(-200000) : host.logs
                color: Theme.fg2
                selectionColor: Theme.red
                font.family: Theme.mono
                font.pixelSize: 12
            }
        }
    }

    Component.onCompleted: host.fetchLogs()
}
