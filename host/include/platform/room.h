/* 0.0.47: the room changes, seen by the port (host/null/room.c reads roomload.c's world / room / entrance once a frame):
 * logged (world, room, entrance), and the Vita's Destiny Islands start's jump (host/vita/main.c, the menu's Debug tab).
 * Not part of the PS2 build. */
#ifndef KH1_PLATFORM_ROOM_H
#define KH1_PLATFORM_ROOM_H
#include "common.h"
/* kind 3: seen by the frame's poll (the room, entrance and world the game set); 2: the jump's own func_00112bb8 */
void PlatRoomChange(s32 kind, s32 world, s32 room, s32 area, s32 entrance);
/* the Destiny Islands start (host/null/room.c): the Dive's door, func_00112bb8(7) in world 0 */
#define KH1_ROOM_WARP_WORLD 0
#define KH1_ROOM_WARP_ENTRANCE 7
#define KH1_ROOM_SAVE_BYTES 0x16c00
#define KH1_ROOM_WARP_WAIT 90 /* frames the player stands in world 0 first */
#define KH1_ROOM_WARP_WALK 60.0f /* 0.0.49: and how far he walks by the stick first (his own control) */
#define KH1_ROOM_WARP_PUSH 45     /* 0.0.49: frames in a row the stick is pushed first */
void kh1_room_warp_stick(int pushed); /* 0.0.49: once a frame, the pad's read: the left stick pushed */
void kh1_room_warp_arm(const u8 *image); /* the door's save image, or 0 */
void kh1_room_warp_poll(void);          /* once a frame (the pad's read) */
extern int kh1_room_warp_done;
/* 2026-11-12 (feat/stage6-p13): a one-shot jump to a world / room / entrance (roomload.c's func_00112b48, as a door
 * asks), once the player has stood KH1_ROOM_GOTO_WAIT frames in a row in the field: a measuring route into a room a
 * save does not open in (the Destiny Islands' room 3 from the card's Seaside Shack save).  Vita config.txt goto=W,R,E;
 * host KH1_HOST_GOTO=W,R,E.  W,R,E@F waits for frame F; jumps joined by ';' (1,3,10;1,2,7@6500) are made one after
 * the other, each armed once the one before is made.  Off (world < 0) by default */
#define KH1_ROOM_GOTO_WAIT 120
void kh1_room_goto_arm(s32 world, s32 room, s32 entrance);
extern int kh1_room_goto_done;
/* 2026-12-29 (#407): goal= (Vita config.txt), the places a test route has to come to, for the check where frames= stops the
 * run (host/null/room.c; docs/autopilot-routes.md "Each route's goal").  Without the key these do and print nothing */
void kh1_room_goal_set(const char *v); /* the key's value, which stays where it is */
void kh1_room_goal_flight(void);       /* a Gummi flight is set up (host/ovr/gumshot.c) */
int kh1_room_goal_stop(void);          /* right before the stop line: says what was met or missed; 1 when one was missed */
#endif
