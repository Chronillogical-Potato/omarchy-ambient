import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "run.js" as Run

// One long run of dominoes. A steel ball drops on it and they fall both ways, each
// one onto the next; the camera goes along with them, rises, and what lies on
// the table is the Omarchy mark. Then it all runs backwards, and the ball falls
// somewhere else. A click or A drops it on the domino nearest the pointer, or
// winds them back up. Music makes the standing ones hop and lights the fallen.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    readonly property var all: Run.lay()
    property var run: Run.push(all, all.length - 1)
    property int first: all.length - 1
    // How many have fallen: up while they fall, down while they rise again.
    property real front: -8
    // "stand", "fall", "lie" or "rise", and for how long.
    property string act: "stand"
    property real since: 0
    property int turn: 0
    // 0 beside the dominoes, 1 above the mark.
    property real above: 0
    property vector3d look: Qt.vector3d(0, 0, 0)
    property vector3d touch: Qt.vector3d(0, 0, 0)
    // The ball, in seconds from when it lands.
    property real ball: 60
    readonly property vector3d goal: Qt.vector3d(all[first].x, 0, all[first].z)

    function begin(which) {
        first = which;
        run = Run.push(all, which);
        act = "fall";
        since = 0;
        front = -8;
        ball = -0.62;
    }
    function nearest(x, z) {
        let best = 0, far = 1e9;
        for (let n = 0; n < all.length; ++n) {
            const d = Math.hypot(all[n].x - x, all[n].z - z);
            if (d < far) { far = d; best = n; }
        }
        return best;
    }
    function press() {
        if (act === "stand" || (act === "rise" && front < 4)) begin(nearest(touch.x, touch.z));
        else if (act === "lie") { act = "rise"; since = 0; }
    }
    // Where the falling is, on the way to the last of them.
    function place(n) {
        const way = run.way;
        for (let k = 1; k < way.length; ++k) if (way[k][0] >= n) {
            const t = Math.max(0, (n - way[k - 1][0]) / Math.max(1e-6, way[k][0] - way[k - 1][0]));
            return Qt.vector3d(way[k - 1][1] + (way[k][1] - way[k - 1][1]) * t, 0, way[k - 1][2] + (way[k][2] - way[k - 1][2]) * t);
        }
        return Qt.vector3d(way[way.length - 1][1], 0, way[way.length - 1][2]);
    }

    function go(dt) {
        since += dt;
        ball += dt;
        const quick = 1 + Math.max(0, pilot.boost) * 1.5;
        if (act === "fall") {
            if (ball >= 0) front = Math.max(front, 0) + dt * 13.5 * quick;
            if (front > run.long + 9) { act = "lie"; since = 0; }
        } else if (act === "lie") {
            if (since > 8 / quick) { act = "rise"; since = 0; }
        } else if (act === "rise") {
            // Like a film run backwards, slow at both ends.
            front -= dt * Math.min(46, 8 + since * 40, 7 + Math.max(0, front) * 2.2) * quick;
            if (front <= 0) { act = "stand"; since = 0; front = -8; }
        } else if (since > 3.2 / quick) {
            // From an end, from the middle, from anywhere.
            turn += 1;
            begin([nearest(40, -50), nearest(-70, 70), nearest(20, 70), nearest(0, -70), nearest(50, 20)][turn % 5]);
        }
        // Down among them while they fall, up in time to read it.
        const done = Math.max(0, Math.min(1, front / run.long));
        const up = act === "fall" ? Math.max(0, Math.min(1, (done - 0.22) / 0.58)) : act === "lie" ? 1 : act === "rise" ? Math.min(1, done * 1.4) : 0;
        above += (up * up * (3 - 2 * up) - above) * (1 - Math.exp(-dt * 1.7));
        const at = act === "fall" || act === "rise" ? place(front + 3) : goal;
        look = look.plus(at.minus(look).times(1 - Math.exp(-dt * (act === "stand" ? 0.9 : 2.4))));
        aim();
    }
    function aim() {
        const tall = Math.tan(camera.fieldOfView * Math.PI / 360), at = camera.scenePosition;
        const dir = camera.forward.plus(camera.right.times(pilot.steerX * tall * width / Math.max(1, height)))
                          .plus(camera.up.times(pilot.steerY * tall));
        touch = at.plus(dir.times(dir.y < -0.02 ? Math.min(900, -at.y / dir.y) : 900));
    }

    ThemeColors { id: themed }

    Pilot {
        id: pilot
        autoFire: 0
        onFire: scene.press()
        onCycle: scene.press()
        onButton: scene.press()
    }

    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) scene.time -= scene.loop;
            scene.go(Math.min(dt, 0.05));
        }
    }

    Texture {
        id: order
        generateMipmaps: false
        minFilter: Texture.Nearest
        magFilter: Texture.Nearest
        mipFilter: Texture.None
        textureData: ProceduralTextureData {
            format: ProceduralTextureData.RGBA32F
            width: scene.all.length
            height: 2
            textureData: scene.run.data
        }
    }

    component Lit: CustomMaterial {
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
        property color hueD: themed.yellow
    }
    component Placed: Lit {
        property real front: scene.front
        property TextureInput run: TextureInput { texture: order }
    }
    component Tile: Placed {
        property real mirrored: 0
        property vector3d touch: scene.touch
        property real touching: pilot.manual
        vertexShader: "tile.vert"
        fragmentShader: "tile.frag"
    }
    component Under: Placed {
        property real lamp: 0
        cullMode: Material.NoCulling
        sourceBlend: CustomMaterial.One
        destinationBlend: CustomMaterial.OneMinusSrcAlpha
        depthDrawMode: Material.NeverDepthDraw
        vertexShader: "under.vert"
        fragmentShader: "under.frag"
    }

    GovernedView {
        id: view
        environment: Lens { colors: themed; quality: view.quality; glow: 0.75; vignetteStrength: 14; vignetteRadius: 0.24 }

        Node {
            position: scene.look.times(1 - scene.above).plus(Qt.vector3d(0, 0, 4 * scene.above))
            eulerRotation.y: (1 - scene.above) * (28 + Math.sin(scene.time * 0.11) * 30) + Math.sin(scene.time * 0.17) * 3 * scene.above + pilot.steerX * (-9 + 5 * scene.above) + pilot.orbitX
            Node {
                eulerRotation.x: -(19 + 49 * scene.above) + pilot.steerY * 5 + pilot.orbitY * 0.5
                PerspectiveCamera {
                    id: camera
                    y: 5 * (1 - scene.above)
                    z: 92 + 176 * scene.above - pilot.boost * 26
                    fieldOfView: 42
                    clipNear: 1
                    clipFar: 6000
                }
            }
        }

        Model {
            source: "#Sphere"
            depthBias: 1e6
            position: camera.scenePosition
            scale: Qt.vector3d(8, 8, 8)
            materials: Lit { cullMode: Material.FrontFaceCulling; depthDrawMode: Material.NeverDepthDraw; vertexShader: "room.vert"; fragmentShader: "room.frag" }
        }
        Shape { id: tile; shape: Run.block(8.4, 15, 2.2, 0.42) }
        // Upside down under the table, for it to mirror.
        Model {
            visible: view.quality > 0
            geometry: tile
            instancing: Copies { instanceCount: scene.all.length }
            materials: Tile { mirrored: 1; cullMode: Material.NoCulling }
        }
        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            scale: Qt.vector3d(40, 40, 1)
            materials: Lit {
                sourceBlend: CustomMaterial.SrcAlpha
                destinationBlend: CustomMaterial.OneMinusSrcAlpha
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "floor.vert"
                fragmentShader: "floor.frag"
            }
        }
        Model {
            source: "#Rectangle"
            depthBias: -100
            instancing: Copies { instanceCount: scene.all.length }
            materials: Under {}
        }
        Model {
            source: "#Rectangle"
            depthBias: -200
            instancing: Copies { instanceCount: scene.all.length }
            materials: Under { lamp: 1 }
        }
        Model {
            geometry: tile
            instancing: Copies { instanceCount: scene.all.length }
            materials: Tile {}
        }
        Model {
            // It falls, bounces twice and rolls off the table's light.
            readonly property real t: scene.ball
            readonly property real out: Math.atan2(scene.goal.z, scene.goal.x) + 0.5
            readonly property real high: t < 0 ? 15 + 240 * t * t : t < 0.62 ? 15 * (1 - t / 0.62) + 62 * t * (0.62 - t) * 2.2 : t < 1.0 ? 120 * (t - 0.62) * (1.0 - t) : 0
            source: "#Sphere"
            visible: t < 4
            position: Qt.vector3d(scene.goal.x + Math.cos(out) * 34 * Math.max(0, t), 3.6 + high, scene.goal.z + Math.sin(out) * 34 * Math.max(0, t))
            scale: Qt.vector3d(0.072, 0.072, 0.072).times(Math.min(1, Math.max(0, 4 - t)))
            materials: Lit { vertexShader: "ball.vert"; fragmentShader: "ball.frag" }
        }
    }
    component Shape: ProceduralMesh {
        property var shape
        positions: shape.positions
        normals: shape.normals
        indexes: shape.indexes
    }
}
