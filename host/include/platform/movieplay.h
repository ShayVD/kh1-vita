/* The movie player's back end (host/port/movie.c): a port that can play the movie files gives
 * these (host/vita/movie.c: the movie files decoded from the disc image by host/port/moviedec.c).
 * With none, or when open fails, movie.c keeps its stub: each movie ends on its first frame.
 * movie.c keeps the PS2 player's status flow (include/platform/movie.h); the back end only plays.
 * Not part of the PS2 build. */
#ifndef KH1_PLATFORM_MOVIEPLAY_H
#define KH1_PLATFORM_MOVIEPLAY_H

typedef struct KH1MoviePlayer {
    /* open the movie movies.c names (func_0024b9a8: "opn.dat" ...), stopped at its start: 0 when it
     * can play, else the stub takes over */
    int (*open)(const char *name);
    /* 1 once it is buffered and can start (the PS2's 0x200), -1 when it failed */
    int (*ready)(void);
    void (*start)(void);
    void (*pause)(int on);
    /* the sound faded out over n game frames (a skip) */
    void (*fade)(int frames);
    /* each game frame: the picture's time in ms; 0 while playing, 1 once played to its end */
    int (*poll)(unsigned *ms, unsigned *length_ms);
    void (*close)(void);
} KH1MoviePlayer;

/* set by the port before the game starts (host/vita/main.c), 0 for the stub */
extern const KH1MoviePlayer *kh1_movie_player;

#endif
