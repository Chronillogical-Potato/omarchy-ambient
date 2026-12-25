import QtQuick

// The race as the driver reads it: the place, who is ahead and by how much, what is left
// of the lap and the nitro in the tank. In the theme's colors, over the scene, beside Hud.
Item {
    id: board
    property var colors
    property real shown: 0
    property int place: 8
    property int lap: 1
    property int wins: 0
    // Meters to the end of the lap, and its length.
    property real remaining: 0
    property real length_: 5000
    // 0..1: the tank, what a shot takes of it, the slipstream and the shot being spent.
    property real tank: 0
    property real shot: 0.25
    property real wake: 0
    property real nitro: 0
    property real time: 0
    readonly property real unit: Math.max(0.45, Math.min(height / 1080, width / 1400))
    readonly property var hues: [colors.accent, colors.magenta, colors.cyan, colors.red, colors.green, colors.yellow, Qt.tint(colors.accent, Qt.rgba(colors.green.r, colors.green.g, colors.green.b, 0.5))]
    // A row for each of the others and the last one for the player: its place, name and gap.
    property var places: [0, 1, 2, 3, 4, 5, 6, 7]
    property var names: ["", "", "", "", "", "", "", ""]
    property var gaps: [0, 0, 0, 0, 0, 0, 0, 0]

    function tell(cars, driven) {
        const at = cars.map(r => r.d).concat([driven]);
        places = at.map(d => at.filter(o => o > d).length);
        names = cars.map(r => r.name).concat(["YOU"]);
        gaps = at.map(d => Math.round(d - driven));
    }
    function say(what, also, won) { title.text = what; under.text = also; toast.won = won === true; call.restart(); }
    // Asked for nitro that is not there.
    function empty() { shake.restart(); }

    visible: shown > 0.01
    opacity: shown

    component Label: Text {
        color: board.colors.foreground
        font { family: "JetBrainsMono Nerd Font"; bold: true; pixelSize: 22 * board.unit }
        style: Text.Outline
        styleColor: Qt.rgba(board.colors.background.r, board.colors.background.g, board.colors.background.b, 0.55)
    }
    component Plate: Rectangle {
        color: Qt.rgba(board.colors.background.r, board.colors.background.g, board.colors.background.b, 0.74)
        radius: 14 * board.unit
        border { width: 1.5 * board.unit; color: Qt.rgba(board.colors.foreground.r, board.colors.foreground.g, board.colors.foreground.b, 0.16) }
    }

    Plate {
        id: table
        x: 64 * board.unit - 24 * (1 - board.shown)
        y: 68 * board.unit
        width: 270 * board.unit
        height: 418 * board.unit

        Row {
            x: 20 * board.unit; y: 8 * board.unit
            spacing: 6 * board.unit
            Label {
                id: number
                text: board.place
                color: board.place === 1 ? board.colors.yellow : board.colors.foreground
                font.pixelSize: 84 * board.unit
                onTextChanged: pop.restart()
                NumberAnimation { id: pop; target: number; property: "scale"; from: 1.35; to: 1; duration: 320; easing.type: Easing.OutBack }
            }
            Label { anchors.baseline: number.baseline; text: "/ 8"; font.pixelSize: 32 * board.unit; opacity: 0.7 }
        }
        Column {
            anchors { right: parent.right; rightMargin: 20 * board.unit }
            y: 30 * board.unit
            Label { anchors.right: parent.right; text: "LAP " + board.lap; font.pixelSize: 24 * board.unit }
            Label { anchors.right: parent.right; text: "\uf091 " + board.wins; color: board.colors.yellow; font.pixelSize: 24 * board.unit; opacity: board.wins > 0 ? 1 : 0.45 }
        }
        // What is left of the lap.
        Rectangle {
            id: way
            x: 20 * board.unit; y: 112 * board.unit
            width: parent.width - 40 * board.unit; height: 5 * board.unit; radius: height / 2
            color: Qt.rgba(board.colors.foreground.r, board.colors.foreground.g, board.colors.foreground.b, 0.2)
            Rectangle { width: Math.max(height, parent.width * (1 - board.remaining / board.length_)); height: parent.height; radius: height / 2; color: board.colors.accent }
        }
        Repeater {
            model: 8
            Item {
                id: row
                required property int index
                readonly property bool me: index === 7
                readonly property int gap: board.gaps[index]
                x: 10 * board.unit
                y: (128 + 35 * board.places[index]) * board.unit
                width: table.width - 20 * board.unit; height: 33 * board.unit
                Behavior on y { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
                Rectangle { anchors.fill: parent; radius: 8 * board.unit; visible: row.me; color: board.colors.accent; opacity: 0.30 }
                Rectangle { x: 10 * board.unit; anchors.verticalCenter: parent.verticalCenter; width: 5 * board.unit; height: 20 * board.unit; radius: width / 2; color: row.me ? board.colors.foreground : board.hues[row.index] }
                Label { x: 26 * board.unit; anchors.verticalCenter: parent.verticalCenter; text: board.places[row.index] + 1 + "  " + board.names[row.index]; font { pixelSize: 19 * board.unit; bold: row.me } }
                Label { anchors { right: parent.right; rightMargin: 10 * board.unit; verticalCenter: parent.verticalCenter } visible: !row.me; text: (row.gap > 0 ? "+" : "") + row.gap + " m"; opacity: 0.65; font { pixelSize: 16 * board.unit; bold: false } }
            }
        }
    }

    // The tank, beside the dial: as many pieces as it has shots.
    Item {
        id: tank
        property real push: 0
        anchors { right: parent.right; bottom: parent.bottom; rightMargin: (64 + 300 + 36) * board.unit; bottomMargin: 96 * board.unit + 24 * (1 - board.shown) }
        width: 236 * board.unit; height: 62 * board.unit
        transform: Translate { x: tank.push }
        SequentialAnimation {
            id: shake
            loops: 2
            NumberAnimation { target: tank; property: "push"; to: 7 * board.unit; duration: 45 }
            NumberAnimation { target: tank; property: "push"; to: -7 * board.unit; duration: 70 }
            NumberAnimation { target: tank; property: "push"; to: 0; duration: 45 }
        }
        Plate { anchors { fill: parent; margins: -12 * board.unit } }
        Label {
            text: board.wake > 0.25 ? "SLIPSTREAM" : "NITRO"
            color: board.wake > 0.25 ? board.colors.cyan : board.colors.foreground
            font { pixelSize: 20 * board.unit; letterSpacing: 3 * board.unit }
        }
        Row {
            id: cells
            anchors.bottom: parent.bottom
            spacing: 7 * board.unit
            readonly property int many: Math.round(1 / board.shot)
            Repeater {
                model: cells.many
                Rectangle {
                    id: cell
                    required property int index
                    readonly property real full: Math.max(0, Math.min(1, board.tank * cells.many - index))
                    width: (tank.width - cells.spacing * (cells.many - 1)) / cells.many; height: 20 * board.unit; radius: 5 * board.unit
                    color: Qt.rgba(board.colors.foreground.r, board.colors.foreground.g, board.colors.foreground.b, 0.16)
                    Rectangle {
                        width: parent.width * cell.full; height: parent.height; radius: parent.radius
                        color: board.wake > 0.25 ? board.colors.cyan : board.colors.magenta
                        opacity: cell.full >= 1 ? 1 : 0.55
                    }
                }
            }
        }
    }

    // What there is to tell: the start, and how each lap ended.
    Item {
        id: toast
        property bool won: false
        anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: -board.height * 0.19 }
        width: Math.max(title.width, under.width); height: title.height + under.height
        opacity: 0
        visible: opacity > 0.01
        Plate { anchors { fill: parent; margins: -16 * board.unit; leftMargin: -40 * board.unit; rightMargin: -40 * board.unit } }
        Label { id: title; anchors.horizontalCenter: parent.horizontalCenter; color: toast.won ? board.colors.yellow : board.colors.foreground; font { pixelSize: 54 * board.unit; letterSpacing: 6 * board.unit } }
        Label { id: under; anchors { horizontalCenter: parent.horizontalCenter; top: title.bottom } color: board.colors.magenta; font { family: "Noto Sans CJK JP"; pixelSize: 30 * board.unit; letterSpacing: 8 * board.unit } }
        ParallelAnimation {
            id: call
            NumberAnimation { target: toast; property: "scale"; from: 1.5; to: 1; duration: 380; easing.type: Easing.OutBack }
            SequentialAnimation {
                NumberAnimation { target: toast; property: "opacity"; from: 0; to: 1; duration: 160 }
                PauseAnimation { duration: 1700 }
                NumberAnimation { target: toast; property: "opacity"; to: 0; duration: 500 }
            }
        }
    }
}
