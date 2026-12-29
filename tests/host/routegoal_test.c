/* #407: a test route's goal (host/null/room.c, config.txt goal=, docs/autopilot-routes.md "Each route's goal").  room.c alone,
 * with stand-ins for the game symbols it names, polled once a "frame" as the pad's read polls it, then the stop as
 * host/vita/main.c makes it.  Every run is a child process (room.c keeps where it was); all its kh1-goal lines and the
 * stop's answer are compared.
 *
 * A run is written as steps, FRAME and what happens there:
 *   F>W,R  a change to world W room R is asked for (by another entrance each time) and the old player is gone
 *   F+     the player is there
 *   F!     a Gummi flight is set up
 *   F~     600 events start and end, one a frame: more kh1-facts lines than a run may print
 *   F#     the game hangs: no more polls, the vblanks go on
 *
 *   routegoal_test                    the runs below
 *   routegoal_test --routes < LIST    autopilot/config.json's own goals, a line "ROUTE FRAMES GOAL" each: a run that is at
 *                                     each place for exactly its frames meets the goal; a frame late at one of them, a
 *                                     frame early away from it, or never there, it does not
 *   routegoal_test --run GOAL RUN STOP   one run's kh1-goal lines, as the log has them (for hw.game's HW_FAIL_RE) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include "common.h"
#include "data/bss_0064_typed.h"
#include "platform/room.h"

/* the game's, as far as room.c names it */
u8 D_003F8380[KH1_ROOM_SAVE_BYTES], D_003F9F80[0x400], D_004E4528[16 * 0x4C];
static f32 player[16];
u8 *D_002E26A0[3];
char wm_D_00F87E88[21 * 0x58]; /* (wm.x's course table and loaded start event, wmev=: weak in room.c, which macOS does not link unmet) */
s32 wm_D_01080988;
s32 D_002BC128, D_002BC130, D_002BCDA8, D_006437DC, D_006437C0, D_003F720C, D_003F73A4, D_0037A378;
Dir40 *D_006450C0[99];
Save3C D_00645250[99];
void func_00112bb8(s32 e) { (void)e; }
void func_00112b48(s32 w, s32 r, s32 a, s32 e) { (void)w, (void)r, (void)a, (void)e; }
s32 func_00111660(s32 w, s32 r) { (void)w, (void)r; return 0; }
static u32 frame;
unsigned long kh1_host_frame(void) { return frame; }

static int play(const char *goal, const char *s, u32 stop) {
    int hung = 0, flips = 0, r;
    if (goal) kh1_room_goal_set(goal);
    for (frame = 1; frame < stop; frame++) {
        char *e;
        while (*s && strtoul(s, &e, 10) == frame) {
            switch (*e++) {
            case '>':
                D_002BC128 = (s32)strtol(e, &e, 10);
                D_002BC130 = (s32)strtol(e + 1, &e, 10);
                D_002BCDA8++;
                D_002E26A0[0] = 0;
                break;
            case '+': D_002E26A0[0] = (u8 *)player; break;
            case '!': kh1_room_goal_flight(); break;
            case '~': flips = 1200; break;
            case '#': hung = 1; break;
            default: fprintf(stderr, "routegoal_test: a step that is none: %s\n", s); exit(9);
            }
            for (s = e; *s == ' ';) s++;
        }
        if (flips) flips--, D_0037A378 ^= 2;
        if (!hung) kh1_room_warp_poll();
    }
    r = kh1_room_goal_stop(); /* (in the vblank hook: before that frame's pad read) */
    fflush(stdout);
    return r;
}

