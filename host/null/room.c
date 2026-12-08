/* 0.0.47 (platform/room.h): the room changes the game asks for, logged, and the Destiny Islands start's jump.
 *
 * Each change of the world, room or entrance the game asks for (roomload.c's func_00112b48 / func_00112b80 /
 * func_00112bb8 set D_002BC128, D_002BC130, D_002BCDA8; src/ is the decomp's, so the port reads them once a frame from
 * the pad's read instead of hooking those functions) is printed, so a route's rooms can be read from a run.  The Dive's door into the Destiny Islands room (map dh00_03) is
 * func_00112bb8(7) in world 0 (the PT-BR disc's host run, tests/host/pads/di_start.txt: frame 28,121).
 *
 * The jump (kh1_room_warp_arm): the game's save image D_003F8380 (saveimage.c, 0x16c00 bytes: the progress, the
 * flags, the script's variables, the party; the sword kept and the shield given up) as it was at that door, captured
 * once from a host run (KH1_HOST_SAVEDUMP=FILE writes it there), is put back once the player walks in world 0 by
 * the stick (the Dive's first room after a New Game, its opening event over: kh1_room_warp_poll below), and the door's
 * own change is asked for: the room loads as it does through the door.  Host: KH1_HOST_WARP=FILE.  Not part of the PS2 build. */
#include "common.h"
#include "platform/room.h"
char *strchr(const char *, int);

int printf(const char *, ...);
unsigned long kh1_host_frame(void);
void *memcpy(void *, const void *, __SIZE_TYPE__);
void func_00112bb8(s32);
void func_00112b48(s32, s32, s32, s32);
s32 func_00111660(s32, s32);
extern u8 D_003F8380[];    /* saveimage.c: the save image */
extern u8 *D_002E26A0[];   /* the player's actor, 0 while there is none */
extern s32 D_002BC128;     /* roomload.c: the world */
extern s32 D_002BC130;     /* the room */
extern s32 D_002BCDA8;     /* the entrance */

s32 kh1_room_last[5]; /* kind, world, room, area, entrance */
const char *kh1_room_goto; /* 2026-11-12: the Vita's config.txt goto= (kh1_room_warp_poll) */
int kh1_room_warp_done;
u32 kh1_room_changes;

#ifndef KH1_VITA
typedef struct FILE FILE;
FILE *fopen(const char *, const char *);
__SIZE_TYPE__ fwrite(const void *, __SIZE_TYPE__, __SIZE_TYPE__, FILE *);
__SIZE_TYPE__ fread(void *, __SIZE_TYPE__, __SIZE_TYPE__, FILE *);
int fclose(FILE *);
char *getenv(const char *);
int sscanf(const char *, const char *, ...);
void *malloc(__SIZE_TYPE__);
#endif

