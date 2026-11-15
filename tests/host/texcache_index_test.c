/* Indexed versus original circular enumeration, with independently checked
 * fresh pixels. Exercise versions, collisions, eviction/unlink and slot 255. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/texcache.h"
#define KEYS 320
static KH1TexCache scan,indexed;
static u32 seeds[KEYS],versions[KEYS],stamps[KEYS],random_state;
static int raw_known,ver_known,sig_known;
#define CHECK(x) do { if(!(x)) {printf("texcache_index_test: line %d: %s\n",__LINE__,#x);return 1;} } while(0)
static u32 random_word(void) {random_state=random_state*1664525u+1013904223u;return random_state;}
static u32 layout(u32 k) {return 2u<<26|2u<<30|(k+1);}
static u32 key(u32 lo) {return (lo&0x3fff)-1;}
static void pixels(u32 lo,u32 *out) {
    u32 i;
    for(i=0;i<16;i++)out[i]=(lo*2654435761u+seeds[key(lo)]*97u)^(i*0x85ebca6bu);
}
static void read_tex(u32 lo,u32 hi,u32 *out,void *ctx) {
    (void)hi;if(ctx)(*(u32 *)ctx)++;pixels(lo,out);
}
static u32 raw(u32 lo,u32 hi,u32 *out,u32 max) {
    (void)hi;
    if(!raw_known || max<4)return 0;
    out[0]=lo;out[1]=seeds[key(lo)];out[2]=0xaabbccdd;out[3]=0x12345678;return 4;
}
static int same(u32 lo,u32 hi,const u32 *saved,u32 n) {
    u32 current[4];return n==4 && raw(lo,hi,current,4)==4 && !memcmp(saved,current,16);
}
static u32 ver(u32 lo,u32 hi) {(void)hi;return ver_known?versions[key(lo)]:0;}
static int sig(u32 lo,u32 hi,u32 *out) {
    (void)hi;if(!sig_known)return 0;
    out[0]=lo*0x85ebca6bu+seeds[key(lo)];out[1]=seeds[key(lo)]^0x91234567;return 1;
}
static int audit(const KH1TexCache *c) {
    u8 seen[KH1_TEXCACHE_SLOTS];u32 h,n,total=0,texels=0,i;
    memset(seen,0,sizeof seen);
    for(h=0;h<KH1_TEXCACHE_BUCKETS;h++) {
        u32 previous=0;
        for(n=c->layout_head[h];n;n=c->layout_next[n-1]) {
            if(n>c->capacity || n<=previous || seen[n-1] || !c->slot[n-1].n)return 0;
            seen[n-1]=1;previous=n;total++;
        }
    }
    for(i=0;i<KH1_TEXCACHE_SLOTS;i++) {
        if((c->slot[i].n!=0)!=(seen[i]!=0))return 0;
        texels+=c->slot[i].n;
    }
    return total==c->entries && texels==c->texels;
}
static int stats_equal(void) {
#define EQ(field) if(scan.field!=indexed.field)return 0
    EQ(frame);EQ(use);EQ(texels);EQ(draws);EQ(stamp_hits);EQ(hash_hits);EQ(decodes);
    EQ(targets);EQ(full);EQ(hashed);EQ(decoded);EQ(raw_hits);EQ(ver_hits);EQ(sig_hits);
    EQ(ver_bad);EQ(last);EQ(hint_hits);EQ(evict_budget);EQ(evict_slots);EQ(redecodes);
    EQ(changed);EQ(entries);EQ(peak_entries);
#undef EQ
    return 1;
}
static int differential(u32 capacity,int mode) {
    u32 i,k,choice,lo,hi,fresh[16],a_reads=0,b_reads=0,target;
    const u32 *a,*b;int da,db;
    kh1_texcache_capacity=capacity;kh1_texcache_budget=KH1_TEXCACHE_TEXELS;
    CHECK(!kh1_texcache_init(&scan) && !kh1_texcache_init(&indexed));
    memset(seeds,0,sizeof seeds);for(i=0;i<KEYS;i++)versions[i]=stamps[i]=1;
    if(mode>=1)scan.raw=indexed.raw=raw;
    if(mode>=2)scan.same=indexed.same=same;
    if(mode>=3) {scan.ver=indexed.ver=ver;scan.ver_check=indexed.ver_check=1;}
    if(mode>=4)scan.sig=indexed.sig=sig;
    random_state=1234;
    for(i=0;i<6000;i++) {
        if(!(i%32)){kh1_texcache_frame(&scan);kh1_texcache_frame(&indexed);}
        k=random_word()%(i<2500?48:KEYS);choice=random_word();
        if(choice&1){seeds[k]=(choice>>8)%4;versions[k]++;stamps[k]++;}
        else if(choice&2)stamps[k]++; /* re-upload unchanged bytes */
        raw_known=(choice>>3&3)!=0;ver_known=(choice>>5&3)!=0;sig_known=(choice>>7&3)!=0;
        scan.ver_check=indexed.ver_check=mode>=3 && raw_known;
        lo=layout(k);hi=random_word()&~3u;target=i%211==0;
        if(i==4000)kh1_texcache_budget=1024; /* force budget as well as slot eviction */
        if(!(i%17)){memset(scan.hint,0,sizeof scan.hint);memset(indexed.hint,0,sizeof indexed.hint);}
        kh1_texcache_indexed=0;a=kh1_texcache_get(&scan,lo,hi,stamps[k],target,read_tex,&a_reads,&da);
        kh1_texcache_indexed=1;b=kh1_texcache_get(&indexed,lo,hi,stamps[k],target,read_tex,&b_reads,&db);
        CHECK((a!=0)==(b!=0) && da==db && a_reads==b_reads && stats_equal());
        pixels(lo,fresh);
        CHECK(!a || (!memcmp(a,fresh,sizeof fresh) && !memcmp(b,fresh,sizeof fresh)));
        if(!(i%127))CHECK(audit(&scan) && audit(&indexed));
    }
    CHECK(!scan.ver_bad && !indexed.ver_bad && audit(&scan) && audit(&indexed));
    CHECK(indexed.index_searches && indexed.index_visits && indexed.index_candidates);
    kh1_texcache_free(&scan);kh1_texcache_free(&indexed);return 0;
}
static int pressure(u32 capacity,u32 *decodes,u32 *evictions) {
    u32 pass,k,reads=0;int decoded;
    kh1_texcache_capacity=capacity;kh1_texcache_indexed=1;kh1_texcache_budget=KH1_TEXCACHE_TEXELS;
    CHECK(!kh1_texcache_init(&indexed));
    for(pass=0;pass<3;pass++)for(k=0;k<160;k++) {
        kh1_texcache_frame(&indexed);
        CHECK(kh1_texcache_get(&indexed,layout(k),0,1,0,read_tex,&reads,&decoded));
    }
    *decodes=indexed.decodes;*evictions=indexed.evict_slots;
    CHECK(!indexed.evict_budget && audit(&indexed));kh1_texcache_free(&indexed);return 0;
}
/* 2026-11-12 (texkey): textures bound to a source (renderer B's uploads into a few GS addresses, a new source each
 * upload): the cache with the source key (kh1_texcache_srckey 1) and without (0) give the fresh texels at every
 * lookup, the keyed one decodes no more, and the index answers the bound ones without a scan */
