"""srconv: racer packs (CHR<n>.PAK, one per character) and the shared texture pages (SHR.PAK) (P08 WP2).

A racer pack holds what the game's loaders put in its racer stores, in the form the console draws from:
  - limbs and vertices as LoadModelData reads them (source/sdl/src/model_load.c), indices relative to the racer;
  - faces in the game's slot order (triangles C B A A, quads D C B A; UV in the same order) with the texture page
    RemapCharacterTpages (track_init.c) assigns: 0 = PLAYER00 (the file's page byte 0), 1 = PLAYER01, swapped on
    Amy, Tails Doll and Super Sonic's faces after their first (the binary's strict comparisons);
  - the 32-direction lighting table (the GRD file) at 15 bits (plan D19);
  - the animation frames of LoadCharacterAnimations' files in load order, six values a limb a frame.
The weather tint (TintCharacterGouraudTables) is applied by the console at course load, as the game does.

The shared pages: PLAYER00 / PLAYER01 (BIN/GENERAL/*.RAW, 256x256 24-bit) as 8-bit pages with one 256-colour CLUT
each, at tex.SHARED_PAGES; the key green is CLUT index 0 (transparent), as in the course pages.
"""
import os
import re
import struct

import course as C
import formats as F
import tex as T

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "../../../source/sdl/src")
NCHARS = 10
SWAPPED = (3, 6, 9)      # Amy, Tails Doll, Super Sonic: the page swap ranges' first models
SWAP_END = {3: 4, 6: 7}  # ... and the model whose first face ends each range (Super Sonic's runs to the end)


def _sources():
    """-> per character (model path, GRD path, [animation paths]) from the game's own tables."""
    ml = open(os.path.join(SRC, "model_load.c")).read()
    ph = open(os.path.join(SRC, "sonicr_paths.h")).read()
    mdl = {m.group(1): (m.group(2), m.group(3))
           for m in re.finditer(r'#define (PATH_MDL_\w+)\s+PATH_OBJECTS "(\w+)"\s+SEP "([\w.]+)"', ph)}
    order = re.findall(r'(PATH_MDL_\w+),\s+/\* \d', ml)
    grd = re.findall(r'SEP "OBJECTS" SEP "(\w+)"\s+SEP "([\w.]+\.GRD)"', ml)
    anims = {}
    for m in re.finditer(r'static const char \*(\w+)\[\] = \{(.*?)\};\s*LoadCharAnims\((\d+), \1, (\d+)\);', ml, re.S):
        lst = re.findall(r'ANIM\("(\w+)","(\w+)",(\d+)\)', m.group(2))
        assert len(lst) == int(m.group(4)), m.group(1)
        anims[int(m.group(3))] = [(d, f"{p}{n}.BIN") for d, p, n in lst]
    assert len(order) == NCHARS and len(grd) == NCHARS and sorted(anims) == list(range(NCHARS))
    return [(mdl[order[c]], grd[c], anims[c]) for c in range(NCHARS)]


def find(data, d, f):
    base = os.path.join(data, "BIN/OBJECTS", d)
    for name in os.listdir(base):
        if name.upper() == f.upper():
            return os.path.join(base, name)
    raise FileNotFoundError(f"{d}/{f}")


def read_model(path):
    """LoadModelData's reading: -> (limbs [(vfirst, vcount, ffirst, fcount)], verts [(x,y,z)], faces [dict])."""
    b = open(path, "rb").read()
    p, limbs, verts, faces = 0, [], [], []
    while p + 4 <= len(b):
        nv, = struct.unpack_from("<i", b, p)
        p += 4
        if nv <= 0:
            break
        v0, f0 = len(verts), len(faces)
        for _ in range(nv):
            verts.append(struct.unpack_from("<3h", b, p))
            p += 16
        nt, = struct.unpack_from("<i", b, p)
        p += 4
        for _ in range(max(nt, 0)):
            a, bb, c = struct.unpack_from("<3H", b, p)
            uv = b[p + 6:p + 12]
            page, = struct.unpack_from("<B", b, p + 12)
            fl, = struct.unpack_from("<h", b, p + 14)
            p += 16
            faces.append({"v": (v0 + c, v0 + bb, v0 + a, v0 + a),
                          "uv": ((uv[4], uv[5]), (uv[2], uv[3]), (uv[0], uv[1]), (uv[0], uv[1])),
                          "src_page": page, "flags": (fl * 2) & 0xFF})
        nq, = struct.unpack_from("<i", b, p)
        p += 4
        for _ in range(max(nq, 0)):
            a, bb, c, d = struct.unpack_from("<4h", b, p)
            uv = b[p + 8:p + 16]
            page, = struct.unpack_from("<B", b, p + 16)
            fl, = struct.unpack_from("<h", b, p + 18)
            p += 20
            faces.append({"v": (v0 + d, v0 + c, v0 + bb, v0 + a),
                          "uv": ((uv[6], uv[7]), (uv[4], uv[5]), (uv[2], uv[3]), (uv[0], uv[1])),
                          "src_page": page, "flags": ((fl * 2) | 1) & 0xFF})
        limbs.append((v0, nv, f0, len(faces) - f0))
    return limbs, verts, faces


