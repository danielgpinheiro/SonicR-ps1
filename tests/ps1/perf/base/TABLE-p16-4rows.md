# P16 sweep: frame cost per course, weather and time of day

Paced on DuckStation (SCPH-101); lines of 64 us, the 30 fps frame is 526. `cpu`/`gpu` are medians with the
95th in brackets; `late` counts the frames whose CPU or GPU work alone passes 526 (the game overlaps the
two), `drops` the frames with racer faces or world objects dropped for want of room, `words` the primitive
words the frame built (median (95th)). Every run also compares its trace with the oracle and reads the stack
and guard words at its end (a guard hit fails the run).

| Course | Weather | Time | logic | world | racers | objects | HUD | CPU | GPU | words | late | drops |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | clear | 0 | 140 (152) | 320 (424) | 52 (295) | 57 (71) | 39 (41) | 635 (794) | 210 (259) | 11072 (16576) | 2984/3355 | 0+0 |
| 1 | rain | 0 | 148 (159) | 271 (374) | 51 (281) | 80 (100) | 39 (41) | 575 (840) | 186 (265) | 7616 (15408) | 2201/3599 | 0+0 |
| 1 | snow | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 2 | clear | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 2 | rain | 0 | 156 (165) | 321 (422) | 52 (306) | 91 (114) | 39 (41) | 678 (929) | 211 (289) | 10400 (17840) | 3548/3599 | 0+0 |
| 2 | snow | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 3 | clear | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 3 | rain | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 3 | snow | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 4 | clear | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 4 | rain | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 4 | snow | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 5 | clear | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 5 | rain | 0 | - | - | - | - | - | - | - | - | ? | ? |
| 5 | snow | 0 | 129 (135) | 322 (401) | 49 (206) | 74 (83) | 35 (37) | 621 (803) | 143 (193) | 5840 (11184) | 2969/3599 | 0+0 |
