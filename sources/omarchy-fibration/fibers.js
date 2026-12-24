.pragma library
// Geometry builders for Fibration: high-resolution closed ribbon strands and torus shells.

function ribbon(segs) {
    // x: across the strand (-1..1), y: angle around the Hopf circle (0..1)
    var pos = [], nrm = [], uv0 = [], idx = [];
    var V = Qt.vector3d, U = Qt.vector2d;
    for (var j = 0; j <= segs; ++j) {
        var v = j / segs;
        for (var i = 0; i <= 1; ++i) {
            var u = i === 0 ? -1.0 : 1.0;
            pos.push(V(u, v, 0));
            nrm.push(V(0, 0, 1));
            uv0.push(U(u, v));
        }
        if (j > 0) {
            var b = j * 2;
            var a = b - 2;
            idx.push(a, a + 1, b + 1, a, b + 1, b);
        }
    }
    return { positions: pos, normals: nrm, uv0s: uv0, indexes: idx };
}

function torus(nu, nv) {
    var pos = [], nrm = [], uv0 = [], idx = [];
    var V = Qt.vector3d, U = Qt.vector2d;
    for (var j = 0; j <= nv; ++j) {
        var v = j / nv;
        for (var i = 0; i <= nu; ++i) {
            var u = i / nu;
            pos.push(V(u, v, 0));
            nrm.push(V(0, 0, 1));
            uv0.push(U(u, v));
            if (i > 0 && j > 0) {
                var b = j * (nu + 1) + i;
                var a = b - nu - 1;
                idx.push(a - 1, a, b, a - 1, b, b - 1);
            }
        }
    }
    return { positions: pos, normals: nrm, uv0s: uv0, indexes: idx };
}

function build(segs) {
    return {
        ribbon: ribbon(segs),
        torus: torus(56, 40)
    };
}
