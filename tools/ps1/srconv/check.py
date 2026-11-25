"""srconv check / vram: every pack re-read and compared with the source (P04-A, work package 4).

check  - container: magic, version, size, CRC, section table (formats.parse)
       - logic data byte for byte: TERR = .TER file, TMAP = .MAP file, AIDT = LoadAI's buffer, POSN and SUBS
         rebuilt independently from the course file as LoadTrack3 stores them
       - geometry: every part / decoration / vertex / face equal to the source (positions exact, colours
         = byte >> 3, or the GPU colours srconv/txm.py bakes (INFO flags bit 1, P12 D41), flat rule, decoration
         indices and UV slots)
       - textures: every face's corner texels read back through the uploaded VRAM (TexRef -> page, CLUT)
         against the source page texel; key texels stay transparent, others never do
       - mask bits (P09 WP5): the GPU blends a texel of a semi-transparent primitive only when its CLUT word has
         bit 15 (STP). Every non-key word of the pages drawn blended (MISC00, MISC01: effects, shadows, shields;
         the HUD atlas's splash regions) has it; the course pages (opaque world faces) and the other shared pages
         have it only on opaque black (0x8000)
       - limits: course pack against the RAM plan (Factory 561 KiB - 35 KiB strips = 526 KiB, + 18 KiB for the
         decoration pieces of P05, plan D20 = 544 KiB for every course)
vram   - every rectangle of every course and variant (texture uploads, sky, framebuffers) inside 1024x512
         and without overlap; --map prints a 32x32-pixel map per course
"""
import json
import os
import struct

import course as C
import formats as F
import tex as T
import texanim as A
import txm as X

COURSE_LIMIT = (561 - 35 + 18 + 2) * 1024  # plan §6; D20 (P05) added the 18 KiB, D44 (P12c, ring doors) 2 KiB
MAX_MEAN = 1.0          # 4-bit line of texcensus.py; corner texels are compared one by one
OK_MEAN_SPRITE = 1.0    # P12 WP2: the particles' frames on course pages (texcensus's 4-bit line)
DOOR_MAX_MEAN = 2.0     # P12c: the ring doors' pictures may be 4-bit past that line (srconv.DOOR_LEVELS, D44)


def vram_from(packs):
    """Simulated VRAM (dict (x, y) -> halfword) of a list of texture/sky packs."""
    v = {}
    for blob in packs:
        h, s = F.parse(blob)
        if h["kind"] == F.KIND_TEX:
            for r in F.unpack_many("Rect", s["RECT"]):
                words = struct.unpack_from(f"<{r['w'] * r['h']}H", blob, r["offset"])
                for j in range(r["h"]):
                    for i in range(r["w"]):
                        v[(r["x"] + i, r["y"] + j)] = words[j * r["w"] + i]
        else:
            info = F.unpack_many("SkyInfo", s["INFO"])[0]
            words = struct.unpack(f"<{len(s['PIXL']) // 2}H", s["PIXL"])
            for j in range(256):
                for i in range(128):
                    v[(info["x"] + i, info["y"] + j)] = words[j * 128 + i]
            for i in range(256):
                v[(info["clut_x"] + i, info["clut_y"])] = words[128 * 256 + i]
    return v


class _Over:
    """VRAM with a few words overlaid (the console's animation copies)"""

    def __init__(self, base, over):
        self.base, self.over = base, over

    def __getitem__(self, k):
        return self.over[k] if k in self.over else self.base[k]


