import QtQuick
import QtQuick.Controls
import Span

Item {
    id: root
    property var board
    objectName: "toolDock"
    implicitWidth: surface.implicitWidth
    implicitHeight: 58

    function scenePointForPreset(presetIndex) {
        const button = penRepeater.itemAt(presetIndex)
        if (!button)
            return Qt.point(-1, -1)
        const point = button.mapToItem(null, button.width * 0.5, button.height * 0.5)
        return Qt.point(point.x, point.y)
    }

    Rectangle {
        anchors.fill: surface
        anchors.topMargin: 5
        anchors.leftMargin: 3
        anchors.rightMargin: 3
        radius: 18
        color: "#090A0C"
        opacity: 0.34
    }

    Rectangle {
        id: surface
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 54
        implicitWidth: content.implicitWidth + 24
        radius: 18
        color: Theme.toolbar
        border.width: 1
        border.color: Theme.toolbarBorder

        Row {
            id: content
            anchors.centerIn: parent
            spacing: 4

            ToolButton {
                objectName: "undoButton"
                accessibleLabel: "撤销"
                text: "↶"
                enabled: root.board.canUndo
                onClicked: root.board.undo()
            }

            ToolButton {
                objectName: "redoButton"
                accessibleLabel: "重做"
                text: "↷"
                enabled: root.board.canRedo
                onClicked: root.board.redo()
            }

            Rectangle {
                width: 1
                height: 24
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.separator
                opacity: 0.8
            }

            ToolButton {
                objectName: "imageSelectButton"
                accessibleLabel: "选择、移动和缩放图片"
                text: "↖"
                selected: root.board.selectionTool
                onClicked: root.board.selectSelectionTool()
            }

            Repeater {
                id: penRepeater
                model: root.board.presets

                delegate: Rectangle {
                    id: penButton
                    required property var modelData
                    required property int index

                    width: 44
                    height: 42
                    radius: 12
                    color: selected
                           ? Theme.accentSoft
                           : hover.hovered ? Theme.hover
                           : "transparent"
                    objectName: "penButton-" + index
                    Accessible.name: modelData.name
                    Accessible.role: Accessible.Button
                    scale: tap.pressed ? 0.94 : 1.0

                    readonly property bool selected: !root.board.eraser && root.board.activePreset === index

                    Behavior on color {
                        ColorAnimation { duration: Theme.fastDuration }
                    }
                    Behavior on scale {
                        NumberAnimation { duration: Theme.fastDuration; easing.type: Easing.OutCubic }
                    }

                    Rectangle {
                        visible: penButton.selected
                        width: 16
                        height: 3
                        radius: 1.5
                        color: Theme.accent
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 1
                    }

                    PenGlyph {
                        anchors.centerIn: parent
                        penColor: penButton.modelData.color
                        highlighter: penButton.modelData.highlighter
                    }

                    HoverHandler {
                        id: hover
                        cursorShape: Qt.PointingHandCursor
                    }

                    TapHandler {
                        id: tap
                        onTapped: root.board.selectPreset(penButton.index)
                    }

                    ToolTip.visible: hover.hovered
                    ToolTip.text: penButton.modelData.name
                    ToolTip.delay: 420
                }
            }

            Rectangle {
                width: 1
                height: 24
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.separator
                opacity: 0.8
            }

            Rectangle {
                id: eraserButton
                width: 44
                height: 42
                radius: 12
                color: selected
                       ? Theme.accentSoft
                       : eraserHover.hovered ? Theme.hover
                       : "transparent"
                objectName: "eraserButton"
                Accessible.name: "橡皮"
                Accessible.role: Accessible.Button
                scale: eraserTap.pressed ? 0.94 : 1.0

                readonly property bool selected: root.board.eraser

                Behavior on color {
                    ColorAnimation { duration: Theme.fastDuration }
                }
                Behavior on scale {
                    NumberAnimation { duration: Theme.fastDuration; easing.type: Easing.OutCubic }
                }

                Rectangle {
                    visible: eraserButton.selected
                    width: 16
                    height: 3
                    radius: 1.5
                    color: Theme.accent
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 1
                }

                EraserGlyph {
                    anchors.centerIn: parent
                    accentColor: eraserButton.selected ? Theme.accent : "#D88E9E"
                }

                HoverHandler {
                    id: eraserHover
                    cursorShape: Qt.PointingHandCursor
                }

                TapHandler {
                    id: eraserTap
                    onTapped: root.board.selectEraser()
                }

                ToolTip.visible: eraserHover.hovered
                ToolTip.text: "整笔擦除"
                ToolTip.delay: 420
            }
        }
    }
}
