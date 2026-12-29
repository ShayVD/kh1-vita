#!/usr/bin/env python3
"""Inventory the retired direct API and verify the selected Vita graphics backend."""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GROUPS = {
    'glBindFramebuffer / vglBindSharedDepthBuffer / glViewport': 'BeginScene ColorSurfaceInit CreateRenderTarget DepthStencilSurfaceInit DepthStencilSurfaceSetForceLoadMode DepthStencilSurfaceSetForceStoreMode DestroyRenderTarget SetViewport',
    'glFlush / glFinish; per-scene polling explicitly disabled': 'EndScene Finish GetNotificationRegion',
    'vitaGL allocators and mapped VBO/texture storage': 'MapMemory',
    'glCreateShader / glCompileShader / glLinkProgram / glGetUniformLocation': 'ProgramCheck ProgramFindParameterByName ProgramParameterGetResourceIndex ShaderPatcherCreateFragmentProgram ShaderPatcherCreateVertexProgram ShaderPatcherRegisterProgram',
    'glUseProgram / glUniform4fv': 'ReserveFragmentDefaultUniformBuffer ReserveVertexDefaultUniformBuffer SetFragmentProgram SetVertexProgram SetUniformDataF',
    'glDrawArrays / glDrawElements / glVertexAttribPointer': 'Draw SetVertexStream',
    'glEnable / glFrontFace / glDepthFunc / glDepthMask / glStencilFunc / glStencilOp / glScissor; point and line width default 1': 'SetCullMode SetFrontDepthFunc SetFrontDepthWriteEnable SetFrontPointLineWidth SetFrontStencilFunc SetFrontStencilRef SetRegionClip SetTwoSidedEnable',
    'glBindTexture / vglSetupTexture / vglTexturePalettePointer / glTexParameteri': 'SetFragmentTexture TextureInitLinear TextureInitLinearStrided TextureSetMagFilter TextureSetMinFilter TextureSetPalette TextureSetUAddrMode TextureSetVAddrMode',
}

# The only direct GXM calls the port's own files may make: file -> function -> API -> how many times. None submits
# or configures drawing. Any other file, function, API or number of calls fails, in the source and in the objects.
ALLOWED = {
    # The display owner may wait for vitaGL's display queue at orderly process shutdown.
    'display.c': {'kh1_vita_display_finish': {'sceGxmDisplayQueueFinish': 1}},
    # bigpool (#302): maps the one memory block of the port's own for large textures, outside vitaGL's pools.
    # rt_fits (#530): a render target made and given back at once, to know that vitaGL's own will be: it draws nothing
    'vitagl.c': {'bigpool_make': {'sceGxmMapMemory': 1},
                 'rt_fits': {'sceGxmCreateRenderTarget': 1, 'sceGxmDestroyRenderTarget': 1}},
    # The movie player is covered. The video decoder writes its pictures into memory blocks of the port's own, which
    # vitaGL does not allocate: each is mapped for the GPU and unmapped when it is freed, and the vitaGL texture that
    # shows it is pointed at it as a planar YUV texture. vitaGL still draws the picture.
    'movie.c': {'frame_alloc': {'sceGxmMapMemory': 1},
                'frame_free': {'sceGxmUnmapMemory': 1},
                'kh1_vita_movie_draw': {'sceGxmTextureInitLinear': 1, 'sceGxmTextureSetMinFilter': 1,
                                        'sceGxmTextureSetMagFilter': 1, 'sceGxmTextureSetUAddrMode': 1,
                                        'sceGxmTextureSetVAddrMode': 1}},
}
RETIRED = 'gxm.c'  # the old direct backend: not in the Vita build (checked below)
# The objects --elf needs; the other files' objects are checked where the build made them.
RENDER_FILES = ('vitagl.c', 'vgl_ui.c', 'display.c', 'menu.c', 'movie.c')
EXTENSIONS = ('vglBindSharedDepthBuffer', 'vglTexturePalettePointer', 'vglGetBufferDataPointer',
              'vglGetTextureStride', 'vglSetLogCallback', 'vglGetSceneFence', 'vglVertexUniformRowsKH1')


def strip_code(text):
    """C source with comments, strings and character constants blanked."""
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',
                  lambda m: ' ' + '\n' * m.group().count('\n'), text, flags=re.S)


