import QtQuick

// Two themes at once, the one that goes and the one that comes, for scenes that make an
// event of the change: `progress` runs from 0 to 1 while `after` takes the place of
// `before`, and a scene decides what the front between them looks like. At rest both are
// the theme in force and `progress` is 1.
//
//   ThemeShift { id: shift; seconds: 3.5; onShifted: scene.wave = 0 }
//
// `seed` is a number of the theme's own, 0..1, the same every time it comes: with it, or
// with `pick(n)`, a theme can have not only its colors but its own shape of the world.
Item {
    id: shift
    visible: false

    property real seconds: 3.5
    property real progress: 1
    readonly property bool moving: progress < 1
    readonly property Palette before: first
    readonly property Palette after: second

    // A new theme has begun to come in.
    signal shifted()

    component Palette: QtObject {
        property color background
        property color foreground
        property color accent
        property color red
        property color yellow
        property color green
        property color cyan
        property color blue
        property color magenta
        // 0 on dark themes, 1 on light ones.
        property real light: 0
        property real seed: 0
        // One of n, always the same for the same theme.
        function pick(n) { return Math.min(n - 1, Math.floor(seed * n)); }
    }
    Palette { id: first }
    Palette { id: second }

    readonly property var _names: ["background", "foreground", "accent", "red", "yellow", "green", "cyan", "blue", "magenta"]
    property bool _waiting: false

    function _read(palette) {
        const theme = ambient.theme, isLight = theme.mode === "light";
        // Started from here, the themes that come with Omarchy spread evenly over pick(3) to pick(6).
        let sum = 569865706;
        for (const name of _names) {
            const c = Qt.color(theme[name]);
            for (const part of [c.r, c.g, c.b]) sum = Math.imul(sum ^ Math.round(part * 255), 16777619);
            // Too dark to read as light, it is lifted. Its hue is the theme's own.
            const floor = isLight || name === "background" || name === "foreground" ? 0 : 0.62;
            palette[name] = c.hsvValue < floor ? Qt.hsva(Math.max(0, c.hsvHue), c.hsvSaturation, floor, 1) : c;
        }
        sum = Math.imul(sum ^ (sum >>> 15), 0x2c1b3c6d); sum = Math.imul(sum ^ (sum >>> 12), 0x297a2d39);
        palette.light = isLight ? 1 : 0;
        palette.seed = ((sum ^ (sum >>> 15)) >>> 0) / 4294967296;
    }
    function _copy(from, to) {
        for (const name of _names) to[name] = from[name];
        to.light = from.light; to.seed = from.seed;
    }
    // The same passage without a new theme, for a scene that offers it on a click.
    function again() {
        if (moving) return;
        progress = 0;
        shifted();
    }
    function _begin() {
        _waiting = false;
        _copy(second, first);
        _read(second);
        progress = 0;
        shifted();
    }

    // Reads the theme in force. It does so by itself; a scene that needs the seed in its own
    // Component.onCompleted, which may come first, calls it there.
    function start() {
        if (_started) return;
        _started = true;
        _read(first); _read(second);
    }
    property bool _started: false
    Component.onCompleted: start()
    Connections {
        target: ambient
        // Whoever tries one theme after another sees each front end, only sooner.
        function onThemeChanged() { if (shift.moving) shift._waiting = true; else shift._begin(); }
        function onTick(dt) {
            if (!shift.moving) return;
            shift.progress = Math.min(1, shift.progress + dt / shift.seconds * (shift._waiting ? 4 : 1));
            if (shift.moving) return;
            shift._copy(second, first);
            if (shift._waiting) shift._begin();
        }
    }
}