static char got[4096]; /* a run's kh1-goal lines, without that word, joined by | */
static int run(const char *goal, const char *steps, u32 stop) {
    char line[1024];
    int p[2], st = 0;
    FILE *f;
    pid_t pid;
    fflush(stdout);
    if (pipe(p) || (pid = fork()) < 0) { perror("routegoal_test"); exit(9); }
    if (!pid) {
        struct rlimit none = { 0, 0 };
        setrlimit(RLIMIT_CORE, &none); /* a run that crashes answers 99 and leaves no core file in the checkout */
        dup2(p[1], 1);
        close(p[0]);
        close(p[1]);
        _exit(play(goal, steps, stop));
    }
    close(p[1]);
    got[0] = 0;
    f = fdopen(p[0], "r");
    while (fgets(line, sizeof line, f))
        if (strncmp(line, "kh1-goal: ", 10) == 0) {
            line[strcspn(line, "\n")] = 0;
            snprintf(got + strlen(got), sizeof got - strlen(got), "%s%s", got[0] ? "|" : "", line + 10);
        }
    fclose(f);
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 99;
}

static int runs, fails;
static void want(const char *name, const char *goal, const char *steps, u32 stop, const char *lines) {
    int r = run(goal, steps, stop), missed = strstr(lines, "missed: ") != 0;
    runs++;
    if (strcmp(got, lines) == 0 && r == missed) return;
    fails++;
    fprintf(stderr, "routegoal_test: %s\n  goal %s, run %s, stop %u\n  said   %s (answer %d)\n  wanted %s (answer %d)\n", name,
            goal ? goal : "(none)", steps, (unsigned)stop, got, r, lines, missed);
}

