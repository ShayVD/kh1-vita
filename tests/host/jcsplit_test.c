/* Mixed-owner pressure: independent retirement and absolute storage offsets. */
#include <stdio.h>
#include "../../host/port/cmdbuf.c"
static u8 gpu[8192 * 32];
static int fails;
#define EXPECT(x) do { if (!(x)) { printf("jcsplit_test: line %d\n", __LINE__); fails++; } } while (0)
static JcEnt *put(u32 bytes, u32 words, u32 kind) {
    JcEnt *e = jc_alloc(bytes, words, kind);
    if (e) e->last = jc_frame;
    return e;
}
int main(int argc, char **argv) {
    u32 cap = argc > 1 && argv[1][0] == '4' ? 4096u : 8192u;
    u32 i, j, k, ent = 0, gen = 0, off, oldgen, seed = 12345;
    u32 ix[4] = {7, 5, 3, 1};
    JcEnt *a, *b, *c;
    Kh1JcDiag d;
    EXPECT(kh1_cmd_jc_split() == 1);
    EXPECT(!kh1_cmd_jc_split_set(2));
    EXPECT(kh1_cmd_jc_capacity_set(cap));
    kh1_cmd_natjcmap = 4; /* (natra-7: the halves this test was written for; the map's share is checked at the end) */
    kh1_natjc_mem = gpu; kh1_natjc_bytes = 128; kh1_cmd_jcdiag = 1;
    jc_reset();
    EXPECT(!kh1_cmd_jc_split_set(0));
    EXPECT(jc_pool[0].gpu.size == 64 && jc_pool[1].gpu_base == 64);
    a = put(64, 1, 0); EXPECT(a != 0);
    a->hash = 0; a->inmap = 1; a->next = -1; jc_bucket[0] = (s32)(a - jce);
    EXPECT(kh1_cmd_jc_put(ix, 4, &ent, &gen, &off));
    EXPECT(ent == cap / 2 && off == 64 && !memcmp(gpu + off, ix, sizeof(ix)));
    EXPECT(jce[ent].coff == JC_CPU_QW / 2);
    oldgen = gen;
    /* Chain exhaustion cannot evict or unmap a live map entry. */
    b = put(48, 1, 2); EXPECT(b != 0);
    EXPECT(!put(16, 1, 2)); EXPECT(a->live && a->inmap);
    kh1_cmd_jcdiag_read(&d);
    EXPECT(d.blocked_kind[2][2] == 1 && d.blocked_kind[2][0] == 0);
    /* A hot map stays live while aged chain storage retires independently. */
    jc_frame += JC_KEEP; a->last = jc_frame;
    EXPECT(kh1_cmd_jc_put(ix, 4, &ent, &gen, &off));
    EXPECT(!kh1_cmd_jc_live(cap / 2, oldgen));
    EXPECT(a->live && a->inmap && !memcmp(gpu + off, ix, sizeof(ix)));
    /* Symmetric: a blocked chain must not stop map/replay retirement. */
    b->last = jc_frame;
    jc_frame += JC_KEEP; b->last = jc_frame;
    c = put(32, 1, 1); EXPECT(c != 0 && c->goff < 64);
    EXPECT(b->live);
    /* Entry-table quotas are independent even with spare byte space. */
    kh1_natjc_bytes = sizeof(gpu); jc_reset();
    for (i = 0; i < cap / 2; i++) EXPECT(put(16, 1, 2) != 0);
    EXPECT(!put(16, 1, 2));
    EXPECT(put(16, 1, 0) != 0 && put(16, 1, 1) != 0);
    kh1_cmd_jcdiag_read(&d); EXPECT(d.reason[2][KH1_JC_ENTRIES] == 1);
    /* CPU byte exhaustion is local too. */
    jc_reset();
    EXPECT(put(16, JC_CPU_QW / 2, 0) != 0);
    EXPECT(!put(16, 1, 1));
    EXPECT(put(16, 1, 2) != 0);
    /* Contiguous-span failure and charged wrap padding in the second arena. */
    kh1_natjc_bytes = 192; jc_reset();
    a = put(32, 1, 2); b = put(32, 1, 2); c = put(16, 1, 2);
    EXPECT(a && b && c);
    jc_frame += JC_KEEP; EXPECT(jc_free_oldest(&jc_pool[1])); b->last = jc_frame;
    EXPECT(!put(40, 1, 2));
    a = put(32, 1, 2); EXPECT(a && a->goff == 96 && a->glen == 48);
    EXPECT(jc_pool[1].gpu.used == 96);
    /* Random mixed requests, multiple wraps: surviving allocation data and
     * CPU metadata must remain disjoint and byte-identical. */
    kh1_natjc_bytes = 1024; jc_reset();
    for (i = 0; i < 10000; i++) {
        seed = seed * 1664525u + 1013904223u;
        if (!(i % 3)) jc_frame++;
        k = (seed >> 16) % 3;
        a = put(16 * (1 + ((seed >> 8) % 6)), 1 + (seed % 4), k);
        if (a) {
            gpu[a->goff] = (u8)a->gen;
            jc_cpu[a->coff][0] = a->gen;
        }
        for (k = 0; k < 2; k++) {
            JcPool *p = &jc_pool[k];
            if (p->gpu.used > p->gpu.size || p->cpu.used > p->cpu.size) {
                printf("overflow i=%u pool=%u used=%u size=%u head=%u tail=%u n=%u\n", i,k,p->gpu.used,p->gpu.size,p->gpu.head,p->gpu.tail,p->n);
                return 1;
            }
            for (j = 0; j < p->n; j++) {
                b = &jce[p->base + ((p->head + j) & (p->capacity - 1))];
                EXPECT(b->live && (b->kind == 2) == (k == 1));
                EXPECT(b->goff >= p->gpu_base && b->goff < p->gpu_base + p->gpu.size);
                EXPECT(b->coff >= p->cpu_base && b->coff < p->cpu_base + p->cpu.size);
                EXPECT(gpu[b->goff] == (u8)b->gen && jc_cpu[b->coff][0] == b->gen);
            }
        }
    }
    EXPECT(kh1_cmd_jc_put(ix, 4, &ent, &gen, &off) || jc_pool[1].n);
    jc_reset();
    EXPECT(!kh1_cmd_jc_live(ent, gen));
    EXPECT(jc_pool[0].n == 0 && jc_pool[1].n == 0);
    EXPECT(!kh1_cmd_jc_split_set(0));
    /* Uneven/tiny storage still partitions on 16-byte boundaries. */
    kh1_natjc_bytes = 80; jc_reset();
    EXPECT(jc_pool[0].gpu.size == 32 && jc_pool[1].gpu.size == 48);
    EXPECT(put(32, 1, 0) && put(48, 1, 2));
    kh1_natjc_bytes = 16; jc_reset();
    EXPECT(!put(16, 1, 0));
    EXPECT(put(16, 1, 2));
    /* natra-7 (natjcmap=7): the map's pool takes 7 eighths of the bytes and CPU words, the chains' the rest, the
     * entries still halves; both pools still allocate inside their own ranges */
    kh1_cmd_natjcmap = 7;
    kh1_natjc_bytes = 1024; jc_reset();
    EXPECT(jc_pool[0].gpu.size == 896 && jc_pool[1].gpu_base == 896 && jc_pool[1].gpu.size == 128);
    EXPECT(jc_pool[0].cpu.size == JC_CPU_QW / 8 * 7 && jc_pool[1].cpu_base == JC_CPU_QW / 8 * 7);
    EXPECT(jc_pool[0].capacity == cap / 2 && jc_pool[1].capacity == cap / 2);
    a = put(896, 1, 0);
    EXPECT(a && a->goff == 0);
    b = put(128, 1, 2);
    EXPECT(b && b->goff == 896 && b->coff == JC_CPU_QW / 8 * 7);
    EXPECT(!put(16, 1, 2));
    kh1_cmd_natjcmap = 4;
    printf("jcsplit_test: cap=%u %s\n", cap, fails ? "FAIL" : "PASS");
    return fails != 0;
}
