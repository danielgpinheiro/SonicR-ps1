#!/usr/bin/env python3
"""Reader for the host oracle's traces (docs/ps1/oracle-fields.md).

  trace.py info  F                 header: fields, row size, rows, races
  trace.py print F [-f a,b,c] [--from T] [--to T] [--every N]
  trace.py diff  A B [--tol field=N ...] [--tol-file F] [--ignore a,b] [--max N]
                                   first differing tick and field; exit 0 equal, 1 different
  trace.py summary F               per race: ticks, laps and progress of each racer
  trace.py path F [--racer N] [--every N] [--race N]
                                   one lap of a racer's line, for the oracle's autopilot
  trace.py ck F SOUND [MENU]            the console's check numbers (source/ps1/game/testmode.c) as JSON: header CRC,
                                   row size, rows, CRC-32 of the rows (running, every 8 rows), sound-log CRC (at
                                   every 256 frames), bytes and lines

A trace is "SRTRACE1", a u32 header length, the header text ("name:type,..." with
types i32 u32 i16 u16, little endian, no padding), then fixed-width rows.
"""
import struct
import sys

CODES = {"i32": "i", "u32": "I", "i16": "h", "u16": "H"}


class Trace:
    def __init__(self, path):
        with open(path, "rb") as f:
            data = f.read()
        if data[:8] != b"SRTRACE1":
            sys.exit(f"{path}: not a trace")
        (hlen,) = struct.unpack_from("<I", data, 8)
        text = data[12:12 + hlen].decode("ascii")
        self.names, fmt = [], "<"
        for item in text.split(","):
            name, typ = item.split(":")
            self.names.append(name)
            fmt += CODES[typ]
        self.struct = struct.Struct(fmt)
        self.index = {n: i for i, n in enumerate(self.names)}
        body = data[12 + hlen:]
        self.rows = len(body) // self.struct.size
        self.tail = len(body) % self.struct.size
        self.body = body

    def row(self, i):
        return self.struct.unpack_from(self.body, i * self.struct.size)


def fields_arg(t, spec):
    if not spec:
        return list(range(len(t.names)))
    out = []
    for name in spec.split(","):
        if name not in t.index:
            sys.exit(f"no field {name}")
        out.append(t.index[name])
    return out


def opt(args, name, default=None):
    if name in args:
        i = args.index(name)
        v = args[i + 1]
        del args[i:i + 2]
        return v
    return default


def cmd_info(args):
    t = Trace(args[0])
    print(f"{args[0]}: {len(t.names)} fields, row {t.struct.size} bytes, {t.rows} rows"
          + (f", {t.tail} trailing bytes" if t.tail else ""))
    print(" ".join(t.names))


def cmd_print(args):
    f = opt(args, "-f")
    lo = int(opt(args, "--from", 0))
    hi = opt(args, "--to")
    every = int(opt(args, "--every", 1))
    t = Trace(args[0])
    cols = fields_arg(t, f)
    hi = t.rows if hi is None else min(t.rows, int(hi) + 1)
    print(" ".join(t.names[c] for c in cols))
    for i in range(lo, hi, every):
        r = t.row(i)
        print(" ".join(str(r[c]) for c in cols))


def cmd_diff(args):
    tol = {}
    while "--tol" in args:
        k, v = opt(args, "--tol").split("=")
        tol[k] = int(v)
    pats = []
    tf = opt(args, "--tol-file")
    if tf:
        # "FIELD N  # reason": the twin's documented tolerances (docs/ps1/float-sites.md); FIELD may be a glob
        for line in open(tf):
            line = line.split("#", 1)[0].split()
            if line:
                pats.append((line[0], int(line[1])))
    ignore = set((opt(args, "--ignore") or "").split(",")) - {""}
    limit = int(opt(args, "--max", 10))
    a, b = Trace(args[0]), Trace(args[1])
    if a.names != b.names:
        print("different field lists")
        return 1
    import fnmatch
    for name in a.names:
        for p, n in pats:
            if fnmatch.fnmatchcase(name, p):
                tol[name] = max(tol.get(name, 0), n)
    found = 0
    for i in range(min(a.rows, b.rows)):
        ra, rb = a.row(i), b.row(i)
        if ra == rb:
            continue
        for c, name in enumerate(a.names):
            if name in ignore or abs(ra[c] - rb[c]) <= tol.get(name, 0):
                continue
            if found == 0:
                print(f"first difference: row {i} (tick {ra[0]}), field {name}: {ra[c]} != {rb[c]}")
            elif found < limit:
                print(f"  row {i} {name}: {ra[c]} != {rb[c]}")
            found += 1
        if found >= limit:
            break
    if a.rows != b.rows:
        print(f"row counts differ: {a.rows} != {b.rows}")
        found += 1
    if found == 0:
        print(f"equal: {a.rows} rows, 0 differences")
    return 1 if found else 0