#define TT "3,0@3600-6900"
#define DC "2,0@3600-3900;2,3@10800-11400"
#define DC1 "frame 3435: 2,0@3600-3900 reached|"
static void table(void) {
    static const char *const bad[] = {
        "", "3", "3,", ",0", "3.0", "3,0,0", "3, 0", " 3,0", "3,0 ", "-3,0", "flihgt", "Flight", "flights", "flight,0", "3,0;",
        ";3,0", "3,0;;3,1", "3,0@", "3,0@x", "3,0@3600-", "3,0@-6900", "3,0@6900-3600", "3,0@3600-6900-7000",
        "3,0@3600,6900", "3,0@3600-6900 3,1", "1234567890,0", "3,0@1234567890", "3,0;1,1;1,2;1,3;1,4;1,5;1,6;1,7;1,8"
    };
    u32 i;
    want("without the key nothing is said", 0, "2838>3,0 2926+ 7107!", 7000, "");
    want("there for the whole window", TT, "2530>1,1 2598+ 2838>3,0 2926+", 7000,
         "frame 2926: " TT " reached|met: " TT);
    want("never there", TT, "2530>8,7 2598+", 7000, "missed: " TT " (never reached)");
    want("the change asked for, no player", TT, "2530>8,7 2598+ 2838>3,0", 7000, "missed: " TT " (never reached)");
    want("the title only", TT, "", 7000, "missed: " TT " (never reached)");
    want("there on the first frame", TT, "3500>3,0 3600+", 7000, "frame 3600: " TT " reached|met: " TT);
    want("a frame late", TT, "3500>3,0 3601+", 7000,
         "frame 3601: " TT " reached|missed: " TT " (there from frame 3601 to 6999)");
    want("away after the last frame", TT, "2838>3,0 2926+ 6901>3,9 6910+", 7000, "frame 2926: " TT " reached|met: " TT);
    want("away on the last frame", TT, "2838>3,0 2926+ 6900>3,9 6910+", 7000,
         "frame 2926: " TT " reached|missed: " TT " (there from frame 2926 to 6899)");
    want("away before the window and back in it", TT, "2838>3,0 2926+ 3000>3,9 3010+ 4000>3,0 4010+", 7000,
         "frame 2926: " TT " reached|missed: " TT " (there from frame 4010 to 6999)");
    want("away before the window and back in time", TT, "2838>3,0 2926+ 3000>3,9 3010+ 3100>3,0 3110+", 7000,
         "frame 2926: " TT " reached|met: " TT);
    want("there for the window, and again later", TT, "2838>3,0 2926+ 6950>3,9 6960+ 6970>3,0 6980+", 7000,
         "frame 2926: " TT " reached|met: " TT);
    want("the room loaded again in the window", TT, "2838>3,0 2926+ 5000>3,0 5010+", 7000,
         "frame 2926: " TT " reached|missed: " TT " (there from frame 5010 to 6999)");
    want("another room of the world, the room's number elsewhere", TT, "2838>3,1 2926+ 3000>1,0 3010+", 7000,
         "missed: " TT " (never reached)");
    want("the run stops in the window", TT, "2838>3,0 2926+", 6000,
         "frame 2926: " TT " reached|missed: " TT " (there from frame 2926 to 5999)");
    want("two places, both", DC, "3373>2,0 3435+ 7625>2,3 7669+ 11589>1,0 11695+", 12500,
         DC1 "frame 7669: 2,3@10800-11400 reached|met: " DC);
    want("two places, the second missed", DC, "3373>2,0 3435+", 12500,
         DC1 "missed: 2,3@10800-11400 (never reached)");
    want("two places, both missed", DC, "3373>2,0 3435+ 3800>2,3 3810+ 11000>1,0", 12500,
         DC1 "frame 3810: 2,3@10800-11400 reached|missed: 2,0@3600-3900 (there from frame 3435 to 3799); "
         "2,3@10800-11400 (there from frame 3810 to 10999)");
    want("without frames a short stay will do", "1,3;2,0", "2838>1,3 2906+ 4152>2,0 4214+ 4548>2,3 4592+", 5000,
         "frame 2906: 1,3 reached|frame 4214: 2,0 reached|met: 1,3;2,0");
    want("without frames, never there", "1,3;2,0", "2838>1,3 2906+", 5000, "frame 2906: 1,3 reached|missed: 2,0 (never reached)");
    want("one frame, there at it", "3,0@3600", "2838>3,0 2926+ 3601>3,9", 7000, "frame 2926: 3,0@3600 reached|met: 3,0@3600");
    want("one frame, away at it", "3,0@3600", "2838>3,0 2926+ 3600>3,9", 7000,
         "frame 2926: 3,0@3600 reached|missed: 3,0@3600 (there from frame 2926 to 3599)");
    want("the flight", "flight@7200-8100", "2530>8,7 2598+ 7107! 8647!", 9000,
         "frame 7107: flight@7200-8100 reached|met: flight@7200-8100");
    want("no flight (#403)", "flight@7200-8100", "2530>8,7 2598+", 9000, "missed: flight@7200-8100 (never reached)");
    want("a flight over in the window", "flight@7200-8100", "2530>8,7 2598+ 7107! 8000>3,0 8050+", 9000,
         "frame 7107: flight@7200-8100 reached|missed: flight@7200-8100 (there from frame 7107 to 7999)");
    want("the flight leaves the room", "8,7@2600-7200", "2530>8,7 2598+ 7107!", 9000,
         "frame 2598: 8,7@2600-7200 reached|missed: 8,7@2600-7200 (there from frame 2598 to 7106)");
    want("a hang before the room", TT, "2530>1,1 2598+ 2700#", 7000, "missed: " TT " (never reached)");
    want("a hang in the room", TT, "2838>3,0 2926+ 3100#", 7000,
         "frame 2926: " TT " reached|missed: " TT " (there from frame 2926 to 3099)");
    want("the facts' lines used up", TT, "100~ 2838>3,0 2926+", 7000, "frame 2926: " TT " reached|met: " TT);
    want("eight places", "1,1;1,2;1,3;1,4;1,5;1,6;1,7;12,34", "10>1,1 11+ 20>1,2 21+ 30>1,3 31+ 40>1,4 41+ 50>1,5 51+ 60>1,6 61+ "
         "70>1,7 71+ 80>12,34 81+", 100, "frame 11: 1,1 reached|frame 21: 1,2 reached|frame 31: 1,3 reached|"
         "frame 41: 1,4 reached|frame 51: 1,5 reached|frame 61: 1,6 reached|frame 71: 1,7 reached|frame 81: 12,34 reached|"
         "met: 1,1;1,2;1,3;1,4;1,5;1,6;1,7;12,34");
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) { /* missed wherever the run goes; said at once and at the stop */
        char one[512], two[1024];
        snprintf(one, sizeof one, "missed: goal=%s cannot be read: W,R or flight, each alone or with @FIRST-LAST, at most 8 "
                 "joined by ;", bad[i]);
        snprintf(two, sizeof two, "%s|%s", one, one);
        want("a goal that cannot be read", bad[i], "2838>3,0 2926+ 7107!", 9000, two);
    }
}

