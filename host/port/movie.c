/* The movie player for every port (include/platform/movie.h): dkmovie.x's front end calls
 * these through its table D_00F28478 (ovl/dkmovie/platform.tsv).
 *
 * With a back end (host/include/platform/movieplay.h: the Vita's, host/vita/movie.c, which decodes
 * the movie files from the disc image), the movie plays with the PS2 player's status flow, read from its table
 * functions (ovl/dkmovie/hand func_00f27680 ... func_00f27a78; the decode task func_00f23ae8):
 *   - open: the table's frame count (+0x28) 0x7FFFFFFF until the length is known, status 0 until
 *     the stream is buffered (flag 0x200), then 2;
 *   - start (the hold flag 0x100 cleared): playing, status 3 once a picture is shown (flag 4), 1
 *     on the last picture (cur == count - 1);
 *   - frame, once a game frame (the front end's callback): the current picture into the table's
 *     +0x14 (30 a second, the files' rate); at the end flag 0x8000 (status 4: the front end puts
 *     the display back), from the next step 0x40000 (status 5: it runs the clean-up func_001111b0
 *     and drops its callback), as the decode task does;
 *   - stopped (entry 5, which the title calls each frame after its skip, states 14 / 19): the
 *     first call fades the sound out, and 11 calls in the stream stops (flag 8), then 1 once ended.
 *     The PS2 sent sound command 0x32 (0x50 here, 0xEF 30 pictures before the end) to fade its own
 *     stream voice; the port's movie sound is the back end's, so it fades that instead.
 *   - pause (entry 6, the system-message band): flag 0x40 (status 3), the stream paused.
 * The game decides every skip (title states 13 / 18: the attract demo on any button, the FFX-2
 * trailer on START); the script's movies (the opening and endings) have none on the PS2, the port's
 * skipscenes=1 gives them START (kh1_movie_skip, host/port/sceneskip.c).
 * The table's width (+0x18) stays 0: the back end draws the picture itself, over the frame copy
 * of the PS2's 0x118000 buffer (brightfade.c case 2), which then draws nothing.
 *
 * Without a back end or a file, the stub as before: each movie opens, is ready at once and ends
 * on the first frame after its start, as a movie of no frames would, with the PS2 player's
 * ending (status 4, then 5).  The game then goes on as after a play to the end (the title's
 * states 13 / 18, the event script's wait 490).  Not part of the PS2 build. */
#include <stdio.h>
#include "common.h"
#include "platform/movie.h"
#include "platform/movieplay.h"

char *func_0024b9a8(s32 n); /* movies.c: the movie's file name */
extern u8 kh1_memmap[];     /* host/port/memmap.c: the overlay area at 0xF20000 */
#define TABLE_S32(off) (*(s32 *)&kh1_memmap[0xF28478 - 0x6A0000 + (off)])

const KH1MoviePlayer *kh1_movie_player;
int kh1_movie_skipall; /* 0.0.45 (menu skipmovies=; was kh1_movie_skip before main's START skip took the name) */

#define F_SHOWN 0x4      /* a picture shown */
#define F_STOP 0x8       /* stop asked (a skip) */
#define F_PAUSE 0x40
#define F_HOLD 0x100     /* opened, not started */
#define F_READY 0x200    /* buffered */
#define F_ENDED 0x8000
#define F_DONE 0x40000

static s32 status; /* the stub's: 2 ready, 3 playing, 4 ended, 5 done */
static const KH1MoviePlayer *play; /* the back end, while a movie is open in it */
static u32 flags;
static s32 count, cur, stop_calls, faded;
static s32 movie_n, skip_frames; /* the open movie; the port's skip (kh1_movie_skip): frames since, 0 none */

static s32 frames_of(unsigned ms) { return (s32)((unsigned long long)ms * 30 / 1000); }

s32 PlatMovieOpen(s32 n) {
    const char *name = n >= 0 && n < 6 ? func_0024b9a8(n) : "?";
    play = 0;
    if (kh1_movie_skipall) {
        printf("kh1-movie: open %d (%s): skipped (skipmovies=1), reported as ended\n", (int)n, name);
        status = 2;
        return 0;
    }
    if (kh1_movie_player && n >= 0 && n < 6 && kh1_movie_player->open(name) == 0) {
        play = kh1_movie_player;
        flags = F_HOLD;
        count = 0x7FFFFFFF;
        cur = stop_calls = faded = skip_frames = 0;
        movie_n = n;
        TABLE_S32(0x28) = count;
        TABLE_S32(0x14) = 0;
        printf("kh1-movie: open %d (%s): playing the file\n", (int)n, name);
        return 0;
    }
    printf("kh1-movie: open %d (%s): %s, reported as ended\n", (int)n, name,
           kh1_movie_player ? "the player could not open it" : "no movie player in this port");
    status = 2;
    return 0;
}

s32 PlatMovieStart(void) {
    if (play) {
        if (flags & F_HOLD) {
            flags &= ~F_HOLD;
            play->start();
        }
        return 0;
    }
    if (status == 2) status = 3;
    return 0;
}

