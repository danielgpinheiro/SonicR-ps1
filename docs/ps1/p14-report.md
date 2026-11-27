# P14 memory card

Status: WP0 complete. WP1 blocked at the mid-sector card-removal check. Game saves and the DEV disc are pending.

The capacity census and the 128-vblank one-block write on both emulators are in [save-format.md](save-format.md).

## Card removal

On stock PCSX-Redux with 2 MiB, the test ejected slot 1 at the eighth invocation of the SDK's sector write step. The emulator acknowledged the initial bytes, then stopped acknowledging when the card was removed. The same test disc finished a normal write in 128 vertical blanks with the card inserted. At vertical blank 1,700 in the removal run, the scene had reached frame 629 and the game fiber had yielded for file I/O 616,990 times. The write callback had never fired. The freshly formatted card image still compared equal to its original bytes.

Run `tools/ps1/card_pull_test.sh` to repeat the test. It fails when the callback never fires, when the emulator misses the ejection, when the interrupted write reports success, or when the card image changes. The probe uses a disposable card and a test-only file on the gametest disc.

At nugget revision `56e2e254`, the public filesystem's blocking and callback variants both issue asynchronous sector transfers. After the first acknowledge, these advance only on the controller interrupt. The raw blocking sector API has a watchdog in `MemoryCard::irqTransferBlocking`. The asynchronous path has no equivalent and no public cancel method. The filesystem releases SIO0 in its completion path. Returning early from the game's wait would leave the controller bus held and a live callback pointing into an expired stack frame.

Keeping the public async path as specified requires a watchdog in the SDK. A port-local alternative would keep the filesystem and schedule individual watchdog-protected blocking sectors between game frames, with a new measurement of frame latency. The P14 brief explicitly calls for a decision when the SDK path needs changing.

## Independent checks

The host oracle's optional `ghostslots=1` run wrote GHOST/G00.GHO. With KEEP_SAVES=1, a second launch against the same private game folder entered Resort Island with two racers and one human. With the key omitted, ta_ghost's trace, sound log, menu log and save block matched the P13 references byte for byte.

With slot 1 empty, PCSX-Redux found the formatted card in slot 2. The timing write returned OK in 128 vertical blanks. Its 32-byte palette and 128-byte icon bitmap matched the compiled Sonic R artwork byte for byte. A BIOS manager screenshot and the complete gameplay round trip remain pending.
