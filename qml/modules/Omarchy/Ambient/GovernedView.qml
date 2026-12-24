import QtQuick
import QtQuick3D

// A View3D that gives up detail before it gives up frames. First it draws fewer pixels
// (`sharp`: 1, 0.85, 0.72), which nobody waits for, when it draws less than 90% of the
// frame rate in force over two seconds; it tries them again when all goes well. Only
// where that is not enough, below 80%, does it step `quality` down (2, 1, 0): that
// compiles its shaders again, and the picture stops meanwhile. When one step could not
// be enough it takes all of them.
// `quality=low|medium|high` in the source's settings fixes it.
View3D {
    id: view
    readonly property string wanted: ambient.settings.quality ?? "auto"
    property int quality: wanted === "low" ? 0 : wanted === "medium" ? 1 : 2
    property real sharp: 1
    readonly property real pixels: quality > 1 ? sharp : [0.5, 0.72][quality]

    property int _frames: 0
    property real _span: 0
    property real _warmup: 3
    property int _late: 0
    // How long it has gone well, and how long it has to before more pixels are tried:
    // twice as long after each time they were too many.
    property real _well: 0
    property real _patience: 20
    property bool _trying: false

    anchors.fill: parent
    renderMode: View3D.Offscreen
    explicitTextureWidth: Math.max(1, Math.round(width * ambient.scale * pixels))
    explicitTextureHeight: Math.max(1, Math.round(height * ambient.scale * pixels))

    Connections {
        target: ambient
        enabled: view.wanted === "auto" && view.quality > 0
        function onResumed(pause) { view._warmup = 2; }
        // The frames counted so far were asked for at another rate.
        function onFpsChanged() { view._frames = 0; view._span = 0; }
        // Frames that reached the screen, not ticks: see AmbientContext::setSurface.
        function onDrawn(dt) {
            // Shaders compile in the first seconds.
            if (view._warmup > 0) { view._warmup -= Math.min(dt, 0.5); return; }
            // Hidden or paused, not slow, unless every frame is like that.
            if (dt > 0.5) {
                view._frames = 0;
                view._span = 0;
                view._late += 1;
                if (view._late > 3) view.quality = 0;
                return;
            }
            view._late = 0;
            view._frames += 1;
            view._span += dt;
            if (view._span < 2) return;
            const target = ambient.fps > 0 ? Math.min(60, ambient.fps) : 60;
            const held = view._frames / view._span / target;
            const fewer = view.quality > 1 && view.sharp > 0.72;
            if (held < (fewer ? 0.9 : 0.8)) {
                if (view._trying) view._patience *= 2;
                view._well = 0;
                if (held < 0.4) {
                    view.quality = 0;
                    view._warmup = 1.5;
                } else if (fewer) {
                    view.sharp = view.sharp > 0.85 && held > 0.7 ? 0.85 : 0.72;
                    view._warmup = 0.3;
                } else {
                    view.quality -= 1;
                    view._warmup = 1.5;
                }
                view._trying = false;
            } else if (view.quality > 1 && view.sharp < 1) {
                view._trying = false;
                view._well = held > 0.96 ? view._well + view._span : 0;
                if (view._well > view._patience) {
                    view._well = 0;
                    view._trying = true;
                    view.sharp = view.sharp < 0.85 ? 0.85 : 1;
                    view._warmup = 0.3;
                }
            }
            view._frames = 0;
            view._span = 0;
        }
    }
}
