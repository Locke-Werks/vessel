import QtQuick
import QtQuick.Window

Window {
    id: win
    width: 1180
    height: 760
    minimumWidth: 900
    minimumHeight: 560
    visible: true
    color: Theme.black
    title: "Vessel Admin"

    property int current: 0
    readonly property var pages: [
        { name: "Clients", comp: clientsComp },
        { name: "Sessions", comp: statusComp },
        { name: "Encoder", comp: encoderComp },
        { name: "Displays", comp: displaysComp },
        { name: "Audio", comp: audioComp },
        { name: "Camera", comp: cameraComp },
        { name: "Settings", comp: settingsComp },
        { name: "Logs", comp: logsComp },
    ]

    Component { id: clientsComp; ClientsPage {} }
    Component { id: statusComp; StatusPage {} }
    Component {
        id: encoderComp
        KeyEditor {
            eyebrow: "Video"; title: "Encoder"
            prefixes: ["nvenc_", "qsv_", "amd_", "sw_", "encoder", "hevc_mode", "av1_mode", "capture", "min_threads", "adapter_name"]
            // VRAM guard options, listed even before they are first set.
            pinned: ["nvenc_wait_soft_ms", "nvenc_wait_hard_ms", "nvenc_vram_protect", "nvenc_realtime_hags"]
        }
    }
    Component {
        id: displaysComp
        KeyEditor {
            eyebrow: "Video"; title: "Displays"
            prefixes: ["output_name", "dd_", "resolutions", "fps", "headless_mode", "double_refreshrate", "fallback_mode", "isolated_virtual_display"]
        }
    }
    Component {
        id: audioComp
        KeyEditor {
            eyebrow: "Sound"; title: "Audio"
            prefixes: ["audio_sink", "virtual_sink", "stream_audio", "install_steam_audio_drivers", "keep_sink_default"]
        }
    }
    Component { id: cameraComp; CameraPage {} }
    Component { id: settingsComp; SettingsPage {} }
    Component { id: logsComp; LogsPage {} }

    // Sidebar
    Rectangle {
        id: side
        width: 220
        anchors { top: parent.top; bottom: parent.bottom; left: parent.left }
        color: Theme.surface
        Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.border }

        Column {
            anchors.fill: parent
            anchors.topMargin: 28
            spacing: 2
            Text {
                x: 24
                text: "VESSEL"
                color: Theme.white
                font.family: Theme.heading; font.pixelSize: 20; font.weight: Font.Bold; font.letterSpacing: 3
            }
            Text {
                x: 24
                text: "ADMIN"
                color: Theme.red
                font.family: Theme.heading; font.pixelSize: 11; font.letterSpacing: Theme.eyebrowTracking
            }
            Item { width: 1; height: 24 }
            Repeater {
                model: win.pages
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: side.width - 1
                    height: 40
                    color: win.current === index ? Theme.redSubtle : (nav.containsMouse ? Theme.elevated : "transparent")
                    Rectangle { visible: win.current === index; width: 2; height: parent.height; color: Theme.red }
                    Text {
                        x: 24
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.name.toUpperCase()
                        color: win.current === index ? Theme.white : Theme.fg3
                        font.family: Theme.heading; font.pixelSize: 12; font.letterSpacing: 1.8
                    }
                    MouseArea { id: nav; anchors.fill: parent; hoverEnabled: true; onClicked: win.current = index }
                }
            }
        }

        Column {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 24 }
            spacing: 6
            Row {
                spacing: 8
                Rectangle {
                    width: 8; height: 8; radius: 4
                    anchors.verticalCenter: parent.verticalCenter
                    color: host.state === "ready" ? Theme.success : (host.state === "notoken" || host.state === "denied") ? Theme.warning : Theme.danger
                }
                Text {
                    text: host.state === "ready" ? "CONNECTED" : host.state === "notoken" ? "NO ADMIN TOKEN" : host.state === "denied" ? "TOKEN REJECTED" : host.state === "error" ? "HOST ERROR" : "NOT REACHABLE"
                    color: Theme.fg2; font.family: Theme.heading; font.pixelSize: 11; font.letterSpacing: 1.5
                }
            }
            Text {
                width: parent.width
                text: host.endpoint
                wrapMode: Text.WrapAnywhere
                color: Theme.fg4; font.family: Theme.mono; font.pixelSize: 10
            }
        }
    }

    // Content
    Item {
        id: content
        anchors { left: side.right; right: parent.right; top: parent.top; bottom: parent.bottom }

        Loader {
            anchors.fill: parent
            active: host.state === "ready"
            sourceComponent: win.pages[win.current].comp
        }

        // Not reachable / error
        Column {
            visible: host.state === "unreachable" || host.state === "error"
            anchors.centerIn: parent
            width: Math.min(520, parent.width - 80)
            spacing: 14
            Text { text: "CONNECTION"; color: Theme.red; font.family: Theme.heading; font.pixelSize: 11; font.letterSpacing: Theme.eyebrowTracking }
            Text {
                text: host.state === "error" ? "Host returned an error." : "Host not reachable."
                color: Theme.white; font.family: Theme.heading; font.pixelSize: 28; font.weight: Font.Bold
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: "Nothing answered at " + host.endpoint + ". Start the Vessel host service, or point VESSEL_ADMIN_URL at it. Retrying every 5 seconds."
                color: Theme.fg2; font.family: Theme.body; font.pixelSize: 14
            }
            Text {
                width: parent.width
                wrapMode: Text.WrapAnywhere
                visible: host.message.length > 0
                text: host.message
                color: Theme.fg4; font.family: Theme.mono; font.pixelSize: 12
            }
            Btn { text: "Retry now"; primary: true; onClicked: host.refresh() }
        }

        // Local admin token missing or refused. There is no password form: the
        // panel only ever authenticates with the token the host writes.
        Column {
            visible: host.state === "notoken" || host.state === "denied"
            anchors.centerIn: parent
            width: Math.min(520, parent.width - 80)
            spacing: 14
            Text { text: "AUTHENTICATION"; color: Theme.red; font.family: Theme.heading; font.pixelSize: 11; font.letterSpacing: Theme.eyebrowTracking }
            Text {
                text: host.state === "notoken" ? "No admin token." : "Admin token rejected."
                color: Theme.white; font.family: Theme.heading; font.pixelSize: 28; font.weight: Font.Bold
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: host.state === "notoken"
                      ? "The Vessel host writes a token for this panel each time it starts, readable only by the user signed in at the console. Check that the host is running, and that this panel runs as that user. Retrying every 5 seconds."
                      : "The host did not accept the token. It may have restarted between reads, or this panel is pointed at a different host. Retrying every 5 seconds."
                color: Theme.fg2; font.family: Theme.body; font.pixelSize: 14
            }
            Text {
                width: parent.width
                wrapMode: Text.WrapAnywhere
                visible: host.message.length > 0
                text: host.message
                color: Theme.fg4; font.family: Theme.mono; font.pixelSize: 12
            }
            Btn { text: "Retry now"; primary: true; onClicked: host.refresh() }
        }

        // Transient notice from write operations
        Rectangle {
            id: toast
            property bool ok: true
            anchors { right: parent.right; bottom: parent.bottom; margins: 24 }
            width: toastText.implicitWidth + 32
            height: 40
            radius: Theme.radius
            color: Theme.elevated
            border.color: ok ? Theme.success : Theme.danger
            visible: opacity > 0
            opacity: 0
            Behavior on opacity { NumberAnimation { duration: 160 } }
            Text { id: toastText; anchors.centerIn: parent; color: Theme.fg2; font.family: Theme.body; font.pixelSize: 13 }
            Timer { id: toastTimer; interval: 3500; onTriggered: toast.opacity = 0 }
            Connections {
                target: host
                function onNotice(text, ok) { toastText.text = text; toast.ok = ok; toast.opacity = 1; toastTimer.restart() }
            }
        }
    }
}
