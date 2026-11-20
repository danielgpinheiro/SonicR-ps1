"""srconv front: the front end's two 3D scenes (P11 WP1; docs/ps1/ui-layout.md).

- FRONT.PAK + FRTEX.PAK: BIN/OPTION/OPTION3.BIN, the menu scene (InitOptionStuff, game_loop.c): the course
  previews, the mode and Time Attack items, the trophies' stands, ... that Draw3DModelD3D draws by object index.
- TITLE.PAK: BIN/TITLES/TITLES3.BIN, the title scene (InitTitleScreen): the five racers on the title.

Both files hold only decorations (no track parts), which LoadTrack3File loads as the game's objects 0.. in file
order, mode 1 (Draw3DModelD3D subtracts the pivot). Each becomes a KIND_COURSE pack with course = 0 and the
decoration sections only: DECO / DVTX / DFAC / TREF, as a course's (vertices local, game axes, the file's colours
as 15-bit; the console applies TintTrackGourauds' rule, game/sr_course.c's sr_courseTint), no clusters (a menu model
is drawn whole).

Textures. OPTION3's faces use the 14 pages InitOptionStuff loads at 0..13 (course pages and OPTION00) and the
racer pages at 14 / 15. Pages 0..13 go into an atlas as a course's do (tex.layout: 32 x 32 blocks, 4-bit where a
16-colour CLUT holds, else 8-bit), in the scene's home (ui.SCENE_HOME, row 256 from MISC00) with its CLUTs in strip
rows 240..255 (the course CLUT rows: free in the menus); FRTEX.PAK uploads it. Faces on 14 / 15 point at the shared
PLAYER00 / PLAYER01 pages (tex.SHARED_PAGES). TITLES3's faces use page 0 = TITLES00, which the title loads as a UI
page (ui.HOMES): they point at it there.
"""
import os

import course as C
import formats as F
import tex as T
import ui as U

OPTION_PAGES = ["RUIN/RUIN00.RAW", "RUIN/RUIN03.RAW", "RUIN/RUIN01.RAW", "FACTORY/FACT00.RAW", "FACTORY/FACT01.RAW",
                "FACTORY/FACT02.RAW", "ISLAND/ISLAND01.RAW", "ISLAND/ISLAND04.RAW", "ISLAND/ISLAND03.RAW",
                "ISLAND/ISLAND02.RAW", "CITY/CITY02.RAW", "CITY/CITY00.RAW", "EMERALD/CAS00.RAW",
                "BIN/OPTION/OPTION00.RAW"]
SHARED = {14: "PLAYER00", 15: "PLAYER01"}
SCENE_CLUT_YS = T.CLUT_YS[:16]       # 240..255


def parse(data, rel, cid=0):
    r = C.Rd(open(C.find(data, rel), "rb").read())
    r.o = 4 + r.i32() * 128
    if r.i32() != 0:
        raise ValueError(f"{rel}: track parts in a front-end scene")
    decs = C.read_decs(r)
    return {"id": cid, "name": rel, "parts": [], "decs": decs, "subs": [], "pos_counts": [0] * 7, "pos": [],
            "ter": b"", "map": None, "ai": b"", "no_clusters": True}


def direct_ref(f, tpage, clut):
    """TexRef for a face on a whole page in VRAM: the face's own texels"""
    tx = C.corners(f)
    out = {"tpage": tpage, "clut": clut}
    for k in range(4):
        u, v = tx[k] if k < len(tx) else tx[2]
        out[f"u{k}"], out[f"v{k}"] = u, v
    return out


def shared_ref(f):
    (px, py), (cx, cy), d = T.SHARED_PAGES[SHARED[f["page"]]]
    return direct_ref(f, T.tpage_word(px, py, d), T.clut_word(cx, cy))


