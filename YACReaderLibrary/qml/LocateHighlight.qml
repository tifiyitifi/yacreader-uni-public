import QtQuick

// locate-in-library: the blue frame of Aves' locate-in-album, drawn over a cover. A 45 degree
// wedge of the border turns clockwise once and the frame fades out, so the row that was found
// is easy to spot without staying marked.
Item {
    id: root

    property bool active: false
    // Bumped on every request: asking twice for the same comic starts the frame again.
    property int revision: 0
    property color color: "#2E7DE9"
    property real borderWidth: 3

    // Aves' sweeper starts with the wedge at the top-left and turns a full circle.
    readonly property real startAngle: Math.PI * -3 / 4
    readonly property real sweepWindow: Math.PI / 4
    property real sweepAngle: 0

    opacity: 0
    visible: opacity > 0.001
    z: 2

    onSweepAngleChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()
    onBorderWidthChanged: canvas.requestPaint()
    // The canvas is hidden while the frame fades in; the first visible frame has to be drawn.
    onVisibleChanged: if (visible) canvas.requestPaint()

    onRevisionChanged: {
        if (active)
            start()
    }
    onActiveChanged: {
        if (!active)
            stop()
    }

    Component.onCompleted: {
        // The delegate can be created by the scroll that follows the request, with the row
        // already marked: the frame starts with the first frame of the delegate.
        if (active && revision > 0)
            start()
    }

    function start() {
        stop()
        opacity = 0
        sweepAngle = 0
        canvas.requestPaint()
        animation.restart()
    }

    function stop() {
        animation.stop()
        opacity = 0
        sweepAngle = 0
        canvas.requestPaint()
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        renderStrategy: Canvas.Cooperative

        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)

            if (root.opacity <= 0 || width <= 0 || height <= 0)
                return

            const cx = width / 2
            const cy = height / 2
            const radius = Math.sqrt(width * width + height * height) / 2

            // Aves' Sweeper clips the whole border with a rotating 45 degree wedge.
            ctx.save()
            ctx.beginPath()
            ctx.moveTo(cx, cy)
            ctx.arc(cx, cy, radius, root.startAngle + root.sweepAngle,
                    root.startAngle + root.sweepAngle + root.sweepWindow)
            ctx.closePath()
            ctx.clip()

            ctx.strokeStyle = root.color
            ctx.lineWidth = root.borderWidth
            const inset = root.borderWidth / 2
            ctx.strokeRect(inset, inset, width - root.borderWidth, height - root.borderWidth)
            ctx.restore()
        }
    }

    SequentialAnimation {
        id: animation

        // Aves: 150 ms fade in, 650 ms sweep, 150 ms fade out.
        PropertyAnimation { target: root; property: "opacity"; from: 0; to: 1; duration: 150 }
        PropertyAnimation {
            target: root
            property: "sweepAngle"
            from: 0
            // Aves stops a window short: the wedge ends on the start of the border, not
            // one wedge past it.
            to: Math.PI * 2 - root.sweepWindow
            duration: 650
            easing.type: Easing.InOutCubic
        }
        PauseAnimation { duration: 60 }
        PropertyAnimation { target: root; property: "opacity"; to: 0; duration: 150 }
        onFinished: root.sweepAngle = 0
    }
}
