#!/usr/bin/env python3
"""Static census of the Sonic R course files (layout of LoadTrack3, source/sdl/src/track_geometry.c).

usage: census.py table  [DATA]          the plan's table (parts, quads, vertices, decorations, pages)
       census.py detail [DATA]          histograms, colour spread, face sizes, extents, compact sizes
       census.py json   [DATA]          everything as JSON (read by texcensus.py and the report)

DATA defaults to ../SonicR_Data (the workspace shim). Prints counts only, never game bytes.
"""
import json
import math
import os
import struct
import sys

COURSES = [
    ("Resort Island", "ISLAND/ISLAND_E.BIN"),
    ("Radical City", "CITY/CITY_B.BIN"),
    ("Regal Ruin", "RUIN/RUIN_D.BIN"),
    ("Reactive Factory", "FACTORY/FACTRY_E.BIN"),
    ("Radiant Emerald", "EMERALD/EMRALD_B.BIN"),
]


class Rd:
    def __init__(self, b):
        self.b, self.o = b, 0

    def i32(self):
        v = struct.unpack_from("<i", self.b, self.o)[0]
        self.o += 4
        return v

    def i16(self):
        v = struct.unpack_from("<h", self.b, self.o)[0]
        self.o += 2
        return v

    def u8(self):
        v = self.b[self.o]
        self.o += 1
        return v

    def raw(self, n):
        v = self.b[self.o:self.o + n]
        self.o += n
        return v


def parse(path):
    """Returns the course as plain lists. Coordinates as in the file (Z not negated)."""
    r = Rd(open(path, "rb").read())
    hdr = r.i32()
    r.o += hdr * 128
    parts = []
    for _ in range(r.i32()):
        ox, oy, oz, fl = r.i32(), r.i32(), r.i32(), r.i32()
        nv = r.i32() & 0xFFFF
        verts = []
        for _ in range(nv):
            x, y, z = r.i16(), r.i16(), r.i16()
            c = struct.unpack_from("<HHH", r.b, r.o)
            r.o += 6
            verts.append((x, y, z, c[0], c[1], c[2]))
        faces = []
        for f in range(r.i32()):
            d = r.raw(12)
            # strip: face f uses vertices 2f, 2f+1, 2f+3, 2f+2
            faces.append({"page": d[0], "uv": [(d[2], d[3]), (d[8], d[9]), (d[6], d[7]), (d[4], d[5])],
                          "flags": d[10] | d[11] << 8, "vi": [2 * f, 2 * f + 1, 2 * f + 3, 2 * f + 2]})
        subs = 0
        while r.i32() != -1:
            r.o += 12
            subs += 1
        parts.append({"origin": (ox, oy, oz), "radius": fl & 0xFFFF, "verts": verts, "faces": faces,
                      "subs": subs})
    decs = []
    for _ in range(r.i32()):
        px, py, pz, fl = r.i32(), r.i32(), r.i32(), r.i32()
        piv = (r.i32(), r.i32(), r.i32())
        rot = (r.i16(), r.i16(), r.i16())
        faces = []
        for _ in range(r.i32()):
            vi = [r.i16(), r.i16(), r.i16()]
            uv = [(r.u8(), r.u8()) for _ in range(3)]
            tf = r.i32()
            faces.append({"page": tf & 0xFF, "uv": uv, "flags": (tf >> 16) & 0xFFFF, "vi": vi})
        for _ in range(r.i32()):
            vi = [r.i16(), r.i16(), r.i16(), r.i16()]
            uv = [(r.u8(), r.u8()) for _ in range(4)]
            tf = r.i32()
            faces.append({"page": tf & 0xFF, "uv": uv, "flags": (tf >> 16) & 0xFFFF, "vi": vi})
        verts = []
        for _ in range(r.i32()):
            x, y, z = r.i16(), r.i16(), r.i16()
            cr, cg, cb, _pad = r.u8(), r.u8(), r.u8(), r.u8()
            verts.append((x, y, z, cr, cg, cb))
        decs.append({"origin": (px, py, pz), "radius": fl & 0xFFFF, "pivot": piv, "rot": rot,
                     "verts": verts, "faces": faces})
    sections = []
    for s in range(7):
        n = r.i32()
        sections.append(n)
        r.o += n * (6 if s == 6 else 12)
    return {"header_records": hdr, "parts": parts, "decs": decs, "sections": sections,
            "size": len(r.b), "tail": len(r.b) - r.o}


def pct(sorted_vals, p):
    if not sorted_vals:
        return 0
    return sorted_vals[min(len(sorted_vals) - 1, int(len(sorted_vals) * p))]


def hist(vals, edges):
    out = [0] * (len(edges) + 1)
    for v in vals:
        i = 0
        while i < len(edges) and v >= edges[i]:
            i += 1
        out[i] += 1
    return out


def face_stats(objs, world):
    """Edge lengths and colour spread of every face. world(obj, vert) -> (x, y, z)."""
    edges, spreads, flat8, flat16, n = [], [], 0, 0, 0
    for o in objs:
        for f in o["faces"]:
            vs = [o["verts"][i] for i in f["vi"] if 0 <= i < len(o["verts"])]
            if len(vs) < 3:
                continue
            n += 1
            longest = 0
            for a in range(len(vs)):
                p, q = vs[a], vs[(a + 1) % len(vs)]
                longest = max(longest, math.dist(p[:3], q[:3]))
            edges.append(longest)
            sp = max(max(v[3 + k] for v in vs) - min(v[3 + k] for v in vs) for k in range(3))
            spreads.append(sp)
            flat8 += sp <= 8
            flat16 += sp <= 16
    return edges, spreads, flat8, flat16, n