def find_in_functions(text, pattern):
    """(function, match) for each match of pattern in the code; '#' in a directive, '' outside any function.

    Each branch of an #if starts at the depth the #if had, so branches that each open a block still balance."""
    code = strip_code(text)
    token = re.compile(r'^[ \t]*#(?:\\.|[^\\\n])*|[{};]|' + pattern, re.M | re.S)
    found, branches, depth, owner, head = [], [], 0, '', 0
    for m in token.finditer(code):
        t = m.group()
        if t.lstrip().startswith('#'):
            word = re.match(r'\s*#\s*(\w*)', t).group(1)
            if word.startswith('if'):
                branches.append((depth, owner))
            elif word.startswith('el') and branches:
                depth, owner = branches[-1]
            elif word == 'endif' and branches:
                branches.pop()
            found += [('#', x.group()) for x in re.finditer(pattern, t)]
            if not depth:
                head = m.end()
        elif t == '{':
            if not depth:
                before = re.sub(r'__attribute__\s*\(\(.*?\)\)', ' ', code[head:m.start()], flags=re.S)
                name = re.search(r'(\w+)\s*\(', before)
                owner = name.group(1) if name and '=' not in before else ''
            depth += 1
        elif t == '}':
            depth -= 1
            assert depth >= 0, 'unbalanced braces: the audit cannot tell which function a call is in'
            if not depth:
                owner, head = '', m.end()
        elif t == ';':
            if not depth:
                head = m.end()
        else:
            found.append((owner, t))
    assert not depth, 'unbalanced braces: the audit cannot tell which function a call is in'
    return found


def check_operations(header, backend):
    """The recorder's operations (the enum BEGIN_SCENE .. OPS) are exactly the cases of the backend's dispatch."""
    enums = [e for e in re.findall(r'\benum\b[^{};]*\{([^}]*)\}', strip_code(header)) if 'KH1_GXM_BEGIN_SCENE' in e]
    assert len(enums) == 1, 'gxmrec.h: no single enum with KH1_GXM_BEGIN_SCENE'
    names = [n.split('=')[0].strip() for n in enums[0].split(',') if n.strip()]
    assert names[0] == 'KH1_GXM_BEGIN_SCENE' and names[-1] == 'KH1_GXM_OPS', \
        f'gxmrec.h: the operations must run from KH1_GXM_BEGIN_SCENE to KH1_GXM_OPS: {names}'
    operations = set(names[:-1])
    # Other switches (the frame dump's) name some operations too: only the function that begins scenes counts.
    found = [(owner, t.split()[-1]) for owner, t in find_in_functions(backend, r'\bcase\s+KH1_GXM_\w+')]
    owners = {owner for owner, name in found if name == 'KH1_GXM_BEGIN_SCENE'}
    assert len(owners) == 1, f'vitagl.c: no single function dispatches KH1_GXM_BEGIN_SCENE: {sorted(owners)}'
    cases = {name for owner, name in found if owner in owners}
    assert cases == operations, (f'vitagl.c: operations without a case: {sorted(operations - cases)}; '
                                 f'cases that are no operation: {sorted(cases - operations)}')
    return cases


def check_source(name, text):
    """The file names a GXM function (called or not) only where ALLOWED says."""
    found = {}
    for owner, api in find_in_functions(text, r'\bsceGxm\w*'):
        calls = found.setdefault(owner, {})
        calls[api] = calls.get(api, 0) + 1
    allowed = ALLOWED.get(name, {})
    assert found == allowed, f'{name}: direct GXM use {found}, allowed {allowed}'


def check_imports(name, listing):
    """The object (nm -u) imports exactly the GXM functions its source is allowed."""
    found = set(re.findall(r'\bU (sceGxm\w*)$', listing, re.M))
    allowed = {api for calls in ALLOWED.get(name, {}).values() for api in calls}
    assert found == allowed, f'{name}.o: GXM imports {sorted(found)}, allowed {sorted(allowed)}'


def check_extensions(listing):
    """The library (nm -g --defined-only) defines every extension the port needs."""
    missing = [s for s in EXTENSIONS if not re.search(r'\bT ' + s + r'$', listing, re.M)]
    assert not missing, f'libvitaGL.a: missing extensions {missing}'