static u32 fnv(const u8 *p, u32 n) {
    u32 h = 2166136261u, i;
    for (i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

void PlatRoomChange(s32 kind, s32 world, s32 room, s32 area, s32 entrance) {
    kh1_room_last[0] = kind;
    kh1_room_last[1] = world;
    kh1_room_last[2] = room;
    kh1_room_last[3] = area;
    kh1_room_last[4] = entrance;
    kh1_room_changes++;
    printf("kh1-host: room change %d at frame %lu: world %d room %d area %d entrance %d\n", (int)kind, kh1_host_frame(),
           (int)world, (int)room, (int)area, (int)entrance);
#ifndef KH1_VITA
    if (world == KH1_ROOM_WARP_WORLD && entrance == KH1_ROOM_WARP_ENTRANCE && !kh1_room_warp_done &&
        getenv("KH1_HOST_SAVEDUMP")) {
        FILE *f = fopen(getenv("KH1_HOST_SAVEDUMP"), "wb");
        if (f) {
            fwrite(D_003F8380, 1, KH1_ROOM_SAVE_BYTES, f);
            fclose(f);
            printf("kh1-host: save image at the door written to %s (hash %08x)\n", getenv("KH1_HOST_SAVEDUMP"),
                   fnv(D_003F8380, KH1_ROOM_SAVE_BYTES));
        }
    }
#endif
}

static s32 goto_w = -1, goto_r, goto_e;
static u32 goto_stood;
static unsigned long goto_from; /* 2026-11-16: W,R,E@F, not before frame F (a route that plays one world first) */
static const char *goto_next;   /* 2026-12-01: W,R,E[@F];W,R,E[@F]...: the next jump, armed once one is made */
int kh1_room_goto_done;
static void goto_parse(const char *p) {
    int gw, gr, ge;
    const char *at = strchr(p, '@'), *semi = strchr(p, ';');
    goto_next = semi ? semi + 1 : 0;
    if (at && semi && at > semi) at = 0;
    goto_from = 0;
    if (sscanf(p, "%d,%d,%d", &gw, &gr, &ge) == 3) kh1_room_goto_arm(gw, gr, ge);
    if (at)
        for (at++; *at >= '0' && *at <= '9'; at++) goto_from = goto_from * 10 + (unsigned long)(*at - '0');
}
void kh1_room_goto_arm(s32 world, s32 room, s32 entrance) {
    goto_w = world;
    goto_r = room;
    goto_e = entrance;
    goto_stood = 0;
}
static void goto_poll(void) {
    s32 area;
    if (goto_w < 0 || kh1_room_goto_done) return;
    if (!D_002E26A0[0] || kh1_host_frame() < goto_from) {
        goto_stood = 0;
        return;
    }
    if (++goto_stood < KH1_ROOM_GOTO_WAIT) return;
    kh1_room_goto_done = 1;
    area = func_00111660(goto_w, goto_r);
    printf("kh1-host: goto: world %d room %d entrance %d (area %d) asked for at frame %lu\n", (int)goto_w, (int)goto_r,
           (int)goto_e, (int)area, kh1_host_frame());
    PlatRoomChange(2, goto_w, goto_r, area, goto_e);
    func_00112b48(goto_w, goto_r, area, goto_e);
    if (goto_next && strchr(goto_next, ',')) { /* the next jump of a chain, from its own frame */
        goto_parse(goto_next);
        kh1_room_goto_done = 0;
    }
}

static const u8 *warp_img;
static int warp_armed;
static u32 warp_stood;
static u32 warp_push;      /* frames in a row the stick has been pushed */
static f32 warp_px, warp_pz; /* the player's place when the push began */
void kh1_room_warp_stick(int pushed) {
    if (!pushed || !D_002E26A0[0]) {
        warp_push = 0;
        return;
    }
    if (!warp_push++) {
        const f32 *p = (const f32 *)(D_002E26A0[0] + 0x10);
        warp_px = p[0];
        warp_pz = p[2];
    }
}
void kh1_room_warp_arm(const u8 *image) {
    warp_img = image;
    warp_armed = image != 0;
    warp_stood = 0;
}

/* once a frame, from the pad's read (the game thread, inside its frame) */
void kh1_room_warp_poll(void) {
    static s32 w0 = -2, r0 = -2, e0 = -2;
    if (D_002BC128 != w0 || D_002BC130 != r0 || D_002BCDA8 != e0) { /* a room change asked for since the last frame */
        w0 = D_002BC128;
        r0 = D_002BC130;
        e0 = D_002BCDA8;
        PlatRoomChange(3, w0, r0, -1, e0);
    }
    { /* 2026-11-12 (stage7-texsrc): goto (host KH1_HOST_GOTO, the Vita's config.txt goto=) ENTRANCE@FRAME: once,
       * from that frame with a player on the field, the current world's entrance is asked for as a door would (a
       * loaded save's room to another of its world's: the Destiny Islands cutscene of 0.3.0's slowdown) */
        static int goto_e = -2;
        static unsigned long goto_f;
        if (goto_e == -2) {
            const char *p = kh1_room_goto;
#ifndef KH1_VITA
            if (!p) p = getenv("KH1_HOST_GOTO");
#endif
            goto_e = -1;
            if (p && strchr(p, ',')) { /* 2026-11-12 (busy-profile): W,R,E is stage6-p13's form (kh1_room_goto_arm); both
                                        * merged under the one key, so the comma tells them apart */
                goto_parse(p);
                p = 0;
            }
            if (p && *p) {
                goto_e = 0;
                while (*p >= '0' && *p <= '9') goto_e = goto_e * 10 + (*p++ - '0');
                goto_f = 0;
                if (*p == '@')
                    for (p++; *p >= '0' && *p <= '9'; p++) goto_f = goto_f * 10 + (unsigned long)(*p - '0');
            }
        }
        if (goto_e >= 0 && kh1_host_frame() >= goto_f && D_002E26A0[0]) {
            printf("kh1-host: goto: world %d entrance %d asked for at frame %lu\n", (int)D_002BC128, goto_e,
                   kh1_host_frame());
            PlatRoomChange(2, D_002BC128, -1, -1, goto_e);
            func_00112bb8(goto_e);
            goto_e = -1;
        }
    }
#ifndef KH1_VITA
    static int env = -1;
    if (env < 0) {
        const char *p = getenv("KH1_HOST_WARP");
        env = 0;
        if (p && *p) {
            static u8 *img;
            FILE *f = fopen(p, "rb");
            img = (u8 *)malloc(KH1_ROOM_SAVE_BYTES);
            if (f && img && fread(img, 1, KH1_ROOM_SAVE_BYTES, f) == KH1_ROOM_SAVE_BYTES) {
                kh1_room_warp_arm(img);
                env = 1;
            } else
                printf("kh1-host: KH1_HOST_WARP=%s: not a save image\n", p);
            if (f) fclose(f);
        }
    }
#endif
    goto_poll();
    if (!warp_armed) return;
    if (!D_002E26A0[0] || D_002BC128 != KH1_ROOM_WARP_WORLD) {
        warp_stood = 0;
        return;
    }
    /* 0.0.49: only once the player walks by the stick: the pad's read says each frame whether the stick is pushed
     * (kh1_room_warp_stick), and the jump waits until it has been pushed KH1_ROOM_WARP_PUSH frames in a row and the
     * player has walked KH1_ROOM_WARP_WALK from where he stood when the push began: the field is his, no event runs.
     * 0.0.48 jumped KH1_ROOM_WARP_WAIT frames after he appeared, inside the Dive's opening event, and the Destiny Islands
     * room kept its event mode (the black bars, the player held); a test on his position alone was fooled by the event
     * moving him */
    if (++warp_stood < KH1_ROOM_WARP_WAIT || warp_push < KH1_ROOM_WARP_PUSH) return;
    {
        const f32 *p = (const f32 *)(D_002E26A0[0] + 0x10);
        f32 dx = p[0] - warp_px, dz = p[2] - warp_pz;
        if (dx * dx + dz * dz < KH1_ROOM_WARP_WALK * KH1_ROOM_WARP_WALK) return;
    }
    warp_armed = 0;
    memcpy(D_003F8380, warp_img, KH1_ROOM_SAVE_BYTES);
    printf("kh1-host: Destiny Islands start: the door's save image put back (hash %08x) and its entrance %d asked for at "
           "frame %lu\n", fnv(D_003F8380, KH1_ROOM_SAVE_BYTES), KH1_ROOM_WARP_ENTRANCE, kh1_host_frame());
    kh1_room_warp_done = 1;
    PlatRoomChange(2, KH1_ROOM_WARP_WORLD, -1, -1, KH1_ROOM_WARP_ENTRANCE);
    func_00112bb8(KH1_ROOM_WARP_ENTRANCE);
}
