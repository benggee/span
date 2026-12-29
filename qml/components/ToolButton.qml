import QtQuick
import QtQuick.Controls
import Span

Button {
    id: control

    property bool selected: false
    property string accessibleLabel: ""
    property color glyphColor: Theme.textPrimary
    property int cornerRadius: 12

    implicitWidth: 42
    implicitHeight: 42
    padding: 0
    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    text: ""
    objectName: accessibleLabel
    Accessible.name: accessibleLabel

    background: Rectangle {
        radius: control.cornerRadius
        color: control.selected
               ? Theme.accentSoft
               : control.down ? Theme.pressed
               : control.hovered ? Theme.hover
               : "transparent"
        border.width: control.visualFocus ? 1 : 0
        border.color: Theme.accent

        Behavior on color {
            ColorAnimation { duration: Theme.fastDuration }
        }
    }

    contentItem: Text {
        text: control.text
        color: control.enabled ? (control.selected ? Theme.accent : control.glyphColor) : Theme.textMuted
        opacity: control.enabled ? 1.0 : 0.55
        font.family: Theme.fontFamily
        font.pixelSize: 22
        font.weight: Font.Medium
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    ToolTip.visible: hovered && accessibleLabel.length > 0
    ToolTip.text: accessibleLabel
    ToolTip.delay: 420
}
