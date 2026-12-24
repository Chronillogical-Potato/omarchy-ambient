import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "city.js" as City

// A city that folds. The avenue ahead rises and closes overhead until there are streets
// above the street; whoever looks goes up, turns over between both and comes down on the
// other one, which opens flat again, and so on without a cut: the city is a strip, and only
// the place on it and the way they face change. A click sends a wave through the blocks; a
// right click or LB/RB fold it or open it now, the wheel or triggers go faster. Music
// lifts the blocks and lights the windows.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI

    // Where on the strip, and which way: 1 or -1.
    property real stand: 32
    property real way: 1
    readonly property real crease: 105
    readonly property real radius: 90
    property real angle: 0
    property real wave: 100
    property real pace: 0

    // One fold: still, folding, folded, across, folded, opening.
    readonly property var span: [6, 21, 9, 17, 6, 19]
    property int stage: 0
    property real into: 2

    // The eye over the street, and how it is turned.
    property real high: 4.6
    property real pitch: 4
    property real roll: 0

    readonly property var city: ambient.kept("city", () => City.build())

    function smooth(x) { const t = Math.max(0, Math.min(1, x)); return t * t * (3 - 2 * t); }
    function smoother(x) { const t = Math.max(0, Math.min(1, x)); return t * t * t * (t * (t * 6 - 15) + 10); }

    function next() {
        into = 0;
        stage = (stage + 1) % 6;
        if (stage === 4) {
            // On the other city now: the same picture, told from there.
            stand += way * (2 * crease + Math.PI * radius);
            way = -way;
            high = 4.6;
            roll = 0;
        }
    }
    function step(dt) {
        into += dt;
        if (into >= span[stage]) next();
        const t = into / span[stage], full = Math.PI;
        let go = 1;
        if (stage === 0) { angle = 0; high = 4.6; roll = 0; pitch = 5; }
        else if (stage === 1) { angle = full * smoother(t); pitch = 5 + 27 * smooth(t * 1.25); go = 1 - 0.45 * smooth(t); }
        else if (stage === 2) { angle = full; pitch = 32 + 8 * Math.sin(Math.PI * smooth(t)); go = 0.55; }
        else if (stage === 3) {
            const e = smoother(t);
            angle = full;
            high = 4.6 + (2 * radius - 9.2) * e;
            roll = 180 * smoother(t * 1.15 - 0.075);
            // Up while it climbs, level across, and down on the other side is up again.
            // Level between both; upside down, up is where it came from.
            pitch = 32 - 34 * Math.sin(Math.PI * smooth(t));
            go = 0.55 * (1 - smooth(t * 2.5));
        }
        else if (stage === 4) { angle = full; pitch = 32; go = 0.55 * smooth(t); }
        else { angle = full * (1 - smoother(t)); pitch = 32 - 27 * smooth(t * 1.2 - 0.2); go = 0.55 + 0.45 * smooth(t); }
        pace += (go * (9 + ambient.audio.energy * 6) * (1 + 1.8 * Math.max(0, pilot.boost) + 0.9 * Math.min(0, pilot.boost)) - pace) * (1 - Math.exp(-dt * 1.6));
        stand += way * pace * dt;
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 26
        onFire: scene.wave = 0
        onCycle: scene.hurry()
        onButton: scene.hurry()
    }
    function hurry() {
        // On to the next move, unless it is making one.
        if (stage === 0 || stage === 2 || stage === 4) into = span[stage];
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.wave = Math.min(100, scene.wave + dt);
            scene.step(dt);
        }
    }

    component Lit: CustomMaterial {
        shadingMode: CustomMaterial.Unshaded
        cullMode: Material.NoCulling
        property real time: scene.time
        property real light: themed.light
        property matrix4x4 spectrum: ambient.audio.spectrum
        property real kick: ambient.audio.kick
        property real energy: ambient.audio.energy
        property real stand: scene.stand
        property real way: scene.way
        property real crease: scene.crease
        property real radius: scene.radius
        property real angle: scene.angle
        property real wave: scene.wave
        property real mark: 0
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.blue
        property color hueB: themed.accent
        property color hueC: themed.cyan
        property color hueG: themed.green
        property color hueM: themed.magenta
        property color hueR: themed.red
        property color hueY: themed.yellow
    }
    component Shape: ProceduralMesh {
        property var parts: null
        positions: parts?.positions ?? []
        normals: parts?.normals ?? []
        uv0s: parts?.uv0s ?? []
        uv1s: parts?.uv1s ?? []
        indexes: parts?.indexes ?? []
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.6; adjustmentSaturation: 1.18; adjustmentContrast: 1.10; vignetteStrength: 16 }

        Node {
            position: Qt.vector3d(0, scene.high, 0)
            eulerRotation.z: scene.roll
            Node {
                eulerRotation.y: -pilot.steerX * 24 - pilot.orbitX + Math.sin(scene.time * 0.071) * 7
                PerspectiveCamera {
                    id: camera
                    eulerRotation.x: scene.pitch + pilot.steerY * 14 + pilot.orbitY * 0.6
                    // As wide as an upright screen needs.
                    fieldOfView: Math.min(88, 62 * Math.max(1, Math.sqrt(1.3 * scene.height / Math.max(1, scene.width))))
                    clipNear: 0.5
                    clipFar: 4000
                }
            }
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(30, 30, 30)
            materials: Lit {
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
        Model {
            geometry: Shape { parts: scene.city.block }
            instancing: Copies { instanceCount: 12 * 18 }
            materials: Lit { vertexShader: "block.vert"; fragmentShader: "block.frag" }
        }
        Model {
            geometry: Shape { parts: scene.city.mark }
            instancing: Copies { instanceCount: 6 }
            materials: Lit { mark: 1; vertexShader: "block.vert"; fragmentShader: "block.frag" }
        }
        Model {
            geometry: Shape { parts: scene.city.ground }
            instancing: Copies { instanceCount: 12 * 18 }
            materials: Lit { vertexShader: "ground.vert"; fragmentShader: "ground.frag" }
        }
        Model {
            geometry: Shape { parts: scene.city.car }
            instancing: Copies { instanceCount: 8 * 12 * 18 }
            materials: Lit { vertexShader: "car.vert"; fragmentShader: "car.frag" }
        }
    }
}
