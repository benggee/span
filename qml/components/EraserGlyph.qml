import QtQuick

Item {
    id: root
    property color accentColor: "#E89AA9"
    implicitWidth: 28
    implicitHeight: 30

    Rectangle {
        width: 15
        height: 24
        radius: 4
        x: 7
        y: 3
        rotation: 28
        transformOrigin: Item.Center
        color: "#F3F1EC"

        Rectangle {
            width: parent.width
            height: 8
            radius: 4
            anchors.bottom: parent.bottom
            color: root.accentColor
        }

        Rectangle {
            width: 1.4
            height: 11
            radius: 1
            x: 3.5
            y: 2.5
            color: "#FFFFFF"
            opacity: 0.72
        }
    }
}
