import QtQuick

// Page chrome: eyebrow, title, then content in a scrolling column.
Item {
    id: root
    property string eyebrow
    property string title
    default property alias content: column.data

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: column.implicitHeight + 64
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        SmoothWheel { flick: flick }

        Column {
            id: column
            x: 40
            y: 32
            width: flick.width - 80
            spacing: 16

            Text {
                text: root.eyebrow.toUpperCase()
                color: Theme.red
                font.family: Theme.heading
                font.pixelSize: 11
                font.letterSpacing: Theme.eyebrowTracking
            }
            Text {
                text: root.title
                color: Theme.white
                font.family: Theme.heading
                font.pixelSize: 28
                font.weight: Font.Bold
            }
        }
    }
}
