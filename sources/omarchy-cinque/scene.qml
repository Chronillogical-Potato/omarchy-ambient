import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient
import "car.js" as Car
import "villa.js" as Villa
import "tree.js" as Tree

// A roadster parked before a tiled house, among cherry trees in bloom. Brush a
// branch with the pointer or left stick and its petals come off, fall on the
// stones or on the car and stay there; what was brushed bare grows back. A click
// or A revs the engine and blows the petals off the car, a right click, LB or RB
// walks to the next view. The mark is wrought into the gate and turns on the tower.
Item {
    id: scene

    property real time: 0
    // The clock starts over here, so shaders get it whole however long this runs: 1000 turns for every
    // sin(time * w) whose w has three decimals. What counts turns (fract, mod) uses rates of n / loop.
    readonly property real loop: 2000 * Math.PI
    property real wind: 0.2
    property real rev: 0
    property int shot: 0
    property real stay: 0

    readonly property vector3d sun: Qt.vector3d(-0.62, 0.60, 0.50).normalized()
    readonly property vector3d parked: Qt.vector3d(0.75, 0, 0.4)
    readonly property real heading: 64.4 * Math.PI / 180

    // Where the camera may stand, what it looks at, and its field of view.
    readonly property var shots: [
        [Qt.vector3d(0.40, 1.16, 12.2), Qt.vector3d(0.42, 1.36, 0), 22],
        [Qt.vector3d(4.1, 0.55, 4.6), Qt.vector3d(0.5, 0.95, 0.3), 40],
        [Qt.vector3d(-3.4, 1.30, -2.4), Qt.vector3d(0.6, 0.85, 0.3), 44],
        [Qt.vector3d(3.3, 3.0, 5.4), Qt.vector3d(0.3, 0.9, -0.4), 42]
    ]
    property vector3d eye: shots[0][0]
    property vector3d target: shots[0][1]
    property real field: 22

    // The trees: x, z, size, turn, and which way round.
    readonly property var trees: [
        { x: 5.7, z: -4.2, size: 0.112, turn: 25 }, { x: -5.6, z: -5.2, size: 0.090, turn: 200 },
        { x: -5.8, z: 0.6, size: 0.098, turn: 110 }, { x: 9.6, z: 6.4, size: 0.125, turn: 300 }
    ]
    // More of them outside the wall, with fewer and larger flowers.
    readonly property var grove: [
        { x: 20.5, z: -3.0, size: 0.112, turn: 70 }, { x: 20.8, z: 14.6, size: 0.120, turn: 160 }, { x: -20.8, z: -2.2, size: 0.115, turn: 20 },
        { x: -21.5, z: 6.8, size: 0.105, turn: 250 }, { x: 3.4, z: 24.0, size: 0.112, turn: 310 }, { x: -6.0, z: 24.5, size: 0.118, turn: 95 }
    ]
    readonly property var grown: ambient.kept("tree", () => Tree.grow(0.9, 11))
    readonly property var sparse: ambient.kept("tree-far", () => Tree.grow(0.2, 5))
    // The blossoms of each, in the world.
    property var buds: []

    // The hand: the point on a crown under the pointer, and how much it stirs there.
    property vector3d finger: Qt.vector3d(0, -50, 0)
    property real stir: 0
    property var brushes: [0, 0, 0, 0, 0, 0, 0, 0].map(() => [0, -50, 0, 0])
    property matrix4x4 brushA: Qt.matrix4x4(0, 0, 0, 0, -50, -50, -50, -50, 0, 0, 0, 0, 0, 0, 0, 0)
    property matrix4x4 brushB: Qt.matrix4x4(0, 0, 0, 0, -50, -50, -50, -50, 0, 0, 0, 0, 0, 0, 0, 0)
    property bool brushLive: false

    // Every petal in the air or on the ground: three rows of four numbers each.
    readonly property int most: 3072
    property var falls: new Float32Array(most * 12)
    property int next: 0
    property bool dirty: false
    property real owed: 0
    property var roof: []

    // How high the ground, or the car on it, is at a place.
    function floorAt(x, z) {
        const dx = x - parked.x, dz = z - parked.z, c = Math.cos(heading), s = Math.sin(heading);
        const h = Car.height(roof, dx * c + dz * s, dz * c - dx * s);
        return h > 0 ? h + 0.012 : 0.012;
    }
    function let_(x, y, z, vx, vy, vz, born, stays) {
        const n = next, o = n * 4, r = most * 4, sink = 0.62 + 0.35 * Math.random();
        const drift = wind * (0.55 + 0.5 * Math.random()) + 0.12;
        let low = 0, last = 1, ex = x, ez = z;
        // It falls until it meets something: look twice, for the car is not flat.
        for (let k = 0; k < 3; ++k) {
            last = Math.max(0.3, (y + vy * 0.5 - low) / sink);
            ex = x + vx * 0.5 + drift * last;
            ez = z + vz * 0.5 + drift * 0.25 * last;
            low = floorAt(ex, ez);
        }
        falls[o] = x; falls[o + 1] = y; falls[o + 2] = z; falls[o + 3] = born;
        falls[r + o] = vx; falls[r + o + 1] = vy; falls[r + o + 2] = vz; falls[r + o + 3] = last;
        falls[2 * r + o] = ex; falls[2 * r + o + 1] = low; falls[2 * r + o + 2] = ez; falls[2 * r + o + 3] = last + stays;
        next = (n + 1) % most;
        dirty = true;
    }
    // One off tree t; near a point if there is one.
    function drop(t, near, push) {
        const all = buds[t];
        if (!all) return;
        let best = 0, far = 1e9;
        for (let k = 0; k < (near ? 46 : 1); ++k) {
            const i = Math.floor(Math.random() * all.length / 3) * 3;
            const d = near ? (all[i] - near.x) ** 2 + (all[i + 1] - near.y) ** 2 + (all[i + 2] - near.z) ** 2 : 0;
            if (d < far) { far = d; best = i; }
        }
        const w = () => (Math.random() - 0.5) * push;
        let_(all[best], all[best + 1], all[best + 2], w(), w() * 0.6, w(), time, 34);
    }
    // The camera walks around the car, never over or through it: where it stands
    // is an angle, a distance and a height about the car, and those are what
    // change between two places. The angles all lie in front of the house, so
    // the way from one to another is the open side of the court.
    function about(p) {
        const x = p.x - parked.x, z = p.z - parked.z;
        return [Math.atan2(x, z), Math.hypot(x, z), p.y];
    }
    // The longest nose is 2.4 m from the middle; the house, the trees and the
    // fountain leave the long view only from the front.
    readonly property real nearest: 3.3
    function room(angle) {
        const off = Math.abs(Math.atan2(Math.sin(angle), Math.cos(angle)));
        const t = Math.max(0, Math.min(1, (off - 0.35) / 0.8));
        return 12.6 - (12.6 - 5.5) * t * t * (3 - 2 * t);
    }
    readonly property var goals: shots.map(s => about(s[0]).concat(s[1].x, s[1].y, s[1].z, s[2]))
    property var stand: goals[0].slice()
    property var pace: [0, 0, 0, 0, 0, 0, 0]
    property real lean: 0
    property real rise: 0
    property real close: 1
    function walk(dt) {
        const goal = goals[shot];
        // Sets off and arrives gently; a new place on the way only bends the walk.
        const w = 1.35, e = Math.exp(-w * dt);
        for (let i = 0; i < 7; ++i) {
            const d = stand[i] - goal[i], c = pace[i] + w * d;
            stand[i] = goal[i] + (d + c * dt) * e;
            pace[i] = (pace[i] - w * c * dt) * e;
        }
        // On top of it, the hand and a slow sway.
        const k = 1 - Math.exp(-dt * 1.1), swing = time * 0.11;
        lean += ((pilot.steerX * 7 + pilot.orbitX * 0.35 + Math.sin(swing) * 3) * Math.PI / 180 - lean) * k;
        rise += (pilot.steerY * 0.22 + Math.sin(swing * 1.3) * 0.08 + pilot.orbitY * 0.02 - rise) * k;
        close += (1 - pilot.boost * 0.22 - close) * k;
        const angle = stand[0] + lean, far = Math.max(nearest, Math.min(room(angle), stand[1] * close));
        eye = Qt.vector3d(parked.x + Math.sin(angle) * far, Math.max(0.35, stand[2] + rise), parked.z + Math.cos(angle) * far);
        target = Qt.vector3d(stand[3], stand[4], stand[5]);
        field = stand[6];
    }

    // Finds the crown under the pointer and what a stroke over it takes with it.
    function touch(dt) {
        const tall = Math.tan(field * Math.PI / 360), wide = tall * width / Math.max(1, height);
        const f = camera.forward, r0 = camera.right, u0 = camera.up;
        let dx = f.x + r0.x * (pilot.steerX * wide) + u0.x * (pilot.steerY * tall);
        let dy = f.y + r0.y * (pilot.steerX * wide) + u0.y * (pilot.steerY * tall);
        let dz = f.z + r0.z * (pilot.steerX * wide) + u0.z * (pilot.steerY * tall);
        const invL = 1 / Math.max(1e-6, Math.hypot(dx, dy, dz));
        dx *= invL; dy *= invL; dz *= invL;
        let hit = -1, ax = finger.x, ay = finger.y, az = finger.z, first = 1e9;
        for (let k = 0; k < trees.length; ++k) {
            const t = trees[k], rx = 29 * t.size, ry = 15 * t.size, rz = 25 * t.size;
            const ox = (eye.x - t.x) / rx, oy = (eye.y - 40 * t.size) / ry, oz = (eye.z - t.z) / rz;
            const wx = dx / rx, wy = dy / ry, wz = dz / rz;
            const a = wx * wx + wy * wy + wz * wz, b = ox * wx + oy * wy + oz * wz;
            const q = b * b - a * (ox * ox + oy * oy + oz * oz - 1);
            if (q < 0) continue;
            const root = Math.sqrt(q), s = Math.max(0.8, (-b - root) / a + 0.35 * Math.min(1.6, root / a));
            if ((-b + root) / a > 0.5 && s < first) { first = s; hit = k; ax = eye.x + dx * s; ay = eye.y + dy * s; az = eye.z + dz * s; }
        }
        const moved = hit < 0 ? 0 : Math.min(1.2, Math.hypot(ax - finger.x, ay - finger.y, az - finger.z));
        finger = hit < 0 ? Qt.vector3d(0, -50, 0) : Qt.vector3d(ax, ay, az);
        // Coming in from outside is not a stroke.
        const stroke = moved < 1.2 ? moved * pilot.manual : 0;
        stir += (Math.min(1, stroke / Math.max(dt, 0.001) * 0.45) - stir) * (1 - Math.exp(-dt * 9));
        if (hit >= 0 && stroke > 0.002) {
            const at = finger;
            owedHere += stroke * 150;
            while (owedHere >= 1) { owedHere -= 1; drop(hit, at, 1.5); }
            let b = 0;
            for (let k = 0; k < 8; ++k) {
                const p = brushes[k], n = Math.hypot(p[0] - ax, p[1] - ay, p[2] - az);
                if (n < 0.45) { b = k; break; }
                if (p[3] < brushes[b][3]) b = k;
            }
            const p = brushes[b], same = Math.hypot(p[0] - ax, p[1] - ay, p[2] - az) < 0.45;
            if (same) p[3] = Math.min(1, p[3] + stroke * 0.5);
            else { p[0] = ax; p[1] = ay; p[2] = az; p[3] = Math.min(0.5, stroke * 0.7); }
            brushLive = true;
        }
        if (brushLive) {
            const decay = Math.exp(-dt / 11);
            let any = false;
            for (let k = 0; k < 8; ++k) {
                brushes[k][3] *= decay;
                if (brushes[k][3] > 1e-4) any = true;
                else brushes[k][3] = 0;
            }
            const pack = o => Qt.matrix4x4(
                brushes[o][0], brushes[o + 1][0], brushes[o + 2][0], brushes[o + 3][0],
                brushes[o][1], brushes[o + 1][1], brushes[o + 2][1], brushes[o + 3][1],
                brushes[o][2], brushes[o + 1][2], brushes[o + 2][2], brushes[o + 3][2],
                brushes[o][3], brushes[o + 1][3], brushes[o + 2][3], brushes[o + 3][3]);
            brushA = pack(0);
            brushB = pack(4);
            brushLive = any;
        }
    }
    property real owedHere: 0

    function roar() {
        rev = 1;
        // Off the car with them.
        const r = most * 4;
        for (let n = 0; n < most; ++n) {
            const o = n * 4, x = falls[2 * r + o], y = falls[2 * r + o + 1], z = falls[2 * r + o + 2];
            if (y < 0.2 || time < falls[o + 3] + falls[r + o + 3] || time > falls[o + 3] + falls[2 * r + o + 3]) continue;
            const keep = next;
            next = n;
            let_(x, y + 0.02, z, -2.4 + Math.random() * 1.2, 1.4 + Math.random() * 1.6, 0.6 + Math.random() * 2.2, time + Math.random() * 0.12, 20);
            next = keep;
        }
        for (let t = 0; t < 3; ++t) for (let k = 0; k < 26; ++k) drop(t, null, 0.8);
    }

    Component.onCompleted: {
        const from = grown.bloom.positions;
        buds = trees.map(t => {
            const c = Math.cos(t.turn * Math.PI / 180) * t.size, s = Math.sin(t.turn * Math.PI / 180) * t.size, out = new Float32Array(from.length / 4 * 3);
            for (let i = 0, k = 0; i < from.length; i += 4) { const p = from[i]; out[k++] = t.x + p.x * c + p.z * s; out[k++] = p.y * t.size; out[k++] = t.z + p.z * c - p.x * s; }
            return out;
        });
        roof = ambient.kept("roof", () => Car.roofline(hull.shape));
        // It has been going on for a while when the scene opens.
        for (let k = 0; k < 900; ++k) {
            const t = k % 4, all = buds[t], i = Math.floor(Math.random() * all.length / 3) * 3;
            let_(all[i], all[i + 1], all[i + 2], 0, 0, 0, -Math.random() * 22, 34);
        }
    }

    ThemeColors { id: themed }
    // 0 on a theme of greys alone: there the house and the garden lose the clay
    // and the green of their own, and only the car keeps its paint.
    readonly property real hued: Math.min(1, 5 * Math.max(themed.accent.hsvSaturation, themed.red.hsvSaturation, themed.yellow.hsvSaturation, themed.green.hsvSaturation))
    Rectangle { anchors.fill: parent; color: themed.background }

    Pilot {
        id: pilot
        autoFire: 0
        patience: 7
        onFire: scene.roar()
        onCycle: step => { scene.shot = (scene.shot + step + scene.shots.length) % scene.shots.length; scene.stay = 0; }
        onButton: scene.wind = 1.6
    }

    Connections {
        target: ambient.audio
        function onBeat(strength) { for (let k = 0; k < 5 + strength * 14; ++k) scene.drop(k % 3, null, 0.5); }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            scene.time += dt;
            if (scene.time >= scene.loop) {
                scene.time -= scene.loop;
                for (let n = 0; n < scene.most; ++n) scene.falls[n * 4 + 3] = Math.max(-1e5, scene.falls[n * 4 + 3] - scene.loop);
                scene.dirty = true;
            }
            // A gust now and then, more wind when the machine works.
            const gust = Math.pow(Math.max(0, Math.sin(scene.time * 0.21) * Math.sin(scene.time * 0.083 + 1)), 3);
            const want = 0.14 + gust * 0.9 + ambient.load.cpu * 0.25 + Math.max(0, pilot.boost) * 1.3 + ambient.audio.energy * 0.25;
            scene.wind += (want - scene.wind) * (1 - Math.exp(-dt * 0.8));
            scene.rev *= Math.exp(-dt * 1.7);
            scene.owed += dt * (15 + scene.wind * 40);
            while (scene.owed >= 1) { scene.owed -= 1; scene.drop(Math.floor(Math.random() * 4), null, 0.2); }

            // Left alone it walks around by itself.
            scene.stay = pilot.manual > 0.4 ? 0 : scene.stay + dt;
            if (scene.stay > 24) { scene.stay = 0; scene.shot = (scene.shot + 1) % scene.shots.length; }
            scene.walk(dt);
            camera.position = scene.eye;
            camera.lookAt(scene.target);
            scene.touch(dt);
            if (scene.dirty) { petals.textureData = scene.falls.buffer; scene.dirty = false; }
        }
    }

    component Lit: CustomMaterial {
        shadingMode: CustomMaterial.Shaded
        property real time: scene.time
        property real light: themed.light
        property real wind: scene.wind
        property real rev: scene.rev
        property real kick: ambient.audio.kick
        property real bass: ambient.audio.bass
        property matrix4x4 spectrum: ambient.audio.spectrum
        property vector3d sun: scene.sun
        property color sky: themed.background
        property color ink: themed.foreground
        property color hueA: themed.accent
        property color hueB: themed.magenta
        property color hueC: themed.cyan
        property color hueD: themed.yellow
        property color hueE: themed.green
        property real hued: scene.hued
        property color hueF: themed.red
        vertexShader: "solid.vert"
    }
    component Shape: ProceduralMesh {
        property var shape
        positions: shape.positions
        normals: shape.normals
        uv0s: shape.uv0s ?? []
        uv1s: shape.uv1s ?? []
        indexes: shape.indexes
    }
    component Painted: Lit {
        property vector2d course: Qt.vector2d(Math.cos(scene.heading), Math.sin(scene.heading))
        property real body: 0
        property real rim: 0.26
        property TextureInput marks: TextureInput { texture: lettering }
        fragmentShader: "car.frag"
        cullMode: Material.NoCulling
    }

    GovernedView {
        id: view
        // The first frame has no meshes yet.
        opacity: Math.max(0, Math.min(1, (ambient.time - 0.4) / 0.9))
        Shape { id: hull; shape: ambient.kept("body", () => Car.body()) }
        Shape { id: fittings; shape: ambient.kept("parts", () => Car.parts()) }
        Shape { id: helm; shape: ambient.kept("helm", () => Car.helm()) }
        Shape { id: frontWheel; shape: ambient.kept("wheel-front", () => Car.wheel(0.335, 0.255, 0.02)) }
        Shape { id: rearWheel; shape: ambient.kept("wheel-rear", () => Car.wheel(0.355, 0.335, 0.10)) }
        Shape { id: wood; shape: scene.grown.wood }
        Shape { id: blossom; shape: scene.grown.bloom }
        Shape { id: farWood; shape: scene.sparse.wood }
        Shape { id: farBlossom; shape: scene.sparse.bloom }

        // Shared materials to avoid duplicate uniform buffer updates and pipeline switches.
        Lit { id: vaneMat; fragmentShader: "vane.frag" }
        Painted { id: hullMat; body: 1 }
        // Only the body skin and wheel spokes use discard; solid car parts keep hardware Early-Z/TBDR HSR.
        Painted { id: fittingsMat; fragmentShader: "car-solid.frag" }
        Painted { id: frontWheelMat; rim: 0.335 - 0.052 }
        Painted { id: rearWheelMat; rim: 0.355 - 0.052 }
        Lit {
            id: flameMat
            shadingMode: CustomMaterial.Unshaded
            sourceBlend: CustomMaterial.One
            destinationBlend: CustomMaterial.One
            depthDrawMode: Material.NeverDepthDraw
            vertexShader: "flame.vert"
            fragmentShader: "flame.frag"
        }
        Lit { id: woodMat; vertexShader: "wood.vert"; fragmentShader: "wood.frag" }
        Lit {
            id: bloomMat
            cullMode: Material.NoCulling
            property real thick: 1.45
            property vector4d hand: Qt.vector4d(scene.finger.x, scene.finger.y, scene.finger.z, scene.stir)
            property matrix4x4 brushA: scene.brushA
            property matrix4x4 brushB: scene.brushB
            vertexShader: "bloom.vert"
            fragmentShader: "bloom.frag"
        }
        // Grove trees 1..5 sit outside every shadow cone: Unshaded skips PCF shadow lookups.
        // Grove tree 0's western crown catches tree 0's shadow in shot 2, so it keeps Shaded without brush/hand math.
        Lit {
            id: farShadedBloomMat
            cullMode: Material.NoCulling
            property real thick: 2.6
            vertexShader: "far-shaded-bloom.vert"
            fragmentShader: "bloom.frag"
        }
        Lit {
            id: farWoodMat
            shadingMode: CustomMaterial.Unshaded
            vertexShader: "far-wood.vert"
            fragmentShader: "far-wood.frag"
        }
        Lit {
            id: farBloomMat
            shadingMode: CustomMaterial.Unshaded
            cullMode: Material.NoCulling
            property real thick: 2.6
            vertexShader: "far-bloom.vert"
            fragmentShader: "far-bloom.frag"
        }

        environment: Lens { colors: themed; quality: view.quality; glow: 0.55; vignetteStrength: 26; vignetteRadius: 0.30 }

        // What is written on the car: the name on the screen's strip, and its own.
        Texture {
            id: lettering
            sourceItem: Text {
                width: 512
                height: 128
                text: "Cinque"
                color: "white"
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                fontSizeMode: Text.Fit
                font { pixelSize: 104; italic: true; family: "cursive" }
            }
        }

        PerspectiveCamera {
            id: camera
            fieldOfView: scene.field
            clipNear: 0.1
            clipFar: 120
        }
        DirectionalLight {
            rotation: Quaternion.lookAt(scene.sun.times(10), Qt.vector3d(0, 0, 0))
            castsShadow: true
            shadowMapQuality: [Light.ShadowMapQualityMedium, Light.ShadowMapQualityHigh, Light.ShadowMapQualityVeryHigh][view.quality]
            shadowMapFar: 26
            shadowBias: 0.03
            shadowFactor: 100
            softShadowQuality: view.quality > 1 ? Light.PCF16 : Light.PCF8
            pcfFactor: 0.03
        }

        Model {
            source: "#Sphere"
            castsShadows: false
            depthBias: 1e6
            materials: Lit {
                shadingMode: CustomMaterial.Unshaded
                cullMode: Material.FrontFaceCulling
                depthDrawMode: Material.NeverDepthDraw
                vertexShader: "sky.vert"
                fragmentShader: "sky.frag"
            }
        }
        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            scale: Qt.vector3d(1.2, 1.2, 1)
            castsShadows: false
            materials: Lit { property vector4d car: Qt.vector4d(scene.parked.x, scene.parked.z, Math.cos(scene.heading), Math.sin(scene.heading)); fragmentShader: "ground.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("villa", () => Villa.build()) }
            materials: Lit { cullMode: Material.NoCulling; property TextureInput mask: TextureInput { texture: LogoMask {} } fragmentShader: "villa.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("spray", () => Villa.spray()) }
            materials: Lit { cullMode: Material.NoCulling; fragmentShader: "spray.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("leaves-" + view.quality, () => Villa.leaves([0.6, 1, 1.4][view.quality])) }
            materials: Lit { cullMode: Material.NoCulling; vertexShader: "leaf.vert"; fragmentShader: "leaf.frag" }
        }
        Model {
            geometry: Shape { shape: ambient.kept("lawn-" + view.quality, () => Villa.lawn([0.5, 1, 1.6][view.quality])) }
            castsShadows: false
            materials: Lit { cullMode: Material.NoCulling; vertexShader: "grass.vert"; fragmentShader: "grass.frag" }
        }
        // The mark for a weathervane.
        Node {
            position: Qt.vector3d(-0.6, 6.02, -11.15)
            Model { source: "#Cylinder"; y: 0.35; scale: Qt.vector3d(0.0004, 0.007, 0.0004); materials: vaneMat }
            Model {
                y: 1.02
                scale: Qt.vector3d(0.042, 0.042, 0.042)
                eulerRotation.y: 20 + Math.sin(scene.time * 0.5) * 22 + scene.wind * 40
                geometry: LogoGeometry { depth: 1.2 }
                materials: vaneMat
            }
        }

        Node {
            position: scene.parked.plus(Qt.vector3d(0, Math.sin(scene.time * 71) * 0.0035 * scene.rev, 0))
            eulerRotation.y: -scene.heading * 180 / Math.PI
            Model { geometry: hull; materials: hullMat }
            Model { geometry: fittings; materials: fittingsMat }
            // The steering wheel turns with the tyres, five times as far.
            Node {
                position: Qt.vector3d(0.620, 0.815, -0.30)
                eulerRotation.z: -20.1
                Model { eulerRotation.x: pilot.steerX * 80; geometry: helm; castsShadows: false; materials: fittingsMat }
            }
            Repeater3D {
                model: [[1.365, 0.868, 0.335, 1], [1.365, -0.868, 0.335, -1], [-1.365, 0.838, 0.355, 1], [-1.365, -0.838, 0.355, -1]]
                Model {
                    id: wheel
                    required property var modelData
                    readonly property real r: modelData[2]
                    position: Qt.vector3d(modelData[0], r, modelData[1])
                    eulerRotation: Qt.vector3d(0, (modelData[3] < 0 ? 180 : 0) + (modelData[0] > 0 ? pilot.steerX * -16 : 0), 0)
                    geometry: wheel.modelData[0] > 0 ? frontWheel : rearWheel
                    materials: wheel.modelData[0] > 0 ? frontWheelMat : rearWheelMat
                }
            }
            Repeater3D {
                model: [[-1, -1], [1, -1], [-1, 1], [1, 1]]
                Model {
                    required property var modelData
                    source: "#Sphere"
                    visible: scene.rev > 0.05
                    castsShadows: false
                    position: Qt.vector3d(-2.150, 0.608 + modelData[1] * 0.040, modelData[0] * 0.040)
                    materials: flameMat
                }
            }
            Model {
                geometry: Shape { shape: ambient.kept("glass", () => Car.glass()) }
                castsShadows: false
                materials: Lit {
                    shadingMode: CustomMaterial.Unshaded
                    sourceBlend: CustomMaterial.One
                    destinationBlend: CustomMaterial.OneMinusSrcAlpha
                    cullMode: Material.NoCulling
                    vertexShader: "glass.vert"
                    fragmentShader: "glass.frag"
                }
            }
        }

        Repeater3D {
            model: [2, 4, 6][view.quality]
            Node {
                id: distant
                required property int index
                readonly property var spot: scene.grove[index]
                position: Qt.vector3d(spot.x, 0, spot.z)
                scale: Qt.vector3d(spot.size, spot.size, spot.size)
                eulerRotation.y: spot.turn
                Model { geometry: farWood; castsShadows: false; materials: distant.index === 0 ? woodMat : farWoodMat }
                Model { geometry: farBlossom; castsShadows: false; materials: distant.index === 0 ? farShadedBloomMat : farBloomMat }
            }
        }
        Repeater3D {
            model: scene.trees.length
            Node {
                id: tree
                required property int index
                readonly property var spot: scene.trees[index]
                position: Qt.vector3d(spot.x, 0, spot.z)
                scale: Qt.vector3d(spot.size, spot.size, spot.size)
                eulerRotation.y: spot.turn
                Model { geometry: wood; materials: woodMat }
                Model { geometry: blossom; materials: bloomMat }
            }
        }
        Model {
            source: "#Rectangle"
            castsShadows: false
            instancing: Copies { instanceCount: scene.most }
            materials: Lit {
                shadingMode: CustomMaterial.Unshaded
                cullMode: Material.NoCulling
                property TextureInput fall: TextureInput {
                    texture: Texture {
                        generateMipmaps: false
                        minFilter: Texture.Nearest
                        magFilter: Texture.Nearest
                        mipFilter: Texture.None
                        textureData: ProceduralTextureData { id: petals; format: ProceduralTextureData.RGBA32F; width: scene.most; height: 3 }
                    }
                }
                vertexShader: "petal.vert"
                fragmentShader: "petal.frag"
            }
        }
    }
}
