/* The null pad (session 87, vita-port-plan 5.1aa): platform/pad.h for the host runner, with a
 * scripted controller so a run can press START at the title, open the menu or pull the pad out.
 * src/pad/padread.nostrict.c func_0011f668 is the only reader: once a frame it asks socket 0's
 * state, and when it is 1 (stable) reads the button profile (the first time) and the button
 * buffer: bytes 0-1 the digital buttons, active low, in the order of the game's decoded bits
 * (platform/pad.h PAD_*); bytes 2-5 the sticks, right x / y then left x / y, 0-255 with 128 the
 * centre (func_0011f370 reads them when the profile's byte 2 has its low four bits set).  When the
 * pad is not stable for 31 frames, func_0011f668 raises D_002C5968.b0 and the system-message band
 * shows "no controller" (renderer-spec 4.15, func_0010f918).
 *
 *   KH1_HOST_PAD unset   one pad, connected, nothing pressed, the sticks centred
 *   KH1_HOST_PAD=none    no pad: the state never answers 1 (sessions 63 to 86)
 *   KH1_HOST_PAD=FILE    a script, one line per change, held until the next line:
 *                            FRAME BUTTONS [RX RY LX LY]
 *                        FRAME a frame number (main.c's count, the vblanks so far: the boot's
 *                        first read is at frame 1), lines in frame order; BUTTONS "-" (none),
 *                        "out" (pulled out: the state answers 0), a number (the game's bits,
 *                        0x0008 START) or names joined by "+": SELECT L3 R3 START UP RIGHT DOWN
 *                        LEFT L2 R2 L1 R1 TRIANGLE CIRCLE CROSS SQUARE (circle confirms, cross
 *                        cancels: the Japanese layout); the sticks 0-255, 128 when left out.
 *                        "#" starts a comment.  E.g. press START at frame 300 for two frames:
 *                            300 START
 *                            302 -
 *                        Session 136: FRAME BUTTONS goto X Z [R] steers the left stick to the
 *                        field point (X, Z) instead (the player D_002E26A0[0]'s position, +0x10), and
 *                        centres it within R (16) of it, turning the stick by the camera as the
 *                        game does (steer below).  Nothing 3D is drawn on the null platform,
 *                        so this is how a run walks to a place read from the actors with gdb.
 *                        Session 139: FRAME BUTTONS goto vm K [R] steers to script VM K's entity
 *                        (D_0038D170[K].obj, +0x10) where it is each frame: a place the script
 *                        chooses at run time (the second station's box goes to one of two sides
 *                        by the collision group Sora stands on when the crate breaks).
 *                        Session 140: a goto stands still while there is no player (a room change).
 *                        2026-11-03: FRAME BUTTONS waitplayer holds the script's clock at that line
 *                        while there is no player (a save loading), so the lines after it count
 *                        from the field's arrival: the Vita's loads take 1,500-3,300 frames longer
 *                        than the host's, and a run's timing varies.
 *                        2026-11-04: FRAME BUTTONS waittitle holds it until the title menu takes CIRCLE
 *                        (NEW GAME / LOAD shown, its fade done), as waitplayer does for the field, and
 *                        FRAME BUTTONS waitcard until the load screen sees the card in slot 1, and
 *                        FRAME BUTTONS waitslots until its slot list is open.
 *                        wm-native (2026-11-11): FRAME BUTTONS waitword ADDR VALUE holds it until the memory map's
                        word at ADDR equals VALUE: after it, a line's frame counts from an overlay's own frame (wm.x's
                        D_00F850F8), so PCSX2 (tools/host/pcsx2pad.py) gets each press at the same overlay frame.
                        0.0.46: FRAME end ends the script there (nothing pressed); on the Vita its own
 *                        controls take over (host/vita/pad.c, the menu's Destiny Islands start).
 *                        KH1_HOST_POS=N prints the player's position every N frames (at pad reads).
 *
 * KH1_HOST_TRACE >= 1 prints "kh1-host: pad FRAME BUTTONS" when what the game reads changes.  Not
 * part of the PS2 build. */
#include "common.h"
#include "platform/pad.h"
#include "platform/room.h"
#include "data/types/vm_rec.h"
#include "platform/ovl.h"

#ifdef KH1_VITA
/* session 137v: the Vita build links this file too, as config.txt's pad=FILE (host/vita/pad.c calls these
 * when a script is given; the Vita's frame count is main.c's, as the host's) */
#define PlatDbcInit kh1_script_DbcInit
#define PlatPadInit kh1_script_PadInit
#define PlatPadCreateSocket kh1_script_PadCreateSocket
#define PlatPadGetState kh1_script_PadGetState
#define PlatPadGetButtonProfile kh1_script_PadGetButtonProfile
#define PlatPadRead kh1_script_PadRead
#define PlatVibSetActParam kh1_script_VibSetActParam
const char *kh1_vita_pad_script;
#define fprintf(f, ...) printf(__VA_ARGS__) /* newlib's stderr is a macro; the log is stdout */
#endif

