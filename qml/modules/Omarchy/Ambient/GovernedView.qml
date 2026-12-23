import QtQuick
import QtQuick3D

// A View3D that gives up detail before it gives up frames. When it draws less than
// 80% of the frame rate in force over two seconds it steps `quality` down (2, 1, 0), and
// each step also draws fewer pixels. `quality=low|medium|high` in the source's
// settings fixes it.
View3D {
    id: view
    readonly property string wanted: ambient.settings.quality ?? "auto"
    property int quality: wanted === "low" ? 0 : wanted === "medium" ? 1 : 2
    readonly property real pixels: [0.5, 0.72, 1][quality]

    property int _frames: 0
    property real _span: 0
    property real _warmup: 3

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
            // Hidden or paused, not slow.
            if (dt > 0.5) { view._frames = 0; view._span = 0; return; }
            // Shaders compile in the first seconds.
            if (view._warmup > 0) { view._warmup -= dt; return; }
            view._frames += 1;
            view._span += dt;
            if (view._span < 2) return;
            const target = ambient.fps > 0 ? Math.min(60, ambient.fps) : 60;
            if (view._frames / view._span < target * 0.8) {
                view.quality -= 1;
                view._warmup = 1.5;
            }
            view._frames = 0;
            view._span = 0;
        }
    }
}
