/*
 * The CD as a stdio device for the shared game code (P07 WP3).
 *
 * At boot (game kinds) cdFilesScan walks every directory of the disc once into a table: FNV-1a hash of the path as
 * the game spells it (upper case, '/' separators, no ";1"), LBA and size; two names with one hash stop the boot.
 * Then fopen needs no CD access, and a file the disc lacks fails as on the host (the disc mirrors the install's
 * game directories, tools/ps1/game_disc.py). Reads come from the game's fiber: each CD read is issued there and the
 * fiber waits in sr_consoleFileWait until the frame loop has run the CD callback. Small reads go through a 4-sector
 * cache; aligned whole sectors go straight to the caller's buffer. Writes are refused (saves: P14).
 */
#pragma once
#include <psyqo/coroutine.hh>
#include <psyqo/iso9660-parser.hh>

namespace sr {
psyqo::Coroutine<bool> cdFilesScan(psyqo::ISO9660Parser &iso); /* fills the table, installs the device */
}

extern volatile uint32_t g_srCd[6]; /* files, directories, reads, sectors read, cache hits, retries */