def option_scene(data):
    c = parse(data, "BIN/OPTION/OPTION3.BIN")
    bad = {f["page"] for d in c["decs"] for f in d["faces"] if f["page"] > 15}
    if bad:
        raise ValueError(f"OPTION3: faces on pages {sorted(bad)}")
    # the atlas sees the faces on pages 0..13 only
    tex_c = dict(c, decs=[dict(d, faces=[f for f in d["faces"] if f["page"] < 14]) for d in c["decs"]])
    (sx, sy), n = U.SCENE_HOME
    first = T.SLOT_X.index(sx)
    tex_c.update(variants=[0], slots=[(T.SLOT_X[first + k], sy) for k in range(n)], clut_ys=SCENE_CLUT_YS,
                 scene=True, block_pixels=lambda b, vi: T.Img.get(C.find(data, OPTION_PAGES[b[0]])).rect(
                     b[1] * 32, b[2] * 32, b[3] * 32, b[4] * 32))
    lay = T.layout(data, tex_c)
    c["texref"] = lambda f: shared_ref(f) if f["page"] in SHARED else None
    return c, tex_c, lay


def title_scene(data, dep):
    c = parse(data, "BIN/TITLES/TITLES3.BIN")
    bad = {f["page"] for d in c["decs"] for f in d["faces"] if f["page"] != 0}
    if bad:
        raise ValueError(f"TITLES3: faces on pages {sorted(bad)}")
    d = dep["TITLES00"][0]
    x, y = U.home("TITLES00")
    tp, cl = U.tpage_word(x, y, d), T.clut_word(*U.clut_xy("TITLES00"))
    c["texref"] = lambda f: direct_ref(f, tp, cl)
    return c


# the results' decoration per course (ResultsScreen, screen_misc.c: s_trackDecoObjIdx, objects after the track parts)
RESULT_OBJ = {1: 596, 2: 1006, 3: 864, 4: 946, 5: 848}


def results_scene(data, cid):
    """RES<cid>.PAK (P11 WP3): the results screen's turning decoration of the course just raced, as a course-0 pack
    of that one decoration with its own atlas in the scene's home (the results pages overwrite the course's atlas;
    the menu scene is not live there), plus the trophies (ENVM). -> (scene, tex_c, layout)"""
    full = C.parse(data, cid)
    k = RESULT_OBJ[cid] - len(full["parts"])
    if not 0 <= k < len(full["decs"]):
        raise ValueError(f"course {cid}: results object {RESULT_OBJ[cid]} is not a decoration")
    d = full["decs"][k]
    c = {"id": 0, "name": f"course {cid} object {RESULT_OBJ[cid]}", "parts": [], "decs": [d], "subs": [],
         "pos_counts": [0] * 7, "pos": [], "ter": b"", "map": None, "ai": b"", "no_clusters": True}
    (sx, sy), n = U.SCENE_HOME
    first = T.SLOT_X.index(sx)
    tex_c = dict(c, variants=T.variants(cid), slots=[(T.SLOT_X[first + j], sy) for j in range(n)],
                 clut_ys=SCENE_CLUT_YS, scene=True, block_pixels=lambda b, vi: T.block_pixels(data, cid, b, vi))
    return c, tex_c, T.layout(data, tex_c)


def build(data, course_pack, tex_pack, dep):
    """course_pack / tex_pack: srconv's. -> ({file: bytes}, log lines)"""
    c, tex_c, lay = option_scene(data)
    blob, st = course_pack(c, lay)
    tb, ups, errs = tex_pack(tex_c, lay, 0, data)
    files = {"FRONT.PAK": blob, "FRTEX.PAK": tb}
    res = {}
    n4 = sum(1 for d in lay["depth"] if d == 4)
    log = [f"== FRONT.PAK (OPTION3): {len(blob):,} B; {len(c['decs'])} objects, "
           f"{sum(len(d['verts']) for d in c['decs'])} vertices, {sum(len(d['faces']) for d in c['decs'])} faces; "
           f"texrefs {st['texrefs']}",
           f"   FRTEX.PAK {len(tb):,} B: blocks {len(lay['blocks'])} (4-bit {n4}, 8-bit {len(lay['blocks']) - n4}); "
           "atlas pages " + ", ".join(f"{p['depth']}-bit@{p['xy']}" for p in lay["pages"]) +
           f"; CLUT16 used {lay['clut16_used']}"]
    for kind in ("4-bit block", "8-bit page"):
        e = [x for x in errs if x[0] == kind]
        if e:
            log.append(f"   {kind}s {len(e)}: mean error avg {sum(x[2] for x in e) / len(e):.2f}, worst mean "
                       f"{max(x[2] for x in e):.2f}, worst p99 {max(x[3] for x in e):.1f}")
    import envmap as E
    trophies = E.trophies_section()
    for cid in sorted(RESULT_OBJ):
        rc, rt, rl = results_scene(data, cid)
        res[cid] = (rc, rt, rl)
        rblob, _rst = course_pack(rc, rl, [("ENVM", trophies)])
        files[f"RES{cid}.PAK"] = rblob
        sizes = []
        for vi in T.variants(cid):
            tb, _ups, _errs = tex_pack(rt, rl, vi, data)
            files[f"RTX{cid}{'NS'[vi]}.PAK"] = tb
            sizes.append(f"RTX{cid}{'NS'[vi]}.PAK {len(tb):,} B")
        d = rc["decs"][0]
        log.append(f"== RES{cid}.PAK ({rc['name']}): {len(rblob):,} B; {len(d['verts'])} vertices, "
                   f"{len(d['faces'])} faces, trophies {len(trophies):,} B; " + ", ".join(sizes))
    t = title_scene(data, dep)
    tblob, tst = course_pack(t, {"blocks": []})
    files["TITLE.PAK"] = tblob
    log.append(f"== TITLE.PAK (TITLES3): {len(tblob):,} B; {len(t['decs'])} objects, "
               f"{sum(len(d['verts']) for d in t['decs'])} vertices, {sum(len(d['faces']) for d in t['decs'])} faces; "
               f"texrefs {tst['texrefs']}")
    return files, (c, tex_c, lay, t, res), log


