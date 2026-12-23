import QtQuick
import QtQuick3D
import QtQuick3D.Helpers
import Omarchy.Ambient.Sim

// Fish that swim on their own (qml/flock.h) and the texture that shows them to
// shaders: `texelFetch(poses, ivec2(INSTANCE_INDEX + first, row), 0)`, where
// row 0 is the place and the phase of the tail, row 1 the heading and how hard it
// turns, row 2 speed, effort, fright and size, and row 3 the food. The scene
// calls `step(dt)` from its clock.
FlockSim {
    id: sim
    property Texture texture: Texture {
        generateMipmaps: false
        minFilter: Texture.Nearest
        magFilter: Texture.Nearest
        mipFilter: Texture.None
        tilingModeHorizontal: Texture.ClampToEdge
        tilingModeVertical: Texture.ClampToEdge
        textureData: ProceduralTextureData {
            format: ProceduralTextureData.RGBA32F
            width: sim.columns
            height: 4
            textureData: sim.poses
        }
    }
}