typedef struct _IO_FILE FILE;
FILE *fopen(const char *, const char *);
char *fgets(char *, int, FILE *);
int fclose(FILE *);
int printf(const char *, ...);
int fprintf(FILE *, const char *, ...);
extern FILE *stderr;
char *getenv(const char *);
int strcmp(const char *, const char *);
unsigned long strtoul(const char *, char **, int);
void *realloc(void *, unsigned long);
void exit(int);
extern int kh1_host_trace;
unsigned long kh1_host_frame(void);
double strtod(const char *, char **);
float atan2f(float, float);
float sinf(float);
float cosf(float);
float sqrtf(float);
extern s32 D_002BBE0C; /* display.c: the vblanks a step waits for, less one */
int kh1_pad_step_lines; /* 2026-11-14: a script moves on one line a step after a hook of several vblanks (now()) */
extern u8 *D_002E26A0[]; /* the player's actor (the actor table D_002C64A0's entry it has) */
extern float D_004F77E0; /* the camera's angle round y */
extern VmRec D_0038D170[]; /* the field's script VMs (src/vm/script_vm.c) */
extern s32 D_0039A570;     /* how many */
extern struct { s32 x0; u8 pad[12]; } D_00425C28[]; /* the card ports' state: 3 none (yet) */
extern s32 D_006437DC;     /* the load screen's step (src/menu/loadmenu.c): 19 the slot list open */
extern s32 D_002BC07C;     /* the screen fade's level: 128 when done (dktitle.x func_00f228c8 case 27) */
extern u8 kh1_memmap[];    /* the PS2 addresses from 0x6A0000 (host/port/memmap.c): the overlays' data */
void func_00124d58(void *, void *, float, float);

typedef struct {
    unsigned long frame;
    int out;          /* pulled out */
    u32 buttons;      /* the game's decoded bits (active high) */
    u8 stick[4];      /* rx, ry, lx, ly */
    int go;           /* session 136: steer to (gx, gz) */
    float gx, gz, gr;
    int vm;           /* session 139: steer to this VM's entity instead (-1: to gx, gz) */
    int wait;         /* 2026-11-03: hold the script's clock here while there is no player (1), or
                       * 2026-11-04 until the title menu takes CIRCLE (2), until the load screen's
                       * slot list is open (3), until the load screen sees the card in slot 1 (4) */
    int summon;       /* 2026-11-06: start summon N once at this line (-1: none) */
    int fx;           /* 2026-11-09 (natp-rest): start an effect once at this line: 1 pointlight, 2 grid, 3 lens (0 none) */
    float fa, fb, fc; /* (2026-12-02: fc, place's Z) */
    u32 fm;           /* (fx parts' mask) */
    int end;          /* 0.0.46: the script ends here: the Vita's own controls from this line on */
    u32 wa, wv;       /* wm-native (2026-11-11): wait 5 (waitword ADDR VALUE) holds the clock until the memory map's word
                       * at ADDR equals VALUE (an overlay's frame counter: tools/host/pcsx2pad.py waits for the same) */
} NullPadLine;

static NullPadLine *null_pad_lines;
static int null_pad_n = -1;   /* -1: not read yet */
static int null_pad_none;
static int null_pad_last_out = -1;
static u32 null_pad_last_buttons;

static const struct { const char *name; u32 bit; } null_pad_names[] = {
    { "SELECT", PAD_SELECT }, { "L3", PAD_L3 }, { "R3", PAD_R3 }, { "START", PAD_START },
    { "UP", PAD_UP }, { "RIGHT", PAD_RIGHT }, { "DOWN", PAD_DOWN }, { "LEFT", PAD_LEFT },
    { "L2", PAD_L2 }, { "R2", PAD_R2 }, { "L1", PAD_L1 }, { "R1", PAD_R1 },
    { "TRIANGLE", PAD_TRIANGLE }, { "CIRCLE", PAD_CIRCLE }, { "CROSS", PAD_CROSS }, { "SQUARE", PAD_SQUARE },
};

static int space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

/* one word of s at *i into w (at most n - 1 chars); 0 when the line has no more */
static int word(const char *s, int *i, char *w, int n) {
    int k = 0;
    while (space(s[*i])) (*i)++;
    if (s[*i] == 0 || s[*i] == '#') return 0;
    while (s[*i] && !space(s[*i]) && s[*i] != '#') {
        if (k < n - 1) w[k++] = s[*i];
        (*i)++;
    }
    w[k] = 0;
    return 1;
}

static int bad(const char *path, int ln, const char *what, const char *w) {
    fprintf(stderr, "kh1-host: %s:%d: %s: %s\n", path, ln, what, w);
    return 0;
}