def texel_check(data, files, scenes, ui_files):
    """every face's corner texels read back through the VRAM the packs upload (FRTEX.PAK, SHR.PAK's racer pages,
    UI_ENG.PAK's TITLES00) against the source page, as srconv check does for the courses -> (notes, problems)"""
    import check as K
    c, _tex_c, _lay, t, res = scenes
    notes, bad = [], []
    shr = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../build/ps1data/SHR.PAK"), "rb").read() \
        if "SHR.PAK" not in files else files["SHR.PAK"]
    title_page = [b for b in _ui_pages(ui_files["UI_ENG.PAK"]) if b[0] == "TITLES00"][0][1]
    # SHR.PAK first: its MISC00 / MISC01 lie where the scene's atlas goes (the front end uploads it over them)
    v = K.vram_from([shr, files["FRTEX.PAK"], title_page])
    for name, sc, pages in (("FRONT.PAK", c, {**{i: p for i, p in enumerate(OPTION_PAGES)},
                                              14: "GENERAL/PLAYER00.RAW", 15: "GENERAL/PLAYER01.RAW"}),
                            ("TITLE.PAK", t, {0: "LOCALISE/ENG/_TITLE00.RAW"})):
        _h, s = F.parse(files[name])
        trefs = F.unpack_many("TexRef", s["TREF"])
        faces = F.unpack_many("DecoFace", s["DFAC"])
        src = [f for d in sc["decs"] for f in d["faces"]]
        n = err = keyfail = 0
        for f, sf in zip(faces, src):
            tr = trefs[f["tref"]]
            img = T.Img.get(C.find(data, pages[sf["page"]]))
            for k, (x, y) in enumerate(C.corners(sf)):
                want = img.px[y * 256 + x]
                got = K.sample(v, tr["tpage"], tr["clut"], tr[f"u{k}"], tr[f"v{k}"])
                n += 1
                if want == T.KEY:
                    keyfail += got != 0
                elif got == 0:
                    keyfail += 1
                else:
                    err += T.dist2(want, K.to15(got)) ** 0.5
        mean = err / max(1, n)
        notes.append(f"   {name}: {n} corner texels read back, mean error {mean:.2f}, transparency mismatches {keyfail}")
        if keyfail or mean > K.MAX_MEAN:
            bad.append(f"{name}: texels mean {mean:.2f}, key mismatches {keyfail}")
    # the results' decorations, per variant through their own atlas alone
    for cid, (rc, _rt, _rl) in sorted(res.items()):
        _h, s = F.parse(files[f"RES{cid}.PAK"])
        trefs = F.unpack_many("TexRef", s["TREF"])
        faces = F.unpack_many("DecoFace", s["DFAC"])
        src = rc["decs"][0]["faces"]
        for vi in T.variants(cid):
            name = f"RTX{cid}{'NS'[vi]}.PAK"
            v = K.vram_from([files[name]])
            n = err = keyfail = 0
            for f, sf in zip(faces, src):
                tr = trefs[f["tref"]]
                img = T.Img.get(C.find(data, T.page_file(cid, sf["page"], vi)))
                for k, (x, y) in enumerate(C.corners(sf)):
                    want = img.px[y * 256 + x]
                    got = K.sample(v, tr["tpage"], tr["clut"], tr[f"u{k}"], tr[f"v{k}"])
                    n += 1
                    if want == T.KEY:
                        keyfail += got != 0
                    elif got == 0:
                        keyfail += 1
                    else:
                        err += T.dist2(want, K.to15(got)) ** 0.5
            mean = err / max(1, n)
            notes.append(f"   RES{cid}.PAK + {name}: {n} corner texels read back, mean error {mean:.2f}, "
                         f"transparency mismatches {keyfail}")
            if keyfail or mean > K.MAX_MEAN:
                bad.append(f"RES{cid}.PAK + {name}: texels mean {mean:.2f}, key mismatches {keyfail}")
    return notes, bad


