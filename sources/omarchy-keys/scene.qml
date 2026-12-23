import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "keys.js" as Keys

// A keyboard the size of a stage that types "omarchy". Each letter's cubes leap
// off its key and take their place in the name overhead; Return sets it off and
// the next shortcut clears it. The pointer or left stick leans over the keys; a
// click or A presses the one under it. Music plays the keys as an equalizer.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    // An upright screen steps back until the name fits across it.
    readonly property real back: Math.max(1, Math.min(2.6, 1.45 * height / Math.max(1, width)))
    // Letters already typed; -1..6, and the time each one left its key.
    property int typed: 0
    property var leaps: [-100, -100, -100, -100, -100, -100, -100]
    property real gone: -100
    property real cheer: 0
    property real cheerGoal: 0
    property real wait: 1.2
    property int line: 0
    // The last six presses: x, z, when, how hard.
    property var presses: [0, 1, 2, 3, 4, 5].map(() => Qt.vector4d(0, 0, -100, 0))
    // Up to three keys held down together.
    property var held: [-1, -1, -1]
    property real holdUntil: 0

    readonly property var chords: [["Super", "Space"], ["Super", "Return"], ["Super", "Shift", "B"], ["Super", "W"], ["Super", "Shift", "T"], ["Super", "1"], ["Super", "Esc"]]

    // Where the pointer's ray meets the tops of the keys.
    readonly property vector3d touch: {
        const from = camera.scenePosition;
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360);
        const wide = tall * scene.width / Math.max(1, scene.height);
        const dir = camera.forward.plus(camera.right.times(pilot.steerX * wide)).plus(camera.up.times(pilot.steerY * tall));
        const reach = dir.y < -0.02 ? Math.min(900, (9 - from.y) / dir.y) : 900;
        return from.plus(dir.times(reach));
    }

    function press(names, strength) {
        const next = [-1, -1, -1], log = presses.slice();
        names.slice(0, 3).forEach((name, n) => {
            const k = Keys.find(name);
            if (k < 0) return;
            next[n] = k;
            log.pop();
            log.unshift(Qt.vector4d(Keys.ALL[k].x, Keys.ALL[k].z, time, strength));
        });
        held = next;
        presses = log;
        holdUntil = time + 0.16 + names.length * 0.09;
    }

    function type() {
        if (typed < 7) {
            press(["OMARCHY"[typed]], 1);
            const l = leaps.slice();
            l[typed] = time;
            leaps = l;
            typed += 1;
            wait = typed === 7 ? 1.5 : 0.24 + Math.random() * 0.2;
        } else if (typed === 7) {
            press(["Return"], 1.6);
            cheerGoal = 1;
            typed = 8;
            wait = 7;
        } else {
            press(chords[line++ % chords.length], 1.2);
            gone = time;
            typed = 0;
            wait = 2.6;
        }
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 0
        onFire: {
            const k = Keys.under(scene.touch.x, scene.touch.z);
            if (k >= 0) scene.press([Keys.ALL[k].name], 1.6);
            else scene.wait = 0;
        }
        onCycle: scene.wait = 0
        onButton: { scene.cheerGoal = 1; scene.press(["Super", "Space"], 1.6); }
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
                // What happened before keeps its age.
                scene.leaps = scene.leaps.map(t => t - scene.loop);
                scene.gone -= scene.loop;
                scene.holdUntil -= scene.loop;
                scene.presses = scene.presses.map(p => Qt.vector4d(p.x, p.y, p.z - scene.loop, p.w));
            }
            scene.cheerGoal *= Math.exp(-dt * 0.9);
            scene.cheer += (scene.cheerGoal - scene.cheer) * (1 - Math.exp(-dt * (scene.cheerGoal > scene.cheer ? 11 : 3)));
            scene.wait -= dt * (1 + Math.max(0, pilot.boost) * 2);
            if (scene.wait <= 0) scene.type();
            if (scene.time > scene.holdUntil && scene.held[0] >= 0) scene.held = [-1, -1, -1];
        }
    }

    component Lit: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time
        property real light: themed.light
        property real cheer: scene.cheer
        property real kick: ambient.audio.kick
        property matrix4x4 spectrum: ambient.audio.spectrum
        property vector4d press0: scene.presses[0]
        property vector4d press1: scene.presses[1]
        property vector4d press2: scene.presses[2]
        property vector4d press3: scene.presses[3]
        property vector4d press4: scene.presses[4]
        property vector4d press5: scene.presses[5]
        property vector3d touch: scene.touch
        property real touching: 0.15 + pilot.manual * 0.85
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.red
        property color hueF: themed.green
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality }

        // The legends, one per cell of an 8 x 8 sheet.
        Texture {
            id: legends
            sourceItem: Rectangle {
                width: 1536
                height: 1536
                color: "black"
                Repeater {
                    model: Keys.ALL
                    Text {
                        required property var modelData
                        required property int index
                        x: (index % 8) * 192
                        y: Math.floor(index / 8) * 192
                        width: 192
                        height: 192
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: modelData.name === "Super" ? "" : modelData.label
                        color: "white"
                        font { family: "JetBrainsMono Nerd Font"; bold: true; pixelSize: text.length > 2 ? 50 : 104 }
                    }
                }
            }
        }

        Node {
            y: 32
            z: -22
            eulerRotation.y: Math.sin(scene.time * 0.07) * 24 + pilot.steerX * -15 + pilot.orbitX
            Node {
                eulerRotation.x: -27 + Math.sin(scene.time * 0.053 + 1) * 8 + pilot.steerY * 11 + pilot.orbitY * 0.5
                PerspectiveCamera {
                    id: camera
                    z: (262 - pilot.boost * 70 + scene.cheer * 10) * scene.back
                    fieldOfView: 44 + pilot.boost * 9
                    clipNear: 2
                    clipFar: 6000
                }
            }
        }

        Nebula { colors: themed; time: scene.time; flash: scene.cheer * 0.30 }

        // The case, lit by what the keys let through.
        Model {
            source: "#Cube"
            y: -7
            scale: Qt.vector3d(3.12, 0.11, 1.08)
            materials: Lit {
                vertexShader: "plate.vert"
                fragmentShader: "plate.frag"
            }
        }

        Model {
            geometry: ProceduralMesh {
                Component.onCompleted: {
                    const g = Keys.cap();
                    positions = g.positions;
                    normals = g.normals;
                    uv0s = g.uv0s;
                    indexes = g.indexes;
                }
            }
            instancing: InstanceList {
                id: table
                Component.onCompleted: instances = Keys.ALL.map((k, n) => entry.createObject(table, {
                    position: Qt.vector3d(k.x, 0, k.z), customData: Qt.vector4d(k.w, n, k.tone, 0)
                }))
            }
            materials: Lit {
                property vector3d held: Qt.vector3d(scene.held[0], scene.held[1], scene.held[2])
                property TextureInput legend: TextureInput { texture: legends }
                property TextureInput mask: TextureInput { texture: LogoMask {} }
                vertexShader: "cap.vert"
                fragmentShader: "cap.frag"
            }
        }
        Component { id: entry; InstanceListEntry {} }

        // The name: a cube for each of its cells, times what the quality allows.
        Model {
            source: "#Cube"
            instancing: Copies { instanceCount: 738 * [1, 4, 8][view.quality] }
            materials: Lit {
                property real side: view.quality > 0 ? 2 : 1
                property real deep: view.quality > 1 ? 2 : 1
                property vector4d leapA: Qt.vector4d(scene.leaps[0], scene.leaps[1], scene.leaps[2], scene.leaps[3])
                property vector4d leapB: Qt.vector4d(scene.leaps[4], scene.leaps[5], scene.leaps[6], scene.gone)
                property vector4d homeA: Keys.home("O", "M")
                property vector4d homeB: Keys.home("A", "R")
                property vector4d homeC: Keys.home("C", "H")
                property vector4d homeD: Keys.home("Y", "Y")
                property TextureInput cells: TextureInput { texture: LogoCells {} }
                vertexShader: "name.vert"
                fragmentShader: "name.frag"
            }
        }
    }
}
