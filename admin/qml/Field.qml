import QtQuick

Rectangle {
    id: root
    property alias text: input.text
    property alias echoMode: input.echoMode
    property string placeholder
    signal accepted()

    implicitWidth: 220
    implicitHeight: 34
    radius: Theme.radius
    color: Theme.elevated
    border.color: input.activeFocus ? Theme.red : Theme.border

    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        verticalAlignment: TextInput.AlignVCenter
        color: Theme.white
        selectionColor: Theme.red
        font.family: Theme.body
        font.pixelSize: 14
        clip: true
        onAccepted: root.accepted()
    }
    Text {
        anchors.fill: input
        verticalAlignment: Text.AlignVCenter
        text: root.placeholder
        visible: input.text.length === 0 && !input.activeFocus
        color: Theme.fg4
        font: input.font
    }
}