static u32 bound[KEYS],gen[KEYS];
static int src_key(u32 lo,u32 hi,u32 *out) {
    u32 k=key(lo);(void)hi;
    if(!bound[k])return 0;
    out[0]=0x81000000u+k*0x1000;out[1]=64;out[2]=gen[k];return 1;
}
static int src_read(u32 lo,u32 hi,u32 *out) {
    if(!bound[key(lo)])return -1;
    (void)hi;pixels(lo,out);return 0;
}
static int source_keys(void) {
    static KH1TexCache a,b;
    u32 i,k,choice,lo,fresh[16],ra=0,rb=0;const u32 *x,*y;int da,db;
    kh1_texcache_capacity=256;kh1_texcache_indexed=1;kh1_texcache_budget=KH1_TEXCACHE_TEXELS;
    CHECK(!kh1_texcache_init(&a) && !kh1_texcache_init(&b));
    memset(seeds,0,sizeof seeds);memset(bound,0,sizeof bound);memset(gen,0,sizeof gen);
    for(i=0;i<KEYS;i++)versions[i]=stamps[i]=1;
    a.src=b.src=src_key;a.srcread=b.srcread=src_read;a.srcdirect=b.srcdirect=src_key;
    a.raw=b.raw=raw;a.same=b.same=same;a.ver=b.ver=ver;a.sig=b.sig=sig;
    random_state=777;
    for(i=0;i<40000;i++) {
        if(!(i%48)){kh1_texcache_frame(&a);kh1_texcache_frame(&b);}
        k=random_word()%(i<20000?8:KEYS);choice=random_word();
        if(choice&1) { /* an upload: bound to a new source (some of them the bytes of an earlier one) */
            seeds[k]=(choice>>8)%6;bound[k]=(choice>>12&3)!=0;gen[k]=seeds[k]*7+k;versions[k]++;stamps[k]++;
        } else if(choice&2)stamps[k]++;
        raw_known=(choice>>3&3)!=0;ver_known=(choice>>5&3)!=0;sig_known=(choice>>7&3)!=0;
        lo=layout(k);
        kh1_texcache_srckey=0;x=kh1_texcache_get(&a,lo,0,stamps[k],0,read_tex,&ra,&da);
        kh1_texcache_srckey=1;y=kh1_texcache_get(&b,lo,0,stamps[k],0,read_tex,&rb,&db);
        pixels(lo,fresh);
        CHECK(x && y && !memcmp(x,fresh,sizeof fresh) && !memcmp(y,fresh,sizeof fresh));
        if(!(i%127))CHECK(audit(&a) && audit(&b));
    }
    CHECK(b.decodes<=a.decodes && b.src_decodes<=a.src_decodes && b.srckey_hits && b.srckey_hits<=b.srckey_tries && !a.srckey_tries);
    printf("texcache_index_test: texkey: %u lookups, decodes %u / %u, from a source %u / %u (texkey=0 / 1), %u of %u source-key tries answered\n",
           b.draws,a.decodes,b.decodes,a.src_decodes,b.src_decodes,b.srckey_hits,b.srckey_tries);
    kh1_texcache_free(&a);kh1_texcache_free(&b);kh1_texcache_srckey=1;return 0;
}
/* 2026-11-14 (objtex): entries by a caller's key (kh1_texcache_get_key): one layout under many keys (renderer B's
 * slot), the texels always the fill's and made once a key while the entry is kept; and an entry is shared with
 * kh1_texcache_get's source path when the key is the source's, whichever of the two made it */