def _ui_pages(blob):
    """-> [(name, KIND_TEX pack)] of a UI pack"""
    _h, s = F.parse(blob[:F.unpack_many("PackHeader", blob[:32])[0]["size"]])
    names = U.page_names()
    return [(names[e["page"]], blob[e["offset"]:e["offset"] + e["size"]]) for e in F.unpack_many("UiEntry", s["UDIR"])]


def check(files, scenes):
    """the packs parse; every face's TexRef lies in its page and in the scene's home or a shared / UI page; the
    atlas uploads stay inside the scene's home and CLUT rows. -> problems"""
    c, tex_c, lay, t, res = scenes
    bad = []
    (sx, sy), n = U.SCENE_HOME
    home = (sx, sy, 64 * n, 256)
    texs = ["FRTEX.PAK"] + [f"RTX{cid}{'NS'[vi]}.PAK" for cid in sorted(res) for vi in T.variants(cid)]
    for tname in texs:
        _h, s = F.parse(files[tname])
        for r in F.unpack_many("Rect", s["RECT"]):
            rr = (r["x"], r["y"], r["w"], r["h"])
            in_home = U.overlaps(rr, home) and sx <= r["x"] and r["x"] + r["w"] <= sx + 64 * n and r["y"] >= sy
            in_clut = r["x"] == 0 and r["y"] == SCENE_CLUT_YS[0] and r["h"] <= len(SCENE_CLUT_YS)
            if not (in_home or in_clut):
                bad.append(f"{tname}: upload {rr} outside the scene's home and CLUT rows")
    for cid in sorted(res):
        _h, s = F.parse(files[f"RES{cid}.PAK"])
        info = F.unpack_many("CourseInfo", s["INFO"])[0]
        if info["ndecs"] != 1 or info["nparts"] != 0 or "ENVM" not in s:
            bad.append(f"RES{cid}.PAK: INFO {info}, sections {list(s)}")
    for name, sc in (("FRONT.PAK", c), ("TITLE.PAK", t)):
        _h, s = F.parse(files[name])
        info = F.unpack_many("CourseInfo", s["INFO"])[0]
        if info["course"] != 0 or info["nparts"] != 0 or info["ndecs"] != len(sc["decs"]):
            bad.append(f"{name}: INFO {info}")
        trefs = F.unpack_many("TexRef", s["TREF"])
        faces = F.unpack_many("DecoFace", s["DFAC"])
        src = [f for d in sc["decs"] for f in d["faces"]]
        if len(faces) != len(src):
            bad.append(f"{name}: {len(faces)} faces of {len(src)}")
            continue
        for f, sf in zip(faces, src):
            tr = trefs[f["tref"]]
            want = T.tpage_word(*T.SHARED_PAGES[SHARED[sf["page"]]][0], 8) if sf["page"] in SHARED else None
            if want is not None and tr["tpage"] != want:
                bad.append(f"{name}: a racer-page face not on its shared page")
                break
            if name == "FRONT.PAK" and sf["page"] < 14:
                x = (tr["tpage"] & 15) * 64
                y = ((tr["tpage"] >> 4) & 1) * 256
                if not (sx <= x < sx + 64 * n and y == sy):
                    bad.append(f"{name}: an atlas face's page at ({x}, {y}) outside the scene's home")
                    break
    return bad
