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
 * own change is asked for: the room loads as it does through the door.  Host: KH1_HOST_WARP=FILE.
 *
 * 2026-12-23 (#487): the scene's facts and the save slot key, below (kh1_facts_poll).  2026-12-29 (#407): a route's
 * goal, below (goal_at).  Not part of the PS2 build. */
#include "common.h"
#include "data/bss_0064_typed.h"
#include "platform/room.h"
char *strchr(const char *, int);
int strncmp(const char *, const char *, __SIZE_TYPE__);

int printf(const char *, ...);
int snprintf(char *, __SIZE_TYPE__, const char *, ...);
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

/* 2026-12-23 (#487, docs/autopilot-routes.md "The scene's facts in the log"): which scene a run played, always on, one
 * form, a line a fact and nothing per frame; tools/vita/scene_facts.py compares two logs by them:
 *   kh1-facts: frame F: save slot S: world W room R entrance E      the save the load screen loaded and its room
 *   kh1-facts: frame F: new game
 *   kh1-facts: frame F: room W R entrance E asked C player X Y Z    the first frame the room has its player (C: the
 *                                                                   frame of its change)
 *   kh1-facts: frame F: evm NAME                                    a scene file asked for
 *   kh1-facts: frame F: event starts / event ends / event ends skipped
 *   kh1-facts: frame F: saveslot=S: ...                             what the key below did
 *
 * saveslot=S (config.txt; host KH1_HOST_SAVESLOT; 0, the default: the game's choice) is for test routes: the load
 * screen's list opens on slot S, not on the newest save, so a pad needs no DOWNs counted from the card's newest save.
 * The card task (menu/loadmenu.c func_0022a698) picks the newest by the directory entries' times in its step 18, a step
 * of its own: while it is about to run, S's entry in that table (memory, not the card) is given the latest time, and gets
 * its own back after.  When S holds no save the game could load, the list's entries are all dropped: every row is
 * empty, no press loads anything, and the log says so. */
int kh1_room_saveslot;
extern s32 D_006437DC, D_006437C0; /* loadmenu.c: the card task's step; the entry under the cursor */
extern s32 D_003F720C;             /* 1 once a save is loaded (0 when the load screen opens) */
extern s32 D_003F73A4;             /* 1 once a new game's settings are confirmed (0 when that screen opens) */
extern s32 D_0037A378;             /* the script VM's event bits: 1 an event runs, 0 its skip run */
extern u8 D_004E4528[];            /* io/discfile.c: its 16 load tasks (name +0x10, number +0x44) */
#define FACT_LINES 500 /* a run's most: a long play's log stays small */
#define LOAD_TASKS 16
#define LOAD_TASK_SIZE 0x4C
#define SLOTS 99
#define ARRIVE_FRAMES 60 /* a change that never took the old player away */
static u32 fact_lines;
static int fact_ok(void) { return fact_lines < FACT_LINES && ++fact_lines; }

static void saveslot_poll(void) {
    static s32 step0;
    static Dir40 *put;
    static u64 old;
    s32 step = D_006437DC, i, s = kh1_room_saveslot - 1;
    if (step != 18 && put) {
        put->x8 = old;
        put = 0;
    }
    if (step == 18 && step0 != 18 && kh1_room_saveslot) {
        const char *why = 0;
        if (s < 0 || s >= SLOTS) why = "no such slot: nothing is loaded";
        else if (!D_006450C0[s]) why = "the slot is empty: nothing is loaded";
        else if (D_00645250[s].magic != 0x5153484B || D_00645250[s].ver != 0x01317F14) why = "the slot cannot be read: nothing is loaded";
        if (!why) {
            put = D_006450C0[s];
            old = put->x8;
            put->x8 = ~0ULL;
        } else
            for (i = 0; i < SLOTS; i++) D_006450C0[i] = 0;
        if (fact_ok())
            printf("kh1-facts: frame %lu: saveslot=%d: %s\n", kh1_host_frame(), kh1_room_saveslot,
                   why ? why : "the load list opens on it");
    }
    step0 = step;
}

/* 2026-12-29 (#407, docs/autopilot-routes.md "Each route's goal"): goal=PLACE[@FIRST[-LAST]][;...] (config.txt), for test
 * routes: the places a run has to come to, W,R (a world and a room) or `flight` (the Gummi flight, which changes no room),
 * and with frames, be at from FIRST to LAST: its benchmark scene's window.  A run stops at frames= wherever it got to; with
 * the key it says there whether it met its goals, and tools/vita/hw.game's HW_FAIL_RE fails it on a missed one:
 *   kh1-goal: frame F: PLACE@FIRST-LAST reached                 the first time
 *   kh1-goal: met: GOAL                                         at the stop, or
 *   kh1-goal: missed: PLACE@FIRST-LAST (why); ...
 * A goal that cannot be read is a missed one, said when config.txt is read too.  A run is in a room from the first frame with
 * its player (kh1-facts' room line), in the flight from its setup (host/ovr/gumshot.c), each to the next room change, and
 * nowhere after the last frame the game read its pad in: the vblanks of a game that hangs go on to frames= (#515). */
#define GOALS 8
#define GOAL_FLIGHT (-2) /* the flight's world; -1: between two places */
static struct goal {
    const char *s; /* its text, n characters */
    s32 n, world, room;
    u32 from, to; /* there from the one to the other; no frames: at any time */
    u32 in, out;  /* its last stay: the first frame there (0: never yet), the first one no longer there */
    int here, met;
} goal[GOALS];
static int goal_n; /* 0: no goal=; -1: one that cannot be read */
static const char *goal_text;
static u32 goal_alive; /* the last frame the game read its pad in */

static void goal_at(s32 world, s32 room, u32 f) { /* from frame f on the run is at this place and at no other */
    int i;
    for (i = 0; i < goal_n; i++) {
        struct goal *g = &goal[i];
        int here = g->world == world && g->room == room;
        if (here && !g->here) {
            if (!g->in) printf("kh1-goal: frame %u: %.*s reached\n", (unsigned)f, (int)g->n, g->s);
            g->in = f;
        } else if (!here && g->here) {
            g->out = f;
            if (g->in <= g->from && f > g->to) g->met = 1;
        }
        g->here = here;
    }
}
static int goal_num(const char **p, u32 *v) { /* the number at *p, passed; 0: none, or more than 9 digits */
    int n = 0;
    for (*v = 0; **p >= '0' && **p <= '9' && n < 10; n++) *v = *v * 10 + (u32)(*(*p)++ - '0');
    return n > 0 && n < 10;
}
static int goal_read(const char *p) { /* how many goals; -1: p is not goals from end to end */
    int n;
    for (n = 0; n < GOALS; n++) {
        static const struct goal none;
        struct goal *g = &goal[n];
        u32 w, r = 0;
        *g = none;
        g->s = p;
        g->from = ~0u;
        if (strncmp(p, "flight", 6) == 0) {
            p += 6;
            w = (u32)GOAL_FLIGHT;
        } else if (!goal_num(&p, &w) || *p++ != ',' || !goal_num(&p, &r))
            return -1;
        g->world = (s32)w;
        g->room = (s32)r;
        if (*p == '@') {
            p++;
            if (!goal_num(&p, &g->from)) return -1;
            g->to = g->from;
            if (*p == '-') {
                p++;
                if (!goal_num(&p, &g->to) || g->to < g->from) return -1;
            }
        }
        g->n = (s32)(p - g->s);
        if (!*p) return n + 1;
        if (*p++ != ';') return -1;
    }
    return -1; /* more than GOALS of them */
}
static void goal_unread(void) {
    printf("kh1-goal: missed: goal=%s cannot be read: W,R or flight, each alone or with @FIRST-LAST, at most %d joined by ;\n",
           goal_text, GOALS);
}
void kh1_room_goal_set(const char *v) {
    goal_text = v;
    goal_n = goal_read(v);
    if (goal_n < 0) goal_unread();
}
void kh1_room_goal_flight(void) {
    goal_alive = (u32)kh1_host_frame();
    goal_at(GOAL_FLIGHT, 0, goal_alive);
}
int kh1_room_goal_stop(void) {
    char why[768]; /* the goals' text (a line of config.txt, under 256) and 48 a goal */
    int i, n = 0;
    if (!goal_n) return 0;
    if (goal_n < 0) {
        goal_unread();
        return 1;
    }
    goal_at(-1, -1, goal_alive + 1);
    for (i = 0; i < goal_n; i++) {
        const struct goal *g = &goal[i];
        if (g->met) continue;
        n += snprintf(why + n, sizeof why - n, "%s%.*s ", n ? "; " : "", (int)g->n, g->s);
        if (g->in)
            n += snprintf(why + n, sizeof why - n, "(there from frame %u to %u)", (unsigned)g->in, (unsigned)g->out - 1);
        else
            n += snprintf(why + n, sizeof why - n, "(never reached)");
    }
    printf("kh1-goal: %s: %s\n", n ? "missed" : "met", n ? why : goal_text);
    return n > 0;
}
/* 2026-12-29 (#563, docs/autopilot-routes.md "A Gummi ship talk scene"): wmev=NAME[,OFF,VAL] (config.txt; host
 * KH1_HOST_WMEV; "", the default: off) is for test routes: every course's own start event becomes worldmap/ev/NAME.ev, so
 * a flight opens with that scene (wm.x's course table D_00F87E88: 0x58 bytes a row, its two event names at +0x14 and
 * +0x34; func_00f442d8 loads them, func_00f46cb8(0x40) plays the second as the flight starts).  A scene looks at the story
 * first: once a course's events are loaded, save block 2's byte OFF is set to VAL (tz_start, the landing in Deep Jungle,
 * plays while byte 0x2f3 is under 3).  Memory only: the card is not written. */
char kh1_room_wmev[32];
extern char wm_D_00F87E88[] __attribute__((weak));
extern s32 wm_D_01080988 __attribute__((weak)); /* the loaded start event */
extern u8 D_003F9F80[];                         /* saveimage.c: save block 2 */
#define COURSES 21
#define COURSE_SIZE 0x58
#define COURSE_START 0x34
#define COURSE_NAME 0x20

static void wmev_poll(void) {
    static char name[COURSE_NAME];
    static int off = -1, val, state; /* 0: not read, 1: on, 2: the byte is set, -1: off */
    char *row;
    int i;
    if (!state) {
        state = kh1_room_wmev[0] && sscanf(kh1_room_wmev, "%31[^,],%i,%i", name, &off, &val) >= 1 ? 1 : -1;
        if (off >= 0x400) off = -1;
    }
    if (state < 0 || !&wm_D_00F87E88[0] || !&wm_D_01080988) return;
    row = wm_D_00F87E88 + 5 * COURSE_SIZE; /* Deep Jungle's: is wm.x loaded? */
    if (memcmp(row + 0x14, "wld_in_tz", 10) != 0) return;
    if (memcmp(row + COURSE_START, name, sizeof name) != 0) {
        for (i = 0; i < COURSES; i++) memcpy(wm_D_00F87E88 + i * COURSE_SIZE + COURSE_START, name, sizeof name);
        printf("kh1-facts: frame %lu: wmev=%s: every course starts with it\n", kh1_host_frame(), name);
    }
    if (state == 1 && wm_D_01080988) {
        state = 2;
        if (off >= 0) {
            printf("kh1-facts: frame %lu: wmev: save block 2 byte 0x%x: %d, now %d\n", kh1_host_frame(), off, D_003F9F80[off], val);
            D_003F9F80[off] = (u8)val;
        }
    }
}

static int fact_pending;       /* a room change whose player has not come */
static int fact_none;          /* the old room's player was gone since */
static unsigned long fact_asked;
static int fact_slot;          /* a save loaded, its room not known yet */
static void fact_save(void) {
    if (fact_slot && fact_ok())
        printf("kh1-facts: frame %lu: save slot %d: world %d room %d entrance %d\n", kh1_host_frame(), fact_slot,
               (int)D_002BC128, (int)D_002BC130, (int)D_002BCDA8);
    fact_slot = 0;
}
static void fact_room(void) { /* the world, room or entrance changed */
    fact_save();
    fact_pending = 1;
    fact_none = 0;
    fact_asked = kh1_host_frame();
}
static void facts_poll(int changed) {
    static s32 loaded0, new0, ev0, task[LOAD_TASKS];
    static int skipped;
    s32 i, ev = (D_0037A378 & 2) != 0;
    if (D_003F720C == 1 && loaded0 != 1) fact_slot = D_006437C0 + 1;
    loaded0 = D_003F720C;
    if (D_003F73A4 == 1 && new0 != 1 && fact_ok()) printf("kh1-facts: frame %lu: new game\n", kh1_host_frame());
    new0 = D_003F73A4;
    if (changed) {
        fact_room();
        goal_at(-1, -1, goal_alive);
    }
    for (i = 0; i < LOAD_TASKS; i++) { /* a task done between two polls keeps its name and number */
        const u8 *t = D_004E4528 + i * LOAD_TASK_SIZE;
        const char *name = (const char *)t + 0x10, *dot = strchr(name, '.');
        s32 id = *(const s32 *)(t + 0x44) + 1;
        if (id == task[i] || !*name) continue;
        task[i] = id;
        if (dot && dot[1] == 'e' && dot[2] == 'v' && dot[3] == 'm' && fact_ok())
            printf("kh1-facts: frame %lu: evm %s\n", kh1_host_frame(), name);
    }
    if (D_0037A378 & 1) skipped = 1;
    if (ev != ev0) {
        if (fact_ok())
            printf("kh1-facts: frame %lu: event %s\n", kh1_host_frame(), ev ? "starts" : skipped ? "ends skipped" : "ends");
        skipped = 0;
    }
    ev0 = ev;
    if (!fact_pending) return;
    if (!D_002E26A0[0]) {
        fact_none = 1;
        return;
    }
    if (!fact_none && kh1_host_frame() - fact_asked < ARRIVE_FRAMES) return;
    fact_pending = 0;
    goal_at(D_002BC128, D_002BC130, goal_alive); /* (not under fact_ok(): it ends after FACT_LINES) */
    fact_save(); /* (a save of the title's own world 0 room 0: no change was seen) */
    if (fact_ok()) {
        const f32 *p = (const f32 *)(D_002E26A0[0] + 0x10);
        printf("kh1-facts: frame %lu: room %d %d entrance %d asked %lu player %d %d %d\n", kh1_host_frame(),
               (int)D_002BC128, (int)D_002BC130, (int)D_002BCDA8, fact_asked, (int)p[0], (int)p[1], (int)p[2]);
    }
}

/* once a frame, from the pad's read (the game thread, inside its frame) */
void kh1_room_warp_poll(void) {
    static s32 w0 = -2, r0 = -2, e0 = -2;
    int room_changed = 0;
#ifndef KH1_VITA
    static int slot_env;
    if (!slot_env) {
        const char *p = getenv("KH1_HOST_SAVESLOT");
        slot_env = 1;
        if (p) sscanf(p, "%d", &kh1_room_saveslot);
        p = getenv("KH1_HOST_WMEV");
        if (p) sscanf(p, "%31s", kh1_room_wmev);
    }
#endif
    saveslot_poll();
    goal_alive = (u32)kh1_host_frame();
    wmev_poll();
    if (D_002BC128 != w0 || D_002BC130 != r0 || D_002BCDA8 != e0) { /* a room change asked for since the last frame */
        w0 = D_002BC128;
        r0 = D_002BC130;
        e0 = D_002BCDA8;
        PlatRoomChange(3, w0, r0, -1, e0);
        room_changed = 1;
    }
    facts_poll(room_changed);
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