def sample(v, tpage, clut, u, w):
    px, py = (tpage & 15) * 64, ((tpage >> 4) & 1) * 256
    depth = 4 if not (tpage >> 7) & 3 else 8
    cx, cy = (clut & 63) * 16, clut >> 6
    if depth == 4:
        idx = (v[(px + u // 4, py + w)] >> (4 * (u % 4))) & 15
    else:
        idx = (v[(px + u // 2, py + w)] >> (8 * (u % 2))) & 255
    return v[(cx + idx, cy)]


def to15(word):
    return (word & 31, (word >> 5) & 31, (word >> 10) & 31)


def to_rgb15(rgb):
    """a source colour as the converter packs it (srconv.rgb15)"""
    return sum((max(0, min(255, c)) >> 3) << (5 * k) for k, c in enumerate(rgb))


def run(data, out):
    fails, notes = [], []
    for cid in sorted(C.COURSES):
        c = C.parse(data, cid)
        blob = open(os.path.join(out, f"CRS{cid}.PAK"), "rb").read()
        try:
            h, s = F.parse(blob)
        except ValueError as e:
            fails.append(f"CRS{cid}: {e}")
            continue
        info = F.unpack_many("CourseInfo", s["INFO"])[0]
        csec = s  # (s is reused below)
        bad = []
        tx = X.build(c, data) if info["flags"] & 2 else None  # P12 (D41): colours baked for the GPU
        # logic data, byte for byte
        if s["TERR"] != c["ter"]:
            bad.append("TERR differs from the .TER file")
        if c["map"] is not None and s["TMAP"] != c["map"]:
            bad.append("TMAP differs from the .MAP file")
        if info["nsrcdv"] != sum(len(d["verts"]) for d in c["decs"]):
            bad.append("INFO nsrcdv differs from the file's decoration vertices")
        g = C.grid_params(cid)
        if (g is None) != ("GRID" not in s):
            bad.append("grid sections present / absent")
        elif g is not None:
            gi = F.unpack_many("GridInfo", s["GRID"])[0]
            if abs(gi["x0"] - g["x0"] * 16) > 1 or abs(gi["z0"] - g["z0"] * 16) > 1 or \
                    abs(gi["x0"] + 128 * gi["sx"] - g["x1"] * 16) > 64 or abs(gi["z0"] + 128 * gi["sz"] - g["z1"] * 16) > 64:
                bad.append(f"grid rectangle {gi}")
            if list(s["GVIS"]) != g["vis"][:120]:
                bad.append("GVIS differs from g_gridColorTable")
            gt = F.unpack_many("TexRef", s["GTRF"])
            if len(gt) != 120 or any((t["u0"], t["v0"]) != ((k & 7) * 32, ((k & 63) >> 3) * 32) for k, t in enumerate(gt)):
                bad.append("GTRF cells")
        if s["AIDT"] != C.ai_memory(data, cid):
            bad.append("AIDT differs from LoadAI's buffer")
        raw = open(C.find(data, C.COURSES[cid][1]), "rb").read()
        posn, subs = rebuild_positions(raw)
        if s["POSN"] != posn:
            bad.append("POSN differs from the rebuilt position sections")
        if s["SUBS"] != subs:
            bad.append("SUBS differs from the rebuilt sub-entries")
        # geometry
        parts = F.unpack_many("Part", s["PART"])
        pv = F.unpack_many("Vertex", s["PVTX"])
        pf = F.unpack_many("StripFace", s["PFAC"])
        decs = F.unpack_many("Deco", s["DECO"])
        dv = F.unpack_many("Vertex", s["DVTX"])
        df = F.unpack_many("DecoFace", s["DFAC"])
        dcl = F.unpack_many("DecoCluster", s["DCLU"])
        fmap = {}
        tr = F.unpack_many("TexRef", s["TREF"])
        if (len(parts), len(decs)) != (len(c["parts"]), len(c["decs"])):
            bad.append("part / decoration counts")
        for pi, (p, q) in enumerate(zip(c["parts"], parts)):
            if (q["ox"], q["oy"], q["oz"]) != (p["origin"][0], p["origin"][1], -p["origin"][2]) or \
                    q["vcount"] != len(p["verts"]) or q["fcount"] != len(p["faces"]) or \
                    q["radius"] != p["flags"] & 0xFFFF:
                bad.append(f"part header {q}")
                break
            for k, vx in enumerate(p["verts"]):
                w = pv[q["vfirst"] + k]
                rgb_ok = w["rgb"] == tx["prgb"][pi][k] if tx else to15(w["rgb"]) == tuple(min(255, x) >> 3 for x in vx[3:])
                if (w["x"] - q["ox"], w["y"] - q["oy"], -(w["z"] - q["oz"])) != vx[:3] or not rgb_ok:
                    bad.append(f"part vertex {k}")
                    break
        mode2 = set(C.MODE2.get(cid, ()))
        # P12 WP3: the gradient faces (GRDF, course.GRAD_FACES): per face its three slots in order, each the slot's
        # vertex, the UV the game writes and the file's colour of that vertex
        gradf = C.GRAD_FACES.get(cid, {})
        want_g = []
        for gi in sorted(gradf):
            di = gi - len(c["parts"])
            (f,) = c["decs"][di]["faces"]
            for k, (u, v) in enumerate(gradf[gi]):
                r, g, b = c["decs"][di]["verts"][f["vi"][k]][3:]
                want_g.append({"deco": di, "vert": f["vi"][k], "u": u, "v": v, "r": r, "g": g, "b": b, "pad": 0})
        got_g = F.unpack_many("GradVert", s["GRDF"]) if "GRDF" in s else []
        if got_g != want_g:
            bad.append(f"GRDF: {len(got_g)} slots, the game's {len(want_g)} differ")
        for di, (d, q) in enumerate(zip(c["decs"], decs)):
            gi = len(c["parts"]) + di
            rot = d["rot"]
            if cid == 3 and gi in C.RUIN_PITCH:
                rot = (rot[0], ((rot[1] & 0xFFFF) - 0x200) & 0x0FFF, rot[2])
            if (q["px"], q["py"], -q["pz"], q["kx"], q["ky"], -q["kz"]) != d["origin"] + d["pivot"] or \
                    (q["rx"], q["ry"], q["rz"]) != rot or (q["vcount"] != len(d["verts"]) and not q["ccount"]) or \
                    q["ntris"] + q["nquads"] != len(d["faces"]) or \
                    q["flags"] & 0xFF != (1 if gi in mode2 else 0) | (2 if gi in C.GRAD_FACES.get(cid, {}) else 0) or \
                    (q["ccount"] and q["flags"] & 1):
                bad.append(f"decoration header {q}")
                break
            # faces as data (position, colour of each slot; quad; flags): a clustered decoration holds them
            # grouped by piece, so the comparison is order-free there, in order otherwise
            vq = dv[q["vfirst"]:q["vfirst"] + q["vcount"]]
            got = []
            for k in range(len(d["faces"])):
                g = df[q["ffirst"] + k]
                idx = [g[f"i{j}"] | ((g["hi"] >> j) & 1) << 8 for j in range(4)]
                if max(idx) >= len(vq):
                    got = None
                    break
                got.append((tuple((vq[i]["x"], vq[i]["y"], -vq[i]["z"], vq[i]["rgb"]) for i in idx),
                            bool(g["flags"] & 0x80), g["flags"] & 0x7F))
            src = None if got is None else [
                (tuple((*d["verts"][i][:3], tx["drgb"][di][i] if tx else to_rgb15(d["verts"][i][3:])) for i in f["vi"]),
                 f["quad"],
                 f["flags"] & 0x7F) for f in d["faces"]]
            if got is None or (sorted(got) != sorted(src) if q["ccount"] else got != src):
                bad.append(f"decoration faces {gi}")
                break
            # the file's face j is the pack's face fmap[di][j] (for the texture check below)
            slots = {}
            for k, key in enumerate(got):
                slots.setdefault(key, []).append(k)
            fmap[di] = [slots[key].pop(0) for key in src]
            # pieces: they tile the faces and vertices, use only their own vertices, and bound them
            nf = nv = 0
            for cl in dcl[q["cfirst"]:q["cfirst"] + q["ccount"]]:
                if cl["ffirst"] != nf or cl["vfirst"] != nv:
                    bad.append(f"decoration {gi} piece layout")
                    break
                for k in range(cl["ffirst"], cl["ffirst"] + cl["nfaces"]):
                    g = df[q["ffirst"] + k]
                    idx = [g[f"i{j}"] | ((g["hi"] >> j) & 1) << 8 for j in range(4)]
                    if not all(cl["vfirst"] <= i < cl["vfirst"] + cl["vcount"] for i in idx):
                        bad.append(f"decoration {gi} piece uses another piece's vertex")
                        break
                for v in vq[cl["vfirst"]:cl["vfirst"] + cl["vcount"]]:
                    if (v["x"] - cl["cx"]) ** 2 + (v["y"] - cl["cy"]) ** 2 + (v["z"] - cl["cz"]) ** 2 > cl["radius"] ** 2:
                        bad.append(f"decoration {gi} piece sphere")
                        break
                nf += cl["nfaces"]
                nv += cl["vcount"]
            if q["ccount"] and (nf, nv) != (len(d["faces"]), q["vcount"]):
                bad.append(f"decoration {gi} pieces do not cover it")
        # textures: corner texels through VRAM
        variants = T.variants(cid)
        worst = 0.0
        # texture animations (P12b, plan D42): a face of a piece is checked at every step, through the copies the
        # pack's TANM / TANS make, against the frame the converter kept for that step; the error against the
        # game's own frame of the step (frames dropped by the VRAM budget, D17) is reported apart
        import srconv as S  # noqa: E402 (srconv imports this module)
        anim = S.door_layout(data, c)["anim"]  # P12c: the layout with the ring doors' pictures, as convert makes it
        anim_of = {id(f): pc for pc in anim for f in pc["faces"]}
        # the game's own rule (RegisterAnimPolygons), apart from the converter's pieces: every face it animates
        # must be animated on the console (before D42 they all drew their static cell: the green flag)
        gs = A.groups(cid)
        stat = [f for p in c["parts"] for f in p["faces"]] + [f for d in c["decs"] for f in d["faces"]]
        stat = sum(1 for f in stat if id(f) not in anim_of and any(A.registered(f, g) for g in gs))
        if stat:
            bad.append(f"{stat} faces the game animates (RegisterAnimPolygons) drawn from a static cell")
        for vi in variants:
            tblob = open(os.path.join(out, f"TEX{cid}{'NS'[vi]}.PAK"), "rb").read()
            v = vram_from([tblob])
            pages = {}
            n = err = keyfail = 0
            an = aerr = akey = 0
            _h, tsec = F.parse(tblob)
            trows = F.unpack_many("TexAnim", tsec["TANM"]) if "TANM" in tsec else []
            tsteps = F.unpack_many("TexAnimStep", tsec["TANS"]) if "TANS" in tsec else []
            views = {}

            def view(desc, s):
                """VRAM as the console has it at step s of a descriptor"""
                if (desc, s) not in views:
                    ov = {}
                    for r in trows:
                        if r["desc"] != desc:
                            continue
                        st = tsteps[r["first"] + s]
                        for j in range(r["h"]):
                            for i in range(r["w"]):
                                ov[(r["dx"] + i, r["dy"] + j)] = v[(st["sx"] + i, st["sy"] + j)]
                    views[(desc, s)] = _Over(v, ov)
                return views[(desc, s)]

            def src_texel(page, x, y):
                k = (page, vi)
                if k not in pages:
                    pages[k] = T.Img.get(C.find(data, T.page_file(cid, page, vi)))
                return pages[k].px[y * 256 + x]
            faces = [(f, pf[parts[i]["ffirst"] + j]["tref"]) for i, p in enumerate(c["parts"])
                     for j, f in enumerate(p["faces"])]
            faces += [(f, df[decs[i]["ffirst"] + fmap.get(i, range(len(d["faces"])))[j]]["tref"])
                      for i, d in enumerate(c["decs"]) for j, f in enumerate(d["faces"])]
            for f, ti in faces:
                t = tr[ti]
                pc = anim_of.get(id(f))
                if pc is not None:
                    for s in range(len(pc["steps"])):
                        fx, fy, _w, _h2 = A.frame_rect(pc, pc["step_frame"][s])
                        gkx, gky = pc["steps"][s]
                        vv = view(pc["desc"], s)
                        for k, (sx, sy) in enumerate(C.corners(f)):
                            want = src_texel(pc["target"], fx + sx - pc["x"], fy + sy - pc["y"])
                            game = src_texel(pc["target"], gkx + sx - pc["gx"], gky + sy - pc["gy"])
                            got = sample(vv, t["tpage"], t["clut"], t[f"u{k}"], t[f"v{k}"])
                            n += 1
                            an += 1
                            if want == T.KEY:
                                keyfail += got != 0
                            elif got == 0:
                                keyfail += 1
                            else:
                                err += T.dist2(want, to15(got)) ** 0.5
                            if game == T.KEY or got == 0:
                                akey += (game == T.KEY) != (got == 0)
                            else:
                                aerr += T.dist2(game, to15(got)) ** 0.5
                    continue
                for k, (sx, sy) in enumerate(C.corners(f)):
                    want = src_texel(f["page"], sx, sy)
                    got = sample(v, t["tpage"], t["clut"], t[f"u{k}"], t[f"v{k}"])
                    n += 1
                    if want == T.KEY:
                        keyfail += got != 0
                    elif got == 0:
                        keyfail += 1
                    else:
                        err += T.dist2(want, to15(got)) ** 0.5
            # P12c (plan D44): the ring doors, the game's own rule (doors.py reads InitAnim* / AnimateTrackGeometry):
            # every face it registers has its DORF row, drawn closed as the pack's face, and at each step its TexRef
            # samples the extra page where the game's step UVs point
            drows = F.unpack_many("DoorFace", csec["DORF"]) if "DORF" in csec else []
            dgr = F.unpack_many("DoorGroup", csec["DOOR"]) if "DOOR" in csec else []
            dn = derr = dkey = dmiss = 0
            for gi_, g in enumerate(c["doors"]):
                rows = drows[dgr[gi_]["first"]:dgr[gi_]["first"] + dgr[gi_]["count"]] if gi_ < len(dgr) else []
                if gi_ < len(dgr) and (dgr[gi_]["item"], dgr[gi_]["state"]) != (g["group"], g["state"]):
                    bad.append(f"door group {gi_}: item / counter {dgr[gi_]}")
                for fi_, e in enumerate(g["faces"]):
                    if e["where"] == "part":
                        at, deco = parts[e["owner"]]["ffirst"] + e["index"], 0
                        t0 = pf[at]["tref"]
                    else:
                        at, deco = decs[e["owner"]]["ffirst"] + fmap.get(e["owner"], range(1 << 16))[e["index"]], 1
                        t0 = df[at]["tref"]
                    r = rows[fi_] if fi_ < len(rows) else None
                    if r is None or (r["face"], r["deco"], r["kind"], r["t0"]) != (at, deco, e["kind"], t0):
                        dmiss += 1
                        continue
                    ts = [r["t1"], r["t2"], r["t3"]]
                    for k, sf in enumerate(e["steps"]):
                        t = tr[ts[k]]
                        for j, (sx, sy) in enumerate(C.corners(sf)):
                            want = src_texel(sf["page"], sx, sy)
                            got = sample(v, t["tpage"], t["clut"], t[f"u{j}"], t[f"v{j}"])
                            dn += 1
                            if want == T.KEY or got == 0:
                                dkey += (want == T.KEY) != (got == 0)
                            else:
                                derr += T.dist2(want, to15(got)) ** 0.5
            nd = sum(len(g["faces"]) for g in c["doors"])
            notes.append(f"course {cid} {T.VARIANTS[vi]}: ring doors {len(c['doors'])} groups, {nd} faces "
                         f"(pictures {S.DOOR_LEVELS[c['door_level']][2]}), {dn} corner texels over their steps: "
                         f"mean error {derr / max(1, dn):.2f}, transparency mismatches {dkey}")
            if dmiss:
                bad.append(f"{dmiss} of {nd} ring door faces have no DORF row (drawn closed when the door opens)")
            if dkey or derr / max(1, dn) > DOOR_MAX_MEAN:
                bad.append(f"ring doors {T.VARIANTS[vi]}: mean {derr / max(1, dn):.2f}, key mismatches {dkey}")
            # P12 WP2: the particles' frames on course pages (SPRT, course.SPRITES): one row per frame in the game's order,
            # its TexRef in TREF, every texel of the frame through VRAM equal to the game's page (key = transparent)
            srows = F.unpack_many("Sprite", csec["SPRT"]) if "SPRT" in csec else []
            want_s = [f["sprite"] for f in c.get("sprite_faces", ())]
            if [(r["page"], r["u"], r["v"], r["size"]) for r in srows] != want_s:
                bad.append(f"SPRT rows {len(srows)} differ from the course's sprite frames {len(want_s)}")
            sn = serr = skey = 0
            for r in srows:
                if r["tref"] >= len(tr):
                    bad.append(f"SPRT frame {r['page']}/{r['u']},{r['v']}: TexRef {r['tref']} past TREF ({len(tr)})")
                    continue
                t = tr[r["tref"]]
                for j in range(r["size"]):
                    for i in range(r["size"]):
                        want = src_texel(r["page"], r["u"] + i, r["v"] + j)
                        got = sample(v, t["tpage"], t["clut"], t["u0"] + i, t["v0"] + j)
                        sn += 1
                        if want == T.KEY or got == 0:
                            skey += (want == T.KEY) != (got == 0)
                        else:
                            serr += T.dist2(want, to15(got)) ** 0.5
            if srows:
                notes.append(f"course {cid} {T.VARIANTS[vi]}: particle frames {len(srows)}, {sn} texels: mean error "
                             f"{serr / max(1, sn):.2f}, transparency mismatches {skey}")
                if skey or serr / max(1, sn) > OK_MEAN_SPRITE:
                    bad.append(f"particle frames {T.VARIANTS[vi]}: mean {serr / max(1, sn):.2f}, key mismatches {skey}")
            mean = err / max(1, n)
            worst = max(worst, mean)
            notes.append(f"course {cid} {T.VARIANTS[vi]}: {n} corner texels, mean error {mean:.2f}, "
                         f"transparency mismatches {keyfail}")
            if an:
                notes.append(f"course {cid} {T.VARIANTS[vi]}: texture animations {len(trows)} pieces copied, "
                             f"{an} corner texels over their steps; against the game's frames (frames kept by "
                             f"the VRAM budget, D17): mean error {aerr / an:.2f}, transparency differs {akey}")
            if akey:
                bad.append(f"textures {T.VARIANTS[vi]}: animated faces' transparency differs from the game's "
                           f"frames at {akey} corner texels")
            if keyfail or mean > MAX_MEAN:
                bad.append(f"textures {T.VARIANTS[vi]}: mean {mean:.2f}, key mismatches {keyfail}")
        # every sky pack parses
        for _tod, _w, _f, tag in T.sky_variants(cid):
            try:
                F.parse(open(os.path.join(out, f"SKY{cid}{tag}.PAK"), "rb").read())
            except ValueError as e:
                bad.append(f"SKY{cid}{tag}: {e}")
        if len(blob) > COURSE_LIMIT:
            bad.append(f"CRS{cid} {len(blob):,} B over the RAM plan's {COURSE_LIMIT:,}")
        notes.append(f"course {cid} {c['name']}: CRS{cid}.PAK {len(blob):,} B of {COURSE_LIMIT:,}; "
                     f"{info['npfac']} strip faces, {info['ndfac']} decoration faces, {info['ntref']} texrefs; "
                     + ("OK" if not bad else "FAIL"))
        fails += [f"course {cid}: {b}" for b in bad]
    for n in notes:
        print(n)
    for f in fails:
        print("FAIL", f)
    fails += mask_bits(out)
    print("check:", "FAIL" if fails else "PASS (container, logic data byte for byte, geometry, textures, mask bits, "
          "limits)")
    return 1 if fails else 0


def mask_bits(out):
    """-> failures: the STP rule of the module docstring, on SHR.PAK and every course's texture packs (rectangles of
    16 rows or fewer are CLUT uploads: the shared pages' rows, the course's blocks at (0, 240) / (0, 496), the HUD
    atlas's at (960, 48))"""
    import hud as H
    bad, counts = [], {"blended": 0, "opaque": 0}
    splash = {(r[7], r[8]) for r in H.layout() if r[0].startswith("splash")}
    blended_at = {cxy for name, (_p, cxy, _d) in T.SHARED_PAGES.items() if name.startswith("MISC")}
    packs = ["SHR.PAK"] + [f"TEX{cid}{'NS'[vi]}.PAK" for cid in sorted(C.COURSES) for vi in T.variants(cid)]
    for pk in packs:
        blob = open(os.path.join(out, pk), "rb").read()
        _h, s = F.parse(blob)
        for r in F.unpack_many("Rect", s["RECT"]):
            if r["h"] > 16:
                continue
            words = struct.unpack_from(f"<{r['w'] * r['h']}H", blob, r["offset"])
            for i, w in enumerate(words):
                x, y = r["x"] + i % r["w"], r["y"] + i // r["w"]
                blended = (r["h"] == 1 and (r["x"], y) in blended_at) or (x - x % 16, y) in splash
                counts["blended" if blended else "opaque"] += 1
                if w and blended and not w & 0x8000:
                    bad.append(f"mask bits: {pk} CLUT ({x}, {y}) {w:#06x} blended, no STP")
                elif not blended and w & 0x8000 and w != 0x8000:
                    bad.append(f"mask bits: {pk} CLUT ({x}, {y}) {w:#06x} opaque page with STP")
    print(f"mask bits: {counts['blended']:,} CLUT words of blended pages / regions, {counts['opaque']:,} of opaque "
          f"ones: " + ("OK" if not bad else f"{len(bad)} failures"))
    return bad[:20]


def rebuild_positions(raw):
    """POSN and SUBS rebuilt straight from the course file, LoadTrack3's way (no shared code with course.py)."""
    o = 4 + struct.unpack_from("<i", raw, 0)[0] * 128

    def i32():
        nonlocal o
        o += 4
        return struct.unpack_from("<i", raw, o - 4)[0]
    def skip(record):
        nonlocal o
        n = i32()           # read first: `o += k * i32()` would load o before the read advances it
        o += record * n
    subs = b""
    for _ in range(i32()):
        o += 16
        n = i32() & 0xFFFF
        o += 12 * n
        skip(12)
        while True:
            s = i32()
            if s == -1:
                break
            x, z, y = i32(), i32(), i32()
            subs += struct.pack("<iii", x, z, -y)
    for _ in range(i32()):
        o += 16 + 12 + 6
        skip(16)
        skip(20)
        skip(10)
    counts, vals = [], []
    for sec in range(7):
        n = i32()
        counts.append(n)
        for _ in range(n):
            if sec == 6:
                if o + 6 > len(raw):
                    vals += [0, 0, 0]
                    continue
                a, b, c = struct.unpack_from("<hhh", raw, o)
                o += 6
                vals += [a, -b, c]
            else:
                a, b, c = i32(), i32(), i32()
                vals += [a >> 12, b >> 12, -(c >> 12)] if sec == 2 else [a, b, -c]
    return struct.pack(f"<7I{len(vals)}i", *counts, *vals), subs


def vram(out, show):
    fails = 0
    print("| Course | Variant | 4-bit pages | 8-bit pages | Slots used / 22 | CLUT16 used / free | Check |")
    print("|---|---|---:|---:|---:|---|---|")
    for cid in sorted(C.COURSES):
        lay = json.load(open(os.path.join(out, f"layout_{cid}.json")))
        for vi, rects in enumerate(lay["rects"]):
            rs = [("framebuffer A", *T.FRAMEBUFFERS[0]), ("framebuffer B", *T.FRAMEBUFFERS[1]),
                  ("sky", T.SKY_XY[0], T.SKY_XY[1], 128, 256), ("sky CLUT", T.SKY_CLUT[0], T.SKY_CLUT[1], 256, 1),
                  ("system", *T.SYSTEM_RECT)]
            rs += [("upload", *r) for r in rects]
            shr = os.path.join(out, "SHR.PAK")  # P08: the shared sets, resident beside every course
            if os.path.exists(shr):
                blob = open(shr, "rb").read()
                rs += [("shared", r["x"], r["y"], r["w"], r["h"]) for r in F.unpack_many("Rect", F.parse(blob)[1]["RECT"])]
            bad = []
            for i, a in enumerate(rs):
                if a[1] < 0 or a[2] < 0 or a[1] + a[3] > 1024 or a[2] + a[4] > 512:
                    bad.append(f"{a} outside VRAM")
                for b in rs[i + 1:]:
                    if a[1] < b[1] + b[3] and b[1] < a[1] + a[3] and a[2] < b[2] + b[4] and b[2] < a[2] + a[4]:
                        bad.append(f"{a} overlaps {b}")
            fails += bool(bad)
            p4 = sum(1 for p in lay["pages"] if p["depth"] == 4)
            p8 = len(lay["pages"]) - p4
            tiles = 2 if lay["tiles_clut"] else 0
            lod = 1 if lay.get("lod") else 0
            imp = 1 if lay.get("imp") else 0  # the impostor page (P05d, plan D22)
            nimp = lay.get("imp_count", 0)
            used = p4 + 2 * p8 + tiles + 2 + lod + imp  # P08: the LOD page is 4-bit (one slot)
            c16 = len(lay["tiles_clut"]) + sum(1 for b in lay["blocks"] if b["depth"] == 4) + nimp
            free = T.CLUT_ROWS * 20 - 16 * (p8 + lod) - c16  # a 256-entry row keeps x 256-319: 4 small CLUTs
            print(f"| {cid} | {T.VARIANTS[vi]} | {p4} | {p8} | {used} | "
                  f"{c16} / {free} | "
                  f"{'OK' if not bad else '; '.join(bad)} |")
            if show and vi == 0:
                grid = [["." for _ in range(32)] for _ in range(16)]
                for name, x, y, w, h in rs:
                    ch = {"f": "F", "s": "S", "u": "T"}[name[0]]
                    if name == "upload" and x == 0 and w == 320:
                        ch = "c"
                    for yy in range(y // 32, (y + h + 31) // 32):
                        for xx in range(x // 32, (x + w + 31) // 32):
                            grid[yy][xx] = ch
                print("\n".join("".join(r) for r in grid))
    print("vram:", "FAIL" if fails else "no overlap, everything inside 1024x512")
    return 1 if fails else 0
