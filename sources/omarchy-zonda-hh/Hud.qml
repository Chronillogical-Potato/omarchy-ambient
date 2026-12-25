import QtQuick
import QtQuick.Shapes

// What the driver reads while playing: the speed on its dial, how far they have
// come, against the longest drive before, and the marks they have picked up. In the theme's colors, over the scene.
Item {
    id: hud
    property var colors
    // Kilometers an hour, meters, marks.
    property real speed: 0
    property real distance: 0
    property int marks: 0
    property real nitro: 0
    // 0..1, how much of it is there.
    property real shown: 0
    property real hint: 0
    // How far above the bottom the keys are told, clear of a dock and of what else is there.
    property real low: 84
    readonly property real most: 420
    readonly property real unit: Math.max(0.45, Math.min(height / 1080, width / 1400))
    readonly property color tone: Qt.tint(colors.accent, Qt.rgba(colors.red.r, colors.red.g, colors.red.b, Math.max(0, Math.min(1, (speed - 270) / 110))))

    // The longest drive before this one: the whole length of the bar until it is passed.
    // The first one has a kilometer to go.
    property real best: 0
    property real beat: 0
    property real time: 0
    readonly property real goal: best > 0 ? best : 1000
    readonly property bool record: distance > goal
    // The same for the marks, with 25 to pick up the first time.
    property int mostMarks: 0
    readonly property int marksGoal: mostMarks > 0 ? mostMarks : 25
    readonly property bool marksRecord: marks > marksGoal
    onRecordChanged: cheer.say(record, "DISTANCE RECORD")
    onMarksRecordChanged: { cheer.say(marksRecord, "OMARCHY RECORD"); if (marksRecord) shine.restart(); }

    function picked() { hop.restart(); ring.restart(); }
    // The middle of the mark on the counter, and its size.
    function mark() { const p = coin.mapToItem(hud, coin.width / 2, coin.height / 2); return Qt.vector3d(p.x, p.y, coin.width); }
    function far(m) { return m < 1000 ? Math.floor(m) + " m" : (m / 1000).toFixed(m < 1e5 ? 2 : 1) + " km"; }
    function hue(p) { const c = [colors.accent, colors.magenta, colors.yellow, colors.cyan], t = ((p % 1) + 1) % 1 * 4, i = Math.floor(t), a = c[i % 4], b = c[(i + 1) % 4], k = t - i; return Qt.rgba(a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, 1); }

    visible: shown > 0.01
    opacity: shown

    // Something darker under a small label, for whatever neon passes behind it.
    component Backing: Rectangle {
        z: -1
        anchors { fill: parent; margins: -7 * hud.unit; leftMargin: -14 * hud.unit; rightMargin: -14 * hud.unit }
        radius: height / 2
        color: Qt.rgba(hud.colors.background.r, hud.colors.background.g, hud.colors.background.b, 0.62)
    }
    component Label: Text {
        color: hud.colors.foreground
        font { family: "JetBrainsMono Nerd Font"; bold: true; pixelSize: 22 * hud.unit }
        style: Text.Outline
        styleColor: Qt.rgba(hud.colors.background.r, hud.colors.background.g, hud.colors.background.b, 0.55)
    }
    component Arc: Shape {
        id: arc
        property color tint
        property real wide: 6
        property real from: 0
        property real to: 1
        property real inset: 0
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: arc.tint
            strokeWidth: arc.wide * hud.unit
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            PathAngleArc {
                centerX: arc.width / 2; centerY: arc.height / 2
                radiusX: arc.width / 2 - arc.inset * hud.unit; radiusY: radiusX
                startAngle: 140 + 260 * arc.from
                sweepAngle: 260 * Math.max(0.0001, arc.to - arc.from)
            }
        }
    }

    // The dial, clear of a dock along the bottom.
    Item {
        id: dial
        width: 300 * hud.unit
        height: width
        anchors { right: parent.right; bottom: parent.bottom; rightMargin: 64 * hud.unit; bottomMargin: 84 * hud.unit + 24 * (1 - hud.shown) }
        Rectangle {
            anchors.fill: parent
            anchors.margins: -10 * hud.unit
            radius: width / 2
            color: Qt.rgba(hud.colors.background.r, hud.colors.background.g, hud.colors.background.b, 0.55)
        }
        Arc { tint: Qt.rgba(hud.colors.foreground.r, hud.colors.foreground.g, hud.colors.foreground.b, 0.18); inset: 12; wide: 10 }
        Arc { tint: Qt.rgba(hud.colors.red.r, hud.colors.red.g, hud.colors.red.b, 0.55); inset: 25; wide: 3; from: 340 / hud.most }
        // Its glow under the needle's light.
        Arc { tint: Qt.rgba(hud.tone.r, hud.tone.g, hud.tone.b, 0.22 + 0.25 * hud.nitro); inset: 12; wide: 24; to: Math.min(1, hud.speed / hud.most) }
        Arc { tint: hud.tone; inset: 12; wide: 10; to: Math.min(1, hud.speed / hud.most) }
        Repeater {
            model: 8
            Item {
                required property int index
                anchors.fill: parent
                rotation: 140 + 260 * index * 60 / hud.most
                Rectangle {
                    x: parent.width - 42 * hud.unit; y: parent.height / 2 - height / 2
                    width: 11 * hud.unit; height: 3 * hud.unit; radius: height / 2
                    color: hud.colors.foreground
                    opacity: hud.speed >= index * 60 ? 0.95 : 0.4
                }
                Label {
                    x: parent.width - 66 * hud.unit - width / 2; y: parent.height / 2 - height / 2
                    rotation: -parent.rotation
                    text: index * 60
                    font { pixelSize: 14 * hud.unit; bold: false }
                    opacity: 0.75
                }
            }
        }
        Label {
            anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: -6 * hud.unit }
            text: Math.round(hud.speed)
            font.pixelSize: 78 * hud.unit
        }
        Label {
            anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: 52 * hud.unit }
            text: "KM/H"
            color: hud.tone
            font { pixelSize: 19 * hud.unit; letterSpacing: 3 * hud.unit }
        }
        Label {
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 14 * hud.unit }
            text: hud.far(hud.distance)
            font.pixelSize: 26 * hud.unit
        }
    }

    // The marks picked up, under the bar, where they fly to. What holds them fills up to
    // the most there have been, and past that it is alight as the bar is.
    Rectangle {
        id: pill
        property real glory: hud.marksRecord ? 1 : 0
        property real burst: 0
        Behavior on glory { enabled: hud.marksRecord; NumberAnimation { duration: 500; easing.type: Easing.OutCubic } }
        anchors { fill: purse; margins: -9 * hud.unit; leftMargin: -20 * hud.unit; rightMargin: -24 * hud.unit }
        radius: height / 2
        color: Qt.rgba(hud.colors.background.r, hud.colors.background.g, hud.colors.background.b, 0.55)
        scale: 1 + 0.12 * burst
        SequentialAnimation {
            id: shine
            NumberAnimation { target: pill; property: "burst"; from: 0; to: 1; duration: 160; easing.type: Easing.OutQuad }
            NumberAnimation { target: pill; property: "burst"; to: 0; duration: 900; easing.type: Easing.InOutQuad }
        }
        Repeater {
            model: 3
            Rectangle {
                required property int index
                readonly property real out: (index + 1) * (4 + 5 * pill.burst) * hud.unit
                anchors { fill: parent; margins: -out }
                visible: pill.glory > 0
                radius: height / 2
                color: hud.hue(0.5 - hud.time * 0.35)
                opacity: pill.glory * (0.10 + 0.08 * hud.beat + 0.10 * pill.burst)
            }
        }
        Item {
            width: parent.width * Math.min(1, hud.marks / hud.marksGoal); height: parent.height
            clip: true
            Behavior on width { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
            Rectangle {
                id: level
                width: pill.width; height: pill.height; radius: height / 2
                function at(p) { const c = hud.colors.yellow, h = hud.hue(p * 0.6 - hud.time * 0.35), g = pill.glory; return Qt.rgba(c.r + (h.r - c.r) * g, c.g + (h.g - c.g) * g, c.b + (h.b - c.b) * g, 0.28 + 0.27 * g); }
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: level.at(0.0) }
                    GradientStop { position: 0.33; color: level.at(0.33) }
                    GradientStop { position: 0.67; color: level.at(0.67) }
                    GradientStop { position: 1.0; color: level.at(1.0) }
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: "transparent"
            border { width: (1.5 + pill.glory) * hud.unit; color: pill.glory > 0 ? hud.hue(0.5 - hud.time * 0.35) : Qt.rgba(hud.colors.foreground.r, hud.colors.foreground.g, hud.colors.foreground.b, 0.28) }
        }
    }
    Label {
        anchors { left: pill.right; leftMargin: 26 * hud.unit; verticalCenter: pill.verticalCenter }
        text: (hud.mostMarks > 0 || hud.marksRecord ? "\uf091 " : "\uf11e ") + Math.max(hud.marksGoal, hud.marks)
        color: hud.marksRecord ? hud.colors.yellow : hud.colors.foreground
        font.pixelSize: 24 * hud.unit
        Backing {}
    }
    Row {
        id: purse
        spacing: 16 * hud.unit
        anchors { horizontalCenter: parent.horizontalCenter; top: bar.bottom; topMargin: 26 * hud.unit }
        Item {
            id: coin
            readonly property int cell: Math.max(2, Math.round(3.2 * hud.unit))
            width: cell * 15
            height: width
            anchors.verticalCenter: parent.verticalCenter
            // The mark on its own grid: a row, the first column of a run and its end.
            Repeater {
                model: ["###############", "#......#......#", "#.######...##.#", "#.#.........#.#", "#.#.........#.#", "#.#.........#.#", "#.#.........#.#", "###.........#.#", "#.#.........#.#", "#.#.........#.#", "#.#.........#.#", "#.#.........#.#", "#.###########.#", "#......#......#", "########.######"].reduce((all, row, y) => {
                    for (let x = 0, end; x < 15; x = end + 1) {
                        for (end = x; row[end] === "#";) ++end;
                        if (end > x) all.push([x, y, end - x]);
                    }
                    return all;
                }, [])
                Rectangle {
                    required property var modelData
                    x: modelData[0] * coin.cell; y: modelData[1] * coin.cell
                    width: modelData[2] * coin.cell; height: coin.cell
                    color: hud.colors.yellow
                }
            }
            // The light it lands with.
            Rectangle {
                id: halo
                anchors.centerIn: parent
                width: parent.width * (1.1 + 1.1 * (1 - opacity)); height: width; radius: width / 2
                color: "transparent"
                border { width: 3 * hud.unit; color: hud.colors.yellow }
                opacity: 0
                NumberAnimation { id: ring; target: halo; property: "opacity"; from: 0.9; to: 0; duration: 420; easing.type: Easing.OutQuad }
            }
            SequentialAnimation {
                id: hop
                NumberAnimation { target: coin; property: "scale"; to: 1.28; duration: 70; easing.type: Easing.OutQuad }
                NumberAnimation { target: coin; property: "scale"; to: 1; duration: 260; easing.type: Easing.OutBack }
            }
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: hud.marks
            font.pixelSize: 50 * hud.unit
        }
    }

    // How far, against the longest drive before. Past it the bar is full and its length
    // is this drive: the old record is a notch that falls behind, and light runs through.
    Item {
        id: bar
        property real glory: hud.record ? 1 : 0
        property real burst: 0
        readonly property real reach: Math.min(1, hud.distance / hud.goal) * width
        readonly property real notch: Math.min(1, hud.goal / Math.max(1, hud.distance)) * width
        width: Math.min(720 * hud.unit, hud.width * 0.55)
        height: 14 * hud.unit
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 68 * hud.unit - 24 * (1 - hud.shown) }
        Behavior on glory { enabled: hud.record; NumberAnimation { duration: 500; easing.type: Easing.OutCubic } }
        onGloryChanged: if (glory > 0 && !flare.running && burst === 0) flare.start()
        SequentialAnimation {
            id: flare
            NumberAnimation { target: bar; property: "burst"; from: 0.001; to: 1; duration: 160; easing.type: Easing.OutQuad }
            NumberAnimation { target: bar; property: "burst"; to: 0.001; duration: 900; easing.type: Easing.InOutQuad }
        }
        Connections { target: hud; function onRecordChanged() { if (!hud.record) bar.burst = 0; } }
        scale: 1 + 0.06 * burst

        Rectangle {
            anchors.fill: parent
            anchors.margins: -5 * hud.unit
            radius: height / 2
            color: Qt.rgba(hud.colors.background.r, hud.colors.background.g, hud.colors.background.b, 0.55)
            border { width: 1.5 * hud.unit; color: Qt.rgba(hud.colors.foreground.r, hud.colors.foreground.g, hud.colors.foreground.b, 0.28) }
        }
        // Its glow: wider past the record, and with the beat.
        Repeater {
            model: 3
            Rectangle {
                required property int index
                readonly property real out: (index + 1) * (4 + 3 * bar.glory + 5 * bar.burst) * hud.unit
                x: -out; y: -out
                width: Math.max(bar.height, bar.reach) + out * 2; height: bar.height + out * 2; radius: height / 2
                color: bar.glory > 0 ? hud.hue(-hud.time * 0.35) : hud.colors.accent
                opacity: 0.10 + bar.glory * (0.05 + 0.08 * hud.beat) + 0.10 * bar.burst
            }
        }
        Rectangle {
            id: fill
            width: Math.max(height, bar.reach); height: bar.height; radius: height / 2
            // Colors that run along it once it is a record.
            function at(p) { const c = Qt.tint(hud.colors.accent, Qt.rgba(1, 1, 1, 0.25 * p)), h = hud.hue(p * 0.9 - hud.time * 0.35), g = bar.glory; return Qt.rgba(c.r + (h.r - c.r) * g, c.g + (h.g - c.g) * g, c.b + (h.b - c.b) * g, 1); }
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: fill.at(0.0) }
                GradientStop { position: 0.2; color: fill.at(0.2) }
                GradientStop { position: 0.4; color: fill.at(0.4) }
                GradientStop { position: 0.6; color: fill.at(0.6) }
                GradientStop { position: 0.8; color: fill.at(0.8) }
                GradientStop { position: 1.0; color: fill.at(1.0) }
            }
        }
        // Strokes of light that rush by as fast as the road.
        Repeater {
            model: 12
            Rectangle {
                required property int index
                readonly property real p: ((index / 12 - hud.distance / 90) % 1 + 1) % 1
                visible: bar.glory > 0
                x: bar.height + p * (bar.width - bar.height * 2) - width / 2; y: bar.height * 0.18
                width: 5 * hud.unit; height: bar.height * 0.64; radius: width / 2
                rotation: 24
                color: "white"
                opacity: bar.glory * 0.75 * Math.min(1, p * 8, (1 - p) * 8)
            }
        }
        // The old record, falling behind.
        Rectangle {
            visible: bar.glory > 0
            x: bar.notch - width / 2; y: -7 * hud.unit
            width: 4 * hud.unit; height: bar.height + 14 * hud.unit; radius: width / 2
            color: hud.colors.foreground
            border { width: 1; color: hud.colors.background }
            opacity: bar.glory
        }
        Label {
            visible: bar.glory > 0 && hud.best > 0
            x: Math.max(0, Math.min(bar.width - width, bar.notch - width / 2)); y: -height - 7 * hud.unit
            text: hud.far(hud.goal)
            font { pixelSize: 16 * hud.unit; bold: false }
            opacity: 0.8 * bar.glory * Math.max(0, Math.min(1, (bar.width - bar.notch) / (70 * hud.unit)))
        }
        // Where the car is on it.
        Rectangle {
            readonly property real size: (24 + 5 * bar.glory * hud.beat + 10 * bar.burst) * hud.unit
            width: size; height: size; radius: size / 2
            x: Math.max(bar.height / 2, bar.reach - bar.height / 2) - size / 2; y: (bar.height - size) / 2
            color: "white"
            border { width: 4 * hud.unit; color: bar.glory > 0 ? hud.hue(0.9 - hud.time * 0.35) : hud.colors.accent }
        }
        // Its length: a flag for the first goal, a cup for a record.
        Label {
            anchors { left: parent.right; leftMargin: 32 * hud.unit; verticalCenter: parent.verticalCenter }
            text: (hud.best > 0 || hud.record ? "\uf091 " : "\uf11e ") + hud.far(Math.max(hud.goal, hud.distance))
            color: hud.record ? hud.colors.yellow : hud.colors.foreground
            font.pixelSize: 24 * hud.unit
            Backing {}
        }
        Rectangle {
            anchors { fill: cheer; margins: -8 * hud.unit; leftMargin: -26 * hud.unit; rightMargin: -20 * hud.unit }
            radius: height / 2
            color: Qt.rgba(hud.colors.background.r, hud.colors.background.g, hud.colors.background.b, 0.62)
            opacity: cheer.opacity
            scale: cheer.scale
            visible: cheer.visible
        }
        Label {
            id: cheer
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.bottom; topMargin: 100 * hud.unit }
            function say(on, what) { if (on) { text = what; shout.restart(); } else { shout.stop(); opacity = 0; } }
            color: hud.hue(-hud.time * 0.35)
            font { pixelSize: 44 * hud.unit; letterSpacing: 6 * hud.unit }
            opacity: 0
            visible: opacity > 0.01
            ParallelAnimation {
                id: shout
                NumberAnimation { target: cheer; property: "scale"; from: 1.8; to: 1; duration: 420; easing.type: Easing.OutBack }
                SequentialAnimation {
                    NumberAnimation { target: cheer; property: "opacity"; from: 0; to: 1; duration: 180 }
                    PauseAnimation { duration: 2600 }
                    NumberAnimation { target: cheer; property: "opacity"; to: 0; duration: 700 }
                }
            }
        }
    }

    Label {
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: hud.low * hud.unit }
        text: "WASD or arrows: drive   ·   Space: nitro   ·   Right button: look around   ·   Esc: leave"
        font { pixelSize: 19 * hud.unit; bold: false }
        opacity: hud.hint
        visible: opacity > 0.01
    }
}