s32 PlatMovieClose(void) {
    if (play) {
        play->close(); /* again after an end: the back end's close does nothing then */
        play = 0;
        flags = 0;
    }
    status = 0;
    return 0;
}

s32 PlatMovieStatus(void) {
    if (!play) return status;
    if (flags & F_DONE) return 5;
    if (flags & F_ENDED) return 4;
    if (flags & F_SHOWN) return cur == count - 1 ? 1 : 3;
    if (flags & F_READY) return 2;
    if (flags & F_PAUSE) return 3;
    return 0;
}

static void ended(void) {
    if (!(flags & F_ENDED)) printf("kh1-movie: ended at picture %d of %d%s\n", (int)cur, (int)count,
                                   flags & F_STOP ? " (skipped)" : "");
    flags |= F_ENDED;
    play->close(); /* the picture is no longer drawn: the front end puts the game's display back */
}

/* once a frame, from the front end's callback (the PS2 player's decoder step) */
s32 PlatMovieFrame(void) {
    unsigned ms = 0, len = 0;
    int r;
    if (!play) {
        if (status == 4)
            status = 5;
        else if (status == 3)
            status = 4;
        return 0;
    }
    if (flags & F_ENDED) {
        flags |= F_DONE;
        return 0;
    }
    if (!(flags & F_READY)) {
        r = play->ready();
        if (r < 0) { /* the stream failed: ended, as the stub's */
            printf("kh1-movie: the movie did not open, reported as ended\n");
            flags |= F_READY;
            ended();
            return 0;
        }
        if (r > 0) flags |= F_READY;
        return 0;
    }
    if (flags & F_HOLD) return 0;
    if (skip_frames && ++skip_frames > 11) { /* the port's skip: the sound faded over 10 frames, now the end */
        flags |= F_STOP;
        ended();
        return 0;
    }
    r = play->poll(&ms, &len);
    if (len && count == 0x7FFFFFFF) {
        count = frames_of(len);
        if (count < 1) count = 1;
        TABLE_S32(0x28) = count;
    }
    if (r) {
        ended();
        return 0;
    }
    cur = frames_of(ms);
    if (cur > count - 1) cur = count - 1;
    flags |= F_SHOWN;
    TABLE_S32(0x14) = cur;
    return 0;
}

void PlatMoviePause(s32 on) {
    if (!play) return;
    if (on && !(flags & F_PAUSE)) {
        flags |= F_PAUSE;
        play->pause(1);
    } else if (!on && (flags & F_PAUSE)) {
        flags &= ~F_PAUSE;
        play->pause(0);
    }
}

/* 0.0.45: the playing movie ended now, as one played to its end (the front end then puts the display back and goes
 * on: the opening's script to the Dive); from the menu, in the game thread's vblank between two frames */
void kh1_movie_skip_now(void) {
    if (!play || (flags & F_ENDED)) return;
    if (!(flags & F_READY)) flags |= F_READY;
    flags &= ~(F_HOLD | F_PAUSE);
    flags |= F_STOP;
    ended();
}

/* the port's skip (host/port/sceneskip.c, skipscenes=1): START during a movie the event script plays (the
 * opening, the endings; the title's 3 / 5 have the game's own skip) fades its sound out and ends it at the 11th
 * frame, as the title's skip does; the script then goes on as after a full play (status 4, then 5).  1 when it
 * took the press */
unsigned long kh1_host_frame(void);
int kh1_movie_skippable(void) {
    return play && movie_n != 3 && movie_n != 5 && !(flags & (F_HOLD | F_ENDED)) && !skip_frames;
}
int kh1_movie_skip(void) {
    if (!kh1_movie_skippable()) return 0;
    printf("kh1-movie: skipped at picture %d (START, skipscenes=1), frame %lu\n", (int)cur, kh1_host_frame());
    skip_frames = 1;
    play->fade(10);
    return 1;
}

/* 2026-12-03: the cutscene pause menu (the Vita's menu.c, sceneskip.c's scenepause=1) holds the playing movie, its
 * picture and its sound, while it is up; the game's own pause (F_PAUSE) is left as it is */
void kh1_movie_hold(int on) {
    static int held;
    if (on && play && !held && !(flags & (F_PAUSE | F_HOLD | F_ENDED))) {
        held = 1;
        play->pause(1);
    } else if (!on && held) {
        held = 0;
        if (play && !(flags & (F_PAUSE | F_ENDED))) play->pause(0);
    }
}

/* entry 5: the title's skip (func_00f27a78) */
s32 PlatMovieStopped(void) {
    if (!play) return 1;
    if (!faded) {
        faded = 1;
        stop_calls = 0;
        play->fade(10);
    } else if (++stop_calls >= 11 && !(flags & F_STOP)) {
        flags |= F_STOP;
        ended();
    }
    return (flags & F_ENDED) ? 1 : 0;
}
