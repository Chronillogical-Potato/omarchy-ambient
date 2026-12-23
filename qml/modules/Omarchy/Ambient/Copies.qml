import QtQuick
import QtQuick3D.Helpers

// `instanceCount` copies of a model for a CustomMaterial to place by
// INSTANCE_INDEX. The table's own transforms are not meant to be used: they are
// spread out only because RandomInstancing refuses to pile copies up.
RandomInstancing {
    position: InstanceRange {
        from: Qt.vector3d(-1e5, -1e5, -1e5)
        to: Qt.vector3d(1e5, 1e5, 1e5)
    }
    randomSeed: 1
}
