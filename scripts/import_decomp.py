#!/usr/bin/env python3
"""Validate the pinned decomp submodule; generated outputs stay in build/work/."""
import argparse
import json
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT / 'decomp')
    args = parser.parse_args()
    source = args.source.resolve()
    if source != (ROOT / 'decomp').resolve():
        parser.error('Este port usa o submódulo separado decomp/ fixado pelo upstream')
    pin = subprocess.check_output(['git', 'ls-tree', 'HEAD', 'decomp'], cwd=ROOT, text=True).split()[2]
    current = subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'], text=True).strip()
    if current != pin:
        parser.error(f'Submódulo em {current}; esperado {pin}')
    build = ROOT / 'build'
    (build / 'work').mkdir(parents=True, exist_ok=True)
    for path, target in ((ROOT / 'out', 'build/work'), (source / 'out', '../build/work')):
        if path.is_dir() and not path.is_symlink():
            # A fresh worktree can hold an empty out/ where the link belongs (#412): replace it.
            # One with files in it is kept: they may be someone's build output.
            files = [p for p in path.rglob('*') if not p.is_dir() or p.is_symlink()]
            if files:
                parser.error(f'Área de saída {path} é um diretório com {len(files)} arquivo(s) '
                             f'(ex.: {files[0]}); esperado link para {target}. '
                             f'Mova o conteúdo para build/work/ e apague o diretório')
            for sub in sorted(path.rglob('*'), key=lambda p: len(p.parts), reverse=True):
                sub.rmdir()
            path.rmdir()
            print(f'Diretório vazio {path} substituído pelo link para {target}')
        if not path.exists() and not path.is_symlink():
            path.symlink_to(target, target_is_directory=True)
        if not path.is_symlink() or path.readlink().as_posix() != target:
            parser.error(f'Área de saída incorreta: {path}; esperado link para {target}')
    git_info = subprocess.check_output(['git', '-C', str(source), 'rev-parse', '--git-path', 'info/exclude'], text=True).strip()
    exclude = Path(git_info)
    if not exclude.is_absolute():
        exclude = source / exclude
    content = exclude.read_text() if exclude.exists() else ''
    if '/out' not in content.splitlines():
        exclude.parent.mkdir(parents=True, exist_ok=True)
        exclude.write_text(content + '\n/out\n')
    for name in ('SLPS_251.98', 'LIBSSL.IRX'):
        path = ROOT / name
        if path.is_symlink():
            if path.readlink().as_posix() != 'decomp/' + name:
                parser.error(f'Entrada com destino incorreto: {path}')
        elif path.exists():
            parser.error(f'Entrada já existe e não é um link: {path}')
        else:
            path.symlink_to('decomp/' + name)
    (build / 'import.json').write_text(json.dumps({'source': str(source), 'commit': current,
                                                  'outputs': 'build/work'}, indent=2) + '\n')
    print(f'kh1-vita com decomp/ em {current}; saídas em build/work/')


if __name__ == '__main__':
    main()