def read_anim(path):
    """LoadAnimationData: a 4-byte header, then 24-byte entries until the last whole one."""
    b = open(path, "rb").read()
    k = (len(b) - 4) // 24 if len(b) >= 4 else 0
    return [struct.unpack_from("<6i", b, 4 + 24 * i) for i in range(k)]


def load_all(data):
    """-> list of per-character dicts, the page swap applied with the game's global face numbering."""
    out, poly_start = [], 0
    for c, ((md, mf), (gd, gf), anims) in enumerate(_sources()):
        limbs, verts, faces = read_model(find(data, md, mf))
        grd = open(find(data, gd, gf), "rb").read()
        assert len(grd) >= len(verts) * 96, (c, len(grd))
        frames, files = [], []
        for d, f in anims:
            e = read_anim(find(data, d, f))
            files.append((len(frames), len(e)))
            frames += e
        out.append({"char": c, "limbs": limbs, "verts": verts, "faces": faces, "grd": grd[:len(verts) * 96],
                    "frames": frames, "files": files, "poly_start": poly_start, "name": md})
        poly_start += len(faces)
    starts = [ch["poly_start"] for ch in out]
    for ch in out:
        for k, f in enumerate(ch["faces"]):
            i = ch["poly_start"] + k
            page = 0 if f["src_page"] == 0 else 1
            if (starts[3] < i < starts[4]) or (starts[6] < i < starts[7]) or starts[9] < i:
                page ^= 1
            f["page"] = page
    return out


def rgb15(r, g, b):
    return (r >> 3) | (g >> 3) << 5 | (b >> 3) << 10


def pack12(e, base):
    """one animation entry as 9 bytes: six 12-bit fields from bit 0 (x, y, z less the racer's bases, three angles)"""
    vals = [e[0] - base[0], e[1] - base[1], e[2] - base[2], e[3], e[4], e[5]]
    w = 0
    for k, v in enumerate(vals):
        assert 0 <= v < 4096, (k, v)
        w |= v << (12 * k)
    return w.to_bytes(9, "little")


def unpack12(b, base):
    w = int.from_bytes(b, "little")
    v = [(w >> (12 * k)) & 4095 for k in range(6)]
    return (v[0] + base[0], v[1] + base[1], v[2] + base[2], v[3], v[4], v[5])


MENU_ANIMS = (2, 6)  # character select's poses: ANIM_STILL and WIN_POSE (screen_charsel.c)


def menu_frames(c, nframes):
    """P13 WP1: the frames character select can show for racer c: every value of its ANIM_STILL and WIN_POSE frame
    streams (anim_data.c, the game's table) up to the loop marker, as the screen reads them (frame & 0xFFF, less 1),
    plus frame 0 (the drawer's fallback for a value out of range). -> sorted frame numbers."""
    src = open(os.path.join(SRC, "anim_data.c")).read()
    fs = {m.group(1): [int(x) for x in m.group(2).split(",")]
          for m in re.finditer(r"static short (s_fs_\w+)\[\] = \{(.*?)\};", src)}
    tables = re.findall(r"\(uintptr_t\)(s_ap_\w+), 18,", src)
    assert len(tables) == NCHARS, tables
    body = re.search(r"static uintptr_t " + tables[c] + r"\[\] = \{(.*?)\};", src, re.S).group(1)
    ents = [a or None for a, _ in re.findall(r"\(uintptr_t\)(s_fs_\w+)|(\b0),", body)]
    keep = {0}
    for k in MENU_ANIMS:
        for v in fs[ents[k]] if ents[k] else []:
            if v == -1:
                break
            f = (v & 0xFFF) - 1
            if 0 <= f < nframes:
                keep.add(f)
    return sorted(keep)


