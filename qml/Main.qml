import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Span
import "components"

ApplicationWindow {
    id: window
    width: 1360
    height: 860
    minimumWidth: 980
    minimumHeight: 640
    visible: true
    title: "span"
    color: Theme.background

    property bool sidebarOpen: true
    property int windowedVisibility: Window.Windowed

    function toggleImmersiveFullscreen() {
        if (window.visibility === Window.FullScreen) {
            window.visibility = window.windowedVisibility
        } else {
            if (window.visibility === Window.Windowed || window.visibility === Window.Maximized)
                window.windowedVisibility = window.visibility
            window.visibility = Window.FullScreen
        }
    }

    onVisibilityChanged: {
        // Remember whether full screen should return to a normal or maximized
        // window, but ignore transient minimized/full-screen states.
        if (visibility === Window.Windowed || visibility === Window.Maximized)
            windowedVisibility = visibility
    }

    BoardController {
        id: board
        objectName: "boardController"
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.background

        gradient: Gradient {
            GradientStop { position: 0.0; color: "#202227" }
            GradientStop { position: 0.42; color: Theme.background }
            GradientStop { position: 1.0; color: "#131417" }
        }
    }

    // The sheet fills the complete client area with square corners. Controls are
    // overlaid on the paper, without a surrounding dark gutter or header row.
    Rectangle {
        id: canvasSurface
        anchors.fill: parent
        radius: 0
        color: Theme.paper
        clip: true

        CanvasItem {
            id: canvas
            objectName: "canvasItem"
            anchors.fill: parent
            controller: board
            focus: true
            z: 1

            Component.onCompleted: forceActiveFocus()
        }

        Item {
            id: emptyState
            objectName: "emptyState"
            anchors.centerIn: parent
            width: 380
            height: 146
            // A page may contain pictures, handwriting, or both. The invitation
            // belongs only on a genuinely untouched sheet.
            visible: board.strokeCount === 0 && board.imageCount === 0 && !canvas.isDrawing
            opacity: visible ? 1 : 0
            z: 2

            Behavior on opacity {
                NumberAnimation { duration: Theme.normalDuration; easing.type: Easing.OutCubic }
            }

            Rectangle {
                width: 52
                height: 52
                radius: 17
                color: Theme.paperBadge
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top

                Text {
                    text: "✎"
                    color: Theme.paperMuted
                    font.family: Theme.fontFamily
                    font.pixelSize: 25
                    anchors.centerIn: parent
                }
            }

            Text {
                anchors.top: parent.top
                anchors.topMargin: 64
                anchors.horizontalCenter: parent.horizontalCenter
                text: "从这里开始写"
                color: Theme.paperInk
                font.family: Theme.fontFamily
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }

            Text {
                anchors.top: parent.top
                anchors.topMargin: 104
                anchors.horizontalCenter: parent.horizontalCenter
                text: "触控笔或鼠标都可以  ·  中键拖动白板"
                color: Theme.paperMuted
                font.family: Theme.fontFamily
                font.pixelSize: 12
                font.letterSpacing: 0.2
            }
        }

    }

    // Only genuinely interactive chrome is registered here. CanvasItem uses the
    // hit result to forward Wacom nib clicks to the QML control under the nib.
    Item {
        id: interactiveChrome
        objectName: "interactiveChrome"
        anchors.fill: parent
        z: 20

        ToolDock {
            id: toolDock
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 15
            board: board
            z: 4
        }

        // One window-level button stays on the paper so immersive full screen
        // can be left after the system title bar disappears. Its glyph changes
        // from "full screen" to "shrink" while the window is full screen.
        Rectangle {
            id: windowControls
            objectName: "windowControls"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.rightMargin: 27
            anchors.topMargin: 15
            width: 58
            height: 54
            radius: 18
            color: Theme.toolbar
            border.width: 1
            border.color: Theme.toolbarBorder
            z: 4

            ToolButton {
                id: windowModeButton
                objectName: "windowModeButton"
                anchors.centerIn: parent
                accessibleLabel: window.visibility === Window.FullScreen ? "缩小窗口" : "进入沉浸全屏"
                onClicked: window.toggleImmersiveFullscreen()
                contentItem: WindowGlyph {
                    kind: "fullscreen"
                    color: Theme.textPrimary
                }
            }
        }

        Row {
            anchors.left: parent.left
            anchors.leftMargin: 27
            anchors.top: parent.top
            anchors.topMargin: 17
            spacing: 10
            z: 3

            ToolButton {
                id: sidebarToggle
                objectName: "sidebarToggle"
                accessibleLabel: window.sidebarOpen ? "收起白板页侧栏" : "显示白板页侧栏"
                selected: window.sidebarOpen
                width: 42
                height: 42
                cornerRadius: Theme.panelRadius
                anchors.verticalCenter: parent.verticalCenter
                onClicked: window.sidebarOpen = !window.sidebarOpen
                contentItem: WindowGlyph {
                    kind: "menu"
                    color: Theme.textPrimary
                }
                background: Rectangle {
                    radius: sidebarToggle.cornerRadius
                    color: sidebarToggle.down
                           ? Theme.pressed
                           : sidebarToggle.hovered
                             ? (sidebarToggle.selected ? Qt.lighter(Theme.accentSoft, 1.2)
                                                       : Theme.accentSoft)
                             : sidebarToggle.selected ? Theme.accentSoft : Theme.toolbar
                    Behavior on color {
                        ColorAnimation { duration: Theme.fastDuration }
                    }
                }
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                TextInput {
                    id: titleInput
                    objectName: "documentTitle"
                    width: Math.min(implicitWidth + 12, 228)
                    text: board.title
                    color: Theme.paperInk
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.background
                    selectByMouse: true
                    font.family: Theme.fontFamily
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    padding: 0
                    clip: true
                    Accessible.name: "文档标题"

                    onEditingFinished: board.title = text
                    Keys.onEscapePressed: {
                        text = board.title
                        focus = false
                    }
                }

                Row {
                    spacing: 6
                    Rectangle {
                        width: 6
                        height: 6
                        radius: 3
                        anchors.verticalCenter: parent.verticalCenter
                        color: board.saveFailed ? "#C84848" : "#45966D"
                    }
                    Text {
                        text: board.saveStatus
                        color: board.saveFailed ? "#BC3E3E" : Theme.paperMuted
                        font.family: Theme.fontFamily
                        font.pixelSize: 11
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

        }

        Sidebar {
            id: sidebar
            board: board
            width: 264
            anchors.top: parent.top
            anchors.topMargin: 76
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 18
            x: window.sidebarOpen ? 18 : -292
            opacity: window.sidebarOpen ? 1 : 0
            enabled: window.sidebarOpen
            z: 2

            Behavior on x {
                NumberAnimation { duration: Theme.normalDuration; easing.type: Easing.OutCubic }
            }
            Behavior on opacity {
                NumberAnimation { duration: Theme.fastDuration }
            }
        }

        ImageToolbar {
            board: board
            canvas: canvas
        }
    }
}
