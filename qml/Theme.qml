pragma Singleton
import QtQuick

QtObject {
    readonly property string fontFamily: "Microsoft YaHei UI"

    readonly property color background: "#17181B"
    readonly property color raised: "#22242A"
    readonly property color toolbar: "#27292F"
    readonly property color toolbarBorder: "#3C3F48"
    readonly property color separator: "#41444D"
    readonly property color hover: "#343740"
    readonly property color pressed: "#3D404A"
    readonly property color accent: "#BBA2FF"
    readonly property color accentSoft: "#403453"
    readonly property color textPrimary: "#F1EEE9"
    readonly property color textSecondary: "#9899A2"
    readonly property color textMuted: "#6F717B"
    readonly property color success: "#74D5A2"
    readonly property color danger: "#FF8585"

    readonly property color paper: "#F4F0E7"
    readonly property color paperInk: "#282A2F"
    readonly property color paperMuted: "#817B72"
    readonly property color paperBadge: "#EAE3D7"
    readonly property color zoomSurface: "#FFFCF7"
    readonly property color zoomBorder: "#DDD5C8"

    readonly property int fastDuration: 120
    readonly property int normalDuration: 170
    readonly property int panelRadius: 6
}
