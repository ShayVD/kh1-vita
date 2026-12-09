/* 2026-12-07 (natra-nmap; docs/native-renderer-a.md "The map's materials carry their answers"; config.txt nmat=, host
 * KH1_HOST_NMAT; 1 the default).  Included by pipes.c (its tex_lookup reads it); dmawalk.c's raclut names the material.
 *
 * A map group's DIRECT is a material (dmawalk.c raclut: its record's address, qwords and natgrid's generation).  While
 * raclut gives a learned material its answer, dmawalk.c tells the recorder which one it is (kh1_pipes_nm_mat: its index
 * in raclut's table and the count of the learning that made it); the texture lookups of the group's draws (the TEX0
 * the material wrote) then take the material's kept answer for the texture's pages - their newest stamp and the
 * target they lie in (kh1_gsmem_tex_stamp / kh1_gsmem_tex_target, which scan the texture's pages) - with no scan,
 * while the change counts of the groups of pages the texture lies in (gsmem.h KH1GsPgv) are as when it was read:
 * every write of a page's stamp, drawn bits or target moves its group's count, so the answer is the scan's.  The first
 * use of a material (or of one whose pages moved) scans as before and keeps the answer.  The rest of the lookup (the
 * texture cache's get, the ops) is as before, so every op and cache mark is the same.
 *
 * 0: every lookup scans the pages; 2, the check mode: the scan made too and compared with the kept answer
 * (kh1_pipes_nm_n[5], [6]); the scan's answer is used */
int kh1_pipes_nmat = 1;
/* [0] lookups given the material's answer, [1] answers kept (scanned), [2] lookups of a material not of its TEX0,
 * [3] scanned again: the pages moved, [4] not keepable (a format the model does not keep, too many page groups), [5]
 * check mode compared, [6] of them different, [7] of [3] the scan's answer the same as the one kept (2026-12-08) */
u32 kh1_pipes_nm_n[8];
#define NM_TAB 1024u /* (dmawalk.c RAC_TAB) */
typedef struct {
    u32 id, lo, hi, stamp, target;
    KH1GsPgv k;
} NmMat;
static NmMat *nm_tab;
static s32 nm_cur = -1;
static u32 nm_cur_id;
/* dmawalk.c raclut: the material whose answer was just given (idx ~0u: none), until the next DIRECT or the op's end */
void kh1_pipes_nm_mat(u32 idx, u32 id) {
    nm_cur = -1;
    if (!kh1_pipes_nmat || idx >= NM_TAB) return;
    if (!nm_tab && !(nm_tab = (NmMat *)calloc(NM_TAB, sizeof *nm_tab))) return;
    nm_cur = (s32)idx;
    nm_cur_id = id;
}
/* the stamp and target of TEX0 (lo, hi)'s pages, as kh1_gsmem_tex_stamp / kh1_gsmem_tex_target give them */
static void nm_stamp(u32 lo, u32 hi, u32 *stamp, u32 *target) {
    NmMat *m;
    if (nm_cur < 0 || !kh1_pipes_nmat) {
        *stamp = kh1_gsmem_tex_stamp(lo, hi);
        *target = kh1_gsmem_tex_target(lo, hi);
        return;
    }
    m = &nm_tab[nm_cur];
    if (m->id == nm_cur_id && m->k.n && m->lo == lo && m->hi == hi && kh1_gsmem_pgv_same(&m->k)) {
        kh1_pipes_nm_n[0]++;
        if (kh1_pipes_nmat != 2) {
            *stamp = m->stamp;
            *target = m->target;
            return;
        }
        *stamp = kh1_gsmem_tex_stamp(lo, hi);
        *target = kh1_gsmem_tex_target(lo, hi);
        kh1_pipes_nm_n[5]++;
        if (*stamp != m->stamp || *target != m->target) {
            if (kh1_pipes_nm_n[6]++ < 8)
                printf("kh1-host: nmat check: TEX0 %08x %08x: kept stamp %u target %u, the scan's %u %u\n", lo, hi,
                       m->stamp, m->target, *stamp, *target);
        }
        return;
    }
    if (m->id == nm_cur_id && m->k.n && (m->lo != lo || m->hi != hi)) {
        kh1_pipes_nm_n[2]++; /* (another TEX0 in the group: scanned, the material's answer kept as it was) */
        *stamp = kh1_gsmem_tex_stamp(lo, hi);
        *target = kh1_gsmem_tex_target(lo, hi);
        return;
    }
    *stamp = kh1_gsmem_tex_stamp(lo, hi);
    *target = kh1_gsmem_tex_target(lo, hi);
    if (m->id == nm_cur_id && m->k.n) { /* (the pages moved: [7] those whose answer came out the same) */
        kh1_pipes_nm_n[3]++;
        kh1_pipes_nm_n[7] += *stamp == m->stamp && *target == m->target;
    }
    m->id = nm_cur_id;
    m->lo = lo;
    m->hi = hi;
    m->stamp = *stamp;
    m->target = *target;
    m->k.n = 0;
    if (!kh1_gsmem_pgv_take(&m->k, lo, hi)) {
        m->k.n = 0;
        kh1_pipes_nm_n[4]++;
        return;
    }
    kh1_pipes_nm_n[1]++;
}
