import QtQuick
import Span

Item {
    id: root
    // "fullscreen" is the diagonal two-way arrow used for both full screen and
    // shrink; "menu" is the three-bar sidebar toggle.
    property string kind: "fullscreen"
    property color color: Theme.textPrimary

    implicitWidth: 20
    implicitHeight: 20

    onKindChanged: glyph.requestPaint()
    onColorChanged: glyph.requestPaint()

    Canvas {
        id: glyph
        width: 20
        height: 20
        anchors.centerIn: parent
        contextType: "2d"
        antialiasing: true

        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.strokeStyle = root.color

            if (root.kind === "menu") {
                ctx.lineWidth = 2
                ctx.lineCap = "butt"
                ctx.beginPath()
                ctx.moveTo(4, 5.5)
                ctx.lineTo(16, 5.5)
                ctx.moveTo(4, 10)
                ctx.lineTo(16, 10)
                ctx.moveTo(4, 14.5)
                ctx.lineTo(16, 14.5)
                ctx.stroke()
                return
            }

            // One diagonal arrow for both directions, matching OneNote's
            // full-screen / shrink control.
            ctx.lineWidth = 1.8
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            ctx.beginPath()
            ctx.moveTo(5, 15)
            ctx.lineTo(15, 5)
            ctx.moveTo(15, 5)
            ctx.lineTo(15, 10)
            ctx.moveTo(15, 5)
            ctx.lineTo(10, 5)
            ctx.moveTo(5, 15)
            ctx.lineTo(5, 10)
            ctx.moveTo(5, 15)
            ctx.lineTo(10, 15)
            ctx.stroke()
        }
    }
}
