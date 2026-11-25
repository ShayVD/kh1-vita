/* config.txt's keys of
 * the disc reads (host/port/cd_image.c, host/null/plat_null.c) and the event scenes' timing (host/ovr/scenetime.c)
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       cdbulk=0              2026-11-15 (docs/di-slow-stretch.md): each disc read asks the file system for one sector
 *                             at a time, a seek and a 2048-byte read each (as before); 1, the default: one seek and
 *                             one read a request (host/port/cd_image.c); 2: as 1, each such read compared with
 *                             the sector-at-a-time one (check mode).  The `disc:` line has the time and the counts
 *       scenetime=N           2026-11-15 (docs/game-time.md "Event scenes", host/ovr/scenetime.c): 1 (the default) while
 *                             an event scene runs the script VM steps at the room's own rate (2 vblanks a pass in a
 *                             30 pictures/s room) however many vblanks the step took, so its waits, moves and tweens
 *                             keep the PS2's timing against the voices; and the vblanks over the cap are given to
 *                             the script (a hitch; not a load's stall).  0: the game's drivers as they are.  scenelog=1 prints
 *                             each event's start and end and each voice clip's frame
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_game(char *line, char *v) {
    if (strcmp(line, "cdbulk") == 0) { extern int kh1_cd_bulk; kh1_cd_bulk = atoi(v); } /* cd_image.c */
    else if (strcmp(line, "cdasync") == 0) { extern int kh1_cd_async; kh1_cd_async = atoi(v); } /* 2026-11-16: plat_null.c PlatCdRead */
    else if (strcmp(line, "scenetime") == 0) kh1_scene_time = atoi(v) != 0; /* 2026-11-15 (host/ovr/scenetime.c) */
    else return 0;
    return 1;
}

/* The watchdog's lines of these keys (#342): host/vita/main.c's watchdog calls kh1_keys_game_log_window(PART)
 * every 2 s at the place each part had there, so the log keeps its order; a new line goes in its part */
void kh1_keys_game_log_window(int part) {
    switch (part) {
    case 1:
        { /* 2026-11-15 (host/ovr/scenetime.c): an event's script against the clock */
            static u32 s0[5];
            u32 s[5], i;
            for (i = 0; i < 5; i++) { s[i] = kh1_scene_stat[i] - s0[i]; s0[i] += s[i]; }
            vlog("kh1-vita: scenetime=%d: %u script passes in %u steps of events (%u.%02u a step, the most %u; %u "
                 "vblanks); over the cap: %u vblanks made up, %u left out (a load)\n", kh1_scene_time, s[1], s[0],
                 s[0] ? s[1] / s[0] : 0, s[0] ? s[1] * 100 / s[0] % 100 : 0, kh1_scene_stat[5], s[4], s[2], s[3]);
            kh1_scene_stat[5] = 0;
        }
        break;
    }
}
