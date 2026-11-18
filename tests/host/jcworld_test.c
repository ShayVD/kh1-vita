/* 2026-11-16 (cmdbuf.h kh1_cmd_natjcworld, docs/natjc-world-reset.md): natjc's arenas emptied at a world change, only
 * once no frame in flight can read them; natbjk's entries stop being live at the change; room changes reset only in
 * mode 2; mode 0 never resets; a goto's ask (kind 2) alone does nothing. */
#include <stdio.h>
#include "../../host/port/cmdbuf.c"
u32 kh1_room_changes;
s32 kh1_room_last[5];
static u8 gpu[1 << 16];
static int fails;
#define EXPECT(x) do { if (!(x)) { printf("jcworld_test: line %d\n", __LINE__); fails++; } } while (0)
static void room(s32 kind, s32 w, s32 r) {
    kh1_room_last[0] = kind;
    kh1_room_last[1] = w;
    kh1_room_last[2] = r;
    kh1_room_changes++;
}
static void frame(void) {
    jc_frame++;
    jc_place_poll();
}
static JcEnt *map_entry(u32 h) { /* a map op's entry, in the lookup */
    JcEnt *e = jc_alloc(64, 2, 0);
    if (!e) return 0;
    e->hash = h;
    e->last = jc_frame;
    e->next = jc_bucket[h & (JC_BUCKETS - 1)];
    jc_bucket[h & (JC_BUCKETS - 1)] = (s32)(e - jce);
    e->inmap = 1;
    return e;
}
int main(void) {
    u32 ix[4] = {1, 2, 3, 4}, ent, gen, off, i, r0;
    JcEnt *a;
    kh1_natjc_mem = gpu;
    kh1_natjc_bytes = sizeof gpu;
    jc_reset();
    EXPECT(kh1_cmd_natjcworld == 1);
    room(3, 16, 29); /* the first world seen: nothing to empty */
    frame();
    EXPECT(!jcw_pending && kh1_cmd_natjc_resets == 0);
    a = map_entry(0x1234);
    EXPECT(a && kh1_cmd_jc_put(ix, 4, &ent, &gen, &off));
    EXPECT(kh1_cmd_jc_live(ent, gen));
    room(3, 16, 28); /* another room of the same world: kept in mode 1 */
    frame();
    EXPECT(!jcw_pending && a->inmap && jc_pool[0].n == 1);
    room(2, 3, 0); /* a goto's ask: the change follows */
    frame();
    EXPECT(!jcw_pending);
    a->last = jc_frame; /* (read by this frame's draw) */
    room(3, 3, 0);      /* Traverse Town */
    frame();
    EXPECT(jcw_pending && !a->inmap && jc_bucket[0x1234 & (JC_BUCKETS - 1)] == -1);
    EXPECT(!kh1_cmd_jc_live(ent, gen));                /* (natbjk's entry no longer drawn from) */
    EXPECT(!kh1_cmd_jc_put(ix, 4, &ent, &gen, &off)); /* (nothing made while waiting) */
    for (i = 2; i < JC_KEEP; i++) {                    /* a frame in flight may still read a's list */
        frame();
        EXPECT(jcw_pending && jc_pool[0].n == 1 && jc_pool[1].n == 1 && a->live);
    }
    frame();
    EXPECT(!jcw_pending && kh1_cmd_natjc_resets == 1 && !jc_pool[0].n && !jc_pool[1].n && !a->live);
    EXPECT(!jc_pool[0].gpu.used && !jc_pool[1].gpu.used && !jc_pool[0].cpu.used);
    EXPECT(kh1_cmd_jc_put(ix, 4, &ent, &gen, &off) && kh1_cmd_jc_live(ent, gen));
    /* An arena whose entries were last read long ago is emptied at the next frame's end */
    for (i = 0; i < 2 * JC_KEEP; i++) frame();
    room(3, 1, 0);
    frame();
    EXPECT(jcw_pending);
    frame();
    EXPECT(!jcw_pending && kh1_cmd_natjc_resets == 2);
    /* Mode 2: every room change */
    kh1_cmd_natjcworld = 2;
    r0 = kh1_cmd_natjc_resets;
    room(3, 1, 3);
    for (i = 0; i <= JC_KEEP; i++) frame();
    EXPECT(kh1_cmd_natjc_resets == r0 + 1);
    /* Mode 0: as before, never */
    kh1_cmd_natjcworld = 0;
    a = map_entry(0x55);
    room(3, 8, 7);
    for (i = 0; i <= JC_KEEP; i++) frame();
    EXPECT(kh1_cmd_natjc_resets == r0 + 1 && a->live && a->inmap && !jcw_pending);
    printf("jcworld_test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
