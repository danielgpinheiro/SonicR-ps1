#!/usr/bin/env python3
"""occl: how much of what the console draws is hidden behind other geometry (P05c WP0, the PVS estimate).

    python3 -I tools/ps1/occl/occl.py [--course 1] [--far 60] [--step 4] [--cam build/ps1data/CAMn.BIN]

Exports the converted course pack (track parts and decoration pieces, the objects the renderer culls one by one)
to build/occl/sceneN.bin, builds tools/ps1/occl/occl.c with the host compiler and runs it over the lap's camera
path (campath.py). Per sampled frame it draws the opaque faces into a 320 x 240 depth buffer, then tests every
object in view: an object none of whose pixels reaches the buffer's depth is hidden. Prints the share of in-view
objects and faces that are hidden (median / 95th percentile / lap). Numbers only; no picture is written.

Opaque = the face's texture rectangle has no transparent texel (CLUT word 0); rotating decorations and faces with
transparent texels never hide anything. Faces with a vertex nearer than the near limit or past the far distance
do not hide anything either, and an object with such a face in view counts as visible: the estimate is
conservative.
"""
import os
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
sys.path.insert(0, os.path.join(ROOT, "tools/ps1/srconv"))
import formats as F  # noqa: E402
import preview  # noqa: E402


def opaque_table(c, vram):
    out = []
    for t in c["TREF"]:
        tp, cl = t["tpage"], t["clut"]
        px, py = (tp & 15) * 64, ((tp >> 4) & 1) * 256
        d8 = (tp >> 7) & 3
        cx, cy = (cl & 63) * 16, cl >> 6
        us = [t[f"u{k}"] for k in range(4)]
        vs = [t[f"v{k}"] for k in range(4)]
        ok = True
        for v in range(min(vs), max(vs) + 1):
            for u in range(min(us), max(us) + 1):
                if d8:
                    idx = (vram.get((px + u // 2, py + v), 0) >> (8 * (u % 2))) & 255
                else:
                    idx = (vram.get((px + u // 4, py + v), 0) >> (4 * (u % 4))) & 15
                if vram.get((cx + idx, cy), 0) == 0:
                    ok = False
                    break
            if not ok:
                break
        out.append(ok)
    return out


def export(out, cid, path):
    c, vram = preview.load(out, cid, 0)
    opq = opaque_table(c, vram)
    objs, faces = [], []  # objs: (kind, rotating); faces: (obj, occluder, verts)
    pv, dv = c["PVTX"], c["DVTX"]
    for p in c["PART"]:
        if p["radius"] == 0xFFFF:
            continue
        o = len(objs)
        objs.append((0, 0))
        verts = [(v["x"], v["y"], v["z"]) for v in pv[p["vfirst"]:p["vfirst"] + p["vcount"]]]
        for f in range(p["fcount"]):
            sf = c["PFAC"][p["ffirst"] + f]
            idx = [2 * f, 2 * f + 1, 2 * f + 3, 2 * f + 2]
            if max(idx) < len(verts):
                faces.append((o, opq[sf["tref"]], [verts[i] for i in idx]))
    for d in c["DECO"]:
        if d["radius"] == 0xFFFF:
            continue
        rot = d["flags"] & 1
        vs = dv[d["vfirst"]:d["vfirst"] + d["vcount"]]
        if rot:
            L = preview.euler(d["rx"], d["ry"], d["rz"])
            verts = [(d["kx"] + ((L[0] * v["x"] + L[1] * v["y"] + L[2] * v["z"]) >> 12),
                      d["ky"] + ((L[3] * v["x"] + L[4] * v["y"] + L[5] * v["z"]) >> 12),
                      d["kz"] + ((L[6] * v["x"] + L[7] * v["y"] + L[8] * v["z"]) >> 12)) for v in vs]
        else:
            verts = [(d["kx"] + v["x"], d["ky"] + v["y"], d["kz"] + v["z"]) for v in vs]
        nf = d["ntris"] + d["nquads"]
        groups = [(cl["ffirst"], cl["nfaces"]) for cl in c["DCLU"][d["cfirst"]:d["cfirst"] + d["ccount"]]] \
            if d["ccount"] else [(0, nf)]
        for f0, n in groups:
            o = len(objs)
            objs.append((1 if d["ccount"] else 2, rot))  # 1 a piece of a large decoration, 2 a whole one
            for f in c["DFAC"][d["ffirst"] + f0:d["ffirst"] + f0 + n]:
                idx = [f[f"i{k}"] | ((f["hi"] >> k) & 1) << 8 for k in range(4)]
                nv = 4 if f["flags"] & 0x80 else 3
                vv = [verts[i] for i in idx[:nv]]  # corners in order, as preview.py draws them
                faces.append((o, opq[f["tref"]] and not rot, vv))
    with open(path, "wb") as fh:
        fh.write(struct.pack("<4sII", b"OCCL", len(objs), len(faces)))
        for k, r in objs:
            fh.write(struct.pack("<BB", k, r))
        for o, occ, vv in faces:
            vv4 = vv + [vv[-1]] * (4 - len(vv))
            fh.write(struct.pack("<HBB", o, 1 if occ else 0, len(vv)))
            for x, y, z in vv4:
                fh.write(struct.pack("<iii", x, y, z))
    return len(objs), len(faces), sum(1 for f in faces if f[1])


def main():
    a = sys.argv[1:]
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    cid = int(get("--course", "1"))
    far = int(get("--far", "60"))
    step = int(get("--step", "4"))
    cam = get("--cam", os.path.join(ROOT, f"build/ps1data/CAM{cid}.BIN"))
    data = os.path.join(ROOT, "build/ps1data")
    wd = os.path.join(ROOT, "build/occl")
    os.makedirs(wd, exist_ok=True)
    scene = os.path.join(wd, f"scene{cid}.bin")
    no, nf, nocc = export(data, cid, scene)
    print(f"course {cid}: {no} objects, {nf} faces, {nocc} opaque occluders")
    exe = os.path.join(wd, "occl")
    src = os.path.join(ROOT, "tools/ps1/occl/occl.c")
    if not os.path.exists(exe) or os.path.getmtime(exe) < os.path.getmtime(src):
        subprocess.run(["/usr/bin/clang", "-O2", "-o", exe, src, "-lm"], check=True)
    r = subprocess.run([exe, scene, cam, str(far), str(step)] + (["-v"] if "-v" in a else []) + (["-pvs", get("--pvs", "0")] if "--pvs" in a else []))
    sys.exit(r.returncode)


if __name__ == "__main__":
    main()