/* BUTTONS into *b (or *out); 0 when it is not one */
static int buttons(const char *w, u32 *b, int *out) {
    char part[16];
    unsigned i;
    int k;
    *b = 0;
    *out = 0;
    if (strcmp(w, "-") == 0) return 1;
    if (strcmp(w, "out") == 0) {
        *out = 1;
        return 1;
    }
    if (w[0] >= '0' && w[0] <= '9') {
        char *end;
        *b = strtoul(w, &end, 0);
        return *end == 0 && *b <= 0xFFFF;
    }
    while (*w) {
        for (k = 0; *w && *w != '+'; w++)
            if (k < 15) part[k++] = *w;
        part[k] = 0;
        if (*w == '+') w++;
        for (i = 0; i < sizeof null_pad_names / sizeof null_pad_names[0]; i++)
            if (strcmp(part, null_pad_names[i].name) == 0) break;
        if (i == sizeof null_pad_names / sizeof null_pad_names[0]) return 0;
        *b |= null_pad_names[i].bit;
    }
    return 1;
}

/* Reads a script; the number of lines, or -1 (printed) when it cannot be read. */
int kh1_null_pad_load(const char *path) {
    FILE *f = fopen(path, "r");
    char s[256], w[64];
    int ln = 0, n = 0, i, k;
    if (!f) {
        fprintf(stderr, "kh1-host: KH1_HOST_PAD=%s: cannot open it\n", path);
        return -1;
    }
    while (fgets(s, sizeof s, f)) {
        NullPadLine L;
        char *end;
        ln++;
        i = 0;
        if (!word(s, &i, w, sizeof w)) continue;
        L.frame = strtoul(w, &end, 0);
        if (*end) return fclose(f), bad(path, ln, "not a frame number", w) - 1;
        if (n && L.frame < null_pad_lines[n - 1].frame)
            return fclose(f), bad(path, ln, "lines out of frame order", w) - 1;
        if (!word(s, &i, w, sizeof w)) return fclose(f), bad(path, ln, "no buttons", s) - 1;
        L.end = 0;
        L.wa = L.wv = 0;
        if (strcmp(w, "end") == 0) { /* 0.0.46 */
            if (word(s, &i, w, sizeof w)) return fclose(f), bad(path, ln, "end takes nothing after it", w) - 1;
            L.buttons = 0;
            L.out = L.go = L.wait = 0;
            L.vm = L.summon = -1;
            L.end = 1;
            for (k = 0; k < 4; k++) L.stick[k] = 128;
            null_pad_lines = realloc(null_pad_lines, (n + 1) * sizeof *null_pad_lines);
            null_pad_lines[n++] = L;
            continue;
        }
        if (!buttons(w, &L.buttons, &L.out)) return fclose(f), bad(path, ln, "not a button", w) - 1;
        L.go = 0;
        L.vm = -1;
        L.wait = 0;
        L.summon = -1;
        L.fx = 0;
        {
            int j = i;
            if (word(s, &j, w, sizeof w) && (strcmp(w, "waitplayer") == 0 || strcmp(w, "waittitle") == 0 ||
                                                      strcmp(w, "waitslots") == 0 || strcmp(w, "waitcard") == 0)) {
                L.wait = strcmp(w, "waittitle") == 0 ? 2 : strcmp(w, "waitslots") == 0 ? 3 : strcmp(w, "waitcard") == 0 ? 4 : 1;
                if (word(s, &j, w, sizeof w)) return fclose(f), bad(path, ln, "the wait steps take nothing after them", w) - 1;
                for (k = 0; k < 4; k++) L.stick[k] = 128;
                null_pad_lines = realloc(null_pad_lines, (n + 1) * sizeof *null_pad_lines);
                null_pad_lines[n++] = L;
                continue;
            }
            j = i;
            if (word(s, &j, w, sizeof w) && strcmp(w, "waitword") == 0) { /* wm-native: waitword ADDR VALUE */
                char *e2;
                if (!word(s, &j, w, sizeof w)) return fclose(f), bad(path, ln, "waitword ADDR VALUE", s) - 1;
                L.wa = (u32)strtoul(w, &e2, 0);
                if (*e2 || L.wa < 0x6A0000u || L.wa > 0x1FFFFFCu || (L.wa & 3))
                    return fclose(f), bad(path, ln, "waitword: ADDR a word of the memory map (0x6A0000-0x1FFFFFC)", w) - 1;
                if (!word(s, &j, w, sizeof w)) return fclose(f), bad(path, ln, "waitword ADDR VALUE", s) - 1;
                L.wv = (u32)strtoul(w, &e2, 0);
                L.wait = 5;
                for (k = 0; k < 4; k++) L.stick[k] = 128;
                null_pad_lines = realloc(null_pad_lines, (n + 1) * sizeof *null_pad_lines);
                null_pad_lines[n++] = L;
                continue;
            }
            j = i;
            if (word(s, &j, w, sizeof w) && strcmp(w, "summon") == 0) {
                char *e2;
                if (!word(s, &j, w, sizeof w)) return fclose(f), bad(path, ln, "summon N", s) - 1;
                L.summon = (int)strtoul(w, &e2, 0);
                if (*e2 || L.summon > 5) return fclose(f), bad(path, ln, "summon N: N 0-5", w) - 1;
                for (k = 0; k < 4; k++) L.stick[k] = 128;
                null_pad_lines = realloc(null_pad_lines, (n + 1) * sizeof *null_pad_lines);
                null_pad_lines[n++] = L;
                continue;
            }
            j = i;
            if (word(s, &j, w, sizeof w) && strcmp(w, "fx") == 0) { /* fx pointlight R | fx grid I N | fx lens A B */
                char w2[32], w3[32];
                if (!word(s, &j, w, sizeof w) || !word(s, &j, w2, sizeof w2))
                    return fclose(f), bad(path, ln, "fx pointlight R | fx grid I N | fx lens A B", s) - 1;
                L.fx = strcmp(w, "pointlight") == 0 ? 1 : strcmp(w, "grid") == 0 ? 2 : strcmp(w, "lens") == 0 ? 3 :
                       strcmp(w, "place") == 0 ? 4 : strcmp(w, "parts") == 0 ? 5 : 0;
                if (!L.fx) return fclose(f), bad(path, ln, "fx: pointlight, grid, lens, place or parts", w) - 1;
                L.fa = (float)strtod(w2, 0);
                L.fm = (u32)strtoul(w2, 0, 0);
                L.fb = word(s, &j, w3, sizeof w3) ? (float)strtod(w3, 0) : 0.0f;
                L.fc = word(s, &j, w3, sizeof w3) ? (float)strtod(w3, 0) : 0.0f;
                for (k = 0; k < 4; k++) L.stick[k] = 128;
                null_pad_lines = realloc(null_pad_lines, (n + 1) * sizeof *null_pad_lines);
                null_pad_lines[n++] = L;
                continue;
            }
            j = i;
            if (word(s, &j, w, sizeof w) && strcmp(w, "goto") == 0) {
                char *e2;
                L.go = 1;
                L.gr = 16.0f;
                L.gx = L.gz = 0.0f;
                for (k = 0; k < 4; k++) L.stick[k] = 128;
                if (!word(s, &j, w, sizeof w)) return fclose(f), bad(path, ln, "goto X Z [R]", s) - 1;
                if (strcmp(w, "vm") == 0) {
                    if (!word(s, &j, w, sizeof w)) return fclose(f), bad(path, ln, "goto vm K [R]", s) - 1;
                    L.vm = (int)strtoul(w, &e2, 0);
                    if (*e2 || L.vm >= 32) return fclose(f), bad(path, ln, "goto vm K [R]: K 0-31", w) - 1;
                } else {
                    L.gx = (float)strtod(w, &e2);
                    if (!word(s, &j, w, sizeof w)) return fclose(f), bad(path, ln, "goto X Z [R]", s) - 1;
                    L.gz = (float)strtod(w, &e2);
                }
                if (word(s, &j, w, sizeof w)) L.gr = (float)strtod(w, &e2);
                null_pad_lines = realloc(null_pad_lines, (n + 1) * sizeof *null_pad_lines);
                null_pad_lines[n++] = L;
                continue;
            }
        }
        for (k = 0; k < 4; k++) {
            L.stick[k] = 128;
            if (word(s, &i, w, sizeof w)) {
                unsigned long v = strtoul(w, &end, 0);
                if (*end || v > 255) return fclose(f), bad(path, ln, "not a stick value (0-255)", w) - 1;
                L.stick[k] = v;
            } else if (k) {
                return fclose(f), bad(path, ln, "give all four sticks or none", s) - 1;
            } else {
                for (k = 1; k < 4; k++) L.stick[k] = 128;
                break;
            }
        }
        if (word(s, &i, w, sizeof w)) return fclose(f), bad(path, ln, "more than four sticks", w) - 1;
        null_pad_lines = realloc(null_pad_lines, (n + 1) * sizeof *null_pad_lines);
        null_pad_lines[n++] = L;
    }
    fclose(f);
    null_pad_n = n;
    return n;
}

