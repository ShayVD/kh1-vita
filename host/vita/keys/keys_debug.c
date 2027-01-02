/* config.txt's keys of
 * diagnostics and opt-in profiling: traces, timings, counters, skips, pictures and frame dumps, the room
 * jump (goto=) and the pad script (pad=)
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       trace=N               the host's KH1_HOST_TRACE levels into the log (default 1: disc reads;
 *                             2 adds the chain walk's line per DMA send, which costs speed)
 *       pad=PATH              session 137v: a host pad script (tests/host/pads/, host/null/pad.c) played instead of
 *                             the Vita's controls, e.g. ux0:data/kh1/dive.txt
 *       shadertest=1          session 137v: at start, which part of the REGION_REPEAT shader SceShaccCg refuses
 *                             ("kh1-gxm: shadertest" lines; gxm.c)
 *       natvbdiag=1           2026-11-17 (#154): opt-in, a natvbdiag line a window: the failed allocations' largest free
 *                             run, the bytes in flight (and out of the lookup) and the head's in-flight run
 *       fillstat=1            0.0.68: the pixels the GS path's draws cover, added up a window (the `fillstat` lines);
 *                             2026-11-14: 0 by default (profiling, opt-in).  2026-12-26 (#527): the area of each triangle
 *                             inside the target it draws into and its scissor; the bounding boxes before read up to
 *                             several times too high (docs/DEBUG.md "How much of the screen the draws cover")
 *       gsfill=F0,F1[,STEP]   2026-12-26 (#527; host KH1_HOST_GSFILL), profiling (off by default): the GS path's draws
 *                             into the 3D target from frame F0 to F1 by texture, blend and state with the pixels they
 *                             cover a picture, the 30 largest printed at F1 (`gsfill` lines); with a STEP the next STEP
 *                             frames after that, and so on
 *       subtime=1             2026-11-13: the GPU thread's submit timed by step (vitagl.c st; a timer read at each
 *                             step's end, so the draws' own steps read higher than they cost): the watchdog's
 *                             `submit steps` line
 *       drawstat=1            2026-11-12 (host/port/drawstat.c): why draws stay apart and what sorting could give, a line
 *                             a window (opt-in; host KH1_HOST_DRAWSTAT=1, or N for a line every N frames)
 *       goto=W,R,E            2026-11-12 (stage6-p13): once the player has stood 120 frames in the field, the game's
 *                             own room change to world W room R entrance E (a measuring route: goto=1,3,10 is the
 *                             Destiny Islands' room 3 from the card's Seaside Shack save, tt_vita.txt).  2026-11-16:
 *                             goto=W,R,E@F waits for frame F first (a two-world route: goto=3,0,0@6000)
 *       goal=PLACE[;PLACE...] 2026-12-29 (#407, docs/autopilot-routes.md "Each route's goal"), for test routes: where a run
 *                             has to come, W,R (world W room R) or flight (a Gummi flight), at most 8.  PLACE@FIRST-LAST:
 *                             and be there from frame FIRST to LAST.  Where frames= stops the run a kh1-goal: line says
 *                             whether it did; "missed" fails a Vita3K run (tools/vita/hw.game), and so does a goal that
 *                             cannot be read.  Without the key (the default) nothing is checked or printed
 *       ndtime=1              2026-11-22 (docs/dma-vif-native.md "w_native_dir's parts"; opt-in, off by default since
 *                             2026-11-24): times 1 of 4 natdirect payloads' parts on the GS worker (gsregs.h kh1_ndt) and
 *                             objtex's binds by part, and prints the `ndtime=1:` and `otsmp=` lines
 *       gumparts=1            #183, profiling (off by default): the watchdog's `gumparts=1:` line, the Gummi batch runs'
 *                             time (natgummi / natgummi3) by part: the command list's check, natgummivb's hash and lookup,
 *                             the hits' hand-over, the parses, the runs given back (docs/tt-room10-walks.md); #211: also
 *                             the `gumparts=1 by entry:` line, every translated VU1 run's time by program and entry PC,
 *                             the Gummi runs by path and a hit's finer parts (vu1_draw.h kh1_vu1_gumvpc_line); #241:
 *                             also the `gumskip=1 why:` line, why the window's natgummivb hits with their fills were not
 *                             drawn from their held unpacks (#206's count, vu1.c kh1_vu1_gs_why)
 *       gumtex=1              #208, profiling (off by default): the watchdog's `gumtex=1:` line, the Gummi's native ops by
 *                             draw state a window: state changes between them, distinct states and textures a frame,
 *                             and what an exact reorder of the opaque ones could save (pipes.c gt_op;
 *                             docs/tt-room10-walks.md "F3b"); 2 (#209) also the `gumtex=2:` line, the ops whose blend
 *                             is exactly "off" (colour block A.w 128, palette alpha 0 / 128 in use), why the others
 *                             fail, and the reorder those could make exact (pipes.c ga_op; "F3c")
 *       perfcount=0           issue 168: no work counter lines; 1, the default: a `vpk-perfcount: w FIRST LAST FRAMES
 *                             name=total ...` line every 300 frames (perfcount.c, docs/perfcount.md)
 *       fnprof=1              (opt-in, a KH1_FNPROF=1 build) the game thread's functions sampled, `kh1-fnprof:` lines at
 *                             the stop (fnprofstart= / fnprofend= the frames; tools/vita/fnprof.py)
 *       neonprof=1            time 1 call in 16 of each override, either form: a `neon:` watchdog line of est. ms a window
 *       shot=FIRST[,STEP[,COUNT]]  2026-11-02: the display and 3D targets as PPMs, ux0:data/kh1/shot-N-K.ppm (N the
 *                             picture, K the KH1_RT_* kind), at picture FIRST and every STEP after it, COUNT of them
 *                             (default 250, 1), to see a Vita's picture over FTP (docs/vita-build.md); in Vita3K the CPU
 *                             reads no GPU pixels, so they come out black there
 *       vu0rtime=1            (opt-in) the builders' milliseconds a window, and their channel-2 sends', in the vu0r line
 *       drawrep=2             (off by default since 2026-11-16, docs/pr99-review-fixes.md: no gain measured on
 *                             0.7.110; vitagl.c, docs/gpu-thread-0.0.140.md): a draw from GPU memory
 *                             equal to the packed draw before but for its vertices (1) or also its texture (2) goes to
 *                             the vitaGL fork's vglDrawElementsPackedSameKH1 / vglDrawElementsPackedTexKH1 (the stream
 *                             and the draw only; the fork says no when its own state moved); 0, the default: every
 *                             draw the full way
 *       jclook=1              2026-11-16, profiling (off by default): natjc's lookups timed (one in 8, cmdbuf.c) and the
 *                             watchdog's `natjc lookups` line
 *       picgaps=1             2026-11-16, profiling (off by default): the time between two pictures shown measured
 *                             (display.c) and the watchdog's `picture gaps` line
 *       natmapsctest=1 / 2    #153, a test (0 the default; the picture is tinted): the colour scale natmap reads times
 *                             (0.75, 0.875, 1.25, 1) (1), or its RGB pulsed over 64 frames (2)
 *       natmapkey=1           #153, diagnostic (off by default): each window, by P0 / P2 / P3, the chains whose room key
 *                             (the colour scale vf31 / vf27, P0's F) was not the room's, by part, and a few samples
 *       skipmap=1             2026-11-12, diagnostic (0 the default; the picture is wrong): the map grid's chains not
 *                             walked (dmawalk.c); skipobj=1 renderer B's sends; skipppp=1 the effect draw (ppp.c)
 *       skipblend=1 / 2       2026-11-12, diagnostic (0 the default; the picture is wrong with it): translucent draws
 *                             into the 3D target not sent, 1 all of them, 2 only the P2 / P3 map layers (vitagl.c)
 *       gpuprobe=1 / 2+N      2026-12-07 (natra-8, diagnostic, 0 the default; the picture is wrong with it): one
 *                             class of draws left out a 2 s window at a time (vitagl.c; docs/native-renderer-a.md
 *                             "Where the GPU's time goes"): 1 cycles 0 nothing, 1 map opaque, 2 map alpha test, 3 map
 *                             blended, 4 other native, 5 GS path (all into the 3D target), 6 the other targets' draws,
 *                             7 native opaque draws with no discard, 8 the map's draws under a 1 x 1 scissor (their
 *                             geometry's cost alone); 2 + N holds class N.  The `gpuprobe=` line each
 *                             window: the class, pictures, frame-start waits and the draws by class
 *       shaderstat=1          2026-11-12 (diagnostic, 0 the default): each window the fragment programs with the most
 *                             P2 / P3 map draws and the most draws, with their keys (vitagl.c)
 *       goto=E@F              2026-11-12 (measurement runs; goto=W,R,E above is another form): once, from frame F with a player on the field, entrance E of
 *                             the current world asked for as a door would (host/null/room.c; host KH1_HOST_GOTO)
 *       gputime=1             log each 2 s how long the GPU spent on each kind of scene (gxm.c; a polling thread, so
 *                             the frame rate of such a run is a little lower: for the split, not the speed)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_debug(char *line, char *v) {
    if (strcmp(line, "trace") == 0) kh1_host_trace = atoi(v);
    else if (strcmp(line, "ndtime") == 0) kh1_ndt_on = atoi(v); /* 2026-11-22: w_native_dir's parts timed (gsregs.h kh1_ndt) */
    else if (strcmp(line, "natmapkey") == 0) kh1_natmap_keydiag = atoi(v); /* #153, diagnostic: the room key's changes */
    else if (strcmp(line, "natmapsctest") == 0) kh1_natmap_sctest = atoi(v); /* #153, a test: the scale tinted / pulsed */
    else if (strcmp(line, "jclook") == 0) kh1_cmd_jclook = atoi(v) != 0;   /* 2026-11-16: opt-in profiling */
    else if (strcmp(line, "picgaps") == 0) kh1_vita_picgaps = atoi(v) != 0; /* 2026-11-16: opt-in profiling */
    else if (strcmp(line, "drawrep") == 0) { extern int kh1_vita_drawrep; kh1_vita_drawrep = atoi(v); } /* 2026-11-14 */
    else if (strcmp(line, "skipmap") == 0) { extern int kh1_dma_skipmap; kh1_dma_skipmap = atoi(v) ? 1 : 0; } /* 2026-11-12, diagnostic */
    else if (strcmp(line, "skipobj") == 0) { extern int kh1_dma_skipobj; kh1_dma_skipobj = atoi(v) ? 1 : 0; } /* 2026-11-12, diagnostic */
    else if (strcmp(line, "skipblend") == 0) { extern int kh1_vita_skipblend; kh1_vita_skipblend = atoi(v); } /* 2026-11-12, diagnostic */
    else if (strcmp(line, "gpuprobe") == 0) { extern int kh1_vita_gpuprobe; kh1_vita_gpuprobe = atoi(v); } /* 2026-12-07, natra-8, vitagl.c */
    else if (strcmp(line, "shaderstat") == 0) { extern int kh1_vita_shaderstat; kh1_vita_shaderstat = atoi(v) ? 1 : 0; } /* 2026-11-12, vitagl.c */
    else if (strcmp(line, "goto") == 0) { /* 2026-11-12: ENTRANCE@FRAME or W,R,E, host/null/room.c's room jump
                                            * (measurement runs; the comma tells the forms apart there) */
        extern const char *kh1_room_goto;
        static char g[32];
        snprintf(g, sizeof g, "%s", v);
        kh1_room_goto = g;
    }
    else if (strcmp(line, "goal") == 0) { /* 2026-12-29 (#407): the places a test route has to come to (room.c) */
        extern void kh1_room_goal_set(const char *v);
        static char g[256]; /* (as long as a line of config.txt gets) */
        snprintf(g, sizeof g, "%s", v);
        kh1_room_goal_set(g);
    }
    else if (strcmp(line, "perfcount") == 0) kh1_vita_perfcount = atoi(v) != 0; /* issue 168 (perfcount.c) */
    else if (strcmp(line, "gumparts") == 0) { /* #183: opt-in profiling, nd_gum's time by part */
        extern int kh1_vu1_gumparts;
        kh1_vu1_gumparts = atoi(v) != 0;
    }
    else if (strcmp(line, "gumtex") == 0) { /* #208: opt-in profiling, the Gummi ops' draw states (pipes.c) */
        extern int kh1_pipes_gumtex;
        kh1_pipes_gumtex = atoi(v) & 3; /* (#209: 2 / 3 also the exact-alpha count, ga_op) */
    }
    else if (strcmp(line, "natvbdiag") == 0) kh1_natvb_diag = atoi(v);   /* 2026-11-17 (#154): natdraw.c vb_diag_fail */
    else if (strcmp(line, "subtime") == 0) { /* 2026-11-13: vitagl.c st (the submit's steps timed) */
        extern int kh1_vita_subtime;
        kh1_vita_subtime = atoi(v);
    }
    else if (strcmp(line, "drawstat") == 0) kh1_cmd_drawstat = atoi(v); /* 2026-11-12: drawstat.c (opt-in) */
    else if (strcmp(line, "waitprof") == 0) kh1_wp_on = atoi(v) != 0; /* 2026-11-13: the threads' waits (opt-in) */
    else if (strcmp(line, "neonprof") == 0) { extern int kh1_ovr_prof; kh1_ovr_prof = atoi(v); }
    else if (strcmp(line, "fnprof") == 0) { extern int kh1_fnprof_on; kh1_fnprof_on = atoi(v); } /* fnprof.c (opt-in) */
    else if (strcmp(line, "fnprofstart") == 0) { extern u32 kh1_fnprof_start; kh1_fnprof_start = (u32)strtoul(v, 0, 0); }
    else if (strcmp(line, "fnprofend") == 0) { extern u32 kh1_fnprof_end; kh1_fnprof_end = (u32)strtoul(v, 0, 0); }
    else if (strcmp(line, "jcdiag") == 0) kh1_cmd_jcdiag = atoi(v) != 0;
    else if (strcmp(line, "presenttrace") == 0) kh1_vita_presenttrace = atoi(v) != 0;
    else if (strcmp(line, "gputime") == 0) kh1_vita_gputime = atoi(v);
    else if (strcmp(line, "shot") == 0) { /* 2026-11-02: FIRST[,STEP[,COUNT]] pictures to PPMs (gxm.c shot) */
        extern u32 kh1_vita_shot_first, kh1_vita_shot_step, kh1_vita_shot_count;
        char *c = 0;
        kh1_vita_shot_first = strtoul(v, &c, 0);
        if (c && *c == ',') kh1_vita_shot_step = strtoul(c + 1, &c, 0);
        if (c && *c == ',') kh1_vita_shot_count = strtoul(c + 1, &c, 0);
    }
    else if (strcmp(line, "fdump") == 0) { /* 0.0.23: FIRST[,STEP[,COUNT]] GPU frames' structure into the log (vitagl.c) */
        extern u32 kh1_vita_fdump_first, kh1_vita_fdump_step, kh1_vita_fdump_count;
        char *c = 0;
        kh1_vita_fdump_first = strtoul(v, &c, 0);
        if (c && *c == ',') kh1_vita_fdump_step = strtoul(c + 1, &c, 0);
        if (c && *c == ',') kh1_vita_fdump_count = strtoul(c + 1, &c, 0);
    }
    else if (strcmp(line, "vu0rtime") == 0) { extern int kh1_vu0r_time; kh1_vu0r_time = atoi(v); } /* vu0-native */
    else if (strcmp(line, "b3870dbg") == 0) { extern int kh1_b3870_dbg; kh1_b3870_dbg = atoi(v); } /* #270 diagnostic (#272: 128, and 32's sampler / palette / GS / hash logs) */
    else if (strcmp(line, "fillstat") == 0) { extern int kh1_cmd_fillstat; kh1_cmd_fillstat = atoi(v); } /* 0.0.68 */
    else if (strcmp(line, "gsfill") == 0) { /* 2026-12-26 (#527): F0,F1[,STEP] (cmdbuf.c) */
        extern u32 kh1_cmd_gsfill_f0, kh1_cmd_gsfill_f1, kh1_cmd_gsfill_step;
        char *c = 0;
        kh1_cmd_gsfill_f0 = strtoul(v, &c, 0);
        kh1_cmd_gsfill_f1 = c && *c == ',' ? strtoul(c + 1, &c, 0) : 0;
        kh1_cmd_gsfill_step = c && *c == ',' ? strtoul(c + 1, &c, 0) : 0;
    }
    else if (strcmp(line, "pad") == 0) { /* session 137v: a host pad script (host/null/pad.c) */
        static char pad[160];
        snprintf(pad, sizeof pad, "%s", v);
        kh1_vita_pad_script = pad;
    }
    else if (strcmp(line, "shaderlog") == 0) kh1_vita_shaderlog = atoi(v);
    else if (strcmp(line, "shadertest") == 0) kh1_vita_shadertest = atoi(v);
    else if (strcmp(line, "scenelog") == 0) kh1_scene_log = atoi(v); /* 2: skip runs' code dumps */
    else return 0;
    return 1;
}
