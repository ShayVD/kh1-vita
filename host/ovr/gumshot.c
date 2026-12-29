/* Gummi flight shot diagnostics (2026-11-26, 0.0.228: the laser's sound plays but no shot is drawn and nothing is
 * hit).  Log only: every function here calls the game's own code (kh1c_<name>) with the same arguments and returns
 * what it returns; nothing the game reads is changed.  Overrides through host/ovr/overrides.tsv (no mask bit):
 *
 *   wm_00f2cfd8  wm.x's shot spawn (ovl/wm/hand/func_00f2cfd8.c), called by func_00f2f400 for the gun blocks
 *                (a2 58/59/60: the laser, the twin shot, the third gun).  Logged for those: the slot it returns (-1: no
 *                shot), the wm effect handle (+0xE) and the shot's start position (its matrix's row 3, +0x50).
 *   wm_00f2ee48  the laser shot's task (moves the shot while its effect is alive): starts, ends and frames lived.
 *   wm_00f680f8  wm.x's effect table, a free entry (-1: the table is full).
 *   func_00176488  the main ELF's "start a pack item" (src/ppp/pppapi.c): each failure, with whether the id is in
 *                the pack, the effect slots free and the bytes of the live effects (func_00181318, 0x7ffff the most).
 *
 * Lines start "kh1-gumshot:"; the first 16 shot spawns, 32 failures of the gummy.dpx pack's items and 8 of other
 * packs', then a summary when the counts change, at most once a 600 frames.
 *
 *   wm_00f2c518  the flight's setup from the ship (buttons, speeds, the boost kind D_00F8C284: 0 = no boost
 *                block, so the boost button does nothing): logged once per call.  Not only for the log: it also tells
 *                host/null/room.c that a flight began, for a test route's goal=flight (#407).
 *   wm_00f2fa68 / wm_00f2fcf8 / wm_00f2fc50  the boost, the brake and the brake's release: counted (summary).
 *
 * 0.0.229's log: no spawn at all in the flight; the cause was func_00f2f400's loop over the ship's pieces, cut to one
 * pass by gcc 15 (tools/vita/build.py, -fno-aggressive-loop-optimizations). */
#include <stdio.h>
#include <stdint.h>
#include "common.h"
#include "data/pieces/D_00364130.h"
#include "platform/room.h"

typedef struct { s32 data, size, id, pad0C, mask1, mask2; u64 mask3; } GsItem;
typedef struct { u8 pad0[0xC]; s32 n; GsItem items[1]; } GsPack;
typedef struct { u8 on, a0, pad2, a4; s16 a1, a2, a3, pad, a5; u16 snd; s16 task, f12; u8 pad14[0xC]; f32 m[4][4];
                 u8 pad60[0x10]; f32 vec[4]; s32 a9; u8 pad84[0xC]; } GsShot;

s32 kh1c_func_00176488(void *h, void *obj, s32 id, s32 arg3);
s32 kh1c_wm_00f2cfd8(s32 a0, s32 a1, s32 a2, s32 a3, s32 a4, s32 a5, f32 *a6, void *a7, void (*cb)(s32), s32 a9);
void kh1c_wm_00f2ee48(s32 arg0);
s32 kh1c_wm_00f680f8(void);
s32 func_00181318(void);
extern s32 D_0061621C; /* the effects paused (src/ppp/pppsys.c) */
extern GsShot wm_D_00FBEBC0[];
extern u32 wm_D_00F87048; /* wm.x's gummy.dpx pack (ovl/wm/hand/func_00f204d8.c) */
unsigned long kh1_host_frame(void);

static u32 spawns[3], spawn_fail[3], spawn_logged, tasks, task_ends, task_frames, wm_full, ppp_ok, ppp_fail, fail_logged;
static u32 last_sum, other_logged, boosts, brakes, brake_ends;
void kh1c_wm_00f2c518(void *a);
void kh1c_wm_00f2fa68(void);
void kh1c_wm_00f2fcf8(void);
void kh1c_wm_00f2fc50(void);
extern s32 wm_D_00F8C154, wm_D_00F8C158, wm_D_00F8C15C, wm_D_00F8C160, wm_D_00F8C164, wm_D_00F8C1EC, wm_D_00F8C1F0;
extern s32 wm_D_00F8C280, wm_D_00F8C284, wm_D_00F8C288, wm_D_00F8C14C;
extern f32 wm_D_00F8C134, wm_D_00F8C138, wm_D_00F8C13C, wm_D_00F8C140, wm_D_00FBBA64;
static unsigned long last_frame;

static void summary(void) {
    unsigned long f = kh1_host_frame();
    u32 sum = spawns[0] + spawns[1] + spawns[2] + spawn_fail[0] + spawn_fail[1] + spawn_fail[2] + tasks + task_ends +
              wm_full + ppp_fail + boosts + brakes + brake_ends;
    if (sum == last_sum || f < last_frame + 600) return;
    last_sum = sum;
    last_frame = f;
    printf("kh1-gumshot: f%lu shots made %u/%u/%u, not made %u/%u/%u (guns 58/59/60); laser tasks %u started, %u "
           "ended, %u frames lived; wm effect table full %u; pack items started %u, failed %u; boosts %u, brakes %u, "
           "brake releases %u (now boost %d brake %d, gauge %.2f)\n",
           f, spawns[0], spawns[1], spawns[2], spawn_fail[0], spawn_fail[1], spawn_fail[2], tasks, task_ends,
           task_frames, wm_full, ppp_ok, ppp_fail, boosts, brakes, brake_ends, wm_D_00F8C1EC, wm_D_00F8C1F0,
           wm_D_00FBBA64);
}

