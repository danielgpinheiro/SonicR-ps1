#!/usr/bin/env python3
"""srconv: the PC data of Sonic R -> the packs the PlayStation disc holds (P04: courses, textures, skies, racers,
sound, the front end).

usage: srconv.py all [--twice] [--data DIR] [--out DIR]   the whole game: camera paths it lacks (campath.py), every
                                                          course, then chars, sound, ui + hashes
       srconv.py course N [--data DIR] [--out DIR]   one course (1-5)
       srconv.py check  [--out DIR] [--data DIR]     re-read every pack and compare with the source
       srconv.py vram   [--out DIR] [--map]          VRAM rectangles of every course and variant, overlap check
       srconv.py preview N --pose K [--far 60] --png P  draw course N from its packs at pose K (scratch only)
       srconv.py vramcrc PACK...                     CRC-32 of the VRAM each pack uploads (mkdisc.sh's packs.txt)
       srconv.py header                              write source/ps1/gen/srpack.h
       srconv.py chars                               racer packs CHR0-9.PAK and the shared pages SHR.PAK (P08)
       srconv.py doc                                 print the format tables for docs/ps1/asset-format.md
       srconv.py sound [--twice] [--preview DIR]     effects bank SFX.BNK, replay clips RPL1-6.BNK, gen/srsound.h (P10)
       srconv.py ui [--twice]                        the front end: pages UI.PAK, UI_<LANG>.PAK, gen/srui.h, the scenes
                                                     FRONT.PAK + FRTEX.PAK (OPTION3) and TITLE.PAK (TITLES3) (P11)

Inputs: the user's data (default ../SonicR_Data from the repository root, verified by tools/ps1/check_data.sh).
Outputs: build/ps1data/ (ignored by git): CRSn.PAK, TEXnN.PAK / TEXnS.PAK, SKYnTW.PAK (T = D day, N night,
X sunrise/sunset; W = C clear, R rain, S snow), layout_n.json, the chars / sound / ui packs and banks, hashes.txt
(every .PAK and .BNK). Nothing here is committed: game data. The generated headers in source/ps1/gen are.
The disc's file list is tools/ps1/mkdisc.sh's (P04-B, docs/ps1/p04b-report.md), not a converter step.
"""
import argparse
import hashlib
import json
import math
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import course as C  # noqa: E402
import formats as F  # noqa: E402
import tex as T  # noqa: E402
import hud as H  # noqa: E402
import envmap as E  # noqa: E402
import check  # noqa: E402
import impostor as I  # noqa: E402
import txm as X  # noqa: E402
import doors as D  # noqa: E402

REPO = os.path.abspath(os.path.join(HERE, "../../.."))
# Courses whose pack carries an impostor page (P05d, D22/D23): it is built from CAMn.BIN in the output folder, the
# oracle's camera over lap 1 (tools/ps1/campath.py; mkdisc.sh puts it on the disc). `all` makes a missing one first.
# The other courses' camera paths (P12) only feed `impostor.py report`: their packs leave no room in the course arena
# (CRS3.PAK fills it), and impostors are off by default (D23). The list lives in tex.py (the VRAM layout keeps
# the impostor page's slot on these courses, P12b).
IMPOSTOR_COURSES = T.IMPOSTOR_COURSES


def clamp8(v):
    return 0 if v < 0 else 255 if v > 255 else v


def rgb15(r, g, b):
    return (clamp8(r) >> 3) | (clamp8(g) >> 3) << 5 | (clamp8(b) >> 3) << 10


def s16(v, what):
    if not -32768 <= v <= 32767:
        raise ValueError(f"{what} out of 16 bits: {v}")
    return v


CLUSTER_MIN = 32   # static decorations with more faces are cut into pieces (P05 WP9)
CLUSTER_MAX = 24   # faces in a piece at most


