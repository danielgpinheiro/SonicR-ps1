# Sonic R on a real PlayStation: the checklist

Status: P16 WP6, updated for P15b (two-player split screen) 2026-11-30 and for WP-HW1 (item 12, the CD reads)
2026-12-09: DEV disc `~/Files/Sonic R PS1 DEV (3cc32645)/` on a tester's fat SCPH-7001. **Item 12 PASS (user,
2026-12-10)** on CD-R and PSIO (the PSIO plays no CD audio without a `.cu2` sheet: its limit, `p16-report.md`);
**items 1–11 PASS (user, 2026-12-10)**, validated on real hardware with the same disc: the whole checklist passes. Nothing here has been run on a console yet:
every item is `NOT RUN` until the user's result is recorded in [p16-report.md](p16-report.md) /
[p15b-report.md](p15b-report.md) as PASS (user) / FAIL (user, photo) / NOT RUN.
Scope: what to check, in what order, on a retail PS1 with a memory card and two controllers; nothing is claimed to pass
before it does.

## What to take

- The licensed DEV disc (`~/Files/Sonic R PS1 DEV (…)/SonicR.bin/.cue`, the `gamedbg` build: the same game plus the
  on-screen diagnostics strip, D46) and one spare CD-R. The licensed retail disc (the `game` build) for the longer
  session.
- A retail console (the 2 MiB / 1 MiB one), a memory card in slot 1, and **two controllers** (port 1 and port 2 for
  two-player VS split screen, P15b / D65–D68).
- A phone or camera: the diagnostics strip (top-left: frame, fps, prim words, stack) is the one thing a photo must
  show when something fails, together with what is on screen.

## The list

| # | What | How it looks / what to record |
|---|---|---|
| 1 | Boot | The licence screen, the SEGA logo, the game's logos, the title with the attract demo. The strip counts frames; the fps readout settles at **30** on the title and the demos (Factory demo draws both split-screen views) |
| 2 | Menus | Title → mode select → character select → course select → Grand Prix → a race. Every screen legible; the spinner keeps time; VS lobby shows the "2 controllers needed" notice only while port 2 is unplugged, and clears once pad 2 is connected |
| 3 | Each course, first lap | Resort Island, Radical City, Regal Ruin, Reactive Factory, Radiant Emerald: the whole lap, then the results and the podium. The strip's fps stays at 30 on every stretch (P16's sweep says where it does not yet) |
| 4 | The weather and the time of day | One race each in rain and snow, one at night, one at dusk (the game's own time-of-day setting): the track's tint, rain/snow, the lightning flash in rain; the water's reflection where a course has water |
| 5 | Music | The menu music and a race's music start, loop and stop at the results; the music returns after a load; no click at the start or stop |
| 6 | Effects | A speed gate's ribbon, a shield, a held item, a ring's sparkle, a racer's shadow, the fade iris into the race |
| 7 | A save and a reload | Options changed (music volume, a language), then a race finished for a record, then power off and on: the options and the record are the same; the card's browser shows the Sonic R file with its icon (`NO_CARD` / `WRITE` / `DAMAGED` messages as P14's cases if the card is removed) |
| 8 | Attract mode, 30 minutes | Leave the title alone for 30 minutes: demos (including the 2P Reactive Factory attract demo) and menu time-outs keep looping; the strip's frame count keeps rising, the stack free does not fall, nothing hangs |
| 9 | A card pulled mid-save (optional; a spare card only) | P14's cases are tested on the emulators; on a console only with a card that holds nothing else |
| 10 | Pad removed and inserted; reset during a load | The game takes the pad back (or returns to the title); a reset during a load boots cleanly |
| 11 | Two-player VS split screen (vertical & horizontal, P15b) | With two pads plugged in: enter VS lobby (notice disappears when pad 2 is present), join with both pads (Jump / Cross), race vertical split on Resort Island, Radical City, Regal Ruin, Reactive Factory, Radiant Emerald (clear + rain/snow), and switch Options › Game › Split Screen to horizontal top/bottom on Resort Island. Confirm: both views clip cleanly with no bleed across the 2 px border, both HUDs legible, **strip fps stays ≥ 20** (forced D66 frameskip keeps 30 Hz race speed), **Start on pad 1 and Start on pad 2 both pause/unpause** with the centered PAUSE overlay over both views, and finishing a 3-lap race reaches the 2P results/standings screen cleanly. Also verify VS Balloon mode and unplugging/re-plugging pad 2 on the VS lobby |
| 12 | CD reads (WP-HW1, plan D69; the user's 2026-12-09 report), **no memory card** as reported, then with one | Boot to the title three times; enter Options five times and Single Player five times (back out each time); finish Resort Island and leave the results twice. After each step read the overlay's last line **`CD S… E… G…`**: S = sectors the drive skipped and the game read again, E = CD trouble (failed or aborted reads, packs read again, music stops over 3 s), G = the largest gap between two sectors in ms (7 is one sector at double speed). Expected: no red screen and no freeze; S may be above 0 (each one healed), E should stay 0. Record the three numbers per step; a red screen now shows two orange lines of CD counters under its message: photograph them |

## If something fails

- Photograph the screen **with the strip** (the top-left numbers) and note the item number above and the disc's
  build stamp: the title's bottom-left line (`SONICR gamedbg …`).
- A freeze: the strip's last frame number, what was on screen, and whether the music kept playing. Since WP-HW1 a CD
  wait has a bound: a drive that stops answering ends on a red screen ("CD: the drive does not answer", "CD audio:
  no answer") after about 6–8 s instead of a freeze, so wait 10 s before calling it a freeze.
- A red screen: its message **and the two orange CD lines under it** (`CD r… s… k… q… b… f… a…` and
  `g… l… d… e… o… p… w… i…/…/…`, `platform/cdstat.h`: reads, sectors, skips, re-seeks, behind, failed, aborts; largest
  gap in lines, late, no DRQ, DataEnd, out of turn, packs read again, music waits, kicks/strays/orphans).
- A graphics fault: the course, the place (a photo), and whether it moves with the camera.
- A save fault: the card's browser content before and after, and the message the game showed.

## What is not expected on a console

- The PCSX-Redux-only CD strays: a console does not send them (`p16-report.md`, WP3.5). The port's own read
  (`platform/cdread.cpp`) counts any it ever sees (`g_ps1CdReadStray`) and drops it; the counter is read on the
  emulators, not shown on screen — on a console the symptom to look for would be a load's music not returning,
  not a crash.
