import QtQuick
import Span

Item {
    id: root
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
            ctx.lineWidth = 1.7
            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            if (root.kind === "minimize") {
                ctx.beginPath()
                ctx.moveTo(4, 10)
                ctx.lineTo(16, 10)
                ctx.stroke()
                return
            }

            if (root.kind === "restore") {
                ctx.beginPath()
                // Four corners pointing inward: leave immersive full screen.
                ctx.moveTo(8, 3)
                ctx.lineTo(8, 8)
                ctx.lineTo(3, 8)
                ctx.moveTo(12, 3)
                ctx.lineTo(12, 8)
                ctx.lineTo(17, 8)
                ctx.moveTo(17, 12)
                ctx.lineTo(12, 12)
                ctx.lineTo(12, 17)
                ctx.moveTo(3, 12)
                ctx.lineTo(8, 12)
                ctx.lineTo(8, 17)
                ctx.stroke()
                return
            }

            ctx.beginPath()
            // Four corners pointing outward: enter immersive full screen.
            ctx.moveTo(3, 8)
            ctx.lineTo(3, 3)
            ctx.lineTo(8, 3)
            ctx.moveTo(12, 3)
            ctx.lineTo(17, 3)
            ctx.lineTo(17, 8)
            ctx.moveTo(17, 12)
            ctx.lineTo(17, 17)
            ctx.lineTo(12, 17)
            ctx.moveTo(8, 17)
            ctx.lineTo(3, 17)
            ctx.lineTo(3, 12)
            ctx.stroke()
        }
    }
}