def char_pack(ch, menu=None):
    """-> (pack, section sizes); menu = the frames to keep (P13: the menu pack CHM<n>.PAK, lighting row 0)."""
    n = len(ch["verts"])
    fr = ch["frames"]
    base = [min(e[k] for e in fr) for k in range(3)] if fr else [0, 0, 0]
    wide = not all(0 <= e[k] - base[k] < 4096 for e in fr for k in range(3)) or \
        not all(0 <= e[k] < 4096 for e in fr for k in range(3, 6))
    if wide:
        base = [0, 0, 0]
    limb = F.pack_many("CharLimb", [dict(vfirst=a, vcount=b, ffirst=c, fcount=d) for a, b, c, d in ch["limbs"]])
    cvtx = F.pack_many("CharVertex", [dict(x=x, y=y, z=z, reserved=0) for x, y, z in ch["verts"]])
    rows = []
    for f in ch["faces"]:
        r = {f"v{k}": f["v"][k] for k in range(4)}
        for k in range(4):
            r[f"u{k}"], r[f"t{k}"] = f["uv"][k]
        r.update(page=f["page"], flags=f["flags"], reserved=0)
        rows.append(r)
    cfac = F.pack_many("CharFace", rows)
    g = ch["grd"]
    lght = b"".join(struct.pack("<H", rgb15(g[3 * i], g[3 * i + 1], g[3 * i + 2])) for i in range(n * (1 if menu else 32)))
    anim = F.pack_many("CharAnim", [dict(first=a, count=b) for a, b in ch["files"]])
    nl = len(ch["limbs"])
    if menu is not None:  # the kept frames' entries, in frame order, and each full frame's place among them
        place = {f: k for k, f in enumerate(menu)}
        fmap = b"".join(struct.pack("<H", place.get(f, 0xFFFF)) for f in range(len(fr) // nl))
        fr = [e for f in menu for e in fr[f * nl:(f + 1) * nl]]
    fram = b"".join(struct.pack("<6i", *e) for e in fr) if wide else b"".join(pack12(e, base) for e in fr)

    def secs(used):
        info = F.pack_rec("CharInfo", chr=ch["char"], flags=(1 if wide else 0) | (2 if menu else 0), nlimbs=nl,
                          nverts=n, nfaces=len(ch["faces"]), nentries=len(fr), nanims=0 if menu else len(ch["files"]),
                          usedw=(used + 3) // 4, bx=base[0], by=base[1], bz=base[2], reserved=0)
        if menu:
            return [("INFO", info), ("LIMB", limb), ("CVTX", cvtx), ("CFAC", cfac), ("LGHT", lght), ("FRAM", fram),
                    ("FMAP", fmap)]
        return [("INFO", info), ("LIMB", limb), ("CVTX", cvtx), ("CFAC", cfac), ("LGHT", lght), ("ANIM", anim),
                ("FRAM", fram)]
    blob = F.build(F.KIND_CHAR, secs(0))
    _h, table = F.parse(blob)
    hdr_secs = F.unpack_many("SectionEntry", blob[32:32 + 12 * 7])
    used = max(e["offset"] + e["size"] for e in hdr_secs)
    blob = F.build(F.KIND_CHAR, secs(used))
    return blob, {k: len(v) for k, v in secs(used)}


def check_pack(ch, blob):
    """Read the pack back and compare it with the source bytes. -> list of problems (empty = exact)."""
    bad = []
    _h, s = F.parse(blob)
    info = F.unpack_many("CharInfo", s["INFO"])[0]
    if [tuple(r.values()) for r in F.unpack_many("CharLimb", s["LIMB"])] != [tuple(l) for l in ch["limbs"]]:
        bad.append("limbs")
    if [(r["x"], r["y"], r["z"]) for r in F.unpack_many("CharVertex", s["CVTX"])] != list(ch["verts"]):
        bad.append("vertices")
    for r, f in zip(F.unpack_many("CharFace", s["CFAC"]), ch["faces"]):
        if (tuple(r[f"v{k}"] for k in range(4)) != f["v"] or
                tuple((r[f"u{k}"], r[f"t{k}"]) for k in range(4)) != f["uv"] or
                r["page"] != f["page"] or r["flags"] != f["flags"]):
            bad.append("faces")
            break
    if info["flags"] & 1:
        got = [struct.unpack_from("<6i", s["FRAM"], 24 * k) for k in range(info["nentries"])]
    else:
        base = (info["bx"], info["by"], info["bz"])
        got = [unpack12(s["FRAM"][9 * k:9 * k + 9], base) for k in range(info["nentries"])]
    if got != [tuple(e) for e in ch["frames"]]:
        bad.append("frames")
    if any(blob[4 * info["usedw"]:]) or 4 * info["usedw"] > len(blob):
        bad.append("used")
    g, lg = ch["grd"], s["LGHT"]
    errs = []
    for i in range(len(g)):
        w, = struct.unpack_from("<H", lg, (i // 3) * 2)
        c5 = (w >> (5 * (i % 3))) & 31
        errs.append(abs(g[i] - (c5 << 3 | c5 >> 2)))
    return bad, sum(errs) / len(errs), max(errs)


def check_menu_pack(ch, full, blob, keep):
    """P13 WP1: the menu pack against the full one: everything but the lighting rows 1-31, the animation files and
    the frames not kept is the full pack's, byte for byte; FMAP names each kept frame. -> list of problems."""
    bad = []
    _h, f = F.parse(full)
    _h, m = F.parse(blob)
    fi, mi = F.unpack_many("CharInfo", f["INFO"])[0], F.unpack_many("CharInfo", m["INFO"])[0]
    for k in ("chr", "nlimbs", "nverts", "nfaces", "bx", "by", "bz"):
        if fi[k] != mi[k]:
            bad.append("info " + k)
    if mi["flags"] != fi["flags"] | 2 or mi["nanims"] or "ANIM" in m:
        bad.append("flags")
    for sid in ("LIMB", "CVTX", "CFAC"):
        if f[sid] != m[sid]:
            bad.append(sid)
    if m["LGHT"] != f["LGHT"][:2 * fi["nverts"]]:
        bad.append("LGHT")
    nl, per = fi["nlimbs"], 24 if fi["flags"] & 1 else 9
    fmap = struct.unpack(f"<{len(m['FMAP']) // 2}H", m["FMAP"])
    if len(fmap) != fi["nentries"] // nl or [i for i, v in enumerate(fmap) if v != 0xFFFF] != keep or \
            mi["nentries"] != len(keep) * nl:
        bad.append("FMAP")
    for i, fn in enumerate(keep):
        if m["FRAM"][i * nl * per:(i + 1) * nl * per] != f["FRAM"][fn * nl * per:(fn + 1) * nl * per]:
            bad.append(f"frame {fn}")
            break
    if any(blob[4 * mi["usedw"]:]):
        bad.append("used")
    return bad


# ---------------------------------------------------------------- shared pages
def shared_pack(data, lang=None):
    """The shared pages (tex.SHARED_PAGES; KIND_TEX, no key mask). -> (blob, [(name, depth, mean, p99)]).
    lang (P11 WP6): ICON00 alone, from that language's LOCALISE/<lang>/_ICON00.RAW (the race's banners, placings and
    pause box are in the language: the course load uploads ICN<n>.PAK after SHR.PAK, whose ICON00 is English)."""
    ups, stats = [], []
    for name, ((px, py), (cx, cy), depth) in T.SHARED_PAGES.items():
        if lang and name != "ICON00":
            continue
        img = T.Img.get(C.find(data, f"LOCALISE/{lang}/_ICON00.RAW") if lang else os.path.join(data, "GENERAL", f"{name}.RAW"))
        if depth == 8:
            pal, idx, mean, p99, key = T.quantise(img.px, 256)
            pal = pal + [(0, 0, 0)] * (256 - len(pal))
            ups.append((px, py, 128, 256, T.pack_texels(idx, 8)))
            stp = 0x8000 if name.startswith("MISC") else 0  # blended effects / shadows: semi-transparency per texel
            ups.append((cx, cy, 256, 1, [T.word(c, key, i) | (stp if T.word(c, key, i) else 0) for i, c in enumerate(pal)]))
            stats.append((name, depth, mean, p99))
            continue
        idx, clut, means, p99s = [0] * (256 * 256), [], [], []
        for cell in range(16):
            u0, v0 = (cell % 4) * 64, (cell // 4) * 64
            cpx = [img.px[(v0 + y) * 256 + u0 + x] for y in range(64) for x in range(64)]
            pal, cidx, mean, p99, key = T.quantise(cpx, 16)
            pal = pal + [(0, 0, 0)] * (16 - len(pal))
            for k, i in enumerate(cidx):
                idx[(v0 + k // 64) * 256 + u0 + k % 64] = i
            clut += [T.word(c, key, i) | (0x8000 if T.word(c, key, i) else 0) for i, c in enumerate(pal)]
            means.append(mean), p99s.append(p99)
        ups.append((px, py, 64, 256, T.pack_texels(idx, 4)))
        ups.append((cx, cy, 256, 1, clut))
        stats.append((name, depth, sum(means) / 16, max(p99s)))
    info = F.pack_rec("TexInfo", course=0, variant=0, nrects=len(ups), ntiles=0)
    head = 32 + 12 * 3
    pix_off = (head + len(info) + F.size("Rect") * len(ups) + 3) & ~3
    rows, pix, o = [], b"", pix_off
    for x, y, w, h, words in ups:
        assert len(words) == w * h
        rows.append({"x": x, "y": y, "w": w, "h": h, "offset": o})
        b = b"".join(v.to_bytes(2, "little") for v in words)
        pix += b
        o += len(b)
    blob = F.build(F.KIND_TEX, [("INFO", info), ("RECT", F.pack_many("Rect", rows)), ("PIXL", pix)])
    got = F.unpack_many("Rect", F.parse(blob)[1]["RECT"])
    assert blob[got[0]["offset"]:got[0]["offset"] + 8] == pix[:8], "PIXL offset"
    return blob, stats


DEFAULT5 = (0, 1, 2, 3, 4)


def convert(data, out, log, write):
    chars = load_all(data)
    tot5, fails = 0, 0
    for ch in chars:
        blob, secs = char_pack(ch)
        bad, mean, worst = check_pack(ch, blob)
        fails += bool(bad)
        write(out, f"CHR{ch['char']}.PAK", blob)
        nl = len(ch["limbs"])
        keep = menu_frames(ch["char"], len(ch["frames"]) // nl)
        mblob, _ = char_pack(ch, keep)
        mbad = check_menu_pack(ch, blob, mblob, keep)
        fails += bool(mbad)
        write(out, f"CHM{ch['char']}.PAK", mblob)
        mused = 4 * F.unpack_many("CharInfo", F.parse(mblob)[1]["INFO"])[0]["usedw"]
        log(f"== CHM{ch['char']}.PAK menu pack: {len(mblob):,} B ({mused:,} read); {len(keep)} of "
            f"{len(ch['frames']) // nl} frames, lighting row 0; {'EXACT' if not mbad else 'MISMATCH ' + ','.join(mbad)}")
        used = 4 * F.unpack_many("CharInfo", F.parse(blob)[1]["INFO"])[0]["usedw"]
        if ch["char"] in DEFAULT5:
            tot5 += used
        log(f"== CHR{ch['char']}.PAK {ch['name']}: {len(blob):,} B ({used:,} read); limbs {len(ch['limbs'])}, vertices "
            f"{len(ch['verts'])}, faces {len(ch['faces'])}, frames {len(ch['frames'])}"
            f"{' (int32)' if F.unpack_many('CharInfo', F.parse(blob)[1]['INFO'])[0]['flags'] & 1 else ''}; "
            f"lighting error mean {mean:.2f} worst {worst}; {'EXACT' if not bad else 'MISMATCH ' + ','.join(bad)}")
    log(f"   default five racers in RAM: {tot5:,} B = {tot5 / 1024:.1f} KiB of the 300 KiB budget")
    blob, stats = shared_pack(data)
    write(out, "SHR.PAK", blob)
    for name, depth, mean, p99 in stats:
        what = "8-bit page" if depth == 8 else "4-bit page, a CLUT per 64x64 cell (p99: worst cell)"
        log(f"== SHR.PAK {name}: {what}, quantisation mean {mean:.2f} p99 {p99:.2f} steps")
    log(f"   SHR.PAK {len(blob):,} B")
    for n, lang in enumerate(("FRE", "GER", "ITA", "SPA"), 1):  # P11 WP6: the race's ICON00 in the other languages
        blob, stats = shared_pack(data, lang)
        write(out, f"ICN{n}.PAK", blob)
        log(f"== ICN{n}.PAK ICON00 {lang}: quantisation mean {stats[0][2]:.2f} p99 {stats[0][3]:.2f} steps, {len(blob):,} B")
    return fails