/* KH1_HOST_FORK (host/null/main.c): a forked run goes on with another script from this frame */
int kh1_null_pad_reload(const char *path) {
    null_pad_n = 0;
    null_pad_none = 0;
    return kh1_null_pad_load(path);
}

/* a wait line's condition: 1 the field has a player; 2 the title menu (dktitle.x func_00f228c8's state
 * D_00F2C708 27, NEW GAME / LOAD) is up and its fade done (D_002BC07C 128), so CIRCLE is taken.
 * Before that the title's logo (state 26) takes any button and the menu's CIRCLEs are dropped, and the
 * Vita gets there 1,000-3,000 frames later than the host, varying run to run; 3 the load screen's slot list
 * is open (menu/loadmenu.c's step D_006437DC 19): the Vita's card reads before it take longer, and presses
 * meant for the list were lost while its "checking the memory card" step still ran; 4 the load screen's port
 * window has seen a card in slot 1 (D_00425C28[0].x0 not 3, menu/loadframe.c func_0022b410): CIRCLE on the
 * port before that opens the "no memory card" box instead of the card */
static int waited(const NullPadLine *L) {
    int kind = L->wait;
    const char *o;
    if (kind == 5) return *(const u32 *)(kh1_memmap + L->wa - 0x6A0000) == L->wv;
    if (kind == 1) return D_002E26A0[0] != 0;
    if (kind == 3) return D_006437DC == 19;
    if (kind == 4) return D_00425C28[0].x0 != 3;
    o = PlatOvlCurrent();
    return o && strcmp(o, "dktitle.x") == 0 && *(const s32 *)(kh1_memmap + 0xF2C708 - 0x6A0000) == 27 && D_002BC07C == 128;
}

