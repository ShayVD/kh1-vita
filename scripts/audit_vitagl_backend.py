#!/usr/bin/env python3
"""Inventory the retired direct API and verify the selected Vita graphics backend."""
import argparse
import hashlib
import json
import os
import re
import subprocess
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

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--elf', type=Path, help='also verify the linked Vita executable')
    args = parser.parse_args()
    mapping = {'sceGxm'+name: replacement for replacement, names in GROUPS.items() for name in names.split()}
    legacy = (ROOT/'host/vita/gxm.c').read_text()
    apis = set(re.findall(r'\bsceGxm\w+(?=\s*\()',legacy))
    assert apis <= mapping.keys(), f'Unmapped GXM APIs: {apis-mapping.keys()}'
    backend = (ROOT/'host/vita/vitagl.c').read_text()
    header = (ROOT/'host/include/platform/gxmrec.h').read_text()
    # Sizes and limits in the same header, not operations.
    constants = {'KH1_GXM_OPS','KH1_GXM_CALLS','KH1_GXM_PIPES','KH1_GXM_FRAGS',
                 'KH1_GXM_KEEP_TGT','KH1_GXM_KEEP_MAX','KH1_GXM_KEEP_SCREENS'}
    operations = set(re.findall(r'\bKH1_GXM_[A-Z_]+',header)) - constants
    cases = set(re.findall(r'case (KH1_GXM_[A-Z_]+):',backend))
    assert len(cases)==12 and operations <= cases, (operations-cases,cases)
    for name in ('vitagl.c','vgl_ui.c','display.c','menu.c'):
        text = (ROOT/'host/vita'/name).read_text()
        # The display owner may wait for vitaGL's display queue at orderly
        # process shutdown. It does not submit or configure rendering state.
        if name == 'display.c':
            assert len(re.findall(r'\bsceGxmDisplayQueueFinish\s*\(\s*\)', text)) == 1
            text = re.sub(r'\bsceGxmDisplayQueueFinish\s*\(\s*\)', '', text)
        assert not re.search(r'\bsceGxm\w+\s*\(',text), name
    build = (ROOT/'tools/vita/build.py').read_text()
    assert '("vita", ("gxm.c",))' in build and '"-lvita2d"' not in build
    assert 't["libs"][0] = os.path.join(vgl, "libvitaGL.a")' in build
    metadata = json.loads((ROOT/'build/deps/vitagl.json').read_text())
    library = Path(metadata['source'])
    sdk = Path(os.environ.get('VITASDK', Path.home()/'vitasdk'))
    nm = str(sdk/'bin/arm-vita-eabi-nm')
    assert hashlib.sha256((library/'libvitaGL.a').read_bytes()).hexdigest()==metadata['library_sha256']
    exports = subprocess.check_output([nm,'-g','--defined-only',str(library/'libvitaGL.a')],text=True)
    extensions = ['vglBindSharedDepthBuffer','vglTexturePalettePointer','vglGetBufferDataPointer',
                  'vglGetTextureStride','vglSetLogCallback','vglGetSceneFence','vglVertexUniformRowsKH1']
    for symbol in extensions:
        assert re.search(r'\bT '+symbol+r'$',exports,re.M), symbol
    assert subprocess.check_output(['git','-C',str(library),'rev-parse','HEAD'],text=True).strip()==metadata['commit']
    assert 'ggdrn/vitaGL-KH1' in metadata.get('remote',''), metadata.get('remote')
    report = {'operations':sorted(cases),'legacy_api_mapping':{key:mapping[key] for key in sorted(apis)},
              'local_library':metadata,'extensions':extensions,'runtime_validation':'Hardware testing required'}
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
        for obj in ('vitagl.c.o','vgl_ui.c.o','display.c.o','menu.c.o'):
            imports = subprocess.check_output([nm,'-u',str(elf.parent/'vita'/obj)],text=True)
            if obj == 'display.c.o':
                assert len(re.findall(r'\bU sceGxmDisplayQueueFinish$', imports, re.M)) == 1
                imports = re.sub(r'^.*\bU sceGxmDisplayQueueFinish$', '', imports, flags=re.M)
            assert not re.search(r'\bU sceGxm',imports), obj
        report['link'] = {'elf_sha256': hashlib.sha256(elf.read_bytes()).hexdigest(),
                          'definitions':dict(zip(owners,locations))}
    output = ROOT/'build/reports/vitagl-audit.json'
    output.parent.mkdir(parents=True,exist_ok=True)
    output.write_text(json.dumps(report,indent=2)+'\n')
    print(f'vitaGL audit: PASS ({len(cases)} commands, {len(apis)} direct APIs mapped, {len(extensions)} local extensions)')
    if args.elf:
        print('Vita ELF: vitaGL renderer, UI, and local extension definitions verified')

if __name__=='__main__':
    main()