def clusters(verts, faces):
    """Cut a static decoration into spatial pieces of at most CLUSTER_MAX faces (median splits of the face centres
    along the longest axis), so the console culls and transforms each piece on its own. -> (vertices, faces,
    cluster records): faces grouped by piece, each piece's vertices contiguous (a shared vertex is copied), face
    indices still relative to the decoration."""
    def centre(f):
        vs = [verts[i] for i in f["vi"][:4 if f["quad"] else 3]]
        return [sum(v[k] for v in vs) / len(vs) for k in range(3)]

    def split(group):
        if len(group) <= CLUSTER_MAX:
            return [group]
        cs = [centre(faces[i]) for i in group]
        ext = [max(c[k] for c in cs) - min(c[k] for c in cs) for k in range(3)]
        k = ext.index(max(ext))
        order = [g for _, g in sorted(zip((c[k] for c in cs), group), key=lambda t: (t[0], t[1]))]
        h = len(order) // 2
        return split(order[:h]) + split(order[h:])
    out_v, out_f, recs = [], [], []
    for group in split(list(range(len(faces)))):
        group.sort()  # the file's order inside a piece
        used = sorted({i for g in group for i in faces[g]["vi"]})
        remap = {i: len(out_v) + n for n, i in enumerate(used)}
        vfirst, ffirst = len(out_v), len(out_f)
        out_v += [verts[i] for i in used]
        for g in group:
            f = dict(faces[g])
            f["vi"] = [remap[i] for i in f["vi"]]
            out_f.append(f)
        pts = [verts[i][:3] for i in used]
        lo = [min(p[k] for p in pts) for k in range(3)]
        hi = [max(p[k] for p in pts) for k in range(3)]
        c = [(lo[k] + hi[k]) // 2 for k in range(3)]
        r2 = max(sum((p[k] - c[k]) ** 2 for k in range(3)) for p in pts)
        r = math.isqrt(r2)
        if r * r < r2:
            r += 1
        # centre and vertices in pack axes (z negated)
        recs.append({"cx": s16(c[0], "piece x"), "cy": s16(c[1], "piece y"), "cz": s16(-c[2], "piece z"),
                     "radius": r + 1, "vfirst": vfirst, "vcount": len(used), "ffirst": ffirst, "nfaces": len(group)})
    return out_v, out_f, recs


# P12c (plan D44): how the ring doors' open pictures are stored, in order of preference: the first layout that keeps
# every texture animation's frames as the course has them without doors is taken (never a D42 cut)
DOOR_LEVELS = ((None, False, "at the depth their error asks"), (8, False, "8-bit"), (4, False, "4-bit"),
               (None, True, "the last step only, at the depth its error asks"), (8, True, "the last step only, 8-bit"),
               (4, True, "the last step only, 4-bit"))


def door_layout(data, c):
    """-> the texture layout with the ring doors (c gains "doors", "door_faces", "door_level")"""
    base = T.layout(data, dict(c, door_faces=()))
    want = [len(pc["frames"]) for pc in base["anim"]]
    ds = D.doors(c)
    for k, (depth, final, _what) in enumerate(DOOR_LEVELS):
        c["doors"] = D.final_only(ds) if final else ds
        c["door_faces"] = D.step_faces(c["doors"])
        try:
            lay = T.layout(data, c, depth)
        except ValueError as e:
            if "exhausted" not in str(e):
                raise
            continue
        if [len(pc["frames"]) for pc in lay["anim"]] == want:
            c["door_level"] = k
            return lay
    raise ValueError(f"{c['name']}: the ring doors' pictures do not fit VRAM without cutting a texture animation "
                     "(P12c stop: ask)")


def course_pack(c, lay, extra=()):
    """-> (pack bytes, statistics). extra: sections appended last (the impostors, P05d)."""
    trefs, tindex = [], {}

    def tref(f):
        r = (c.get("texref") or (lambda f: None))(f) or T.texref(lay, f, C.block_of(lay["blocks"], f))
        k = tuple(r[n] for n in F.RECORDS["TexRef"][1])
        if k not in tindex:
            tindex[k] = len(trefs)
            trefs.append(r)
        return tindex[k]
    parts, pv, pf = [], [], []
    flat = 0
    txm = c.get("txm")
    for pi, p in enumerate(c["parts"]):
        ox, oy, oz = p["origin"]
        parts.append({"ox": ox, "oy": oy, "oz": -oz, "radius": p["flags"] & 0xFFFF, "vfirst": len(pv),
                      "vcount": len(p["verts"]), "ffirst": len(pf), "fcount": len(p["faces"]),
                      "sfirst": p["sfirst"], "scount": p["scount"],
                      "txm": (txm["pidx"][len(parts)][0] | txm["pidx"][len(parts)][1] << 8) if txm else 0})
        # world positions: every part then shares one GTE translation, so a vertex two parts share is computed
        # identically in both (per-part translations round on their own: cracks along the seams, P05)
        prgb = txm["prgb"][pi] if txm else [rgb15(*v[3:6]) for v in p["verts"]]  # D41: baked for the GPU
        for (x, y, z, r, g, b), rgb in zip(p["verts"], prgb):
            pv.append({"x": s16(ox + x, "part x"), "y": s16(oy + y, "part y"), "z": s16(-(oz + z), "part z"),
                       "rgb": rgb})
        for f in p["faces"]:
            isflat, cols = X.flat_face(c, p, f)
            flat += isflat
            if txm:  # D41: the mean of the four baked colours
                cols = [[(prgb[i] >> (5 * k) & 31) * 8 + 4 for k in range(3)] for i in f["vi"]]
            mean = [(sum(col[k] for col in cols) + 2) // 4 for k in range(3)]
            pf.append({"tref": tref(f), "flags": (f["flags"] & 7) | (0x80 if isflat else 0),
                       "txm": txm["fidx"][len(pf)] if txm else 0, "flat": rgb15(*mean) if isflat else 0})
    decs, dv, df, dcl = [], [], [], []
    dfi = {}  # (decoration, file face index) -> DFAC index
    mode2 = set(C.MODE2.get(c["id"], ()))
    gradf = C.GRAD_FACES.get(c["id"], {})
    grdf = []
    for di, d in enumerate(c["decs"]):
        px, py, pz = d["origin"]
        kx, ky, kz = d["pivot"]
        ntri = sum(1 for f in d["faces"] if not f["quad"])
        gi = len(c["parts"]) + di  # the game's object index
        rx, ry, rz = d["rot"]
        if c["id"] == 3 and gi in C.RUIN_PITCH:
            ry = (((ry & 0xFFFF) - 0x200) & 0x0FFF)
        verts, faces, clus = d["verts"], [dict(f, _j=j) for j, f in enumerate(d["faces"])], []  # _j: the file's
        # face index, which the ring doors' table needs after clusters() reorders (P12c)
        if gi not in mode2 and len(faces) > CLUSTER_MIN and not c.get("no_clusters"):
            verts, faces, clus = clusters(d["verts"], faces)
        decs.append({"px": px, "py": py, "pz": -pz, "radius": d["flags"] & 0xFFFF, "kx": kx, "ky": ky, "kz": -kz,
                     "rx": rx, "ry": ry, "rz": rz, "vfirst": len(dv),
                     "vcount": len(verts), "ffirst": len(df), "ntris": ntri, "nquads": len(faces) - ntri,
                     "flags": (1 if gi in mode2 else 0) | (2 if gi in gradf else 0) | ((txm["didx"][di] << 8) if txm else 0), "cfirst": len(dcl) if clus else 0, "ccount": len(clus)})
        dcl += clus
        if gi in gradf:  # P12 WP3: one triangle, not clustered: the slots' vertices index the decoration's own
            (f,) = d["faces"]
            if f["quad"] or clus:
                raise ValueError(f"gradient face {gi:#x}: one unclustered triangle expected")
            for k, (u, v) in enumerate(gradf[gi]):
                r, g, b = d["verts"][f["vi"][k]][3:]
                grdf.append({"deco": di, "vert": f["vi"][k], "u": u, "v": v, "r": r, "g": g, "b": b, "pad": 0})
        drgb = {tuple(v): w for v, w in zip(d["verts"], txm["drgb"][di])} if txm else None  # clusters copy vertices
        for v in verts:
            x, y, z, r, g, b = v
            dv.append({"x": x, "y": y, "z": s16(-z, "decoration z"), "rgb": drgb[tuple(v)] if txm else rgb15(r, g, b)})
        for f in faces:
            dfi[(di, f["_j"])] = len(df)
            vi = f["vi"]
            if not all(0 <= i < len(verts) for i in vi):
                raise ValueError(f"decoration index out of range: {vi}")
            if max(vi) > 511:
                raise ValueError(f"decoration index over 9 bits: {vi}")
            df.append({"i0": vi[0] & 255, "i1": vi[1] & 255, "i2": vi[2] & 255, "i3": vi[3] & 255,
                       "tref": tref(f), "flags": (f["flags"] & 0x7F) | (0x80 if f["quad"] else 0),
                       "hi": sum(((vi[k] >> 8) & 1) << k for k in range(4))})
    # P12c (plan D44): the ring doors: per face its closed TexRef (the one drawn) and each step's
    dgroups, dfaces = [], []
    for g in c.get("doors", ()):
        dgroups.append({"item": g["group"], "state": g["state"], "first": len(dfaces), "count": len(g["faces"])})
        for e in g["faces"]:
            if e["where"] == "part":
                at = parts[e["owner"]]["ffirst"] + e["index"]
                closed = pf[at]["tref"]
            else:
                at = dfi[(e["owner"], e["index"])]
                closed = df[at]["tref"]
            if closed != tref(e["face"]):
                raise ValueError(f"door face {e['where']} {e['owner']}/{e['index']}: TexRef mismatch")
            ts = [closed] + [tref(sf) for sf in e["steps"]]
            ts += [closed] * (4 - len(ts))
            dfaces.append({"face": at, "kind": e["kind"], "deco": 1 if e["where"] == "deco" else 0,
                           "t0": ts[0], "t1": ts[1], "t2": ts[2], "t3": ts[3]})
    # P12 WP2: the particles' frames on course pages (course.SPRITES); their TexRefs join TREF (before it is packed)
    sprt = [{"page": f["sprite"][0], "u": f["sprite"][1], "v": f["sprite"][2], "size": f["sprite"][3],
             "tref": tref(f)} for f in c.get("sprite_faces", ())]
    for n, v in (("parts", len(parts)), ("part vertices", len(pv)), ("part faces", len(pf)),
                 ("decoration vertices", len(dv)), ("decoration faces", len(df)), ("texrefs", len(trefs))):
        if v > 65535:
            raise ValueError(f"{n}: {v} over 16 bits")
    posn = b"".join(n.to_bytes(4, "little") for n in c["pos_counts"]) + \
        b"".join((v & 0xFFFFFFFF).to_bytes(4, "little") for v in c["pos"])
    subs = F.pack_many("Sub", [{"x": x, "z": z, "ny": ny} for x, z, ny in c["subs"]])
    info = F.pack_rec("CourseInfo", course=c["id"], flags=(1 if c["id"] == 5 else 0) | (2 if txm else 0), nparts=len(parts),
                      ndecs=len(decs), npvtx=len(pv), npfac=len(pf), ndvtx=len(dv), ndfac=len(df),
                      ntref=len(trefs), nsubs=len(c["subs"]), nblocks=len(lay["blocks"]),
                      nsrcdv=sum(len(d["verts"]) for d in c["decs"]))
    secs = [("INFO", info), ("PART", F.pack_many("Part", parts)), ("PVTX", F.pack_many("Vertex", pv)),
            ("PFAC", F.pack_many("StripFace", pf)), ("DECO", F.pack_many("Deco", decs)),
            ("DVTX", F.pack_many("Vertex", dv)), ("DFAC", F.pack_many("DecoFace", df)),
            ("DCLU", F.pack_many("DecoCluster", dcl)),
            ("TREF", F.pack_many("TexRef", trefs)), ("SUBS", subs), ("POSN", posn), ("TERR", c["ter"])]
    if c["map"] is not None:
        secs.append(("TMAP", c["map"]))
    secs.append(("AIDT", c["ai"]))
    g = C.grid_params(c["id"])
    if g is not None:
        if len(lay["tiles_clut"]) != 120:
            raise ValueError(f"{c['name']}: ground tiles have {len(lay['tiles_clut'])} CLUTs")
        sx, sz = round((g["x1"] - g["x0"]) * 16 / 128), round((g["z1"] - g["z0"]) * 16 / 128)
        secs.append(("GRID", F.pack_rec("GridInfo", x0=round(g["x0"] * 16), z0=round(g["z0"] * 16), sx=sx, sz=sz,
                                        rgb=rgb15(0xE0, 0xE0, 0xE0), reserved=0)))
        secs.append(("GVIS", bytes(g["vis"][:120])))
        secs.append(("GTRF", F.pack_many("TexRef", [T.tile_texref(lay, t) for t in range(120)])))
        if lay["lod"]:
            (lx, ly), (cx, cy) = lay["lod"]["xy"], lay["lod"]["clut"]
            secs.append(("GLOD", F.pack_rec("GridLod", tpage=T.tpage_word(lx, ly, 4), clut=T.clut_word(cx, cy),
                                            x=lx, y=ly)))
    if txm:  # P12 (D41): the variants' tables of texel means (parts, decorations and faces hold their index)
        n = len(txm["tables"][0])
        secs.append(("TXMT", n.to_bytes(4, "little") + b"".join(bytes(e) for t in txm["tables"] for e in t)))
    door = [("DOOR", F.pack_many("DoorGroup", dgroups)), ("DORF", F.pack_many("DoorFace", dfaces))] if dgroups else []
    door += [("SPRT", F.pack_many("Sprite", sprt))] if sprt else []
    door += [("GRDF", F.pack_many("GradVert", grdf))] if grdf else []
    secs += [e for e in extra if e[0] != "ENVM"] + door + [e for e in extra if e[0] == "ENVM"]
    blob = F.build(F.KIND_COURSE, secs)
    stats = {"size": len(blob), "sections": {s: len(b) for s, b in secs}, "flat_faces": flat,
             "track_faces": len(pf), "strip_saving": len(pf) * (12 - F.size("StripFace")), "texrefs": len(trefs)}
    return blob, stats


def tex_pack(c, lay, vi, data, made=None):
    """made: tex.tex_uploads' result to reuse (the impostors add to it)."""
    ups, keymask, errs = made or T.tex_uploads(data, c, lay, vi)
    anim_rows, anim_steps = T.anim_table(lay) if lay.get("anim") else ([], [])  # P12b (plan D42)
    head = 32 + 12 * ((4 if keymask else 3) + (2 if anim_rows else 0))
    info = F.pack_rec("TexInfo", course=c["id"], variant=vi, nrects=len(ups), ntiles=120 if keymask else 0)
    # offsets are absolute: lay out INFO, RECT, then PIXL right after (sections aligned to 4; all sizes are)
    rect_size = F.size("Rect") * len(ups)
    pix_off = head + len(info) + rect_size
    pix_off = (pix_off + 3) & ~3
    rows, pix, o = [], b"", pix_off
    for x, y, w, h, words in ups:
        assert len(words) == w * h
        rows.append({"x": x, "y": y, "w": w, "h": h, "offset": o})
        b = b"".join(v.to_bytes(2, "little") for v in words)
        pix += b
        o += len(b)
    secs = [("INFO", info), ("RECT", F.pack_many("Rect", rows)), ("PIXL", pix)]
    if keymask:
        secs.append(("KEYM", keymask))
    if anim_rows:
        secs += [("TANM", F.pack_many("TexAnim", anim_rows)), ("TANS", F.pack_many("TexAnimStep", anim_steps))]
    blob = F.build(F.KIND_TEX, secs)
    h, s = F.parse(blob)
    got = F.unpack_many("Rect", s["RECT"])
    assert blob[got[0]["offset"]:got[0]["offset"] + 8] == pix[:8], "PIXL offset"
    return blob, ups, errs


def sky_pack(cid, tod, weather, fname, data):
    px = T.sky_image(data, cid, tod, weather, fname)
    pal, words, mean, p99 = T.sky_upload(px)
    info = F.pack_rec("SkyInfo", course=cid, tod=tod, weather=weather, x=T.SKY_XY[0], y=T.SKY_XY[1],
                      clut_x=T.SKY_CLUT[0], clut_y=T.SKY_CLUT[1])
    pix = b"".join(v.to_bytes(2, "little") for v in words + pal)
    return F.build(F.KIND_SKY, [("INFO", info), ("PIXL", pix)]), (mean, p99)


def convert(cid, data, out, log):
    t0 = time.time()
    c = C.parse(data, cid)
    lay = door_layout(data, c)
    c["txm"] = X.build(c, data)
    blob, st = course_pack(c, lay)
    write(out, f"CRS{cid}.PAK", blob)
    n4 = sum(1 for d in lay["depth"] if d == 4)
    log(f"== {cid} {c['name']}: CRS{cid}.PAK {len(blob):,} B; blocks {len(lay['blocks'])} (4-bit {n4}, 8-bit "
        f"{len(lay['blocks']) - n4}); atlas pages " +
        ", ".join(f"{p['depth']}-bit@{p['xy']}" for p in lay["pages"]) +
        f"; CLUT16 used {lay['clut16_used']}, free {lay['clut16_free']}; flat {st['flat_faces']}/{st['track_faces']} "
        f"track faces; texrefs {st['texrefs']}")
    log("   sections " + ", ".join(f"{k} {v:,}" for k, v in st["sections"].items()))
    made = {vi: T.tex_uploads(data, c, lay, vi) for vi in T.variants(cid)}
    # impostors (P05d): drawn from the packs just made, ranked on the lap's camera path when there is one
    cam = os.path.join(out, f"CAM{cid}.BIN")
    imp = None
    if cid in IMPOSTOR_COURSES and os.path.exists(cam):
        import copy
        vrams = [check.vram_from([tex_pack(c, lay, vi, data, copy.deepcopy(made[vi]))[0]]) for vi in T.variants(cid)]
        imp = I.build(blob, vrams, lay, I.cams(cam), log)
    else:
        log(f"   impostors: none ({'no camera path ' + os.path.basename(cam) if cid in IMPOSTOR_COURSES else 'not an impostor course'})")
    if imp:
        blob, st = course_pack(c, lay, imp["secs"])
        write(out, f"CRS{cid}.PAK", blob)
        log(f"   CRS{cid}.PAK with impostors {len(blob):,} B")
        for k, vi in enumerate(T.variants(cid)):
            I.apply(made[vi][0], imp["ups"][k])
    rects = []
    for vi in T.variants(cid):
        tb, ups, errs = tex_pack(c, lay, vi, data, made[vi])
        name = f"TEX{cid}{'NS'[vi]}.PAK"
        write(out, name, tb)
        rects.append([list(u[:4]) for u in ups])
        for kind in ("4-bit block", "8-bit page", "ground tile"):
            e = [x for x in errs if x[0] == kind]
            if e:
                log(f"   {name} {kind}s {len(e)}: mean error avg {sum(x[2] for x in e) / len(e):.2f}, worst mean "
                    f"{max(x[2] for x in e):.2f}, worst p99 {max(x[3] for x in e):.1f}; over the 4-bit line "
                    f"{sum(1 for x in e if x[2] > T.OK_MEAN or x[3] > T.OK_P99)}")
        log(f"   {name} {len(tb):,} B, {len(ups)} uploads")
    skies = []
    for tod, w, fname, tag in T.sky_variants(cid):
        sb, (mean, p99) = sky_pack(cid, tod, w, fname, data)
        write(out, f"SKY{cid}{tag}.PAK", sb)
        skies.append(f"{tag} {mean:.2f}/{p99:.1f}")
    log(f"   skies (256 colours, mean/p99): " + ", ".join(skies))
    lay_json = {"course": cid, "pages": [{"depth": p["depth"], "xy": p["xy"], "clut": p.get("clut")}
                                         for p in lay["pages"]],
                "blocks": [{"src": b, "depth": d, "at": w, "clut": cl} for b, d, w, cl in
                           zip(lay["blocks"], lay["depth"], lay["where"], lay["clut"])],
                "tiles_clut": lay["tiles_clut"], "rects": rects, "stats": st, "lod": lay["lod"],
                "imp": lay["imp"] if imp else None, "imp_count": imp["count"] if imp else 0}
    with open(os.path.join(out, f"layout_{cid}.json"), "w") as fh:
        json.dump(lay_json, fh, indent=0, sort_keys=True)
    log(f"   {time.time() - t0:.0f} s")
    return st


def write(out, name, blob):
    with open(os.path.join(out, name), "wb") as fh:
        fh.write(blob)


def hashes(out):
    rows = []
    for n in sorted(os.listdir(out)):
        if n.endswith((".PAK", ".BNK")):
            rows.append(f"{hashlib.sha256(open(os.path.join(out, n), 'rb').read()).hexdigest()}  {n}")
    with open(os.path.join(out, "hashes.txt"), "w") as fh:
        fh.write("\n".join(rows) + "\n")
    return rows


def vram_crc(blob):
    """CRC-32 of what a pack puts in VRAM, rectangle by rectangle in pack order, rows of little-endian halfwords:
    what the TEST build reads back after the upload (source/ps1/pack.cpp). 0 for a course pack."""
    import zlib
    h, s = F.parse(blob)
    crc = 0
    if h["kind"] == F.KIND_TEX:
        for r in F.unpack_many("Rect", s["RECT"]):
            crc = zlib.crc32(blob[r["offset"]:r["offset"] + 2 * r["w"] * r["h"]], crc)
    elif h["kind"] == F.KIND_SKY:
        crc = zlib.crc32(s["PIXL"][:2 * 128 * 256 + 2 * 256], crc)
    return crc & 0xFFFFFFFF


def check_data(data):
    r = subprocess.run([os.path.join(REPO, "tools/ps1/check_data.sh"), data], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"srconv: the data folder does not match the manifest:\n{r.stdout}{r.stderr}")


def run_courses(a, ids):
    lines = []

    def log(s):
        print(s, flush=True)
        lines.append(s)
    for cid in ids:
        convert(cid, a.data, a.out, log)
    for r in hashes(a.out):
        log(r)
    with open(os.path.join(a.out, "srconv.log"), "w") as fh:
        fh.write("\n".join(lines) + "\n")


def run_chars(a):
    """racer packs CHR0-9.PAK, the shared pages SHR.PAK and the race's icons (P08, P11). True when it passed."""
    import chars
    lines = []

    def log(s):
        print(s, flush=True)
        lines.append(s)
    fails = chars.convert(a.data, a.out, log, write)
    with open(os.path.join(a.out, "srconv_chars.log"), "w") as fh:
        fh.write("\n".join(lines) + "\n")
    return not fails


def run_sound(a):
    """effects bank SFX.BNK, replay clips RPL1-6.BNK, gen/srsound.h (P10). True when it passed."""
    import sound
    import zlib
    bank, rows, clips, wavs, log = sound.build(a.data)
    if a.twice:
        b2, _, c2, _, _ = sound.build(a.data)
        same = b2 == bank and [c for c, _ in c2] == [c for c, _ in clips]
        log.append(f"determinism: {'two encodes identical' if same else 'DIFFERENT'}")
        if not same:
            print("\n".join(log))
            return False
    ok = sound.check(bank, clips, log)
    write(a.out, "SFX.BNK", bank)
    for i, (c, _) in enumerate(clips):
        write(a.out, f"RPL{i + 1}.BNK", c)
    p = os.path.join(REPO, "source/ps1/gen/srsound.h")
    with open(p, "w") as fh:
        fh.write(sound.header_c(bank, rows, clips, wavs))
    log.append(f"{p}; SFX.BNK {len(bank)} B crc {zlib.crc32(bank) & 0xFFFFFFFF:08x}")
    if a.preview_dir:
        sound.preview(a.data, bank, rows, clips, a.preview_dir)
        log.append(f"listening set in {a.preview_dir}")
    print("\n".join(log))
    with open(os.path.join(a.out, "srconv_sound.log"), "w") as fh:
        fh.write("\n".join(log) + "\n")
    return bool(ok)


def run_ui(a):
    """the front end: UI.PAK, UI_<LANG>.PAK, gen/srui.h, FRONT.PAK + FRTEX.PAK, TITLE.PAK, RES / RTX (P11). True
    when it passed."""
    import ui
    import front
    files, dep, log = ui.build(a.data)
    if a.twice:
        ui._qcache.clear()
        files2, _, _ = ui.build(a.data)
        same = files2 == files
        log.append(f"determinism: {'two builds identical' if same else 'DIFFERENT'}")
        if not same:
            print("\n".join(log))
            return False
    bad = ui.check(a.data, files, dep)
    ffiles, scenes, flog = front.build(a.data, course_pack, lambda c, lay, vi, d: tex_pack(c, lay, vi, d), dep)
    if a.twice:
        ff2, _, _ = front.build(a.data, course_pack, lambda c, lay, vi, d: tex_pack(c, lay, vi, d), dep)
        log.append(f"determinism (scenes): {'two builds identical' if ff2 == ffiles else 'DIFFERENT'}")
        bad += [] if ff2 == ffiles else ["scenes differ between two builds"]
    log += flog
    bad += front.check(ffiles, scenes)
    tnotes, tbad = front.texel_check(a.data, ffiles, scenes, files)
    log += tnotes
    bad += tbad
    files.update(ffiles)
    for n, b in files.items():
        write(a.out, n, b)
    p = os.path.join(REPO, "source/ps1/gen/srui.h")
    with open(p, "w") as fh:
        fh.write(ui.header_c(dep))
    log.append(p)
    log += [f"FAIL {b}" for b in bad] or ["check: PASS (texels, keys, CLUTs, homes of every screen)"]
    print("\n".join(log))
    with open(os.path.join(a.out, "srconv_ui.log"), "w") as fh:
        fh.write("\n".join(log) + "\n")
    return not bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd")
    ap.add_argument("rest", nargs="*", help="course number, or the packs of vramcrc")
    ap.add_argument("--data", default=os.environ.get("SR_DATA") or os.path.join(REPO, "../SonicR_Data"))
    ap.add_argument("--out", default=os.path.join(REPO, "build/ps1data"))
    ap.add_argument("--map", action="store_true")
    ap.add_argument("--pose", type=int, default=0, help="preview: row of tests/ps1/poses/courseN.csv")
    ap.add_argument("--far", type=int, default=60, help="preview: far distance in %% of the pose's")
    ap.add_argument("--png", help="preview: output picture (game pixels: scratch directory only)")
    ap.add_argument("--twice", action="store_true", help="all, sound, ui: build twice and compare (determinism)")
    ap.add_argument("--preview-dir", dest="preview_dir", help="sound: decoded WAVs to listen to (scratch directory only)")
    a = ap.parse_args()
    a.n = int(a.rest[0]) if a.rest and a.cmd in ("course", "preview") else None
    if a.cmd == "header":
        p = os.path.join(REPO, "source/ps1/gen/srpack.h")
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w") as fh:
            fh.write(F.header_c() + "\n")
        print(p)
        p = os.path.join(REPO, "source/ps1/gen/srhud.h")
        with open(p, "w") as fh:
            fh.write(H.header_c())
        print(p)
        p = os.path.join(REPO, "source/ps1/gen/srenvmap.h")
        with open(p, "w") as fh:
            fh.write(E.header_c())
        print(p)
        return
    if a.cmd == "doc":
        print(F.doc_tables())
        return
    if a.cmd == "course":
        check_data(a.data)
        os.makedirs(a.out, exist_ok=True)
        run_courses(a, [a.n])
        return
    if a.cmd == "all":
        check_data(a.data)
        os.makedirs(a.out, exist_ok=True)
        t0 = time.time()
        for cid in IMPOSTOR_COURSES:  # the impostor page needs the oracle's camera over lap 1 (P05d)
            cam = os.path.join(a.out, f"CAM{cid}.BIN")
            if not os.path.exists(cam):
                r = subprocess.run([sys.executable, "-I", os.path.join(REPO, "tools/ps1/campath.py"), "--course",
                                    str(cid), "--out", cam])
                if r.returncode:
                    sys.exit(f"srconv all: campath.py --course {cid} failed")
        run_courses(a, sorted(C.COURSES))
        steps = [("chars", run_chars(a)), ("sound", run_sound(a)), ("ui", run_ui(a))]
        rows = hashes(a.out)
        print(f"srconv all: {len(rows)} packs and banks in {time.time() - t0:.0f} s; "
              + ", ".join(f"{n} {'ok' if ok else 'FAIL'}" for n, ok in steps), flush=True)
        sys.exit(0 if all(ok for _, ok in steps) else 1)
    if a.cmd == "chars":
        check_data(a.data)
        os.makedirs(a.out, exist_ok=True)
        sys.exit(0 if run_chars(a) else 1)
    if a.cmd == "sound":
        check_data(a.data)
        os.makedirs(a.out, exist_ok=True)
        sys.exit(0 if run_sound(a) else 1)
    if a.cmd == "ui":
        check_data(a.data)
        os.makedirs(a.out, exist_ok=True)
        sys.exit(0 if run_ui(a) else 1)
    if a.cmd == "check":
        import check
        sys.exit(check.run(a.data, a.out))
    if a.cmd == "preview":
        import preview
        rows = preview.poses(os.path.join(REPO, f"tests/ps1/poses/course{a.n}.csv"))
        r = rows[a.pose]
        fb, n = preview.render(a.out, a.n, r, a.far)
        dst = a.png or os.path.join(a.out, f"preview_{a.n}_{a.pose}.png")
        preview.png(dst, preview.W, preview.H, fb)
        print(f"{dst}: course {a.n} pose {a.pose} (tick {r['tick']}, frame {r['frame']}, {r['why']}), far {a.far} %, "
              f"{n} triangles")
        return
    if a.cmd == "vramcrc":
        for path in a.rest:
            print(f"{os.path.basename(path)} {vram_crc(open(path, 'rb').read()):08x}")
        return
    if a.cmd == "vram":
        import check
        sys.exit(check.vram(a.out, a.map))
    sys.exit(__doc__)


if __name__ == "__main__":
    main()
