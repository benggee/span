import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Span

Rectangle {
    id: root
    property var board
    objectName: "pageSidebar"
    color: Theme.raised
    radius: Theme.panelRadius
    border.width: 1
    border.color: Theme.toolbarBorder

    Rectangle {
        z: -1
        anchors.fill: parent
        anchors.topMargin: 4
        anchors.leftMargin: 3
        anchors.rightMargin: 3
        radius: Theme.panelRadius
        color: "#000000"
        opacity: 0.28
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 58

            Row {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 12
                spacing: 8

                Text {
                    text: "白板页"
                    color: Theme.textPrimary
                    font.family: Theme.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    anchors.verticalCenter: parent.verticalCenter
                }

                Rectangle {
                    width: 24
                    height: 22
                    radius: 8
                    color: "#30323A"
                    anchors.verticalCenter: parent.verticalCenter

                    Text {
                        text: root.board.pageCount
                        color: Theme.textSecondary
                        font.family: Theme.fontFamily
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                        anchors.centerIn: parent
                    }
                }

                Item { Layout.fillWidth: true }

                Button {
                    width: 34
                    height: 34
                    anchors.verticalCenter: parent.verticalCenter
                    padding: 0
                    focusPolicy: Qt.NoFocus
                    hoverEnabled: true
                    text: "+"
                    objectName: "newPageButton"
                    Accessible.name: "新建白板页"

                    background: Rectangle {
                        radius: 11
                        color: parent.hovered ? Theme.accentSoft : "#30323A"
                        border.width: 1
                        border.color: parent.hovered ? Theme.accent : "#41444D"
                        Behavior on color { ColorAnimation { duration: Theme.fastDuration } }
                    }

                    contentItem: Text {
                        text: parent.text
                        color: parent.hovered ? Theme.accent : Theme.textPrimary
                        font.family: Theme.fontFamily
                        font.pixelSize: 22
                        font.weight: Font.Light
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        bottomPadding: 2
                    }

                    ToolTip.visible: hovered
                    ToolTip.text: "新建白板页"
                    ToolTip.delay: 380
                    onClicked: root.board.createPage()
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            color: Theme.toolbarBorder
            opacity: 0.72
        }

        Flickable {
            id: pageFlick
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 10
            Layout.bottomMargin: 8
            contentWidth: width
            contentHeight: pagesColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            Column {
                id: pagesColumn
                x: 9
                width: pageFlick.width - 18
                spacing: 4

                Repeater {
                    model: root.board.pages

                    delegate: Rectangle {
                        id: pageRow
                        required property var modelData
                        required property int index

                        readonly property bool selected: root.board.currentPageId === modelData.id
                        width: pagesColumn.width
                        height: 46
                        radius: 12
                        color: selected ? Theme.accentSoft
                                        : rowHover.hovered ? Theme.hover : "transparent"
                        objectName: "pageRow-" + modelData.id

                        Behavior on color { ColorAnimation { duration: Theme.fastDuration } }

                        Rectangle {
                            visible: pageRow.selected
                            width: 3
                            height: 20
                            radius: 1.5
                            color: Theme.accent
                            anchors.left: parent.left
                            anchors.leftMargin: 5
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Text {
                            visible: !pageRow.selected
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.right: parent.right
                            anchors.rightMargin: 14
                            anchors.verticalCenter: parent.verticalCenter
                            text: pageRow.modelData.title
                            elide: Text.ElideRight
                            color: rowHover.hovered ? Theme.textPrimary : Theme.textSecondary
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                        }

                        TextInput {
                            visible: pageRow.selected
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.right: parent.right
                            anchors.rightMargin: root.board.pageCount > 1 ? 42 : 14
                            anchors.verticalCenter: parent.verticalCenter
                            text: pageRow.selected ? root.board.title : ""
                            color: Theme.textPrimary
                            selectionColor: Theme.accent
                            selectedTextColor: Theme.background
                            selectByMouse: true
                            clip: true
                            padding: 0
                            font.family: Theme.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            objectName: "pageTitleInput"
                            Accessible.name: "当前白板标题"
                            onEditingFinished: {
                                root.board.title = text
                            }
                            Keys.onEscapePressed: {
                                text = root.board.title
                                focus = false
                            }
                        }

                        Button {
                            visible: pageRow.selected && root.board.pageCount > 1
                            width: 30
                            height: 30
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            padding: 0
                            focusPolicy: Qt.NoFocus
                            hoverEnabled: true
                            text: "×"
                            objectName: "deletePageButton"
                            Accessible.name: "删除当前白板页"
                            z: 2

                            background: Rectangle {
                                radius: 9
                                color: parent.hovered ? "#54353D" : "transparent"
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
                            ToolTip.text: "删除这一页"
                            ToolTip.delay: 380
                            onClicked: root.board.deletePage(pageRow.modelData.id)
                        }

                        HoverHandler {
                            id: rowHover
                            cursorShape: pageRow.selected ? Qt.IBeamCursor : Qt.PointingHandCursor
                        }

                        TapHandler {
                            enabled: !pageRow.selected
                            onTapped: root.board.switchPage(pageRow.modelData.id)
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            color: Theme.toolbarBorder
            opacity: 0.5
        }

        Text {
            Layout.fillWidth: true
            Layout.preferredHeight: 42
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: "选中页面后可直接改名"
            color: Theme.textSecondary
            opacity: 0.72
            font.family: Theme.fontFamily
            font.pixelSize: 10
            elide: Text.ElideRight
        }
    }
}
