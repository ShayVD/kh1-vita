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
 *       trictx=0              2026-12-03 (docs/command-triangle.md): the command menu as the game had it (the 4th
 *                             entry the context actions, the summons in the magic list); 1, the default: as the HD
 *                             remaster, the context actions on the triangle (shown above the menu) and the 4th entry
 *                             the summons, a dash when none is learnt
 *       eemath=0              2026-12-02 (docs/black-after-scenes.md "Wonderland, 0.0.245"): the game's acosf / asinf
 *                             out of [-1, 1] give the libm's NaN (as before); 1, the default: +FLT_MAX, the EE's 0 / 0
 *                             in the SDK's fdlibm (host/port/sdk_host.c; the watchdog's eemath line counts them); and
 *                             acosf(0) and acosf(-1) are the EE's chopped constants, not the libm's, one step up (#565)
 *       nanwatch=N            2026-11-30 (docs/black-after-scenes.md "Wonderland, 0.0.237"): every game frame the
 *                             player's actor (its first 0x180 words) and the camera's eye and target are looked at.
 *                             The first frame the player's place is a NaN prints which words became NaNs and what
 *                             they held the last good frame (8 such lines a run).  2 (the default): those words,
 *                             the eye and the target are then put back to their last good values, so Sora does not
 *                             fall out of the room and the picture does not go black; 1: only the line; 0: off
 *       saveslot=N            2026-12-23 (#487, docs/autopilot-routes.md "The save slot key"; for test routes only): the load
 *                             screen's list opens on save slot N (1-99), not on the newest save, so a pad script loads
 *                             the save it means on any card.  A slot that is empty or cannot be read: the log says so
 *                             and no save can be loaded.  0, the default: the game's own choice
 *       wmev=NAME[,OFF,VAL]   2026-12-29 (#563, docs/autopilot-routes.md "A Gummi ship talk scene"; for test routes
 *                             only): every Gummi flight starts with the world map's event NAME (worldmap/ev/NAME.ev);
 *                             before the first one of the run save block 2's byte OFF is set to VAL in memory, so that
 *                             the scene plays on a save that has seen it (a later flight finds the byte as the scene left
 *                             it).  A save made in such a run would hold that byte: do not save.  tz_start,0x2f3,0: the
 *                             talk before the first landing in Deep Jungle
 *       killat=F[,STEP[,END]] 2026-12-26 (#527, docs/DEBUG.md "Reaching a boss's explosion"): a diagnostic, off by default,
 *                             that changes the game: from frame F, every STEP frames (60) until frame END (0: no end)
 *                             the next live enemy in turn gets HP 0 and the game's own death event, so a test route
 *                             reaches a boss's death without the fight.  Never the player, a friend or a friendly
 *                             character.  The log says that it is on and names each enemy (`killat` lines)
 *       discany=1             2026-12-11 (docs/disc-support.md): load a disc whose SLPS_251.98 this build does not know
 *                             (another patch's code) when its layout matches; 0, the default: the "not supported" screen
 *       western=0|1           the font path for such a disc (or to override a known one); -1, the default: the disc's row
 *       ardalign=0            2026-12-11 (docs/ard-align.md): a room's area set (.ard) block that a fan patch left
 *                             unaligned is parsed where it lies (a data abort, as 0.3.0 at the Coliseum's third barrel
 *                             trial); 1, the default: from an aligned copy (host/port/ovl.c PlatArdAlign)
 *
 * Not part of the PS2 build. */
#include "keys.h"

extern int kh1_nan_watch; /* below: nanwatch= */
extern int kh1_ardalign; /* ardalign= (host/port/ovl.c) */
static u32 ka_first, ka_step, ka_end; /* below: killat= */

int kh1_keys_game(char *line, char *v) {
    if (strcmp(line, "cdbulk") == 0) { extern int kh1_cd_bulk; kh1_cd_bulk = atoi(v); } /* cd_image.c */
    else if (strcmp(line, "cdasync") == 0) { extern int kh1_cd_async; kh1_cd_async = atoi(v); } /* 2026-11-16: plat_null.c PlatCdRead */
    else if (strcmp(line, "nanwatch") == 0) kh1_nan_watch = atoi(v); /* 2026-11-30 */
    else if (strcmp(line, "eemath") == 0) { extern int kh1_ee_math; kh1_ee_math = atoi(v); } /* 2026-12-02 (sdk_host.c) */
    else if (strcmp(line, "ardalign") == 0) kh1_ardalign = atoi(v); /* 2026-12-11 (host/port/ovl.c) */
    else if (strcmp(line, "saveslot") == 0) { extern int kh1_room_saveslot; kh1_room_saveslot = atoi(v); } /* 2026-12-23 (room.c) */
    else if (strcmp(line, "wmev") == 0) { extern char kh1_room_wmev[32]; snprintf(kh1_room_wmev, sizeof kh1_room_wmev, "%s", v); } /* 2026-12-29 (room.c) */
    else if (strcmp(line, "killat") == 0) { /* 2026-12-26 (#527), diagnostic: F[,STEP[,END]] */
        char *c = 0;
        ka_first = strtoul(v, &c, 0);
        ka_step = c && *c == ',' ? strtoul(c + 1, &c, 0) : 0;
        ka_end = c && *c == ',' ? strtoul(c + 1, &c, 0) : 0;
        if (!ka_step) ka_step = 60;
    }
    else if (strcmp(line, "discany") == 0) { extern int kh1_disc_any; kh1_disc_any = atoi(v); } /* 2026-12-11 (lang.c) */
    else if (strcmp(line, "western") == 0) { extern int kh1_disc_western; kh1_disc_western = atoi(v); } /* lang.c */
    else if (strcmp(line, "trictx") == 0) { extern int kh1_trictx; kh1_trictx = atoi(v); } /* 2026-12-03 (cmdmenu) */
    else if (strcmp(line, "scenetime") == 0) kh1_scene_time = atoi(v) != 0; /* 2026-11-15 (host/ovr/scenetime.c) */
    else if (strcmp(line, "hudnat") == 0) { extern int kh1_hud_nat; kh1_hud_nat = atoi(v) != 0; } /* 2026-12-14 (hudfan.c) */
    else if (strcmp(line, "swapicons") == 0) { extern int kh1_hud_swap_icons; kh1_hud_swap_icons = atoi(v) != 0; } /* 2026-12-13 (hudicons.c) */
    else if (strcmp(line, "texttime") == 0) { extern int kh1_text_time; kh1_text_time = atoi(v) != 0; } /* 2026-12-13 (scenetime.c) */
    else if (strcmp(line, "voicehold") == 0) { extern int kh1_voice_hold; kh1_voice_hold = atoi(v) != 0; } /* 2026-12-12 (scenetime.c) */
    else return 0;
    return 1;
}

/* The watchdog's lines of these keys (#342): host/vita/main.c's watchdog calls kh1_keys_game_log_window(PART)
 * every 2 s at the place each part had there, so the log keeps its order; a new line goes in its part */
/* 0.0.231 (Wonderland's black field, docs/black-after-scenes.md): the player's place and the view a window, as the host's
 * KH1_HOST_POSLOG: a NaN or a view looking away shows here (whole units; "nan" for a NaN, "-" with no player) */
extern u8 *D_002E26A0[];
extern f32 D_002E2780[4], D_002E2790[4], D_002E27A0, D_002E27A4;
extern s32 D_0037A378;
static const char *vw_num(char *b, f32 f) {
    u32 w;
    memcpy(&w, &f, 4);
    if ((w & 0x7F800000u) == 0x7F800000u) return (w & 0x7FFFFFu) ? "nan" : "inf";
    snprintf(b, 16, "%d", (int)f);
    return b;
}
static void view_line(void) {
    char b[11][16];
    const f32 *q = D_002E26A0[0] ? (const f32 *)(D_002E26A0[0] + 0x10) : 0;
    u32 k, nan = 0;
    if (q) {
        const u32 *w = (const u32 *)D_002E26A0[0];
        for (k = 0; k < 0x180; k++)
            if ((w[k] & 0x7F800000u) == 0x7F800000u && (w[k] & 0x7FFFFFu)) nan++;
    }
    vlog("kh1-vita: view: player %s %s %s (%u NaN words); eye %s %s %s, target %s %s %s, fov x100 %s, roll x1000 %s; "
         "event bits %x\n", q ? vw_num(b[0], q[0]) : "-", q ? vw_num(b[1], q[1]) : "-", q ? vw_num(b[2], q[2]) : "-", nan,
         vw_num(b[3], D_002E2780[0]), vw_num(b[4], D_002E2780[1]), vw_num(b[5], D_002E2780[2]),
         vw_num(b[6], D_002E2790[0]), vw_num(b[7], D_002E2790[1]), vw_num(b[8], D_002E2790[2]),
         vw_num(b[9], D_002E27A0 * 100.0f), vw_num(b[10], D_002E27A4 * 1000.0f), (unsigned)D_0037A378);
}
/* 2026-11-30 (nanwatch=): the PS2's FPU has no NaN (x / 0 is the largest float, 0 x that is 0), so a NaN in the
 * game's state is an operation the port does not do as the EE did (docs/black-after-scenes.md: the jump's root).
 * Wonderland 0.0.237: the player's place became NaN ~120 frames after the event aw05_r011 ended (room 4:4), the
 * camera followed it, Sora fell and the picture went black.  Called from main.c's vblank_tick on the game thread */
int kh1_nan_watch = 2;
static u32 nw_ok[0x180], nw_okf, nw_have, nw_lines, nw_fixed, nw_frames;
static const u8 *nw_actor;
static f32 nw_eye[4], nw_tgt[4];
static int nw_isnan(u32 w) { return (w & 0x7F800000u) == 0x7F800000u && (w & 0x7FFFFFu); }
static int nw_vnan(const f32 *v) {
    u32 w[3];
    memcpy(w, v, 12);
    return nw_isnan(w[0]) || nw_isnan(w[1]) || nw_isnan(w[2]);
}
/* 2026-12-03 (docs/black-after-scenes.md "Wonderland, 0.0.247"): the field camera's state (camctl.c / fieldcam.c,
 * D_00362400-D_0036273F and D_00575810-D_00575A0F) kept on a good frame.  0.0.247's NaN sat in the camera's yaw
 * (D_00362684), which the player's move reads: with only the player and the eye put back, the yaw made them NaN again
 * every other frame and the picture stayed black.  nanwatch=2 puts the camera's NaN words back as well */
extern u8 D_00362400[], D_00575810[];
static u32 nw_cam0[0x340 / 4], nw_cam1[0x200 / 4], nw_camok, nw_camfixed;
static void nw_cam_keep(void) {
    u32 i, w;
    for (i = 0; i < 0x340 / 4; i++) {
        memcpy(&w, D_00362400 + i * 4, 4);
        if (!nw_isnan(w)) nw_cam0[i] = w;
    }
    for (i = 0; i < 0x200 / 4; i++) {
        memcpy(&w, D_00575810 + i * 4, 4);
        if (!nw_isnan(w)) nw_cam1[i] = w;
    }
    nw_camok = 1;
}
static void nw_cam_fix(void) {
    u32 i, w;
    if (!nw_camok) return;
    for (i = 0; i < 0x340 / 4; i++) {
        memcpy(&w, D_00362400 + i * 4, 4);
        if (nw_isnan(w)) { memcpy(D_00362400 + i * 4, &nw_cam0[i], 4); nw_camfixed++; }
    }
    for (i = 0; i < 0x200 / 4; i++) {
        memcpy(&w, D_00575810 + i * 4, 4);
        if (nw_isnan(w)) { memcpy(D_00575810 + i * 4, &nw_cam1[i], 4); nw_camfixed++; }
    }
}
/* 2026-12-07 (docs/black-after-scenes.md "Deep Jungle, 0.0.259"): 0.0.259's NaN in tz00 came back every game frame
 * with the player and the camera put back, so its source sat in another state.  Every live actor of the table
 * (D_002C64A0, 96 records of 0x4B0 bytes, live when bits 32-33 of +0x370 are 1, as func_001230a0 walks it) is kept
 * on a frame its place (+0x10) is finite; one whose place is a NaN is logged (the first 8, with the words gone NaN)
 * and, with nanwatch=2, gets its NaN words back.  The player is one of them, so the player's own lines stay as
 * before */
#define NW_ACTORS 96
#define NW_AW (0x4B0 / 4)
extern u8 D_002C64A0[];
static u32 nw_act[NW_ACTORS][NW_AW];
static u8 nw_act_have[NW_ACTORS];
static u32 nw_act_lines, nw_act_frames, nw_act_fixed, nw_act_first = ~0u;
static void nw_actors(u32 frame) {
    u32 i, k, *a;
    u64 fl;
    for (i = 0; i < NW_ACTORS; i++) {
        a = (u32 *)(D_002C64A0 + i * 0x4B0);
        memcpy(&fl, (u8 *)a + 0x370, 8);
        if ((fl & 0x300000000ull) != 0x100000000ull) { nw_act_have[i] = 0; continue; }
        if ((u8 *)a == D_002E26A0[0]) continue; /* the player: kh1_keys_game_frame's own lines and put-back */
        if (!nw_isnan(a[4]) && !nw_isnan(a[5]) && !nw_isnan(a[6])) {
            memcpy(nw_act[i], a, sizeof nw_act[i]);
            nw_act_have[i] = 1;
            continue;
        }
        nw_act_frames++;
        if (nw_act_first == ~0u) nw_act_first = i;
        if (nw_act_lines < 8) {
            char b[900];
            int len = snprintf(b, sizeof b, "kh1-vita: nanwatch: frame %u actor %u (%08x%s, +0x0 %08x) has a NaN place;"
                               " words gone NaN:", (unsigned)frame, (unsigned)i, (unsigned)(uintptr_t)a, "",
                               (unsigned)a[0]);
            u32 m = 0;
            for (k = 0; k < NW_AW; k++)
                if (nw_isnan(a[k]) && (!nw_act_have[i] || !nw_isnan(nw_act[i][k]))) {
                    if (m < 40 && len < (int)sizeof b - 16) len += snprintf(b + len, sizeof b - len, " %x", (unsigned)k * 4);
                    m++;
                }
            vlog("%s (%u)%s\n", b, (unsigned)m, nw_act_have[i] ? "" : "; no good frame kept");
            nw_act_lines++;
        }
        if (kh1_nan_watch < 2 || !nw_act_have[i]) continue;
        for (k = 0; k < NW_AW; k++)
            if (nw_isnan(a[k]) && !nw_isnan(nw_act[i][k])) a[k] = nw_act[i][k];
        nw_act_fixed++;
    }
}
/* 2026-12-26 (killat=, #527): a hit that takes an enemy's last HP ends in func_00157a30(actor, 2, 0), the death reaction
 * (hitreact.nostrict.c func_001550a0; its state change and event 35 follow from there).  This does the same with no hit:
 * HP 0, then that call.  An enemy is a live actor of side 2 (bits 37-38 of +0x370, what func_00123298 counts; the party
 * is side 1) whose kind (+0x130's +0x4c) is not below 10, the game's own test for a party member, and that can be hit
 * (bit 9 of its flags clear).  An enemy already at HP 0 is asked again only after 300 frames: a boss's core takes more
 * than one (the World of Chaos's needed four) */
#define KA_AGAIN 300
void func_00157a30(void *, s32, s32);
static void ka_frame(u32 frame) {
    static u32 turn, lines, last[NW_ACTORS];
    static int said;
    u32 t;
    if (!said) {
        said = 1;
        vlog("kh1-vita: killat=%u,%u,%u is ON (a diagnostic that changes the game): from frame %u every %u frames a live "
             "enemy gets the game's death event\n", (unsigned)ka_first, (unsigned)ka_step, (unsigned)ka_end,
             (unsigned)ka_first, (unsigned)ka_step);
    }
    if (frame < ka_first || (ka_end && frame >= ka_end) || (frame - ka_first) % ka_step) return;
    if (!D_002E26A0[0]) return; /* no player: no field */
    for (t = 0; t < NW_ACTORS; t++) {
        const u32 i = (turn + t) % NW_ACTORS;
        u8 *a = D_002C64A0 + i * 0x4B0, *st, *info;
        u64 fl;
        s32 hp, kind;
        memcpy(&fl, a + 0x370, 8);
        if ((fl & 0x300000000ull) != 0x100000000ull || (fl >> 37 & 3) != 2) continue;
        if (a == D_002E26A0[0] || a == D_002E26A0[1] || a == D_002E26A0[2]) continue;
        st = *(u8 **)(a + 0x6c);
        info = *(u8 **)(a + 0x130);
        if (!st || !info || (*(u32 *)a & 0x200)) continue;
        kind = *(u16 *)(info + 0x4c);
        if (kind < 10) continue;
        hp = *(s32 *)(st + 0x3c);
        if (hp <= 0 && last[i] && frame - last[i] < KA_AGAIN) continue;
        last[i] = frame;
        turn = i + 1;
        *(s32 *)(st + 0x3c) = 0;
        func_00157a30(a, 2, 0);
        if (lines++ < 100)
            vlog("kh1-vita: killat: frame %u: the death event to actor %u (kind %d, HP %d of %d)\n", (unsigned)frame,
                 (unsigned)i, (int)kind, (int)hp, (int)*(s32 *)(st + 0x40));
        return;
    }
}
void kh1_keys_game_frame(u32 frame) {
    u32 *w, k;
    if (ka_first) ka_frame(frame);
    if (!kh1_nan_watch) return;
    nw_actors(frame);
    w = (u32 *)D_002E26A0[0];
    if (!w) return;
    if ((const u8 *)w != nw_actor) { nw_actor = (const u8 *)w; nw_have = 0; }
    if (!nw_isnan(w[4]) && !nw_isnan(w[5]) && !nw_isnan(w[6])) {
        memcpy(nw_ok, w, sizeof nw_ok);
        nw_okf = frame;
        nw_have = 1;
        nw_cam_keep();
        if (!nw_vnan(D_002E2780) && !nw_vnan(D_002E2790)) {
            memcpy(nw_eye, D_002E2780, sizeof nw_eye);
            memcpy(nw_tgt, D_002E2790, sizeof nw_tgt);
        }
        return;
    }
    nw_frames++;
    if (!nw_have) return;
    if (nw_lines < 8) {
        char b[640];
        int len = snprintf(b, sizeof b, "kh1-vita: nanwatch: frame %u the player's place is a NaN (last good frame %u, "
                           "actor %08x, event bits %x, eye %s); words gone NaN (word: last good):", (unsigned)frame,
                           (unsigned)nw_okf, (unsigned)(uintptr_t)w, (unsigned)D_0037A378,
                           nw_vnan(D_002E2780) ? "NaN" : "finite");
        u32 n = 0;
        for (k = 0; k < 0x180 && len < (int)sizeof b - 32; k++)
            if (nw_isnan(w[k]) && !nw_isnan(nw_ok[k])) {
                f32 f;
                memcpy(&f, &nw_ok[k], 4);
                len += snprintf(b + len, sizeof b - len, " %x:%d", (unsigned)(k * 4), (int)f);
                n++;
            }
        vlog("%s (%u)%s\n", b, (unsigned)n, kh1_nan_watch >= 2 ? "; put back" : "");
        if (!nw_lines) { /* 2026-12-02 (docs/black-after-scenes.md "Wonderland, 0.0.245"): the field camera's state on the
                          * first NaN frame (camctl.c / fieldcam.c's D_00362400-D_0036273F and D_00575810-D_00575A0F, by
                          * their PS2 addresses): the words that are NaNs, the first 40 */
            extern u8 D_00362400[], D_00575810[];
            static const struct { const u8 *p; u32 ps2, n; } r[2] = { { D_00362400, 0x00362400u, 0x340 },
                                                                     { D_00575810, 0x00575810u, 0x200 } };
            u32 i, j, m = 0;
            len = snprintf(b, sizeof b, "kh1-vita: nanwatch: the camera's NaN words:");
            for (i = 0; i < 2; i++)
                for (j = 0; j < r[i].n && m < 40 && len < (int)sizeof b - 12; j += 4) {
                    u32 x;
                    memcpy(&x, r[i].p + j, 4);
                    if (nw_isnan(x)) {
                        len += snprintf(b + len, sizeof b - len, " %06x", (unsigned)(r[i].ps2 + j));
                        m++;
                    }
                }
            vlog("%s (%u)\n", b, (unsigned)m);
        }
        nw_lines++;
    }
    if (kh1_nan_watch < 2) return;
    for (k = 0; k < 0x180; k++)
        if (nw_isnan(w[k]) && !nw_isnan(nw_ok[k])) w[k] = nw_ok[k];
    if (nw_vnan(D_002E2780) || nw_vnan(D_002E2790)) {
        memcpy(D_002E2780, nw_eye, sizeof nw_eye);
        memcpy(D_002E2790, nw_tgt, sizeof nw_tgt);
    }
    nw_cam_fix();
    nw_fixed++;
}

void kh1_keys_game_log_window(int part) {
    switch (part) {
    case 1:
        view_line();
        { /* 2026-12-02 (host/port/sdk_host.c): the game's acosf / asinf out of [-1, 1], answered as the EE did */
            extern u32 kh1_ee_math_n[2];
            static u32 e0[2];
            if (kh1_ee_math_n[0] != e0[0] || kh1_ee_math_n[1] != e0[1])
                vlog("kh1-vita: eemath: %u acosf and %u asinf calls out of [-1, 1] answered +FLT_MAX (the EE's 0 / 0), not "
                     "a NaN\n", (unsigned)(kh1_ee_math_n[0] - e0[0]), (unsigned)(kh1_ee_math_n[1] - e0[1]));
            e0[0] = kh1_ee_math_n[0];
            e0[1] = kh1_ee_math_n[1];
        }
        { /* 2026-12-03 (include/platform/math.h PlatKeepf): the camera yaw's stores kept from a NaN, by store (#id: the
           * order in docs/black-after-scenes.md "Wonderland, 0.0.249") */
            extern unsigned int kh1_nan_kept[32];
            static unsigned int k0[32];
            char b[400];
            int len = snprintf(b, sizeof b, "kh1-vita: nankeep: camera yaw stores kept from a NaN:");
            unsigned i, n = 0;
            for (i = 0; i < 32; i++)
                if (kh1_nan_kept[i] != k0[i]) {
                    len += snprintf(b + len, sizeof b - len, " #%u:%u", i, kh1_nan_kept[i] - k0[i]);
                    k0[i] = kh1_nan_kept[i];
                    n++;
                }
            if (n) vlog("%s\n", b);
        }
        if (nw_act_frames) {
            vlog("kh1-vita: nanwatch=%d: other actors: %u NaN places (the first actor %u), %u put back\n", kh1_nan_watch,
                 (unsigned)nw_act_frames, (unsigned)nw_act_first, (unsigned)nw_act_fixed);
            nw_act_frames = nw_act_fixed = 0;
            nw_act_first = ~0u;
        }
        { /* 2026-12-07: the out-of-range acosf / asinf calls by caller (sdk_host.c ee_note) */
            extern u32 kh1_ee_math_n[2], kh1_ee_math_nan[2];
            extern struct kh1_ee_caller { const void *ra; u32 fn, n, nan; } kh1_ee_callers[8];
            static u32 shown;
            char b[600];
            int len, i;
            if (kh1_ee_math_n[0] + kh1_ee_math_n[1] != shown) {
                shown = kh1_ee_math_n[0] + kh1_ee_math_n[1];
                len = snprintf(b, sizeof b, "kh1-vita: eemath callers (so far; NaN arguments acosf %u asinf %u):",
                               (unsigned)kh1_ee_math_nan[0], (unsigned)kh1_ee_math_nan[1]);
                for (i = 0; i < 8 && kh1_ee_callers[i].ra; i++)
                    len += snprintf(b + len, sizeof b - len, " %s %08x x%u (%u NaN)", kh1_ee_callers[i].fn ? "asinf" : "acosf",
                                    (unsigned)(uintptr_t)kh1_ee_callers[i].ra, (unsigned)kh1_ee_callers[i].n,
                                    (unsigned)kh1_ee_callers[i].nan);
                vlog("%s\n", b);
            }
        }
        if (nw_frames) {
            vlog("kh1-vita: nanwatch=%d: %u frames with the player's place a NaN, %u put back (%u camera words)\n",
                 kh1_nan_watch, (unsigned)nw_frames, (unsigned)nw_fixed, (unsigned)nw_camfixed);
            nw_frames = nw_fixed = nw_camfixed = 0;
        }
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