/* autopilot/config.json's goals: the run that only just meets GOAL, whose places are in the order a run comes to them, but for
 * one change (which: 1 a frame late, 2 away a frame early, 3 never there) at its place K */
static void edge(char *b, size_t size, const char *goal, int k, int which) {
    u32 end = 100; /* the frame the place before is left at, or later */
    int i, n = 0;
    char g[256], *s;
    snprintf(g, sizeof g, "%s", goal);
    b[0] = 0;
    for (i = 0, s = strtok(g, ";"); s; i++, s = strtok(0, ";")) {
        int w = 0, r = 0, flight = strncmp(s, "flight", 6) == 0;
        u32 first = end + 20, last = end + 30;
        const char *at = strchr(s, '@');
        if (!flight) sscanf(s, "%d,%d", &w, &r);
        if (at) {
            sscanf(at, "@%u-%u", &first, &last);
            if (which == 1 && i == k) first++;
            if (which == 2 && i == k) last--;
        }
        if (which != 3 || i != k)
            n += flight ? snprintf(b + n, size - n, "%u! ", first)
                        : snprintf(b + n, size - n, "%u>%d,%d %u+ ", first - 1, w, r, first);
        end = last + 1;
        n += snprintf(b + n, size - n, "%u>999,%d ", end, i); /* away */
    }
}
static int routes(void) {
    char list[512], name[64], goal[256], b[1024], lines[512];
    unsigned stop;
    int n = 0;
    while (fgets(list, sizeof list, stdin)) {
        const char *s;
        int k, places = 1;
        if (sscanf(list, "%63s %u %255[^\n]", name, &stop, goal) != 3) {
            fails++;
            fprintf(stderr, "routegoal_test: not a route, its frames= and its goal: %s", list);
            continue;
        }
        for (s = goal; *s; s++) places += *s == ';';
        n++;
        runs++;
        edge(b, sizeof b, goal, -1, 0);
        snprintf(lines, sizeof lines, "|met: %s", goal);
        if (run(goal, b, stop) != 0 || !strstr(got, lines)) {
            fails++;
            fprintf(stderr, "routegoal_test: route %s: goal %s is not met by a run that is there: %s\n", name, goal, got);
        }
        for (k = 0; k < places; k++) {
            int which;
            for (which = strchr(goal, '@') ? 1 : 3; which <= 3; which++) {
                runs++;
                edge(b, sizeof b, goal, k, which);
                if (run(goal, b, stop) != 1 || !strstr(got, "missed: ")) {
                    fails++;
                    fprintf(stderr, "routegoal_test: route %s: goal %s is met by the run %s: %s\n", name, goal, b, got);
                }
            }
        }
    }
    return n;
}

int main(int argc, char **argv) {
    int n = 0;
    if (argc == 5 && strcmp(argv[1], "--run") == 0) {
        char *s;
        run(argv[2], argv[3], (u32)strtoul(argv[4], 0, 10));
        for (s = strtok(got, "|"); s; s = strtok(0, "|")) printf("kh1-goal: %s\n", s);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--routes") == 0) n = routes();
    else table();
    if (fails || !runs) {
        fprintf(stderr, "routegoal_test: %d of %d runs FAILED\n", fails, runs);
        return 1;
    }
    if (n) printf("routegoal_test: PASS (the goals of %d routes, %d runs)\n", n, runs);
    else printf("routegoal_test: PASS (%d runs)\n", runs);
    return 0;
}
