import QtQuick
import QtQuick3D

// A View3D that gives up detail before it gives up frames. When it draws less than
// 80% of the frame rate in force over two seconds it steps `quality` down (2, 1, 0), and
// each step also draws fewer pixels. When one step could not be enough it takes both.
// `quality=low|medium|high` in the source's settings fixes it.
View3D {
    id: view
    readonly property string wanted: ambient.settings.quality ?? "auto"
    property int quality: wanted === "low" ? 0 : wanted === "medium" ? 1 : 2
    readonly property real pixels: [0.5, 0.72, 1][quality]

    property int _frames: 0
    property real _span: 0
    property real _warmup: 3
    property int _late: 0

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
            const rate = view._frames / view._span;
            if (rate < target * 0.8) {
                view.quality = rate < target * 0.4 ? 0 : view.quality - 1;
                view._warmup = 1.5;
            }
            view._frames = 0;
            view._span = 0;
        }
    }
}
