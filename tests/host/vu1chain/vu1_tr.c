/* tests/host/vu1chain_test.c's stand-in for out/gen/vu1_tr.c (the user's programs, never committed): five one-word
 * "programs" numbered as the native parses' (P18, P11, P10, P0, P4), each told apart by its MPG word; running one
 * records what it reads (vu1chain_test.c fk_run).  No game data.
 * #416: since v0.4.0 (2026-12-11, docs/disc-support.md) a TrProg is known by hashes of its words (vu1.c tr_step), not
 * the words: h16 (unread for programs of 16 words or fewer), then ha / hb of fk_w[i]'s two words as tr_find makes them */
static int fk_run(u32 pc);
static const u32 fk_w[5][2] = {
    { 0x11110018u, 0x8000033Cu }, { 0x11110011u, 0x8000033Cu }, { 0x11110010u, 0x8000033Cu },
    { 0x11110000u, 0x8000033Cu }, { 0x11110004u, 0x8000033Cu },
};
/* tr_step's hashes of fk_w, with no 16-word prefix for a one-pair program. */
static const TrProg tr_progs[] = {
    { 0, 0xce873c7503eec061ull, 0x01ad7ea81cfe48dcull, 1, fk_run, 18, 0 },
    { 0, 0xce66b67503d17920ull, 0xc2c788d87ef9f949ull, 1, fk_run, 11, 0 },
    { 0, 0xce663c7503cdc6a9ull, 0x2cf3af4d8443b586ull, 1, fk_run, 10, 0 },
    { 0, 0xce2fbc75039f5db9ull, 0x7056c1cfdf05df17ull, 1, fk_run, 0, 0 },
    { 0, 0xce263c75039ac5ddull, 0x4fef6292dd4be2d5ull, 1, fk_run, 4, 0 },
};
#define TR_PROGS 5
