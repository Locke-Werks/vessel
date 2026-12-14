import QtQuick

Rectangle {
    id: root
    property string text
    property bool primary: false
    property bool enabledState: true
    signal clicked()

    implicitWidth: label.implicitWidth + 32
    implicitHeight: 34
    radius: Theme.radius
    opacity: enabledState ? 1 : 0.4
    color: primary ? (area.containsMouse ? Theme.redDark : Theme.red) : (area.containsMouse ? Theme.redSubtle : "transparent")
    border.color: primary ? "transparent" : Theme.border

    Text {
        id: label
        anchors.centerIn: parent
        text: root.text.toUpperCase()
        color: root.primary ? Theme.white : Theme.fg2
        font.family: Theme.heading
        font.pixelSize: 12
        font.weight: Font.DemiBold
        font.letterSpacing: 1.2
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: if (root.enabledState) root.clicked()
    }
}