def course_info(c):
    parts, decs = c["parts"], c["decs"]
    pq = [len(p["faces"]) for p in parts]
    pv = sum(len(p["verts"]) for p in parts)
    dtri = sum(1 for d in decs for f in d["faces"] if len(f["vi"]) == 3)
    dquad = sum(1 for d in decs for f in d["faces"] if len(f["vi"]) == 4)
    dv = sum(len(d["verts"]) for d in decs)
    pages = sorted({f["page"] for o in parts + decs for f in o["faces"]})
    per_page = {}
    for o in parts + decs:
        for f in o["faces"]:
            per_page[f["page"]] = per_page.get(f["page"], 0) + 1
    xs, ys, zs = [], [], []
    for p in parts:
        ox, oy, oz = p["origin"]
        for v in p["verts"]:
            xs.append(ox + v[0]); ys.append(oy + v[1]); zs.append(oz + v[2])
    for d in decs:
        ox, oy, oz = d["pivot"]
        for v in d["verts"]:
            xs.append(ox + v[0]); ys.append(oy + v[1]); zs.append(oz + v[2])
    pe, ps, pf8, pf16, pn = face_stats(parts, None)
    de, ds, df8, df16, dn = face_stats(decs, None)
    pe.sort(); de.sort()
    prad = sorted(p["radius"] for p in parts)
    drad = sorted(d["radius"] for d in decs)
    dfaces = sorted(len(d["faces"]) for d in decs)
    ds2 = sum(1 for o in parts + decs for f in o["faces"] if f["flags"] & 1)
    flagvals = {}
    for o in parts + decs:
        for f in o["faces"]:
            flagvals[f["flags"]] = flagvals.get(f["flags"], 0) + 1
    # compact sizes proposed for the PS1 pack: vertex 8 (3 x i16 + 15-bit colour), quad 12, tri 12,
    # part header 16, decoration header 32
    nfaces = sum(pq) + dtri + dquad
    compact = (pv + dv) * 8 + nfaces * 12 + len(parts) * 16 + len(decs) * 32
    return {
        "size": c["size"], "header_records": c["header_records"], "tail": c["tail"],
        "parts": len(parts), "part_quads": sum(pq), "part_quads_max": max(pq), "part_verts": pv,
        "decs": len(decs), "dec_tris": dtri, "dec_quads": dquad, "dec_verts": dv,
        "dec_faces_max": dfaces[-1] if dfaces else 0, "dec_faces_median": pct(dfaces, .5),
        "pages": pages, "faces_per_page": {str(k): per_page[k] for k in sorted(per_page)},
        "sections": c["sections"], "subs": sum(p["subs"] for p in parts),
        "quads_per_part_hist(<4,<8,<12,<16,<20,>=20)": hist(pq, [4, 8, 12, 16, 20]),
        "part_radius(p50,p95,max)": [pct(prad, .5), pct(prad, .95), prad[-1]],
        "dec_radius(p50,p95,max)": [pct(drad, .5), pct(drad, .95), drad[-1] if drad else 0],
        "extent_x": [min(xs), max(xs)], "extent_y": [min(ys), max(ys)], "extent_z": [min(zs), max(zs)],
        "origin_abs_max": max(abs(v) for p in parts for v in p["origin"]),
        "part_local_abs_max": max(abs(v[k]) for p in parts for v in p["verts"] for k in range(3)),
        "dec_local_abs_max": max((abs(v[k]) for d in decs for v in d["verts"] for k in range(3)), default=0),
        "dec_pivot_abs_max": max((abs(v) for d in decs for v in d["pivot"]), default=0),
        "part_verts_colour>255": sum(1 for p in parts for v in p["verts"] if max(v[3:6]) > 255),
        "part_edge(p50,p95,max)": [round(pct(pe, .5)), round(pct(pe, .95)), round(pe[-1])],
        "dec_edge(p50,p95,max)": [round(pct(de, .5)), round(pct(de, .95)), round(de[-1]) if de else 0],
        "part_faces_colour_spread<=8": pf8, "part_faces_colour_spread<=16": pf16, "part_faces": pn,
        "dec_faces_colour_spread<=8": df8, "dec_faces_colour_spread<=16": df16, "dec_faces": dn,
        "part_colour_max": max((v[3 + k] for p in parts for v in p["verts"] for k in range(3)), default=0),
        "dec_colour_max": max((v[3 + k] for d in decs for v in d["verts"] for k in range(3)), default=0),
        "flag_bit0_faces": ds2, "flag_values": {hex(k): v for k, v in sorted(flagvals.items())},
        "faces_total": nfaces, "compact_bytes": compact,
    }


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "table"
    here = os.path.dirname(os.path.abspath(__file__))
    data = sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, "../../../SonicR_Data")
    infos = [(name, course_info(parse(os.path.join(data, rel)))) for name, rel in COURSES]
    if cmd == "json":
        json.dump({n: i for n, i in infos}, sys.stdout, indent=1)
        print()
    elif cmd == "table":
        print("| Course | Track parts | Part quads (max per part) | Part vertices | Decorations | "
              "Decoration faces | Decoration vertices | Pages used |")
        print("|---|---:|---:|---:|---:|---:|---:|---:|")
        for n, i in infos:
            print(f"| {n} | {i['parts']} | {i['part_quads']:,} ({i['part_quads_max']}) | "
                  f"{i['part_verts']:,} | {i['decs']} | {i['dec_tris']} tris + {i['dec_quads']:,} quads | "
                  f"{i['dec_verts']:,} | {len(i['pages'])} |")
    else:
        for n, i in infos:
            print(f"== {n}")
            for k, v in i.items():
                print(f"  {k}: {v}")


if __name__ == "__main__":
    main()
