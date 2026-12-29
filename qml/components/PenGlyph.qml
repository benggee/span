import QtQuick

Item {
    id: root
    property color penColor: "#25272B"
    property bool highlighter: false
    implicitWidth: 26
    implicitHeight: 32

    onPenColorChanged: glyph.requestPaint()
    onHighlighterChanged: glyph.requestPaint()

    Canvas {
        id: glyph
        anchors.fill: parent
        contextType: "2d"
        antialiasing: true

        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()

            if (root.highlighter) {
                ctx.fillStyle = root.penColor
                ctx.globalAlpha = 0.96
                ctx.beginPath()
                ctx.moveTo(7.5, 25.5)
                ctx.lineTo(10.5, 7)
                ctx.lineTo(17.5, 7)
                ctx.lineTo(19.5, 25.5)
                ctx.closePath()
                ctx.fill()

                ctx.globalAlpha = 0.55
                ctx.fillStyle = "#25272B"
                ctx.beginPath()
                ctx.moveTo(9.2, 24.5)
                ctx.lineTo(19.2, 24.5)
                ctx.lineTo(20.5, 28.5)
                ctx.lineTo(8.5, 28.5)
                ctx.closePath()
                ctx.fill()
                return
            }

            // Soft highlight gives coloured nibs enough presence on the dark dock.
            ctx.globalAlpha = 0.16
            ctx.fillStyle = root.penColor
            ctx.beginPath()
            ctx.ellipse(4, 4, 18, 24)
            ctx.fill()

            ctx.globalAlpha = 1
            ctx.fillStyle = root.penColor
            ctx.beginPath()
            ctx.moveTo(13, 29.5)
            ctx.lineTo(9.5, 21.2)
            ctx.lineTo(16.5, 21.2)
            ctx.closePath()
            ctx.fill()
            ctx.strokeStyle = "rgba(255, 255, 255, 0.48)"
            ctx.lineWidth = 0.85
            ctx.stroke()

            ctx.beginPath()
            ctx.moveTo(9.2, 21.5)
            ctx.lineTo(15.8, 21.5)
            ctx.lineTo(17.3, 6.2)
            ctx.quadraticCurveTo(17.1, 3.5, 14.4, 3.5)
            ctx.lineTo(11.2, 3.5)
            ctx.quadraticCurveTo(8.7, 3.5, 8.5, 6.2)
            ctx.closePath()
            ctx.fill()
            ctx.strokeStyle = "rgba(255, 255, 255, 0.34)"
            ctx.lineWidth = 0.7
            ctx.stroke()

            ctx.globalAlpha = 0.38
            ctx.fillStyle = "#FFFFFF"
            ctx.fillRect(11.2, 7.5, 1.2, 10.5)
        }
    }
}
