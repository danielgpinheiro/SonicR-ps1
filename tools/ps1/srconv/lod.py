"""srconv: lower-detail models of the decoration pieces by vertex clustering (P05c WP5a: measured, not adopted).

    python3 -I tools/ps1/srconv/lod.py [COURSE] [--data DIR]   faces and vertices kept per grid size

Vertex clustering: the piece's vertices snap to a grid of `cell` world units (anchored at the piece's lowest
corner); each grid cell becomes one vertex at its members' mean position and mean colour. A face keeps its own
texture coordinates (they belong to the face's texture reference, not to its vertices), so it stretches with its
corners. A face whose corners fall into fewer than three cells is dropped; a quad left with three distinct corners
becomes a triangle with the UVs of the three corners it keeps.

The grid size bounds the error: no vertex moves more than cell * sqrt(3) / 2 (and usually far less), which at the
switch depth z is about cell * 256 / z pixels on screen (cell_for(z, px)).
"""


def cell_for(z, px):
    """Grid size (world units) whose error is about `px` pixels at depth z (the screen's projection H = 256)."""
    return max(1, int(px * z / 256))


def simplify(verts, faces, cell):
    """verts: [(x, y, z, r, g, b)] (piece-local list); faces: [{"vi", "uv", "quad", ...}] with vi into verts.
    -> (lod vertices, lod faces with vi into them, uv lists matching the slots kept)."""
    lo = [min(v[k] for v in verts) for k in range(3)]
    key = [tuple((v[k] - lo[k]) // cell for k in range(3)) for v in verts]
    cid, members = {}, []
    of = []
    for i, k in enumerate(key):
        if k not in cid:
            cid[k] = len(members)
            members.append([])
        members[cid[k]].append(i)
        of.append(cid[k])
    out_v = []
    for m in members:
        n = len(m)
        out_v.append(tuple((sum(verts[i][k] for i in m) + n // 2) // n for k in range(6)))
    out_f = []
    for f in faces:
        n = 4 if f["quad"] else 3
        vi = [of[i] for i in f["vi"][:n]]
        uv = list(f["uv"][:n])
        # drop corners equal to the previous one (cyclic), keeping the face's winding
        keep_v, keep_uv = [], []
        for k in range(n):
            if keep_v and vi[k] == keep_v[-1]:
                continue
            keep_v.append(vi[k])
            keep_uv.append(uv[k])
        while len(keep_v) > 1 and keep_v[-1] == keep_v[0]:
            keep_v.pop()
            keep_uv.pop()
        if len(set(keep_v)) < 3 or len(keep_v) != len(set(keep_v)):
            continue
        g = dict(f)
        if len(keep_v) == 4:
            g["vi"] = keep_v
            g["uv"] = keep_uv
            g["quad"] = True
        else:
            g["vi"] = keep_v + [keep_v[2]]
            g["uv"] = keep_uv
            g["quad"] = False
        out_f.append(g)
    # vertices no face uses are left out
    used = sorted({i for f in out_f for i in f["vi"]})
    remap = {i: n for n, i in enumerate(used)}
    for f in out_f:
        f["vi"] = [remap[i] for i in f["vi"]]
    return [out_v[i] for i in used], out_f


def report(data, cid, cells=(8, 16, 32, 64, 128, 256)):
    """Faces and vertices the clustering keeps over every decoration piece of a course, per grid size, and the
    pieces' longest edge per face (the P05c measurement: the models are already coarse)."""
    import math
    import course as C
    import srconv as S
    S.check_data(data)
    c = C.parse(data, cid)
    mode2 = set(C.MODE2.get(cid, ()))
    kept = {g: [0, 0] for g in cells}
    nf0 = nv0 = 0
    edges = []
    for di, d in enumerate(c["decs"]):
        if len(c["parts"]) + di in mode2 or len(d["faces"]) <= S.CLUSTER_MIN:
            continue
        verts, faces, clus = S.clusters(d["verts"], d["faces"])
        for f in faces:
            vs = [verts[i] for i in f["vi"][:4 if f["quad"] else 3]]
            edges.append(max(math.dist(vs[k][:3], vs[(k + 1) % len(vs)][:3]) for k in range(len(vs))))
        for r in clus:
            pv = verts[r["vfirst"]:r["vfirst"] + r["vcount"]]
            pf = []
            for f in faces[r["ffirst"]:r["ffirst"] + r["nfaces"]]:
                g = dict(f)
                g["vi"] = [i - r["vfirst"] for i in f["vi"]]
                pf.append(g)
            nf0 += len(pf)
            nv0 += len(pv)
            for g in cells:
                lv, lf = simplify(pv, pf, g)
                kept[g][0] += len(lf)
                kept[g][1] += len(lv)
    edges.sort()
    print(f"course {cid}: {nf0} piece faces, {nv0} vertices; longest edge per face median {edges[len(edges) // 2]:.0f}, "
          f"10th {edges[len(edges) // 10]:.0f}, 90th {edges[len(edges) * 9 // 10]:.0f} world units")
    for g, (f, v) in kept.items():
        print(f"  grid {g:4d} (about {g * 256 // 1964} px at 40 % of far): faces {100 * f / nf0:.0f} %, "
              f"vertices {100 * v / nv0:.0f} %")


if __name__ == "__main__":
    import os
    import sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    a = sys.argv[1:]
    report(a[a.index("--data") + 1] if "--data" in a else "../SonicR_Data", int(a[0]) if a and a[0].isdigit() else 1)
