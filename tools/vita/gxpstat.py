"""gxpstat.py (docs/shader-cache-plan.md): measure the GXP programs of a vitaGL shader cache folder.

Each file is serialize_shader's layout (third_party/vitaGL source/custom_shaders.c): u32 matrix count and indices, u32
uniform block count and blocks, then the GXP program.  The GXP header's fields are read at the offsets of Vita3K's
SceGxmProgram (parameter count 0x24, primary / secondary register counts 0x30 / 0x32, temporaries 0x34, primary program
instruction count 0x3c and its offset 0x40, secondary program instruction count 0x44); the parameter names come from the
parameter table (a: attribute, u: uniform, s: sampler).  An instruction is one 64-bit USSE instruction.  An assert checks
that the primary program's offset and count land inside the program.

  python3 -I tools/vita/gxpstat.py CACHE/v4 [shaderkeys.txt] > table.tsv   (shaderkeys.c's output adds the decoded state)"""
import os, struct, sys

def u16(b, o): return struct.unpack_from('<H', b, o)[0]
def u32(b, o): return struct.unpack_from('<I', b, o)[0]

def parse(path):
    b = open(path, 'rb').read()
    o = 0
    nm = u32(b, o); o += 4 + 4 * nm
    nb = u32(b, o); o += 4
    for _ in range(nb):
        o += 1; ln = b[o]; o += 1 + ln
    g = b.find(b'GXP\0', o)
    assert g >= 0, path
    p = b[g:]
    size = u32(p, 8)
    r = dict(file=len(b), gxp=size, type='frag' if '/f/' in path else 'vert')
    r['params'] = u32(p, 0x24)
    poff = 0x28 + u32(p, 0x28)
    r['pa'] = u16(p, 0x30); r['sa'] = u16(p, 0x32); r['temps'] = u32(p, 0x34)
    r['phases'] = u16(p, 0x3a)
    r['instr1'] = u32(p, 0x3c)
    off1 = 0x40 + u32(p, 0x40)
    r['instr2'] = u32(p, 0x44)
    assert off1 + 8 * r['instr1'] <= size + 8, (path, off1, r)
    names = []
    for i in range(r['params']):
        q = poff + 16 * i
        no = q + u32(p, q)
        e = p.index(b'\0', no)
        cat = p[q + 4] & 0xf
        names.append(('a', 'u', 's', 'x', 'B')[cat] + ':' + p[no:e].decode('ascii', 'replace') if cat < 5 else '?')
    r['names'] = ' '.join(names)
    return r

def main():
    root = sys.argv[1]
    desc = {}
    if len(sys.argv) > 2:
        for line in open(sys.argv[2]):
            parts = line.rstrip('\n').split(' ', 2)
            if len(parts) == 3 and parts[0] in 'VF?':
                desc[parts[1]] = parts[2]
    print('\t'.join(['hash', 'type', 'file', 'gxp', 'instr1', 'instr2', 'pa', 'sa', 'temps', 'params', 'names', 'decode']))
    for d, _, fs in sorted(os.walk(root)):
        for f in sorted(fs):
            if not f.endswith('.gxp'):
                continue
            r = parse(os.path.join(d, f))
            h = f[:-4]
            print('\t'.join(str(x) for x in [h, r['type'], r['file'], r['gxp'], r['instr1'], r['instr2'], r['pa'], r['sa'],
                                             r['temps'], r['params'], r['names'], desc.get(h, '')]))

main()