/* the line that holds at this frame (0: before the first, or no script: connected, nothing) */
static const NullPadLine *now(void) {
    static const NullPadLine idle = { 0, 0, 0, { 128, 128, 128, 128 }, 0, 0, 0, 0, -1, 0, -1 };
    static unsigned long held; /* the frames wait lines held the script's clock */
    static int waiting;        /* the last wait line that held it (1-based), for the trace */
    unsigned long fr = kh1_host_frame();
    int lo = 0, hi;
    if (null_pad_n < 0) {
#ifdef KH1_VITA
        const char *s = kh1_vita_pad_script;
#else
        const char *s = getenv("KH1_HOST_PAD");
#endif
        null_pad_n = 0;
        if (s && strcmp(s, "none") == 0)
            null_pad_none = 1;
        else if (s && *s && kh1_null_pad_load(s) < 0)
#ifdef KH1_VITA
            null_pad_n = 0; /* the Vita's own controls (the log says why) */
#else
            exit(2);
#endif
    }
    hi = null_pad_n;
    fr -= held;
    /* the last line with frame <= fr */
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (null_pad_lines[mid].frame <= fr) lo = mid + 1;
        else hi = mid;
    }
    /* 2026-11-14 (kh1_host_vblank, a hook that stands for several vblanks; kh1_pad_step_lines is set by a vbpat
     * pattern or gametime=2): the frame count may then move by more than the vblanks a step waits for, and a press two
     * frames long would never be read.  After such a jump of one hook (up to 8 frames: more is a stretch with no
     * reads, a load) the script moves on one line a step, so every line is read at least once.  Off otherwise */
    if (kh1_pad_step_lines) {
        static unsigned long seen_fr;
        static int seen_lo = -1, limit = -1;
        unsigned long raw = kh1_host_frame();
        if (raw != seen_fr) {
            unsigned long d = raw - seen_fr;
            limit = seen_lo >= 0 && d > (unsigned long)D_002BBE0C + 1 && d <= 8 && lo > seen_lo + 1 ? seen_lo + 1 : -1;
            seen_fr = raw;
        }
        if (limit >= 0 && lo > limit) lo = limit;
        seen_lo = lo;
    }
    if (lo && null_pad_lines[lo - 1].wait && !waited(&null_pad_lines[lo - 1])) {
        /* not there yet: the script's time stays at the wait line's frame */
        static const char *const what[] = { "", "player", "title menu", "slot list", "card", "word" };
        if (kh1_host_trace && waiting != lo)
            printf("kh1-host: pad waits for the %s from frame %lu\n", what[null_pad_lines[lo - 1].wait], kh1_host_frame());
        waiting = lo;
        held = kh1_host_frame() - null_pad_lines[lo - 1].frame;
    } else if (waiting > 0) {
        if (kh1_host_trace) printf("kh1-host: pad wait over at frame %lu\n", kh1_host_frame());
        waiting = -waiting; /* once a line: the next wait line has another index */
    }
    return lo ? &null_pad_lines[lo - 1] : &idle;
}

/* 0.0.46: 1 once the script has reached an end line */
int kh1_null_pad_ended(void) { return now()->end; }

static void trace(const NullPadLine *L) {
    unsigned i;
    if (kh1_host_trace < 1 || (L->out == null_pad_last_out && (L->out || L->buttons == null_pad_last_buttons)))
        return;
    null_pad_last_out = L->out;
    null_pad_last_buttons = L->buttons;
    printf("kh1-host: pad %lu ", kh1_host_frame());
    if (L->out) {
        printf("out\n");
        return;
    }
    if (!L->buttons) printf("-");
    for (i = 0; i < sizeof null_pad_names / sizeof null_pad_names[0]; i++)
        if (L->buttons & null_pad_names[i].bit)
            printf("%s%s", (L->buttons & (null_pad_names[i].bit - 1)) ? "+" : "", null_pad_names[i].name);
    printf("\n");
}