static u32 fill_seed,fills,fill_lo;
static int fill(u32 *out,void *ctx) {
    u32 i;(void)ctx;fills++;
    if(fill_lo){pixels(fill_lo,out);return 0;}
    for(i=0;i<16;i++)out[i]=(fill_seed*0x9e3779b1u)^(i*0x85ebca6bu);
    return 0;
}
static int file_keys(void) {
    static KH1TexCache c;
    u32 i,j,k,k3[3],lo=layout(5),want[16],reads=0;const u32 *t,*u;int d;
    kh1_texcache_capacity=256;kh1_texcache_indexed=1;kh1_texcache_budget=KH1_TEXCACHE_TEXELS;kh1_texcache_srckey=1;
    CHECK(!kh1_texcache_init(&c));
    memset(seeds,0,sizeof seeds);memset(bound,0,sizeof bound);memset(gen,0,sizeof gen);
    c.src=src_key;c.srcread=src_read;c.srcdirect=src_key;
    random_state=4242;fills=0;fill_lo=0;
    for(i=0;i<20000;i++) {
        if(!(i%48))kh1_texcache_frame(&c);
        k=random_word()%40;fill_seed=k;
        k3[0]=0x82000000u+k*0x100;k3[1]=64;k3[2]=k*7;
        t=kh1_texcache_get_key(&c,lo,0,k3,fill,0,&d);
        for(j=0;j<16;j++)want[j]=(k*0x9e3779b1u)^(j*0x85ebca6bu);
        CHECK(t && !memcmp(t,want,sizeof want) && c.last>=0 && c.slot[c.last].tex==t);
        if(!(i%127))CHECK(audit(&c));
    }
    CHECK(fills==40 && c.decodes==40 && c.key_gets==20000 && c.key_hits==20000-40 && c.entries==40);
    /* the GS path decodes layout 7 from its source; the same key then finds that entry, no fill */
    bound[7]=1;gen[7]=3;seeds[7]=2;stamps[7]=5;
    t=kh1_texcache_get(&c,layout(7),0,5,0,read_tex,&reads,&d);
    CHECK(t && d && c.src_decodes==1);
    k3[0]=0x81000000u+7*0x1000;k3[1]=64;k3[2]=3;fill_lo=layout(7);
    u=kh1_texcache_get_key(&c,layout(7),0,k3,fill,0,&d);
    CHECK(u==t && !d && fills==40);
    /* a key's entry made from the file first; the GS path's lookup of that source is answered by it, no decode */
    bound[9]=1;gen[9]=11;seeds[9]=4;
    k3[0]=0x81000000u+9*0x1000;k3[1]=64;k3[2]=11;fill_lo=layout(9);
    t=kh1_texcache_get_key(&c,layout(9),0,k3,fill,0,&d);
    pixels(layout(9),want);
    CHECK(t && d && fills==41 && !memcmp(t,want,sizeof want));
    i=c.decodes;j=c.src_decodes;
    u=kh1_texcache_get(&c,layout(9),0,77,0,read_tex,&reads,&d);
    CHECK(u==t && !d && c.decodes==i && c.src_decodes==j && !reads && audit(&c));
    /* the same bytes under another key: the entry found by its bytes takes the key, nothing kept twice */
    k3[2]=12;
    u=kh1_texcache_get_key(&c,layout(9),0,k3,fill,0,&d);
    CHECK(u==t && !d && fills==42 && c.decodes==i);
    printf("texcache_index_test: objtex: 20000 lookups by key over one layout, 40 fills; entries shared with the source path both ways\n");
    kh1_texcache_free(&c);fill_lo=0;return 0;
}
int main(void) {
    u32 cap,k,old_dec,new_dec,old_evict,new_evict;int mode,decoded;
    for(cap=128;cap<=256;cap*=2)for(mode=0;mode<5;mode++)CHECK(!differential(cap,mode));
    CHECK(!source_keys());
    CHECK(!file_keys());
    CHECK(!pressure(128,&old_dec,&old_evict) && !pressure(256,&new_dec,&new_evict));
    CHECK(old_dec==480 && new_dec==160 && old_evict && !new_evict);
    kh1_texcache_capacity=256;CHECK(!kh1_texcache_init(&indexed));
    for(k=0;k<256;k++)CHECK(kh1_texcache_get(&indexed,layout(k),0,1,0,read_tex,0,&decoded));
    CHECK(indexed.last==255 && indexed.entries==256);
    k=indexed.hint_hits;
    CHECK(kh1_texcache_get(&indexed,layout(255),0,1,0,read_tex,0,&decoded));
    CHECK(!decoded && indexed.last==255 && indexed.hint_hits==k+1);
    /* A full current frame is pinned: no entry may be reclaimed. */
    CHECK(!kh1_texcache_get(&indexed,layout(300),0,1,0,read_tex,0,&decoded));
    CHECK(indexed.full==1 && !indexed.evict_slots && audit(&indexed));
    kh1_texcache_free(&indexed);
    printf("texcache_index_test: 60000 differential lookups preserve pixels/stats; 160-texture cycle decodes %u -> %u; slot 255 and frame pinning OK\n",old_dec,new_dec);
    return 0;
}
