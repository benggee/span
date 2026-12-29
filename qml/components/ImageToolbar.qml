import QtQuick
import QtQuick.Controls
import Span

Rectangle {
    id: root
    property var board
    property var canvas

    readonly property rect imageBox: canvas ? canvas.selectedImageScreenRect : Qt.rect(0, 0, 0, 0)
    readonly property bool showing: board.hasSelectedImage && board.selectionTool
                                          && imageBox.width > 0 && imageBox.height > 0

    visible: showing
    objectName: "imageToolbar"
    width: actions.implicitWidth + 12
    height: 42
    radius: 14
    color: Theme.toolbar
    border.width: 1
    border.color: Theme.toolbarBorder
    x: Math.max(16, Math.min(parent.width - width - 16, imageBox.x + imageBox.width * 0.5 - width * 0.5))
    y: {
        const above = imageBox.y - height - 10
        if (above >= 78)
            return above
        return Math.max(78, Math.min(parent.height - height - 16, imageBox.y + imageBox.height + 10))
    }
    z: 8
    Accessible.name: "所选图片工具"

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 5
        anchors.leftMargin: 3
        anchors.rightMargin: 3
        radius: 14
        color: "#000000"
        opacity: 0.22
        z: -1
    }

    Row {
        id: actions
        anchors.centerIn: parent
        spacing: 2

        Button {
            height: 36
            implicitWidth: 86
            padding: 0
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            objectName: "flipHorizontalButton"
            Accessible.name: "水平翻转所选图片"
            text: "水平翻转"
            onClicked: root.board.flipSelectedImage(true)

            background: Rectangle {
                radius: 10
                color: parent.hovered ? Theme.hover : "transparent"
            }
            contentItem: Text {
                text: parent.text
                color: parent.hovered ? Theme.textPrimary : Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: "左右镜像翻转"
            ToolTip.delay: 400
        }

        Button {
            height: 36
            implicitWidth: 86
            padding: 0
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            objectName: "flipVerticalButton"
            Accessible.name: "垂直翻转所选图片"
            text: "垂直翻转"
            onClicked: root.board.flipSelectedImage(false)

            background: Rectangle {
                radius: 10
                color: parent.hovered ? Theme.hover : "transparent"
            }
            contentItem: Text {
                text: parent.text
                color: parent.hovered ? Theme.textPrimary : Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: "上下镜像翻转"
            ToolTip.delay: 400
        }

        Rectangle {
            width: 1
            height: 22
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.separator
        }

        Button {
            width: 38
            height: 36
            padding: 0
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            objectName: "deleteImageButton"
            Accessible.name: "删除所选图片"
            text: "×"
            onClicked: root.board.deleteSelectedImage()

            background: Rectangle {
                radius: 10
                color: parent.hovered ? "#51343B" : "transparent"
            }
            contentItem: Text {
                text: parent.text
                color: parent.hovered ? Theme.danger : Theme.textSecondary
                font.family: Theme.fontFamily
                font.pixelSize: 19
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: "删除图片"
            ToolTip.delay: 400
        }
    }
}