s32 wm_00f2cfd8(s32 a0, s32 a1, s32 a2, s32 a3, s32 a4, s32 a5, f32 *a6, void *a7, void (*cb)(s32), s32 a9) {
    s32 r = kh1c_wm_00f2cfd8(a0, a1, a2, a3, a4, a5, a6, a7, cb, a9);
    if (a2 >= 58 && a2 <= 60) {
        if (r >= 0) spawns[a2 - 58]++;
        else spawn_fail[a2 - 58]++;
        if (spawn_logged < 16) {
            spawn_logged++;
            if (r >= 0) {
                GsShot *s = &wm_D_00FBEBC0[r];
                printf("kh1-gumshot: f%lu shot gun %d piece %d effect %d: slot %d, wm effect %d, task %d, at %.1f %.1f "
                       "%.1f, scale %.2f %.2f %.2f\n", kh1_host_frame(), a2, a1, a5, r, (s16)s->snd, s->task,
                       s->m[3][0], s->m[3][1], s->m[3][2], s->vec[0], s->vec[1], s->vec[2]);
            } else {
                printf("kh1-gumshot: f%lu shot gun %d piece %d effect %d: not made (-1)\n", kh1_host_frame(), a2, a1,
                       a5);
            }
        }
        summary();
    }
    return r;
}

void wm_00f2ee48(s32 arg0) {
    unsigned long f0 = kh1_host_frame();
    tasks++;
    kh1c_wm_00f2ee48(arg0);
    task_ends++;
    task_frames += (u32)(kh1_host_frame() - f0);
}

void wm_00f2c518(void *a) {
    kh1c_wm_00f2c518(a);
    kh1_room_goal_flight(); /* #407: the gummi route's goal, whatever becomes of the line below */
    printf("kh1-gumshot: f%lu flight setup: buttons boost %04x brake %04x special %04x laser %04x missile %04x; boost "
           "kind %d (0: no boost block), C280 %d C288 %d, partner %d; speed %.3f (brake %.3f, boost %.3f), turn %.3f\n",
           kh1_host_frame(), wm_D_00F8C154, wm_D_00F8C158, wm_D_00F8C15C, wm_D_00F8C164, wm_D_00F8C160, wm_D_00F8C284,
           wm_D_00F8C280, wm_D_00F8C288, wm_D_00F8C14C, wm_D_00F8C140, wm_D_00F8C13C, wm_D_00F8C138, wm_D_00F8C134);
}

void wm_00f2fa68(void) {
    if (!wm_D_00F8C1EC) boosts++;
    kh1c_wm_00f2fa68();
    summary();
}

void wm_00f2fcf8(void) {
    if (!wm_D_00F8C1F0) brakes++;
    kh1c_wm_00f2fcf8();
    summary();
}

void wm_00f2fc50(void) {
    if (wm_D_00F8C1F0) brake_ends++;
    kh1c_wm_00f2fc50();
    summary();
}

s32 wm_00f680f8(void) {
    s32 r = kh1c_wm_00f680f8();
    if (r < 0) wm_full++;
    return r;
}

s32 func_00176488(void *hv, void *obj, s32 id, s32 arg3) {
    s32 r = kh1c_func_00176488(hv, obj, id, arg3);
    if (r) {
        ppp_ok++;
        return r;
    }
    ppp_fail++;
    /* 32 lines for wm.x's gummy.dpx pack (D_00F87048), 8 for any other pack */
    if (hv == (void *)(uintptr_t)wm_D_00F87048 ? fail_logged++ < 32 : other_logged++ < 8) {
        GsPack *h = hv;
        s32 i, found = -1, size = 0, free_slots = 0;
        if (h) {
            for (i = 0; i < h->n; i++) {
                if (h->items[i].id == id) {
                    found = i;
                    size = h->items[i].size;
                    break;
                }
            }
        }
        s32 by[8] = { 0 };
        for (i = 0; i < 256; i++) {
            u32 fl = (u32)(D_00364130.e0C0_3[i].x80 >> 48) & 0xFFFF; /* the slot's flags, +0x86 */
            if (!(fl & 3)) free_slots++;
            by[fl & 7]++;
        }
        printf("kh1-gumshot: f%lu pack %p item id %d (priority %d) not started: %s (item %d of %d, size %d, data %08x), "
               "%d effect slots free (flags&7 0..7: %d %d %d %d %d %d %d %d), live effects %d bytes, paused %d\n",
               kh1_host_frame(), hv, id, arg3, found < 0 ? "id not in the pack" : "the effect was not made", found,
               h ? h->n : -1, size, found < 0 ? 0 : (u32)h->items[found].data, free_slots, by[0], by[1], by[2], by[3],
               by[4], by[5], by[6], by[7], func_00181318(), D_0061621C);
    }
    summary();
    return r;
}