def audit():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--elf', type=Path, help='also verify the linked Vita executable')
    mode.add_argument('--source-only', action='store_true',
                      help="check the port's sources alone: no Vita toolchain, build/deps or vitaGL needed, no report")
    args = parser.parse_args()
    mapping = {'sceGxm'+name: replacement for replacement, names in GROUPS.items() for name in names.split()}
    vita = ROOT/'host/vita'
    apis = set(re.findall(r'\bsceGxm\w+(?=\s*\()',(vita/RETIRED).read_text()))
    assert apis <= mapping.keys(), f'Unmapped GXM APIs: {apis-mapping.keys()}'
    cases = check_operations((ROOT/'host/include/platform/gxmrec.h').read_text(), (vita/'vitagl.c').read_text())
    sources = sorted(p.relative_to(vita).as_posix() for p in vita.rglob('*.[ch]'))
    sources.remove(RETIRED)
    assert set(RENDER_FILES) <= set(sources), f'missing: {set(RENDER_FILES)-set(sources)}'
    for name in sources:
        check_source(name, (vita/name).read_text())
    build = (ROOT/'tools/vita/build.py').read_text()
    assert '("vita", ("gxm.c",))' in build and '"-lvita2d"' not in build, 'build.py: the retired backend is linked'
    assert 't["libs"][0] = os.path.join(vgl, "libvitaGL.a")' in build, 'build.py: libvitaGL.a is not linked'
    if args.source_only:
        print(f'vitaGL audit: PASS (source only: {len(cases)} commands, {len(sources)} files)')
        return
    metadata = json.loads((ROOT/'build/deps/vitagl.json').read_text())
    library = Path(metadata['source'])
    sdk = Path(os.environ.get('VITASDK', Path.home()/'vitasdk'))
    nm = str(sdk/'bin/arm-vita-eabi-nm')
    assert hashlib.sha256((library/'libvitaGL.a').read_bytes()).hexdigest()==metadata['library_sha256'], \
        'libvitaGL.a is not the library build/deps/vitagl.json records'
    exports = subprocess.check_output([nm,'-g','--defined-only',str(library/'libvitaGL.a')],text=True)
    check_extensions(exports)
    assert subprocess.check_output(['git','-C',str(library),'rev-parse','HEAD'],text=True).strip()==metadata['commit'], \
        'vitaGL is not at the commit build/deps/vitagl.json records'
    assert 'ggdrn/vitaGL-KH1' in metadata.get('remote',''), metadata.get('remote')
    report = {'operations':sorted(cases),'legacy_api_mapping':{key:mapping[key] for key in sorted(apis)},
              'local_library':metadata,'extensions':list(EXTENSIONS),'runtime_validation':'Hardware testing required'}
    if args.elf:
        elf = args.elf.resolve()
        symbols = subprocess.check_output([nm, '-g', '--defined-only', str(elf)], text=True)
        addresses = {name:address for address,name in re.findall(r'^([0-9a-f]+) T (\S+)$',symbols,re.M)}
        owners = {'kh1_vita_gxm_init':'host/vita/vitagl.c', 'kh1_vita_gxm_frame':'host/vita/vitagl.c',
                  'vita2d_init':'host/vita/vgl_ui.c', 'vglBindSharedDepthBuffer':'source/gxm.c',
                  'vglTexturePalettePointer':'source/textures.c', 'vglGetTextureStride':'source/textures.c',
                  'vglGetBufferDataPointer':'source/buffers.c', 'vglSetLogCallback':'source/debug.c',
                  'vglVertexUniformRowsKH1':'source/custom_shaders.c'}
        addr2line = str(sdk/'bin/arm-vita-eabi-addr2line')
        locations = subprocess.check_output([addr2line, '-e', str(elf)] + [addresses[s] for s in owners], text=True).splitlines()
        for (symbol, suffix), location in zip(owners.items(),locations):
            assert suffix+':' in location, (symbol,location)
        for name in sources:
            obj = elf.parent/'vita'/(name+'.o')
            if name in RENDER_FILES or obj.exists():
                check_imports(name, subprocess.check_output([nm,'-u',str(obj)],text=True))
        report['link'] = {'elf_sha256': hashlib.sha256(elf.read_bytes()).hexdigest(),
                          'definitions':dict(zip(owners,locations))}
    output = ROOT/'build/reports/vitagl-audit.json'
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(report,indent=2)+'\n')
    print(f'vitaGL audit: PASS ({len(cases)} commands, {len(apis)} direct APIs mapped, {len(EXTENSIONS)} local extensions)')
    if args.elf:
        print('Vita ELF: vitaGL renderer, UI, and local extension definitions verified')

def main():
    try:
        audit()
    except AssertionError as error:
        sys.exit(f'vitaGL audit: FAIL: {error}')

if __name__=='__main__':
    main()
