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

## Instalação no Vita

1. **Prepare o Vita.** Use um Vita com homebrew (HENkaku / Ensō) e o VitaShell instalado. Coloque
   `libshacccg.suprx` em `ur0:data/libshacccg.suprx`; o jogo compila os shaders com ele.
2. **Compile o VPK** (veja [Compilar](#compilar)). Desde a 0.4 há **um VPK só para todos os discos suportados**:
   `make vpk RELEASE=0.4.0`. Não existem mais builds por idioma.
3. **Instale.** Copie o VPK para o Vita e instale pelo VitaShell. A bolha é "Kingdom Hearts - VITA REMIX"
   (title ID `KHDC00001`); a versão de um release fica na versão do app da bolha (a 0.4.0 mostra 00.40), e um build
   de desenvolvimento leva a versão no nome.
4. **Coloque a imagem do disco.** Copie a sua própria ISO para `ux0:data/kh1/kh1.iso`. Pode ser o Final Mix
   japonês, o patch em inglês ou a tradução PT-BR (veja [Discos suportados](#discos-suportados)). O VPK carrega os
   dados do jogo dessa ISO no boot e escolhe o idioma por ela. Para trocar de idioma, troque a ISO; os saves em
   `mc0/` continuam. Um disco que o build não conhece mostra uma tela âmbar, e o `kh1.log` diz o motivo.
5. **Configure (opcional).** Nenhum arquivo de configuração é necessário: os padrões já são os ajustados. Para mudar
   algo, escreva linhas `chave=valor` em `ux0:data/kh1/config.txt` (por exemplo, `wide=0` para 4:3 e `swapox=1`
   para trocar Bola e X). A maioria das opções também está no menu do port, dentro do jogo.
6. **Jogue.** Os saves ficam em `ux0:data/kh1/mc0/`; guarde essa pasta ao atualizar o VPK. Na primeira execução,
   se a pasta não existir, o port a cria como um cartão de memória vazio e formatado, e o jogo já pode salvar (uma
   pasta existente e seus saves nunca são tocados; `mcauto=0` no `config.txt` desliga isso). As primeiras execuções
   pausam um pouco enquanto os shaders são compilados e guardados.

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

O build do PS2 (`make -C decomp`) precisa do `SLPS_251.98` japonês original fixado em `decomp/kh1.toml`
(`[target] sha256`). `make vita` / `make vpk RELEASE=x.y.z` lê uma imagem de disco suportada para os programas
traduzidos no build (os programas da VU1, o driver de som e os programas do Gummi): `KH1_ISO=/caminho/da/sua.iso`,
ou a primeira de `runtime/iso/*.iso` e `runtime/ux0/data/kh1/kh1.iso` (fora do Git). Qualquer disco suportado
serve, e o resultado é o mesmo. O build gera `out/vita/kh1-decomp.vpk` e guarda uma cópia versionada em
`build/VPK/` (um pacote existente nunca é sobrescrito), com logs em `build/logs/` e um relatório (hashes, commit
da vitaGL, disco do build) em `build/reports/`. O `APP_VER` do Vita é um contador de pacotes à parte, registrado
no relatório. O build do PS2 precisa de Linux (ou de um contêiner Linux) e gera tabelas que o port lê; só precisa
ser refeito quando os dados do jogo mudam. Compilar exige Python 3.11 ou mais novo e `$VITASDK`. `make help` lista
os outros alvos, e [docs/vita-build.md](docs/vita-build.md) explica como rodar no Vita.

## Discos suportados

O VPK não traz nenhum dado do jogo: as peças de dados vão zeradas, e no boot o `host/port/lang.c` as carrega do
`SLPS_251.98` do seu disco, pelos símbolos da decompilação. O disco é reconhecido pelo hash do ELF, ou do código
dele, em `tools/vita/discs.tsv`:

| disco (feito a partir da sua própria cópia) | texto | fonte | menus do port |
|---|---|---|---|
| Kingdom Hearts Final Mix, japonês original | japonês | japonesa | inglês |
| patch em inglês da comunidade (<https://gamebanana.com/mods/365725>), v2.001 ou o build de 2026-02-26 | inglês | ocidental | inglês |
| tradução PT-BR | português | ocidental | português |
| patch em espanhol da comunidade (<https://gamebanana.com/mods/756658>), v1.0 | espanhol | ocidental | espanhol |
| outro build desses patches (mesmo código, outros dados) | o dele | ocidental | inglês |

Um disco com outro código ou outro layout mostra a tela âmbar de "disco não suportado". `discany=1` no
`config.txt` tenta mesmo assim, e `western=0|1` escolhe a fonte. `python3 -I tools/vita/discmap.py --check sua.iso`
diz de antemão se um disco vai carregar. Detalhes, incluindo o que um patch de fã pode mover:
[docs/disc-support.md](docs/disc-support.md) (em inglês).

Desde a 0.3.9 o VPK não traz nenhum byte do disco: os programas da VU1 são reconhecidos por hashes, a tradução
do driver de som guarda só endereços e C, e todo build confere o ELF inteiro, o LIBSSL.IRX e os overlays contra o
pacote (`tools/vita/nodata_check.py`, docs/disc-support.md "Phase 2"). Notas de instalação:
[docs/INSTALACAO.md](docs/INSTALACAO.md), [docs/DEBUG.md](docs/DEBUG.md).

## Vídeos

Os vídeos do jogo (abertura, finais, demo da tela de título e trailer de FFX-2) tocam direto da sua ISO: não é
preciso converter nem copiar nada. O port decodifica no Vita os arquivos do `KINGDOM.IMG`, no formato do player
do PS2. `movies=1` no `config.txt` (o padrão) os toca; `movies=0` faz cada vídeo terminar na hora, como antes.
Detalhes em inglês no [README](README.md#movies).

## Logs, saves e shaders

- **Log:** `ux0:data/kh1/kh1.log`, substituído a cada execução.
- **Saves:** `ux0:data/kh1/mc0/BISLPS-25198-NN/`, com os arquivos originais do cartão de memória do PS2.
- **Shaders:** compilados no aparelho e guardados em `ux0:data/kh1/shaders-vitagl/`. Um VPK gerado com uma semente de
  cache (`KH1_SHADER_SEED=DIR`, docs/shader-cache-plan.md) copia seus shaders pré-compilados para essa pasta na primeira
  execução (`shaderseed=0` no `config.txt` desliga isso); as demais variantes são compiladas conforme aparecem, então
  pequenas pausas são possíveis até o cache se formar.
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
