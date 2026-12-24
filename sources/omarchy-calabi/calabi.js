.pragma library
// Parametric sheet grids for Calabi-Yau complex coordinate patches.

function grid(nu, nv) {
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

function build(nu, nv) {
    return {
        patch: grid(nu, nv),
        mini: grid(12, 10)
    };
}
