import QtQuick
import QtQuick3D
import Omarchy.Ambient

// A tiled desktop flying in space: windows open, close, swap and float around
// the mark, each move played on 3D keycaps with Omarchy's own shortcuts. The
// pointer or left stick looks around and focuses the window it points at; a
// click or A plays the next move, LB/RB change workspace. With music the windows
// bob, the blocks around them swell and the terminal shows the spectrum.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    // An upright screen steps back until the desktop fits across it.
    readonly property real back: Math.max(1, Math.min(2.6, 1.45 * height / Math.max(1, width)))
    property real pulse: 0
    // What sets it off; the pulse follows over a few frames, so nothing jumps.
    property real struck: 0
    property real spin: 0
    property real sinceMove: 0
    property int moves: 0
    property int focused: 0
    property int workspace: 0
    property string caption: ""
    property var keys: []
    property real keysAge: 100
    // The windows on screen, in tiling order; each is a slot of `panes`.
    property var tiles: [0, 1, 2]
    property int floating: -1
    property bool full: false

    readonly property real deskW: 400
    readonly property real deskH: 198

    // Dwindle, as Hyprland lays windows out: each one halves what is left,
    // along its longer side.
    function layout() {
        const list = tiles.filter(p => p !== floating);
        let box = { x: -deskW / 2, y: deskH / 2 + 24, w: deskW, h: deskH };
        for (let i = 0; i < list.length; ++i) {
            const last = i === list.length - 1;
            const wide = box.w > box.h * 1.15;
            const mine = { x: box.x, y: box.y, w: box.w, h: box.h };
            if (!last) {
                if (wide) { mine.w = box.w * 0.5; box = { x: box.x + mine.w, y: box.y, w: box.w - mine.w, h: box.h }; }
                else { mine.h = box.h * 0.5; box = { x: box.x, y: box.y - mine.h, w: box.w, h: box.h - mine.h }; }
            }
            panes.objectAt(list[i])?.settle(mine.x + mine.w / 2, mine.y - mine.h / 2, mine.w - 8, mine.h - 8, 0);
        }
        if (floating >= 0) panes.objectAt(floating)?.settle(18, 14, 176, 112, 58);
        if (full && focused >= 0) panes.objectAt(focused)?.settle(0, 24, deskW - 8, deskH - 8, 40);
    }

    function press(list, text) {
        keys = list;
        caption = text;
        keysAge = 0;
        struck = 1;
        sinceMove = 0;
    }

    function open() {
        const next = [0, 1, 2, 3, 4, 5].find(p => !tiles.includes(p));
        if (next === undefined) return false;
        const at = Math.max(0, tiles.indexOf(focused)) + 1;
        tiles = [...tiles.slice(0, at), next, ...tiles.slice(at)];
        panes.objectAt(next).appear();
        focused = next;
        // Omarchy's default bindings.
        const how = [[["SUPER", "RETURN"], "Terminal"], [["SUPER", "SHIFT", "B"], "Browser"], [["SUPER", "SHIFT", "F"], "File manager"],
                     [["SUPER", "SPACE"], "Omarchy menu"], [["SUPER", "SHIFT", "N"], "Editor"], [["SUPER", "SHIFT", "T"], "Activity"]][next];
        press(how[0], how[1]);
        return true;
    }
    function close() {
        if (tiles.length < 3) return false;
        const gone = focused;
        tiles = tiles.filter(p => p !== gone);
        if (floating === gone) floating = -1;
        panes.objectAt(gone).vanish();
        focused = tiles[tiles.length - 1];
        press(["SUPER", "W"], "Close window");
        return true;
    }
    function swap() {
        const a = tiles.indexOf(focused), b = (a + 1) % tiles.length;
        const next = tiles.slice();
        next[a] = tiles[b];
        next[b] = tiles[a];
        tiles = next;
        press(["SUPER", "SHIFT", "→"], "Swap windows");
    }
    function toggleFloat() {
        floating = floating >= 0 ? -1 : focused;
        press(["SUPER", "T"], floating >= 0 ? "Float" : "Tile");
    }
    function toggleFull() {
        full = !full;
        press(["SUPER", "F"], full ? "Full screen" : "Back to tiles");
    }
    function goWorkspace(step) {
        full = false;
        floating = -1;
        workspace = (workspace + step + 4) % 4;
        const sets = [[0, 1, 2], [4, 0, 5, 3], [1, 4], [5, 2, 0, 4, 1]];
        const next = sets[workspace];
        for (let p = 0; p < 6; ++p) {
            if (tiles.includes(p) && !next.includes(p)) panes.objectAt(p).vanish();
            else if (!tiles.includes(p) && next.includes(p)) panes.objectAt(p).appear();
            panes.objectAt(p).kick(step);
        }
        tiles = next;
        focused = next[0];
        spin += step;
        press(["SUPER", String(workspace + 1)], "Workspace " + (workspace + 1));
        layout();
    }
    function play() {
        // A tour of moves, written so each one shows something new.
        const tour = ["open", "swap", "float", "open", "float", "full", "full", "close", "swap", "space"];
        const move = tour[moves % tour.length];
        moves += 1;
        if (full && move !== "full") full = false;
        if (move === "open") { if (!open()) swap(); }
        else if (move === "close") { if (!close()) swap(); }
        else if (move === "swap") swap();
        else if (move === "float") toggleFloat();
        else if (move === "full") toggleFull();
        else { goWorkspace(1); return; }
        layout();
    }

    // What a move and a beat have in common.
    readonly property real thump: Math.max(pulse, ambient.audio.kick * 0.7)

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 0
        onFire: scene.play()
        onCycle: step => scene.goWorkspace(step)
        onButton: name => {
            if (name === "b") { if (scene.close()) scene.layout(); }
            else if (name === "x") { scene.toggleFloat(); scene.layout(); }
            else { scene.toggleFull(); scene.layout(); }
        }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
            }
            scene.keysAge += dt;
            scene.sinceMove += dt;
            scene.struck *= Math.exp(-dt * 1.8);
            scene.pulse += (scene.struck - scene.pulse) * (1 - Math.exp(-dt * (scene.struck > scene.pulse ? 14 : 60)));
            if (scene.sinceMove > 2.7) scene.play();
            for (let p = 0; p < 6; ++p) panes.objectAt(p)?.step(dt);
            // Focus follows the pointer, as it does on the desktop.
            if (pilot.manual > 0.5 && !scene.full) {
                const x = pilot.steerX * 215, y = pilot.steerY * 120;
                const under = scene.tiles.find(p => {
                    const w = panes.objectAt(p);
                    return w && Math.abs(w.px - x) < w.pw / 2 && Math.abs(w.py - y) < w.ph / 2;
                });
                if (under !== undefined) scene.focused = under;
            }
        }
    }
    Component.onCompleted: {
        for (const p of tiles) panes.objectAt(p).appear();
        layout();
    }

    component Body: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time
        property real light: themed.light
        property real kick: ambient.audio.kick
        property matrix4x4 spectrum: ambient.audio.spectrum
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality }

        Node {
            y: 6
            eulerRotation.y: Math.sin(scene.time * 0.21) * 15 + pilot.steerX * -13 + pilot.orbitX
            eulerRotation.x: Math.sin(scene.time * 0.16 + 1) * 4 - 2 + pilot.steerY * 9 + pilot.orbitY
            PerspectiveCamera {
                z: (388 - pilot.boost * 110 + Math.sin(scene.time * 0.29) * 14) * scene.back
                eulerRotation.z: Math.sin(scene.time * 0.23) * 2 + pilot.steerX * -1.5
                fieldOfView: 46
                clipNear: 5
                clipFar: 5000
            }
        }

        Nebula { colors: themed; time: scene.time * 1.6; flash: scene.thump * 0.3 }

        // The mark turning behind the desktop, and rings of blocks around it.
        Node {
            z: -255
            y: 22
            eulerRotation.y: Math.sin(scene.time * 0.30) * 32 + scene.pulse * 8
            eulerRotation.x: Math.sin(scene.time * 0.4) * 14
            scale: Qt.vector3d(26, 26, 26).times(1 + scene.thump * 0.08)
            Model {
                geometry: LogoGeometry { depth: 2.6; bevel: 0.16 }
                materials: Body {
                    property real pulse: scene.thump
                    vertexShader: "core.vert"
                    fragmentShader: "core.frag"
                }
            }
        }
        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: [700, 1300, 2200][view.quality] }
            materials: Body {
                property real pulse: scene.thump
                property real count: [700, 1300, 2200][view.quality]
                property color hueD: themed.yellow
                property color hueE: themed.green
                vertexShader: "ring.vert"
                fragmentShader: "ring.frag"
            }
        }

        Repeater3D {
            id: panes
            model: 6
            Node {
                id: pane
                required property int index

                // Where it is, where it is going, and how fast.
                property real px: 0
                property real py: 0
                property real pz: -300
                property real pw: 100
                property real ph: 70
                property real shown: 0
                property real tilt: 0
                property var goal: ({ x: 0, y: 0, w: 100, h: 70, z: 0, on: 0 })
                property var speed: [0, 0, 0, 0, 0, 0, 0]

                function settle(x, y, w, h, z) { goal = { x: x, y: y, w: w, h: h, z: z, on: 1 }; }
                function appear() {
                    // Flies in out of the mark.
                    px = 0; py = 8; pz = -190; pw = 40; ph = 28; shown = 0;
                    speed = [0, 0, 120, 0, 0, 0, 260];
                    goal = Object.assign({}, goal, { on: 1 });
                }
                function vanish() { goal = { x: px * 2.6, y: py * 1.5 + 30, w: pw * 0.4, h: ph * 0.4, z: 190, on: 0 }; }
                function kick(step) { speed[0] -= step * 420; speed[6] += step * 240; }
                function step(dt) {
                    // Springs, in steps small enough to stay calm at 20 fps.
                    const n = Math.max(1, Math.ceil(dt * 120)), h = dt / n, s = speed;
                    for (let i = 0; i < n; ++i) {
                        s[0] += ((goal.x - px) * 85 - s[0] * 12.5) * h; px += s[0] * h;
                        s[1] += ((goal.y - py) * 85 - s[1] * 12.5) * h; py += s[1] * h;
                        s[2] += ((goal.z - pz) * 60 - s[2] * 11) * h; pz += s[2] * h;
                        s[3] += ((goal.w - pw) * 95 - s[3] * 14) * h; pw += s[3] * h;
                        s[4] += ((goal.h - ph) * 95 - s[4] * 14) * h; ph += s[4] * h;
                        s[5] += ((goal.on - shown) * 60 - s[5] * 14) * h; shown += s[5] * h;
                        s[6] += (-tilt * 60 - s[6] * 7) * h; tilt += s[6] * h;
                    }
                }

                readonly property bool hot: scene.focused === index
                property real heat: hot ? 1 : 0
                Behavior on heat { NumberAnimation { duration: 220 } }

                visible: shown > 0.02
                // The desk is a shallow bowl around the viewer.
                position: Qt.vector3d(px, py + Math.sin(scene.time * 0.8 + index * 1.9) * 1.6,
                                      pz + px * px * 0.0011 + heat * 9 + ambient.audio.band(1 + index * 2) * 15 + Math.sin(scene.time * 0.6 + index * 2.3) * 3)
                eulerRotation.y: -px * 0.105 + tilt * 0.55 + speed[0] * 0.05
                eulerRotation.x: py * 0.05 - speed[1] * 0.04

                Model {
                    source: "#Cube"
                    scale: Qt.vector3d(pane.pw / 100, pane.ph / 100, 0.05)
                    opacity: Math.max(0, Math.min(1, pane.shown))
                    materials: Body {
                        property vector2d span: Qt.vector2d(pane.pw, pane.ph)
                        property real heat: pane.heat
                        property real shown: Math.max(0, Math.min(1, pane.shown))
                        property color own: [themed.accent, themed.cyan, themed.yellow, themed.magenta, themed.green, themed.red][pane.index]
                        property TextureInput screen: TextureInput {
                            texture: Texture {
                                sourceItem: WindowContent {
                                    width: Math.max(160, Math.round(pane.goal.w * 2.8))
                                    height: Math.max(110, Math.round(pane.goal.h * 2.8))
                                    kind: pane.index
                                    colors: themed
                                    time: scene.time
                                    running: pane.goal.on === 1
                                    age: scene.keysAge
                                }
                            }
                        }
                        vertexShader: "pane.vert"
                        fragmentShader: "pane.frag"
                    }
                }
            }
        }

        // The keys that did it.
        Node {
            y: -88
            z: 62
            eulerRotation.x: -20
            Node {
                y: -20
                scale: Qt.vector3d(0.2, 0.2, 0.2)
                opacity: Math.min(1, scene.keysAge * 5)
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: scene.caption
                    color: themed.foreground
                    font { family: "JetBrainsMono Nerd Font"; pixelSize: 52; bold: true; letterSpacing: 2 }
                }
            }
            Repeater3D {
                model: scene.keys
                Node {
                    id: cap
                    required property int index
                    required property string modelData
                    readonly property var widths: scene.keys.map(k => k.length > 2 ? 21 + k.length * 6.2 : 30)
                    readonly property real wide: widths[index]
                    readonly property real start: widths.slice(0, index).reduce((a, b) => a + b + 5, 0)
                    readonly property real total: widths.reduce((a, b) => a + b + 5, -5)
                    // Down in turn, held together, then up.
                    readonly property real age: scene.keysAge - index * 0.09
                    readonly property real down: Math.max(0, Math.min(1, age * 14)) * Math.max(0, Math.min(1, (0.75 - age) * 6))
                    x: start + wide / 2 - total / 2
                    y: Math.max(0, 1 - scene.keysAge * 6 + index * 0.4) * 18
                    z: -down * 7
                    Model {
                        source: "#Cube"
                        scale: Qt.vector3d(cap.wide / 100, 0.27, 0.15)
                        materials: Body {
                            property vector2d span: Qt.vector2d(cap.wide, 27)
                            property real down: cap.down
                            property TextureInput label: TextureInput {
                                texture: Texture {
                                    sourceItem: Rectangle {
                                        width: Math.round(cap.wide * 6)
                                        height: 162
                                        color: "black"
                                        Text {
                                            anchors.centerIn: parent
                                            text: cap.modelData
                                            color: "white"
                                            font { family: "JetBrainsMono Nerd Font"; pixelSize: cap.modelData.length > 2 ? 58 : 84; bold: true }
                                        }
                                    }
                                }
                            }
                            vertexShader: "pane.vert"
                            fragmentShader: "key.frag"
                        }
                    }
                }
            }
        }
    }
}
