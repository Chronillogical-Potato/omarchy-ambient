import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "fish.js" as Fish
import "garden.js" as Garden

// A planted aquarium with the screen for its glass and the mark standing in it.
// Every fish swims on its own (Flock): a hand that comes fast makes those near it
// dart off and their school after them, one that rests brings the curious to
// look at it, and a click or A drops food they race for. Music lives in the
// light, in the stripes of the tetras and in the grooves of the mark.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    property real load: 0
    readonly property real wide: Math.max(12, 13.2 * width / Math.max(1, height))
    readonly property vector3d stand: Qt.vector3d(3.8, Math.max(Garden.ground(3.8 - 5.8, -9), Garden.ground(3.8 + 5.8, -9)), -9)

    // Where the pointer is in the water, halfway into the tank. Worked out once
    // per frame: as a binding it would follow every step of the camera's move.
    property vector3d finger: Qt.vector3d(0, 0, 0)
    function point() {
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360), at = camera.position;
        const dir = camera.forward.plus(camera.right.times(pilot.steerX * tall * width / Math.max(1, height)))
                          .plus(camera.up.times(pilot.steerY * tall));
        shoal.eye = at;
        shoal.finger = finger = at.plus(dir.times(Math.min(45, (at.z - 0.5) / Math.max(0.1, -dir.z))));
    }
    readonly property var stones: [
        [-3.4, -5.5, 2.5, 1.9, 0], [-6.2, -3.4, 1.6, 1.2, 1], [12.0, -6.0, 2.7, 2.3, 2], [14.2, -4.0, 1.7, 1.2, 3],
        [-1.6, -8.6, 1.5, 1.3, 4], [8.2, -3.6, 1.3, 0.9, 5], [-15.6, -2.4, 2.1, 1.5, 6], [18.0, -7.0, 2.4, 2.6, 7], [0.9, -5.2, 0.75, 0.5, 8]
    ]
    readonly property var tree: ambient.kept("tree-" + view.quality, () => Garden.tree([0.6, 1, 1.5][view.quality]))
    readonly property vector3d trunk: Qt.vector3d(-11, Garden.ground(-11, -6) - 0.5, -6)

    function drop() { shoal.feed(Qt.vector3d(finger.x, Math.min(8.4, finger.y), finger.z), 7); }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 24
        patience: 12
        // Food falls from the top when nobody is there to give it.
        onFire: if (manual > 0.3) scene.drop(); else shoal.feed(Qt.vector3d(scene.finger.x, 9, 1), 9)
        onCycle: scene.drop()
        onButton: shoal.scare(scene.finger, 11, 1)
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) { shoal.startle(strength * 0.7); }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
            }
            scene.load += (Math.min(1, ambient.load.cpu + ambient.audio.energy * 0.8) - scene.load) * (1 - Math.exp(-dt * 0.8));
            scene.point();
            shoal.step(dt);
        }
    }

    Flock {
        id: shoal
        low: Qt.vector3d(-scene.wide - 2, -9.5, -13)
        high: Qt.vector3d(scene.wide + 2, 9, 7)
        presence: pilot.manual
        reach: 5.5
        readonly property real full: [0.45, 0.75, 1][view.quality]
        groups: [
            { count: Math.round(170 * full), size: 0.92, speed: 3.4, schools: 3, unity: 0.8, bold: 0.35, low: -6, high: 7 },
            { count: Math.round(44 * full), size: 1.0, speed: 2.7, schools: 2, unity: 0.6, bold: 0.45, low: -5, high: 5 },
            { count: 5, size: 1.9, speed: 1.5, schools: 1, unity: 0.15, bold: 0.7, low: -4, high: 6 },
            { count: 9, size: 1.05, speed: 1.6, schools: 2, unity: 0.3, bold: 0.6, low: -8.6, high: -7.2 },
            { count: 8, size: 1.35, speed: 1.9, schools: 0, bold: 0.85, low: -7, high: 4 }
        ]
        obstacles: {
            const all = [Qt.vector4d(scene.stand.x - 3, scene.stand.y + 3, scene.stand.z, 4), Qt.vector4d(scene.stand.x + 3, scene.stand.y + 3, scene.stand.z, 4),
                         Qt.vector4d(scene.stand.x - 3, scene.stand.y + 9, scene.stand.z, 4), Qt.vector4d(scene.stand.x + 3, scene.stand.y + 9, scene.stand.z, 4)];
            for (const s of scene.stones) all.push(Qt.vector4d(s[0], Garden.ground(s[0], s[1]), s[1], s[2]));
            for (const c of scene.tree.crowns) all.push(Qt.vector4d(scene.trunk.x + c.x, scene.trunk.y + c.y, scene.trunk.z + c.z, c.w * 1.05));
            // The banks.
            for (let x = -28; x <= 28; x += 4) for (let z = -12; z <= 4; z += 5) all.push(Qt.vector4d(x, Garden.ground(x, z) - 3.4, z, 4.2));
            return all;
        }
    }

    component Wet: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        property real time: scene.time
        property real light: themed.light
        property real wide: scene.wide
        property real load: scene.load
        property vector3d stand: scene.stand
        property real kick: ambient.audio.kick
        property real bass: ambient.audio.bass
        property matrix4x4 spectrum: ambient.audio.spectrum
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.green
        property color hueF: themed.red
    }
    component Shape: ProceduralMesh {
        property var shape
        positions: shape.positions
        normals: shape.normals
        uv0s: shape.uv0s ?? []
        uv1s: shape.uv1s ?? []
        indexes: shape.indexes
    }
    component Kind: Model {
        id: sort
        required property int kind
        required property var figure
        // Height and radius of the eye.
        property vector2d eye: Qt.vector2d(0.05, 0.075)
        readonly property int first: { let n = 0; for (let k = 0; k < kind; ++k) n += shoal.groups[k].count; return n; }
        geometry: Shape { shape: ambient.kept("fish-" + sort.kind, () => Fish.build(sort.figure)) }
        instancing: Copies { instanceCount: shoal.groups[sort.kind].count }
        materials: Wet {
            cullMode: Material.NoCulling
            property int kind: sort.kind
            property int first: sort.first
            property vector2d eye: sort.eye
            property TextureInput poses: TextureInput { texture: shoal.texture }
            vertexShader: "fish.vert"
            fragmentShader: "fish.frag"
        }
    }
    component Solid: Wet {
        property int kind: 0
        property real seed: 0
        vertexShader: "solid.vert"
        fragmentShader: "solid.frag"
    }
    component Glassy: Wet {
        cullMode: Material.NoCulling
        sourceBlend: CustomMaterial.One
        destinationBlend: CustomMaterial.OneMinusSrcAlpha
        depthDrawMode: Material.NeverDepthDraw
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.7; vignetteEnabled: false }

        PerspectiveCamera {
            id: camera
            x: Math.sin(scene.time * 0.06) * 1.8 + pilot.steerX * 1.6 + pilot.orbitX * 0.12
            y: 0.6 + Math.sin(scene.time * 0.083) * 0.5 + pilot.steerY * 0.8
            z: 27 - pilot.boost * 8
            eulerRotation: Qt.vector3d(-3.5 - (y - 0.6) * 1.3, x * 1.4, 0)
            fieldOfView: 44
            clipNear: 0.5
            clipFar: 1000
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.position
            scale: Qt.vector3d(8, 8, 8)
            materials: Wet { cullMode: Material.FrontFaceCulling; depthDrawMode: Material.NeverDepthDraw; vertexShader: "open.vert"; fragmentShader: "open.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("sand", () => Garden.sheet()) }
            materials: Wet { cullMode: Material.NoCulling; vertexShader: "ground.vert"; fragmentShader: "ground.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("tuft", () => Garden.tuft()) }
            instancing: Copies { instanceCount: [3500, 8000, 14000][view.quality] }
            materials: Wet { cullMode: Material.NoCulling; vertexShader: "grass.vert"; fragmentShader: "grass.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("ribbon", () => Garden.ribbon(16)) }
            instancing: Copies { instanceCount: [110, 200, 300][view.quality] }
            materials: Wet { cullMode: Material.NoCulling; property int kind: 0; vertexShader: "plant.vert"; fragmentShader: "plant.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("stem", () => Garden.stem()) }
            instancing: Copies { instanceCount: [110, 200, 300][view.quality] }
            materials: Wet { cullMode: Material.NoCulling; property int kind: 1; vertexShader: "plant.vert"; fragmentShader: "plant.frag" }
        }
        Shape { id: boulder; shape: ambient.kept("boulder", () => Garden.ball()) }
        Repeater3D {
            model: scene.stones
            Model {
                id: stone
                required property var modelData
                position: Qt.vector3d(modelData[0], Garden.ground(modelData[0], modelData[1]) + modelData[3] * 0.25, modelData[1])
                scale: Qt.vector3d(modelData[2], modelData[3] * 1.25, modelData[2] * 0.85)
                eulerRotation.y: modelData[4] * 47
                geometry: boulder
                materials: Solid { kind: 1; seed: stone.modelData[4] * 0.37 }
            }
        }
        Model {
            position: scene.trunk
            geometry: Shape { shape: scene.tree.wood }
            materials: Solid {}
        }
        Model {
            position: scene.trunk
            geometry: Shape { shape: scene.tree.moss }
            materials: Wet { cullMode: Material.NoCulling; vertexShader: "moss.vert"; fragmentShader: "moss.frag" }
        }
        Model {
            position: scene.stand.plus(Qt.vector3d(0, 6.2, 0))
            eulerRotation: Qt.vector3d(-3, -9, 0)
            scale: Qt.vector3d(0.82, 0.82, 0.82)
            geometry: LogoGeometry { depth: 1.9; bevel: 0.16 }
            materials: Solid { kind: 2 }
        }

        Kind { kind: 0; figure: ({ deep: 0.25, peak: 0.60, thick: 0.62, tail: 0.50, fork: 0.55, dorsal: [0.10, -0.22, 0.22, 0.20], anal: [-0.15, -0.70, 0.13, 0.14], fine: 12 }); eye: Qt.vector2d(0.055, 0.085) }
        Kind { kind: 1; figure: ({ deep: 0.40, peak: 0.60, thick: 0.45, tail: 0.52, fork: 0.60, dorsal: [0.16, -0.25, 0.26, 0.22], anal: [-0.12, -0.65, 0.16, 0.16], fine: 14 }); eye: Qt.vector2d(0.06, 0.08) }
        Kind { kind: 2; figure: ({ deep: 0.72, peak: 0.56, thick: 0.24, tail: 0.62, fork: 0.15, dorsal: [0.25, -0.75, 0.85, 0.75], anal: [0.10, -0.75, 0.85, 0.80], feelers: 1.0, fine: 22 }); eye: Qt.vector2d(0.07, 0.075) }
        Kind { kind: 3; figure: ({ deep: 0.30, peak: 0.66, thick: 0.80, tail: 0.46, fork: 0.45, dorsal: [0.35, -0.05, 0.30, 0.16], anal: [-0.45, -0.70, 0.12, 0.12], fine: 14 }); eye: Qt.vector2d(0.09, 0.065) }
        Kind { kind: 4; figure: ({ deep: 0.42, peak: 0.60, thick: 0.44, tail: 0.50, fork: 0.12, dorsal: [0.42, -0.72, 0.26, 0.22], anal: [-0.10, -0.72, 0.22, 0.24], feelers: 0.32, fine: 20 }); eye: Qt.vector2d(0.08, 0.085) }

        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: 9 }
            materials: Glassy { vertexShader: "ray.vert"; fragmentShader: "ray.frag" }
        }
        Model {
            source: "#Rectangle"
            instancing: Copies { instanceCount: [300, 420, 600][view.quality] }
            materials: Glassy {
                property TextureInput poses: TextureInput { texture: shoal.texture }
                vertexShader: "drift.vert"
                fragmentShader: "drift.frag"
            }
        }
    }
}
