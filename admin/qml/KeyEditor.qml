import QtQuick

// Generic editor over the host's flat config map. A page narrows it with
// prefixes. The host returns values only for keys set in the config file, so
// the listing also takes every key the host reports it knows, and `pinned`
// keys, which keeps unset settings editable on a fresh install.
Page {
    id: root
    property var prefixes: []
    property var pinned: []
    property var pending: ({})
    readonly property var hidden: ["status", "platform", "version", "vdisplayStatus"]

    function match(k) {
        if (hidden.indexOf(k) >= 0) return false
        if (prefixes.length === 0) return true
        for (let p of prefixes) if (k.startsWith(p)) return true
        return false
    }
    readonly property var keys: {
        const out = []
        for (let k in host.config) if (match(k)) out.push(k)
        for (let k of host.knownKeys) if (match(k) && out.indexOf(k) < 0) out.push(k)
        for (let p of pinned) if (out.indexOf(p) < 0) out.push(p)
        return out.sort()
    }

    Row {
        spacing: 12
        Btn {
            text: "Save"
            primary: true
            enabledState: Object.keys(root.pending).length > 0
            onClicked: { host.saveConfig(root.pending); root.pending = {} }
        }
        Btn { text: "Revert"; onClicked: { root.pending = {}; host.refresh() } }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: Object.keys(root.pending).length + " unsaved"
            color: Theme.fg3
            font.family: Theme.body
            font.pixelSize: 13
        }
    }

    Text {
        visible: root.keys.length === 0
        text: "No matching settings reported by the host."
        color: Theme.fg3
        font.family: Theme.body
    }

    Repeater {
        model: root.keys
        delegate: Rectangle {
            required property string modelData
            width: parent ? parent.width : 0
            height: 48
            color: Theme.surface
            border.color: Theme.border
            radius: Theme.radius

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width * 0.4
                elide: Text.ElideRight
                text: modelData
                color: root.pending[modelData] !== undefined ? Theme.red : Theme.fg2
                font.family: Theme.mono
                font.pixelSize: 13
            }
            Field {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width * 0.55
                placeholder: "unset (host default)"
                text: host.config[modelData] !== undefined ? String(host.config[modelData]) : ""
                onTextChanged: {
                    const orig = host.config[modelData] !== undefined ? String(host.config[modelData]) : ""
                    const p = Object.assign({}, root.pending)
                    if (text === orig) delete p[modelData]; else p[modelData] = text
                    root.pending = p
                }
            }
        }
    }
}