int PlatDbcInit(void) { return 0; }
int PlatPadInit(int mode) { return 0; }
int PlatPadCreateSocket(void *param, void *addr) { return 0; }
/* 1 (stable) while a pad is in, 0 with none or pulled out */
int PlatPadGetState(int socket) {
    const NullPadLine *L = now();
    if (null_pad_none) return 0;
    trace(L);
    return L->out ? 0 : 1;
}
/* a DualShock 2's: every digital button and both sticks (byte 2's low bits: func_0011f668 reads
 * the sticks when they are 0xF) */
int PlatPadGetButtonProfile(int socket, void *profile) {
    u8 *p = profile;
    if (null_pad_none || now()->out) return -1;
    p[0] = p[1] = p[2] = p[3] = 0xFF;
    return 4;
}
/* the left stick for a goto line (session 136): of 64 ways round, the one the game's own turn
 * (camera/view.c func_00124d58: the camera's angle D_004F77E0, as plact.c func_00124e08 applies it to
 * the stick of padread.c func_0011f370) sends closest to the point */
static void steer(const NullPadLine *L, u8 *data) {
    static const NullPadLine *last;
    static int moving;
    const float *pos = (const float *)(D_002E26A0[0] + 0x10);
    float gx = L->gx, gz = L->gz, dx, dz, best = -2.0f, d;
    float v[4] __attribute__((aligned(16))), out[4] __attribute__((aligned(16)));
    int k, bk = 0;
    if (!D_002E26A0[0]) { /* no player (a room change, session 140): stand still */
        data[4] = data[5] = 128;
        return;
    }
    if (L->vm >= 0) {
        const u8 *e = L->vm < D_0039A570 ? (const u8 *)D_0038D170[L->vm].obj : 0;
        if (!e) { /* no such VM or no entity (yet): stand still */
            data[4] = data[5] = 128;
            return;
        }
        gx = ((const float *)(e + 0x10))[0];
        gz = ((const float *)(e + 0x10))[2];
    }
    dx = gx - pos[0];
    dz = gz - pos[2];
    d = sqrtf(dx * dx + dz * dz);
    if (L != last) {
        last = L;
        moving = 0;
        if (kh1_host_trace >= 1)
            printf("kh1-host: pad %lu goto %.1f %.1f from %.1f %.1f %.1f\n", kh1_host_frame(), gx, gz,
                   pos[0], pos[1], pos[2]);
    }
    if (d <= L->gr) {
        if (moving && kh1_host_trace >= 1)
            printf("kh1-host: pad %lu at %.1f %.1f %.1f\n", kh1_host_frame(), pos[0], pos[1], pos[2]);
        moving = 0;
        data[4] = data[5] = 128;
        return;
    }
    moving = 1;
    for (k = 0; k < 64; k++) {
        float c;
        v[0] = sinf(k * 0.0981747704f);
        v[1] = 0.0f;
        v[2] = -cosf(k * 0.0981747704f); /* the stick's y: up is negative */
        v[3] = 0.0f;
        func_00124d58(v, out, D_004F77E0, 0.0f);
        c = (out[0] * dx + out[2] * dz) / d;
        if (c > best) best = c, bk = k;
    }
    data[4] = (u8)(128.0f + 127.0f * sinf(bk * 0.0981747704f));
    data[5] = (u8)(128.0f - 127.0f * cosf(bk * 0.0981747704f));
}

/* with KH1_HOST_POS (2026-11-04): when the field's script VMs change (a room's arrival), one line a VM:
 * K, id, its script's address and pc, its entity's position: what a goto vm K line needs, and which
 * VM runs a script found in a room file (the address less the "loaded ROOM.ard ... at" one) */
static void vm_trace(unsigned long f) {
    static u32 seen;
    u32 h = (u32)D_0039A570;
    int k;
    for (k = 0; k < D_0039A570 && k < 32; k++) h = h * 31u + (u32)(unsigned long)D_0038D170[k].code;
    if (h == seen) return;
    seen = h;
    for (k = 0; k < D_0039A570 && k < 32; k++) {
        const VmRec *v = &D_0038D170[k];
        const float *e = v->obj ? (const float *)((const u8 *)v->obj + 0x10) : 0;
        printf("kh1-host: vm %lu %d id %x code %p pc %d", f, k, v->x0, (void *)v->code, v->pc);
        if (e) printf(" at %.1f %.1f %.1f", e[0], e[1], e[2]);
        printf("\n");
    }
}

#ifndef KH1_VITA
/* KH1_HOST_COLL=FRAME (2026-11-04): at that frame write the room's collision to coll/tris.bin and
 * coll/verts.bin (what tools/host/collmap.py dump reads with gdb, which qemu-user cannot run) */
