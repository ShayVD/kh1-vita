/* 2026-11-12 (dma-walk, docs/native-plan.md "P2 / P3 handed back in the Destiny Islands' beach"; config.txt
 * natp23diag=1, host KH1_HOST_NATP23DIAG=1; 0 the default): a diagnostic only, included by vu1.c after vu1_draw.h.
 *
 * In the user's 0.2.0 run every P2 / P3 batch was handed back to the program from frame 35,889 on (the beach di00_01
 * after an event; ~880 ms of a 2 s window in the VU1 interpreter, 30 -> 9.5 pictures/s) with nd_23_build's "a vertex
 * outside the z planes".  nd_23_build itself is being rewritten (ggdrn), so this re-tests, from outside it, each P2 /
 * P3 batch the native path gave back: the same vertices (VU memory once the held unpacks are written), the same
 * matrix (vf13-16) and screen w row (vf01-04) and the same tests, and counts which rule each batch hits: a vertex
 * behind the eye (w <= 0), past the far plane (z > w), past the near plane in front of the eye (z < -w, which
 * natp23clip clips), the screen w <= 0, too many vertices for the clipper; by how far past the far plane (z / w);
 * and the room it happened in.  Nothing it reads or counts changes what is drawn */
int kh1_vu1_z23diag;
/* [P2, P3]: batches re-tested, batches with a vertex past each rule (one batch may count in several), batches whose
 * only reason is the far plane, vertices tested and past the far plane, the far vertices by z / w (<= 1.001, 1.01,
 * 1.1, 2, 10, more), batches with no vertex outside (given back for another reason) */
u32 kh1_z23d_n[2], kh1_z23d_eye[2], kh1_z23d_far[2], kh1_z23d_near[2], kh1_z23d_sw[2], kh1_z23d_big[2], kh1_z23d_faronly[2],
    kh1_z23d_v[2], kh1_z23d_farv[2], kh1_z23d_hist[2][6], kh1_z23d_none[2];
f32 kh1_z23d_cm[4][4], kh1_z23d_fog[2]; /* the last re-tested batch's clip matrix (vf13-16) and P3's fog a, b */
f32 kh1_z23d_sz[2][4]; /* 2026-11-12 (natp23far): its screen matrix's (vf01-04) z and w rows: the GS's Z = z . c / w . c */
static void z23_diag(int p3, u32 pc) {
    const u32 *h = mem[top & (DATA_QW - 1)];
    u32 nv = h[0] & 0x7FFF, j, k, i2 = top + 1, eye = 0, far = 0, nr = 0, sw0 = 0, idle = p3 ? 0x83 : 0x51;
    f32 cm[4][4], sw[4];
    if (pc != 0xd && pc != idle) return;
    if (!nv || nv * 7u + 8 > DATA_QW) return;
    for (k = 0; k < 4; k++) {
        sw[k] = kh1_z23d_sz[1][k] = fin(vf[1 + k][3]);
        kh1_z23d_sz[0][k] = fin(vf[1 + k][2]);
        for (j = 0; j < 4; j++) cm[k][j] = kh1_z23d_cm[k][j] = fin(vf[13 + k][j]);
    }
    kh1_z23d_fog[0] = fin(vf[p3 ? 30 : 12][3]);
    kh1_z23d_fog[1] = fin(vf[31][3]);
    kh1_z23d_n[p3]++;
    for (j = 0; j < nv; j++, i2 += 3) {
        const u32 *p = mem[i2 & (DATA_QW - 1)];
        f32 x = fin(p[0]), y = fin(p[1]), z = fin(p[2]), cx, cy, cz, cw, ws;
        cx = ((cm[0][0] * x + cm[1][0] * y) + cm[2][0] * z) + cm[3][0];
        cy = ((cm[0][1] * x + cm[1][1] * y) + cm[2][1] * z) + cm[3][1];
        cz = ((cm[0][2] * x + cm[1][2] * y) + cm[2][2] * z) + cm[3][2];
        cw = ((cm[0][3] * x + cm[1][3] * y) + cm[2][3] * z) + cm[3][3];
        ws = ((sw[0] * cx + sw[1] * cy) + sw[2] * cz) + sw[3] * cw;
        kh1_z23d_v[p3]++;
        if (!(cw > 0.0f)) {
            eye = 1;
            continue;
        }
        if (cz > cw) {
            f32 r = cz / cw;
            far = 1;
            kh1_z23d_farv[p3]++;
            kh1_z23d_hist[p3][r <= 1.001f ? 0 : r <= 1.01f ? 1 : r <= 1.1f ? 2 : r <= 2.0f ? 3 : r <= 10.0f ? 4 : 5]++;
        } else if (cz < -cw)
            nr = 1;
        if (!(ws > 0.0f)) sw0 = 1;
    }
    kh1_z23d_eye[p3] += eye;
    kh1_z23d_far[p3] += far;
    kh1_z23d_near[p3] += nr;
    kh1_z23d_sw[p3] += sw0;
    kh1_z23d_big[p3] += nv > Z23_MAX;
    kh1_z23d_faronly[p3] += far && !eye && !sw0 && nv <= Z23_MAX;
    kh1_z23d_none[p3] += !eye && !far && !nr && !sw0 && nv <= Z23_MAX;
}
