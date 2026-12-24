import QtQuick
import QtQuick3D

// A View3D that gives up detail before it gives up frames. First it draws fewer pixels
// (`sharp`, down to 0.6), which nobody waits for, when it draws less than 90% of the
// frames asked for over two seconds; it tries them again when all goes well. Only where
// the fewest are too many, below 80% for six seconds, does it step `quality` down
// (2, 1, 0): that compiles its shaders again, the picture stops meanwhile, and there is
// no way back.
// `quality=low|medium|high` in the source's settings fixes it.
View3D {
    id: view
    readonly property string wanted: ambient.settings.quality ?? "auto"
    property int quality: wanted === "low" ? 0 : wanted === "medium" ? 1 : 2
    property real sharp: 1
    readonly property real pixels: Math.min(sharp, [0.5, 0.72, 1][quality])

    readonly property var _steps: [1, 0.85, 0.72, 0.6]
    property int _frames: 0
    property real _span: 0
    property real _warmup: 3
    property int _late: 0
    property int _slow: 0
    // How long it has gone well, and how long it has to before more pixels are tried:
    // twice as long after each time they were too many, until five good minutes with all.
    property real _well: 0
    property real _patience: 20
    property bool _trying: false

    function _count(warmup) { _warmup = warmup; _frames = 0; _span = 0; }
    function _afresh(warmup) { _count(warmup); _late = 0; _slow = 0; _well = 0; _trying = false; }
    function _failed() {
        if (_trying) _patience = Math.min(320, _patience * 2);
        _trying = false;
    }
    function _judge(held) {
        const fewer = quality > 1 && sharp > 0.6;
        if (held < (fewer ? 0.9 : 0.8)) {
            _well = 0;
            _failed();
            if (fewer) {
                _afresh(0.3);
                // As many as would have held, if the pixels are what it takes.
                sharp = _steps.find(s => s < sharp && s * s <= held * sharp * sharp) ?? 0.6;
            } else if (++_slow > 2) {
                _afresh(1.5);
                quality = held < 0.4 ? 0 : quality - 1;
            }
            return;
        }
        _slow = 0;
        _well = held > 0.95 ? _well + _span : 0;
        if (_well > 30) _trying = false;
        if (_well > 300 && sharp === 1) _patience = 20;
        if (quality > 1 && sharp < 1 && _well > _patience) {
            _afresh(0.3);
            _trying = true;
            sharp = [0.72, 0.85].find(s => s > sharp) ?? 1;
        }
    }

    anchors.fill: parent
    renderMode: View3D.Offscreen
    explicitTextureWidth: Math.max(1, Math.round(width * ambient.scale * pixels))
    explicitTextureHeight: Math.max(1, Math.round(height * ambient.scale * pixels))

    Connections {
        target: ambient
        enabled: view.wanted === "auto" && view.quality > 0
        function onResumed(pause) { view._afresh(2); }
        // The frames counted so far were asked for at another rate.
        function onFpsChanged() { view._afresh(Math.max(0.3, view._warmup)); }
        // Frames that reached the screen, not ticks: see AmbientContext::setSurface.
        function onDrawn(dt) {
            // Shaders compile in the first seconds.
            if (view._warmup > 0) { view._warmup -= Math.min(dt, 0.5); return; }
            // Hidden or paused, not slow, unless every frame is like that.
            if (dt > Math.max(0.5, 2 / ambient.rate)) {
                view._count(0);
                if (++view._late < 4) return;
                view._late = 0;
                view._failed();
                const fewer = view.quality > 1 && view.sharp > 0.6;
                view._afresh(fewer ? 0.3 : 1.5);
                if (fewer) view.sharp = 0.6;
                else view.quality = 0;
                return;
            }
            view._late = 0;
            view._frames += 1;
            view._span += dt;
            if (view._span < 2) return;
            view._judge(view._frames / view._span / ambient.rate);
            view._count(view._warmup);
        }
    }
}