extern u8 *D_002A6238; /* the triangles, 20 bytes each (tools/host/collmap.py) */
extern s32 D_002A6258; /* how many */
extern u8 *D_002A624C; /* the vertices, 12 bytes each */
int mkdir(const char *, unsigned);
unsigned long fwrite(const void *, unsigned long, unsigned long, FILE *);
static void coll_dump(unsigned long f) {
    static long at = -1;
    FILE *o;
    int k, nv = 0;
    if (at == -1) {
        const char *s = getenv("KH1_HOST_COLL");
        at = s ? (long)strtoul(s, 0, 0) : 0;
    }
    if (!at || f < (unsigned long)at || !D_002A6238 || !D_002A624C) return;
    at = 0;
    for (k = 0; k < D_002A6258; k++) {
        const s16 *v = (const s16 *)(D_002A6238 + 20 * k);
        int i;
        for (i = 0; i < 4; i++) if (v[i] >= nv) nv = v[i] + 1;
    }
    mkdir("coll", 0755);
    if ((o = fopen("coll/tris.bin", "wb"))) fwrite(D_002A6238, 20, D_002A6258, o), fclose(o);
    if ((o = fopen("coll/verts.bin", "wb"))) fwrite(D_002A624C, 12, nv, o), fclose(o);
    printf("kh1-host: coll %lu: %d triangles, %d vertices in coll/\n", f, D_002A6258, nv);
}
#else
#define coll_dump(f) ((void)0)
#endif

/* KH1_HOST_POS=N (session 140): print the player's position every N frames, to plan and check
 * goto lines without gdb */
static void pos_trace(void) {
    static int every = -1;
    static unsigned long last;
    unsigned long f = kh1_host_frame();
    const float *pos;
    coll_dump(f);
    if (every < 0) {
        const char *s = getenv("KH1_HOST_POS");
        every = 0;
        while (s && *s >= '0' && *s <= '9') every = every * 10 + *s++ - '0';
    }
    if (!every || (last && f < last + every) || !D_002E26A0[0]) return;
    last = f;
    pos = (const float *)(D_002E26A0[0] + 0x10);
    printf("kh1-host: pos %lu %.1f %.1f %.1f\n", f, pos[0], pos[1], pos[2]);
    vm_trace(f);
}

/* FRAME BUTTONS summon N (2026-11-06): starts summon N (0-5: Dumbo, Bambi, Genie, Tinker Bell, Mushu, Simba; the order of D_00304B00's names) the way the
 * command menu's Summon list does (obj/plctl.nostrict.c func_0013e638's event 6: func_0013bb60 with the
 * player), once, when the line is reached with a player in the field. It skips the list's own test
 * (game/summon.c func_0013a910: the summon learnt, MP, battle mode, the party there), whose answer it
 * prints, so a run can reach a summon's overlay (xs_*.x) without a pad route into a fight */
s32 func_0013a910(s32 n);
void func_0013bb60(void *o, s32 n);
extern s32 D_00304B00[]; /* the summons' names (game/summon.c) */
static void summon(const NullPadLine *L) {
    static const NullPadLine *done;
    if (L == done || !D_002E26A0[0]) return;
    done = L;
    printf("kh1-host: pad %lu summon %d (%s): the command menu would %s it\n", kh1_host_frame(), L->summon,
           (const char *)(unsigned long)D_00304B00[L->summon], func_0013a910(L->summon) ? "allow" : "not allow");
    func_0013bb60(D_002E26A0[0], L->summon);
}

/* FRAME BUTTONS fx ... (2026-11-09, natp-rest: docs/native-plan.md "Stages 2 and 3: the rest"): the effects that select
 * renderer A's rare VU1 programs, started once the way the field VM's library calls start them, so a run can check
 * those programs without a route to the event that uses them:
 *   fx pointlight R  a light record of kind 3 (gfx/light.c func_001226f0, as vm_lib.c func_001ce9b0 / func_001ceac0
 *                    make one) at the player, radius R, colour (128, 96, 64, 1): while it lives the map draws with P6
 *   fx grid I N      map layer I faded in over N frames (gfx/grideff.c func_00108650, vm_lib.c func_001d9880): its
 *                    batches draw with P7 meanwhile
 *   fx lens A B      the lens bulge (gfx/sceneeff.c func_00104268, vm_lib.nofill.c): P8 every frame after */
