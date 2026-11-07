# kh1-vita

[English](README.md) · Português (Brasil)

Um port nativo para PS Vita de **Kingdom Hearts Final Mix** (PS2), feito a partir da decompilação
equivalente [kh1-decomp](https://github.com/ShayVD/kh1-decomp). Em desenvolvimento.

O código do próprio jogo é o C decompilado, compilado para a CPU ARM do Vita com
[vitasdk](https://vitasdk.org). Este repositório contém o que o hardware do PS2 fazia: o renderer, DMA,
som, controles, cartão de memória e as camadas de plataforma. Duas partes ainda não são C puro: o microcódigo
do VU1 é traduzido para C durante o build a partir do seu próprio ELF, e o driver de som do disco roda em um
interpretador MIPS.

## Nenhum dado do jogo neste repositório

Este repositório contém apenas código. Você precisa de uma cópia do jogo extraída legalmente do seu próprio
disco. Um VPK gerado aqui contém bytes do seu ELF, então **nunca compartilhe um**.

## Renderer: vitaGL

O renderer usa a [vitaGL](https://github.com/Rinnegatamante/vitaGL), através do fork
[ggdrn/vitaGL-KH1](https://github.com/ggdrn/vitaGL-KH1) com as extensões do KH1 (scene fences, depth buffer
compartilhado, paletas emprestadas). Ele é o submódulo `third_party/vitaGL`, fixado em um commit. `make deps`
compila `libvitaGL.a` dentro do submódulo (nada é instalado no SDK) e registra o commit, as opções e o hash da
biblioteca em `build/deps/vitagl.json`; o build do VPK recusa uma biblioteca que mudou desde então.

`make deps` executa `scripts/prepare_vitagl.py`, que compila a vitaGL com estas opções (todos os objetos
precisam usar as mesmas): `HAVE_SHADER_CACHE=1 STORE_DEPTH_STENCIL=1 NO_SPLASHSCREEN=1 SAFE_UNIFORMS=1
SAFE_DRAW=1 LOG_ERRORS=1 HAVE_CUSTOM_HEAP=1 HAVE_UNFLIPPED_FBOS=0 DEPTH_STENCIL_HACK=0 HAVE_ACCURATE_MSAA=0
DEBUG_THREAD_SAFENESS=0`. `VITAGL=/caminho/vitaGL` compila e liga outro checkout; o script avisa quando o
submódulo não está no commit fixado, tem alterações não commitadas, ou sua origem não é o fork. Veja
[docs/VITAGL-MIGRATION.md](docs/VITAGL-MIGRATION.md) sobre a migração a partir do renderer GXM.

O Vita precisa de `ur0:data/libshacccg.suprx`: os shaders são compilados no aparelho e guardados pela vitaGL em
`ux0:data/kh1/shaders-vitagl/`.

## Compilar

```bash
git clone --recurse-submodules https://github.com/ShayVD/kh1-vita
cd kh1-vita
cp /caminho/do/seu/SLPS_251.98 /caminho/do/seu/LIBSSL.IRX decomp/
make -C decomp toolchain
make -C decomp
make deps
make vita
```

`SLPS_251.98` precisa ser o ELF japonês original fixado em `decomp/kh1.toml` (`[target] sha256`); o build
confere. O build de PS2 precisa de Linux (ou um contêiner Linux) e gera tabelas que o port lê; só precisa ser
refeito quando os dados do jogo mudam. `make vita` (inglês, o padrão) gera `out/vita/kh1-decomp.vpk` e guarda
uma cópia versionada em `build/VPK/` (`make vpk RELEASE=x.y.z` escolhe a versão; um pacote existente nunca é
sobrescrito). Nenhuma imagem de disco é necessária para compilar. O build precisa de Python 3.11 ou superior e
de `$VITASDK`.

`make vita LANG=ptbr` é o build em português do Brasil: veja [Build PT-BR](#build-pt-br). `make help` lista os
outros alvos, e [docs/vita-build.md](docs/vita-build.md) explica como rodar no Vita.

## Jogar em inglês

Crie você mesmo a ISO em inglês, a partir do seu próprio disco, com o patch de tradução inglesa da comunidade:
<https://gamebanana.com/mods/365725>. Coloque essa ISO no Vita no lugar da japonesa. O port detecta o disco
com o patch durante a execução (compara o hash do `SLPS_251.98` do disco com `[english]` em
`decomp/kh1.toml`) e passa a usar o texto em inglês do patch e a fonte ocidental; qualquer outro disco roda em
japonês. O mesmo VPK serve para os dois: nada específico de idioma é incorporado. Veja
[decomp/docs/english-patch.md](decomp/docs/english-patch.md).

## Build PT-BR

`make vita LANG=ptbr` (ou `make vpk LANG=ptbr RELEASE=x.y.z`) incorpora a tradução em português do Brasil ao
VPK:

- Coloque a ISO PT-BR, criada a partir do seu próprio disco, em `runtime/ux0/data/kh1/kh1.iso` (fora do Git).
  O build extrai dela `SLPS_251.98` e `LIBSSL.IRX` e exige o ELF PT-BR fixado
  (`b447ee707f1f3ad36d70b4b3c2909632e69b242f6d6fcaabaa0d5a48f1c82485`). **O ELF extraído é gravado em
  `decomp/SLPS_251.98`, substituindo o original que estiver lá**: guarde uma cópia do ELF original para voltar
  ao `make vita`.
- `scripts/audit_ptbr.py` confere as referências de texto ocidental da tradução, os dados são cortados do ELF
  PT-BR (`scripts/cut_ptbr_pieces.py`) e os overlays são extraídos da ISO, então os dados PT-BR ficam
  incorporados ao VPK.
- O port é compilado com `KH1_LANG_PTBR`: `host/port/lang.c` ativa o caminho de fonte ocidental apenas para
  esse ELF exato. O título no SFO é `Kingdom Hearts Vita x.y.z`.
- Os pacotes ficam em `build/VPK/KH-Vita-x.y.z.vpk`, os logs em `build/logs/` e um relatório (hashes, commit da
  vitaGL, tradução) em `build/reports/`. O `APP_VER` do Vita é um contador de pacotes separado, registrado no
  relatório.

O build PT-BR está em desenvolvimento; o `wm.x` da tradução ainda exige validação própria. Notas de instalação:
[docs/INSTALACAO.md](docs/INSTALACAO.md), [docs/DEBUG.md](docs/DEBUG.md).

## Vídeos

Os vídeos do jogo (abertura, finais, demo da tela de título e trailer de FFX-2) ficam dentro do `KINGDOM.IMG`
do disco, no formato do player do PS2. O Vita os toca com o decodificador H.264 de hardware (sceAvPlayer); por
isso, converta-os uma vez no computador, a partir da sua própria ISO (precisa de ffmpeg com libx264):

```bash
python3 tools/vita/movies.py caminho/para/kh1.iso --out movies/
```

Copie os arquivos `.mp4` gerados para `ux0:data/kh1/movies/` no Vita. `movies=1` no `config.txt` (o padrão) os
toca; sem o arquivo, o vídeo termina na hora, como antes. Detalhes em inglês no [README](README.md#movies).

## Logs, saves e shaders

- **Log:** `ux0:data/kh1/kh1.log`, substituído a cada execução.
- **Saves:** `ux0:data/kh1/mc0/BISLPS-25198-NN/`, com os arquivos originais do cartão de memória do PS2.
- **Shaders:** compilados no aparelho e guardados em `ux0:data/kh1/shaders-vitagl/`. O VPK não os pré-compila;
  novas variantes são compiladas conforme aparecem, então pequenas pausas são possíveis até o cache se formar.
  `shaderlog=1` no `config.txt` registra o tempo de preparação de cada shader. `shadertest`, `shacc_ext` e
  `shacc_restart` pertencem ao antigo renderer GXM e são ignorados (com aviso no log) com a vitaGL.

## Organização

`decomp/` é o kh1-decomp, fixado em um commit. `src`, `ovl`, `nonmatchings`, `shift`, `include`, `out`, as
tabelas `.tsv` e algumas entradas de `tools/` neste nível são links para ele, para que as ferramentas do port
vejam uma única árvore. `out` e `decomp/out` apontam para `build/work/`, mantendo as saídas fora dos fontes.
Para mudar o C do jogo ou um cabeçalho de wrapper `Plat*`, abra um PR no kh1-decomp e depois atualize o commit
fixado aqui:

```bash
git -C decomp pull origin main
git add decomp
```

```
host/null/   a plataforma nula: modelo da memória do GS, registradores, percurso da cadeia de DMA
host/port/   código compartilhado pelos ports: renderer, VU0 / VU1, som, cartão de memória
host/vita/   a plataforma Vita (vitagl.c: o renderer); host/include/ os cabeçalhos exclusivos do port
tools/       host/ (build e verificações), vita/ (VPK, execuções no aparelho), vu/ (ferramentas e tradutor do VU1)
scripts/     o build versionado do VPK (build_vpk.py), make deps (prepare_vitagl.py), as verificações PT-BR
config/      perfis de config.txt
tests/       port_selftest.sh e tests/host/
third_party/ vitaGL (submódulo), vita-port-kit e vita2d-font (incorporados)
```

## Licença

Veja [LICENSE](LICENSE). third_party/ mantém suas próprias licenças.
