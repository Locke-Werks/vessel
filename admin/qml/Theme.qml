pragma Singleton
import QtQuick

// Specter Point tokens, from docs/design/tokens/colors_and_type.css.
QtObject {
    readonly property color black: "#000000"
    readonly property color red: "#FF0000"
    readonly property color redDark: "#CC0000"
    readonly property color redSubtle: Qt.rgba(1, 0, 0, 0.08)
    readonly property color white: "#FFFFFF"
    readonly property color surface: "#0A0A0A"
    readonly property color elevated: "#141414"
    readonly property color border: "#1F1F1F"
    readonly property color fg2: "#D5D5D5"
    readonly property color fg3: "#8A8A8A"
    readonly property color fg4: "#4A4A4A"
    readonly property color success: "#00CC66"
    readonly property color warning: "#FFB800"
    readonly property color danger: "#FF0000"

    // Sharp corners are the system standard; full radius only for status dots.
    readonly property int radius: 2

    readonly property string heading: "Chakra Petch, Segoe UI"
    readonly property string body: "Outfit, Segoe UI"
    readonly property string mono: "Consolas"
    readonly property real eyebrowTracking: 2.4
}
