/*
 * gametest (P07 WP4): the oracle's autopilot (oracle/bot.c) is not on the console. It records new input logs on the
 * host (tools/ps1/record_race.sh); the console only replays logs, which never turn it on. A run file that does stops.
 */
#include "game/sr_console.h"

unsigned short oracle_bot_pad(void)
{
    sr_consoleStop("oracle autopilot: host only (tools/ps1/record_race.sh)");
}
