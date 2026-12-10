#!/bin/bash
# P16 WP1: the frame-cost sweep. Every course x weather x time of day, a lap by its input log, paced on the timing
# emulator of record (DuckStation, SCPH-101, the windowless host of tools/ps1/ds_boot.sh): per run the section clocks
# (tools/ps1/ps1_perf.sh: logic, world, racers, objects, HUD, CPU, GPU tail, vertical blanks, primitive words, drops)
# and the run's final check line (stack, guard, arena marks), into one table.
#
#   tools/ps1/full_sweep.sh [COURSE...]          courses 1-5 (default all)
#   SR_SWEEP_TIMES="0" SR_SWEEP_WEATHERS="0 1 2" ...   narrow it (P09: a time of day changes colours only, so 0 is
#                                               the cost of all four; the full gate runs every time once)
#
# Output: build/ps1/sweep/course<N>_<W>-<T>.{csv,log}, fail.txt, TABLE.md. A course's lap log is race_course<N>; the
# weather and time of day are forced through the log's NAME@W-T (W 0 clear / 1 rain / 2 snow, T 0-3).
# The look switches are the shipping ones (SR_LOOK unset). One run at a time on the shared DuckStation: the script
# refuses while a DuckStation runs.
set -uo pipefail
cd "$(dirname "$0")/../.."
WS=$(cd ../.. && pwd); [ -d "$WS/emu" ] || WS=$(cd ../../.. && pwd)  # the repo, or the suite's shadow
OUT=${SR_SWEEP_OUT:-build/ps1/sweep${VS:+_vs}}
mkdir -p "$OUT"
# The shared DuckStation is a single host app (the GH3 port's regtests use the same
# emu/duckstation-gh3-headless/duckstation-regtest): wait for it, up to SR_SWEEP_WAIT seconds a run.
wait_ds() {
    local waited=0
    while pgrep -x DuckStation >/dev/null 2>&1 || pgrep -x duckstation-regtest >/dev/null 2>&1; do
        sleep 5
        waited=$((waited + 5))
        if [ "$waited" -ge "${SR_SWEEP_WAIT:-900}" ]; then
            echo "full_sweep.sh: the shared DuckStation stayed busy for ${SR_SWEEP_WAIT:-900}s; NOT RUN" >&2
            return 1
        fi
    done
    return 0
}
COURSES=("$@")
[ ${#COURSES[@]} -eq 0 ] && COURSES=(1 2 3 4 5)
if [ "${VS:-0}" = 1 ]; then
    TIMES=(${SR_SWEEP_TIMES:-0})
    PREFIX=vs_course
    export SR_REALTIME=${SR_REALTIME:-1}
else
    TIMES=(${SR_SWEEP_TIMES:-0 1 2 3})
    PREFIX=race_course
fi
WEATHERS=(${SR_SWEEP_WEATHERS:-0 1 2})
: >"$OUT/fail.txt"
rm -f "$OUT"/course*_*.csv "$OUT"/course*_*.log
for c in "${COURSES[@]}"; do
    for w in "${WEATHERS[@]}"; do
        for t in "${TIMES[@]}"; do
            tag="course${c}_${w}-${t}"
            logname="${PREFIX}${c}@${w}-${t}"
            if [ "${VS:-0}" = 1 ]; then
                if [ "$w" = 1 ] && [ -f "tests/ps1/inputs/vs_course${c}_rain.txt" ]; then logname="vs_course${c}_rain@1-${t}"; fi
                if [ "$w" = 2 ] && [ -f "tests/ps1/inputs/vs_course${c}_snow.txt" ]; then logname="vs_course${c}_snow@2-${t}"; fi
            fi
            wait_ds || { echo "REFUSED $tag" | tee -a "$OUT/fail.txt"; continue; }
            rm -rf build/ps1/gametest/ds
            ok=0
            for attempt in 1 2; do
                if tools/ps1/ps1_perf.sh "$logname" "$OUT/$tag.csv" >"$OUT/$tag.log" 2>&1; then
                    ok=1
                    break
                fi
                wait_ds || break
            done
            if [ $ok -eq 1 ]; then
                if [ "${SR_REALTIME:-0}" = 1 ]; then
                    echo "ok   $tag $(grep -o 'drawn fps:.*' "$OUT/$tag.log" | head -1) $(grep -o 'WP3 GATE.*' "$OUT/$tag.log" | head -1)"
                else
                    echo "ok   $tag $(grep -o 'frames late at 30 fps[^(]*' "$OUT/$tag.log" | head -1)"
                fi
            else
                echo "FAIL $tag" | tee -a "$OUT/fail.txt"
            fi
        done
    done
done
python3 - "$OUT" "${SR_REALTIME:-0}" "${COURSES[@]}" <<'EOF'
import re
import sys
from pathlib import Path

out = Path(sys.argv[1])
rt = sys.argv[2] == "1"
courses = sys.argv[3:]
W = {0: "clear", 1: "rain", 2: "snow"}
rows = []
for c in courses:
    for f in sorted(out.glob(f"course{c}_*.log")):
        m = re.fullmatch(r"course" + c + r"_(\d)-(\d)\.log", f.name)
        if not m:
            continue
        w, t = int(m.group(1)), int(m.group(2))
        text = f.read_text()
        vals = {}
        for name in ("logic", "world", "racers", "objects", "hud", "cpu", "gpu", "words"):
            mm = re.search(rf"^\s+{name}\s+median\s+(\d+)\s+95th\s+(\d+)\s+worst\s+(\d+)", text, re.M)
            if mm:
                vals[name] = tuple(int(x) for x in mm.groups())
        late = re.search(r"frames late at 30 fps.*?: (\d+) of (\d+)", text)
        drops = re.search(r"frames with racer faces dropped: (\d+), with world objects dropped: (\d+)", text)
        vbl = re.search(r"<=2 \(30fps\) \d+ \(([\d.]+)%\).*-> <=3: ([\d.]+)%", text)
        fps = re.search(r"drawn fps: mean ([\d.]+), 1s-window min (\d+), median (\d+); logic rate ([\d.]+) Hz", text)
        gate = re.search(r"WP3 GATE.*?: (PASS|FAIL)", text)
        rows.append({
            "course": c, "w": W[w], "t": t, "v": vals,
            "late": f"{late.group(1)}/{late.group(2)}" if late else "?",
            "drops": f"{drops.group(1)}+{drops.group(2)}" if drops else "?",
            "p30": vbl.group(1) if vbl else "?",
            "ple3": vbl.group(2) if vbl else "?",
            "mean": fps.group(1) if fps else "?",
            "min1s": fps.group(2) if fps else "?",
            "med1s": fps.group(3) if fps else "?",
            "hz": fps.group(4) if fps else "?",
            "gate": gate.group(1) if gate else "?",
        })
if rt:
    lines = ["# P15b 2P real-time sweep", "",
             "Real-time overlapped CPU+GPU + forced 2P frameskip (D66) on DuckStation (SCPH-101, I-cache on).",
             "WP3 gate: 1 s min >= 20 fps AND <=3 vblanks >= 99.0%.", "",
             "| Course | Weather | logic | world | racers | objects | HUD | CPU | words | 30fps% | <=3vbl% | mean fps | 1s min | logic Hz | drops | Gate |",
             "|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|"]
    for r in rows:
        def cell(n):
            v = r["v"].get(n)
            return f"{v[0]} ({v[1]})" if v else "-"
        lines.append(f"| {r['course']} | {r['w']} | {cell('logic')} | {cell('world')} | {cell('racers')} | "
                     f"{cell('objects')} | {cell('hud')} | {cell('cpu')} | {cell('words')} | {r['p30']}% | "
                     f"{r['ple3']}% | {r['mean']} | {r['min1s']} | {r['hz']} | {r['drops']} | {r['gate']} |")
else:
    lines = ["# P16 sweep: frame cost per course, weather and time of day", "",
             "Paced on DuckStation (SCPH-101); lines of 64 us, the 30 fps frame is 526. `cpu`/`gpu` are medians with the",
             "95th in brackets; `late` counts the frames whose CPU or GPU work alone passes 526 (the game overlaps the",
             "two), `drops` the frames with racer faces or world objects dropped for want of room, `words` the primitive",
             "words the frame built (median (95th)). Every run also compares its trace with the oracle and reads the stack",
             "and guard words at its end (a guard hit fails the run).", "",
             "| Course | Weather | Time | logic | world | racers | objects | HUD | CPU | GPU | words | late | drops |",
             "|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for r in rows:
        def cell(n):
            v = r["v"].get(n)
            return f"{v[0]} ({v[1]})" if v else "-"
        lines.append(f"| {r['course']} | {r['w']} | {r['t']} | {cell('logic')} | {cell('world')} | {cell('racers')} | "
                     f"{cell('objects')} | {cell('hud')} | {cell('cpu')} | {cell('gpu')} | {cell('words')} | {r['late']} | {r['drops']} |")
(out / "TABLE.md").write_text("\n".join(lines) + "\n")
print(f"full_sweep: {len(rows)} rows -> {out / 'TABLE.md'}")
EOF
