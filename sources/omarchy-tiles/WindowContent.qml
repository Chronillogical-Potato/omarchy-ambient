import QtQuick
import Omarchy.Ambient

// What the six windows show, drawn in the theme's own colors.
Rectangle {
    id: win
    property int kind: 0
    required property ThemeColors colors
    property real time: 0
    property real age: 0
    property bool running: true
    readonly property var hues: [colors.accent, colors.cyan, colors.green, colors.yellow, colors.magenta, colors.red]
    // Text and gauges move ten times a second: enough for the eye, and the
    // texture is only drawn again when something in it changed.
    readonly property int beat: running ? Math.floor(time * 10) : 0
    readonly property bool playing: ambient.audio.playing
    // Twice as often as the text, and only while it is on screen.
    readonly property int look: running && playing && kind === 0 ? Math.floor(time * 20) : 0
    readonly property var bands: { look; return Array.from({ length: 16 }, (v, n) => ambient.audio.band(n)); }

    color: Qt.tint(colors.background, Qt.alpha(colors.foreground, 0.035))
    clip: true

    component Mono: Text {
        font { family: "JetBrainsMono Nerd Font"; pixelSize: 15 }
        color: win.colors.foreground
        textFormat: Text.StyledText
    }

    Loader {
        anchors { fill: parent; margins: 20 }
        sourceComponent: [terminal, browser, files, launcher, editor, activity][win.kind]
    }

    function rand(n) { const v = Math.sin(n * 12.9898) * 43758.5453; return v - Math.floor(v); }

    Component {
        id: terminal
        Column {
            spacing: 5
            readonly property int typed: win.beat % 130
            readonly property string command: "omarchy theme next"
            Row {
                spacing: 24
                Grid {
                    columns: 15
                    Repeater {
                        model: "###############" + "#......#......#" + "#.######...##.#" + "#.#.........#.#" + "#.#.........#.#"
                             + "#.#.........#.#" + "#.#.........#.#" + "###.........#.#" + "#.#.........#.#" + "#.#.........#.#"
                             + "#.#.........#.#" + "#.#.........#.#" + "#.###########.#" + "#......#......#" + "########.######"
                        Rectangle {
                            required property string modelData
                            required property int index
                            width: 8; height: 8
                            color: modelData === "#" ? win.hues[Math.floor(index / 15 / 3 + win.beat * 0.1) % 5] : "transparent"
                        }
                    }
                }
                Column {
                    spacing: 3
                    Repeater {
                        model: [["OS", "Omarchy"], ["WM", "Hyprland"], ["Shell", "bash"], ["Editor", "neovim"], ["Mood", "excellent"]]
                        Row {
                            required property var modelData
                            required property int index
                            Mono { text: modelData[0]; width: 74; color: win.hues[index % 5]; font.bold: true }
                            Mono { text: modelData[1] }
                        }
                    }
                }
            }
            Item { width: 1; height: 2 }
            Row {
                spacing: 6
                Repeater {
                    model: 6
                    Rectangle { required property int index; width: 34; height: 14; radius: 3; color: win.hues[index] }
                }
            }
            Item { width: 1; height: 2 }
            Mono {
                text: "<font color='" + win.colors.green + "'>❯</font> " + parent.command.slice(0, Math.max(0, parent.typed - 8))
                    + (parent.typed < 30 && win.beat % 6 < 4 ? "▌" : "")
            }
            Repeater {
                model: ["Terminal, editor, bar and lock screen", "All in one palette. No restart.", "✓ Done"]
                Mono {
                    required property string modelData
                    required property int index
                    visible: parent.typed > 34 + index * 6
                    text: modelData
                    color: index === 2 ? win.colors.green : win.colors.foreground
                    opacity: index === 2 ? 1 : 0.75
                }
            }
            Item { width: 1; height: 8 }
            // The palette as a wave.
            Row {
                spacing: 3
                Repeater {
                    model: Math.floor((win.width - 40) / 13)
                    Item {
                        required property int index
                        width: 10
                        height: Math.max(0, Math.min(210, win.height - 350))
                        Rectangle {
                            width: 10; radius: 2
                            readonly property real drawn: 0.12 + 0.44 * (1 + Math.sin(parent.index * 0.33 + win.beat * 0.22) * Math.cos(parent.index * 0.11 - win.beat * 0.07))
                            // The spectrum while there is one.
                            height: parent.height * (win.playing ? 0.05 + 0.95 * win.bands[Math.floor(parent.index * 1.3) % 16] : drawn)
                            anchors.bottom: parent.bottom
                            color: win.hues[Math.floor(parent.index / 7) % 6]
                            opacity: 0.85
                        }
                    }
                }
            }
        }
    }

    Component {
        id: browser
        Column {
            id: page
            spacing: 12
            Rectangle {
                width: parent.width; height: 28; radius: 14
                color: Qt.alpha(win.colors.foreground, 0.08)
                Mono { anchors.centerIn: parent; text: "omarchy.org"; opacity: 0.8 }
            }
            Rectangle {
                width: parent.width; height: Math.max(70, win.height * 0.34); radius: 6
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: win.colors.accent }
                    GradientStop { position: 0.5 + 0.35 * Math.sin(win.beat * 0.06); color: win.colors.magenta }
                    GradientStop { position: 1; color: win.colors.cyan }
                }
                Text {
                    anchors.centerIn: parent
                    text: "OMARCHY"
                    color: win.colors.background
                    font { family: "JetBrainsMono Nerd Font"; pixelSize: Math.min(56, page.width / 7); bold: true; letterSpacing: 4 }
                }
            }
            Repeater {
                model: 5
                Rectangle {
                    required property int index
                    width: page.width * (0.55 + 0.4 * win.rand(index + 3)); height: 9; radius: 4
                    color: Qt.alpha(win.colors.foreground, index === 0 ? 0.55 : 0.22)
                }
            }
        }
    }

    Component {
        id: files
        Flow {
            spacing: 16
            Repeater {
                model: ["Work", "Pictures", "Music", "Videos", "Games", "Notes", "Themes", "Projects", "Downloads", "dotfiles"]
                Column {
                    id: folder
                    required property string modelData
                    required property int index
                    readonly property bool picked: Math.floor(win.beat / 9) % 10 === index
                    spacing: 5
                    Rectangle {
                        width: 84; height: 58; radius: 7
                        color: folder.picked ? win.hues[folder.index % 6] : Qt.alpha(win.hues[folder.index % 6], 0.4)
                        Rectangle { x: 6; y: -6; width: 34; height: 12; radius: 4; color: parent.color; z: -1 }
                    }
                    Mono { width: 84; text: folder.modelData; horizontalAlignment: Text.AlignHCenter; font.pixelSize: 13; elide: Text.ElideRight }
                }
            }
        }
    }

    Component {
        id: launcher
        Column {
            id: menu
            spacing: 4
            readonly property int row: Math.floor(win.beat / 6) % 6
            Mono { text: "Go…" + (win.beat % 8 < 5 ? "▏" : ""); font.pixelSize: 18; opacity: 0.8 }
            Repeater {
                model: ["󰀻  Apps", "󰧑  Learn", "󱓞  Trigger", "󰏘  Style", "  Setup", "󰉉  Install"]
                Rectangle {
                    required property string modelData
                    required property int index
                    width: menu.width; height: Math.min(28, Math.max(20, Math.floor((win.height - 84) / 6))); radius: 5
                    color: menu.row === index ? win.colors.accent : "transparent"
                    Mono {
                        anchors { verticalCenter: parent.verticalCenter; left: parent.left; leftMargin: 12 }
                        text: parent.modelData
                        font.pixelSize: Math.min(16, parent.height - 7)
                        color: menu.row === parent.index ? win.colors.background : win.colors.foreground
                    }
                }
            }
        }
    }

    Component {
        id: editor
        Column {
            id: code
            spacing: 4
            readonly property int first: Math.floor(win.beat / 7)
            Repeater {
                model: Math.max(3, Math.floor((win.height - 40) / 21))
                Row {
                    id: line
                    required property int index
                    readonly property int number: code.first + index + 1
                    spacing: 7
                    Mono { text: line.number % 1000; width: 34; opacity: 0.35; horizontalAlignment: Text.AlignRight; height: 17; font.pixelSize: 13 }
                    Item { width: 4 + Math.floor(win.rand(Math.floor(line.number / 3)) * 4) * 18; height: 1 }
                    Repeater {
                        model: 1 + Math.floor(win.rand(line.number * 3.1) * 5)
                        Rectangle {
                            required property int index
                            width: 16 + win.rand(line.number * 7 + index) * 62; height: 10; radius: 3
                            anchors.verticalCenter: parent.verticalCenter
                            color: win.hues[Math.floor(win.rand(line.number * 13 + index * 5) * 6)]
                            opacity: 0.9
                        }
                    }
                }
            }
        }
    }

    Component {
        id: activity
        Item {
            id: graphs
            Mono { id: head; text: "cpu " + Math.round(ambient.load.cpu * 100) + "%"; font.bold: true; color: win.colors.green }
            Row {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; top: head.bottom; topMargin: 10 }
                spacing: 4
                Repeater {
                    model: 26
                    Item {
                        required property int index
                        width: (graphs.width - 100) / 26; height: parent.height
                        Rectangle {
                            readonly property real v: {
                                const n = win.beat * 0.35 + parent.index;
                                return Math.min(1, 0.12 + ambient.load.cpu * 0.7 + 0.42 * Math.abs(Math.sin(n * 0.31) * Math.sin(n * 0.173 + 1)));
                            }
                            width: parent.width; height: parent.height * v; radius: 2
                            anchors.bottom: parent.bottom
                            color: v > 0.72 ? win.colors.red : v > 0.45 ? win.colors.yellow : win.colors.green
                        }
                    }
                }
            }
        }
    }
}
