#!/usr/bin/env python3
"""w_block (the GS worker's GIF blocks) by the code that sent them, per room, from a Vita kh1.log.

  tools/vita/gssenders.py kh1.log build/symbols/<ver>/kh1.elf <offset, hex: gsops.py prints it> 3:2,3:1

Reads the `gs senders (w_block by the send's caller)` lines (PlatDmaSend's return address, ms sampled, blocks, qwords
by kind) and averages them over the windows with 20 pictures or more (docs/gs-worker-ops.md).
"""
import sys, re, bisect
from collections import defaultdict
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import gsops
log,elf,off,rooms=sys.argv[1],sys.argv[2],int(sys.argv[3],16),sys.argv[4].split(',')
syms=gsops.symbols(elf); ks=sorted(syms)
REST=0xffffffff  # (#504: the table's last slot, every sender that found it full: no code address)
def addr(a): return REST if a=='the rest' else int(a,16)
def name(a):
    if a==REST: return 'the rest'
    x=a-1-off; i=bisect.bisect_right(ks,x)-1
    return '%s+0x%x'%(syms[ks[i]],x-ks[i]) if i>=0 else '?'
room='?';cur=None;W=[]
for l in open(log,errors='replace'):
    m=re.search(r'room change \d+ at frame \d+: world (-?\d+) room (-?\d+)',l)
    if m: room=m[1]+':'+m[2]; continue
    if re.match(r'kh1-vita: watchdog \d+ ms: frame',l): cur={'room':room,'s':{},'pic':0}; W.append(cur); continue
    if cur is None: continue
    m=re.search(r'\[O5\] natobj=\d+: (\d+) pictures',l)
    if m: cur['pic']=int(m[1])
    if l.startswith('kh1-vita: gs senders'):
        for a,ms,b,qw,tags,pk,ad,rl,im in re.findall(r'([0-9a-f]{8}|the rest) (\d+) ms \((\d+) blocks, (\d+) K qw: (\d+) tags, (\d+) K packed, (\d+) K A\+D, (\d+) K reglist, (\d+) K image\)',l):
            cur['s'][addr(a)]=list(map(int,(ms,b,qw,tags,pk,ad,rl,im)))
    if l.startswith("kh1-vita: gs senders' parts:"):  # (0.0.223 on: each sender's time by part, us)
        for a,us,cu,cn,tu,tn,pu,pn,iu,pr,hk,dr,rp in re.findall(r'([0-9a-f]{8}|the rest) (\d+) us: CLUT (\d+) us \((\d+)\), lookups (\d+) us \((\d+)\), copies (\d+) us \((\d+)\), images (\d+) us, (\d+) primitive ops(?:, hook (\d+) us, draw (\d+) us, (\d+) repeats)?',l):
            cur.setdefault('p',{})[addr(a)]=list(map(int,(us,cu,cn,tu,tn,pu,pn,iu,pr,hk or 0,dr or 0,rp or 0)))
for r in rooms:
    ws=[w for w in W if w['room']==r and w['pic']>=20 and w['s']]; n=len(ws)
    if not n: continue
    t=defaultdict(lambda:[0]*8)
    for w in ws:
        for a,v in w['s'].items():
            for i in range(8): t[a][i]+=v[i]
    print('room %s, %d windows (ms, blocks, K qw, tags, K packed, K A+D, K reglist, K image a window)'%(r,n))
    for a,v in sorted(t.items(),key=lambda kv:-kv[1][0])[:10]:
        print('  %-34s %5.0f ms %6.0f blk %5.1f Kqw %6.0f tags | packed %.1f A+D %.1f reglist %.1f image %.1f'%(name(a),*(x/n for x in v)))
    pw=[w for w in ws if w.get('p')]
    if pw:
        P=defaultdict(lambda:[0]*12)
        for w in pw:
            for a,v in w['p'].items():
                for i in range(12): P[a][i]+=v[i]
        m=len(pw)
        # (0.0.224 on: the hook holds the lookups, so the rest leaves out the hook and the draw marks, not the lookups)
        print('  by part, ms a window (%d windows): all | CLUT loads (n) | lookups (n) | primitive hook, lookups in it | '
              'GS memory draw marks | local copies (n) | images | the rest (decode, registers) | primitive ops | '
              'hudskip repeats'%m)
        for a,v in sorted(P.items(),key=lambda kv:-kv[1][0])[:10]:
            us,cu,cn,tu,tn,pu,pn,iu,pr,hk,dr,rp=(x/m for x in v)
            rest=us-cu-pu-iu-(hk+dr if hk or dr else tu)
            print('  %-34s %5.0f | %4.0f (%5.0f) | %4.0f (%5.0f) | %5.0f | %4.0f | %4.0f (%4.0f) | %4.0f | %5.0f | %6.0f | %5.0f'
                  %(name(a),us/1e3,cu/1e3,cn,tu/1e3,tn,hk/1e3,dr/1e3,pu/1e3,pn,iu/1e3,rest/1e3,pr,rp))