typedef struct { s32 kind; u32 flags; s32 c; f32 radius; f32 pos[4], dir[4], col[4]; } NullLight;
NullLight *func_001226f0(s32 a, s32 b, s32 c);
void func_00108650(s32 i, s32 n);
void func_00104268(f32 a, f32 b);
static u32 fx_parts; /* (fx parts: the mask, bit 30 once set) */
static void fx_parts_put(void) {
    u8 *o = (u8 *)D_002E26A0[0];
    if (!(fx_parts >> 30 & 1) || !o) return;
    *(u32 *)(o + 0x394) = fx_parts & ~(3u << 30);
    if (fx_parts >> 31) *(u64 *)(o + 0x370) |= 1ull << 49;
}
static void fx(const NullPadLine *L) {
    static const NullPadLine *done;
    if (L == done || !D_002E26A0[0]) return;
    done = L;
    if (L->fx == 1) {
        NullLight *e = func_001226f0(3, 0, 0);
        const float *p = (const float *)(D_002E26A0[0] + 0x10);
        if (e) {
            e->pos[0] = p[0];
            e->pos[1] = p[1] - 100.0f;
            e->pos[2] = p[2];
            e->pos[3] = 1.0f;
            e->radius = L->fa;
            e->col[0] = 128.0f;
            e->col[1] = 96.0f;
            e->col[2] = 64.0f;
            e->col[3] = 1.0f; /* (as the VM's: func_001ce9b0 sets all four to 1; P6 reads w, vu1_draw_rest.h) */
        }
        printf("kh1-host: pad %lu fx pointlight %.0f at %.1f %.1f %.1f: %s\n", kh1_host_frame(), L->fa, p[0], p[1], p[2],
               e ? "made" : "no free light record");
    } else if (L->fx == 5) {
        /* fx parts MASK (2026-12-08, docs/gs-clut-readback.md "Stealth Sneak"): the player's part mask o->x394, which
         * the object scripts' commands 136 / 137 set (obj/damage.c), so the parts it names draw with renderer B's P19 /
         * P20 (the screen-mapped texture) as the Deep Jungle chameleon's parts do in its fight (tz12).
         * MASK's bit 31 also sets o->x370 bit 49 (func_00136428 then skips the box test, so no 0x100: P20, not P19),
         * and the two are set again every frame from then on (the game's own scripts may change them) */
        u32 m = L->fm;
        fx_parts = m | 1u << 30; /* (bit 30: set) */
        printf("kh1-host: pad %lu fx parts %08x\n", kh1_host_frame(), m);
    } else if (L->fx == 4) {
        /* fx place X Y Z (2026-12-02, docs/black-after-scenes.md "Wonderland, 0.0.245"): the player's position and
         * the copies of it nanwatch saw (0x10, 0x50, 0x100, 0x260, 0x2e0, 0x320) set, to stand where a Vita log says */
        static const u32 offs[] = { 0x10, 0x50, 0x100, 0x260, 0x2e0, 0x320 };
        u32 i;
        for (i = 0; i < sizeof offs / sizeof offs[0]; i++) {
            float *q = (float *)(D_002E26A0[0] + offs[i]);
            q[0] = L->fa;
            q[1] = L->fb;
            q[2] = L->fc;
        }
        printf("kh1-host: pad %lu fx place %g %g %g\n", kh1_host_frame(), L->fa, L->fb, L->fc);
    } else if (L->fx == 2) {
        func_00108650((s32)L->fa, (s32)L->fb);
        printf("kh1-host: pad %lu fx grid %d %d\n", kh1_host_frame(), (int)L->fa, (int)L->fb);
    } else {
        func_00104268(L->fa, L->fb);
        printf("kh1-host: pad %lu fx lens %g %g\n", kh1_host_frame(), L->fa, L->fb);
    }
}

void kh1_sceneskip_pad(u8 *data); /* host/port/sceneskip.c */
int PlatPadRead(int socket, u8 *data) {
    const NullPadLine *L = now();
    kh1_room_warp_poll(); /* 0.0.47: the Destiny Islands start (host/null/room.c) */
    pos_trace();
    if (null_pad_none || L->out) {
        data[0] = data[1] = 0xFF;
        return -1;
    }
    data[0] = ~L->buttons & 0xFF;
    data[1] = (~L->buttons >> 8) & 0xFF;
    data[2] = L->stick[0];
    data[3] = L->stick[1];
    data[4] = L->stick[2];
    data[5] = L->stick[3];
    if (L->go) steer(L, data);
    if (L->summon >= 0) summon(L);
    if (L->fx) fx(L);
    fx_parts_put();
    { /* 0.0.49 (host/null/room.c): the left stick pushed, for the Destiny Islands start's jump */
        int dx = (int)data[4] - 128, dy = (int)data[5] - 128;
        kh1_room_warp_stick(dx * dx + dy * dy > 40 * 40);
    }
#ifndef KH1_VITA
    kh1_sceneskip_pad(data); /* KH1_HOST_SKIPSCENES=1: START skips a cutscene (host/port/sceneskip.c; the Vita's pad.c
                              * calls it after this) */
#endif
    return 6;
}
int PlatVibSetActParam(int socket, int psize, u8 *profile, int dsize, void *data) { return 0; }
#ifndef KH1_VITA
/* the free camera (platform/pad.h): none on the host (its pad scripts turn the camera with L2 / R2) */
int PlatCamStick(f32 *yaw, f32 *pitch) {
    *yaw = *pitch = 0.0f;
    return 0;
}
#endif