def cmd_summary(args):
    t = Trace(args[0])
    ix = t.index
    races = {}
    for i in range(t.rows):
        r = t.row(i)
        races.setdefault(r[ix["race"]], [i, i])[1] = i
    for race, (first, last) in sorted(races.items()):
        a, b = t.row(first), t.row(last)
        print(f"race {race}: rows {first}-{last} ({last - first + 1} ticks), track {b[ix['track']]}, "
              f"players {b[ix['num_players']]}, humans {b[ix['num_humans']]}, demo {b[ix['demo_mode']]}, "
              f"finished {b[ix['race_finished']]}")
        for p in range(b[ix["num_players"]]):
            g = lambda n, row=b: row[ix[f"p{p}_{n}"]]
            print(f"  p{p}: char {g('charId')} laps {g('lapsCompleted')} position {g('racePosition')} "
                  f"progress {a[ix[f'p{p}_trackProgress']]} -> {g('trackProgress')} rings {g('ringCount')} "
                  f"finish {g('finishState')}")
    return 0


def cmd_path(args):
    """One lap of a racer's line as 'x z' lines (the autopilot's path)."""
    racer = int(opt(args, "--racer", 2))
    every = int(opt(args, "--every", 5))
    race = int(opt(args, "--race", 1))
    t = Trace(args[0])
    ix = t.index
    px, pz, laps = ix[f"p{racer}_posX"], ix[f"p{racer}_posZ"], ix[f"p{racer}_lapsCompleted"]
    out, n = [], 0
    for i in range(t.rows):
        r = t.row(i)
        if r[ix["race"]] != race or r[ix["intro_countdown"]] > 0:
            continue
        if r[laps] >= 1:
            break
        if n % every == 0:
            out.append(f"{r[px]} {r[pz]}")
        n += 1
    else:
        sys.exit("the racer did not complete a lap in this trace")
    print("\n".join(out))
    return 0


TRACE_STEP, TRACE_CKS, SOUND_STEP, SOUND_CKS = 8, 1100, 256, 80  # = source/ps1/game/testmode.c


def cmd_ck(args):
    import json
    import zlib
    with open(args[0], "rb") as f:
        data = f.read()
    (hlen,) = struct.unpack_from("<I", data, 8)
    t = Trace(args[0])
    size = t.struct.size
    crc, cks = 0, []
    for i in range(t.rows):
        crc = zlib.crc32(t.body[i * size:(i + 1) * size], crc)
        if (i + 1) % TRACE_STEP == 0 and len(cks) < TRACE_CKS:
            cks.append(crc)
    def line_log(path):  # = testmode.c logWrite: a running CRC, checkpoints by the lines' frame numbers
        lcrc, lck, nbytes, nlines = 0, [], 0, 0
        with open(path, "rb") as f:
            for line in f.read().splitlines(keepends=True):
                frame = int(line.split(b" ", 1)[0])
                while frame >= (len(lck) + 1) * SOUND_STEP and len(lck) < SOUND_CKS:
                    lck.append(lcrc)
                lcrc = zlib.crc32(line, lcrc)
                nbytes += len(line)
                nlines += line.endswith(b"\n")
        while len(lck) < SOUND_CKS:
            lck.append(lcrc)
        return nbytes, nlines, lcrc, lck
    nbytes, nlines, scrc, sck = line_log(args[1])
    out = {"header_crc": zlib.crc32(data[12:12 + hlen]), "row_bytes": size, "rows": t.rows, "crc": crc,
           "trace_ck": cks, "sound_bytes": nbytes, "sound_lines": nlines, "sound_crc": scrc, "sound_ck": sck}
    if len(args) > 2:  # P11: the menu log (ck TRACE SOUND [MENU])
        out["menu_bytes"], out["menu_lines"], out["menu_crc"], out["menu_ck"] = line_log(args[2])
    print(json.dumps(out))


def main(argv):
    cmds = {"info": cmd_info, "print": cmd_print, "diff": cmd_diff, "summary": cmd_summary,
            "path": cmd_path, "ck": cmd_ck}
    if len(argv) < 3 or argv[1] not in cmds:
        print(__doc__)
        return 64
    return cmds[argv[1]](argv[2:]) or 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
