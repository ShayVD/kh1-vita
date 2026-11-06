# KH1 Vita — port local PT-BR

Este diretório é um clone de **https://github.com/ShayVD/kh1-vita.git**, commit `61d8778f0a3071dd61910f32262ac27f857f2ba0`, com adaptações locais para a ISO PT-BR e para builds versionados no Mac. O histórico e o remoto do port foram preservados. Nenhum push foi feito.

## Organização

```text
KH-Vita/
  .git/                    histórico do kh1-vita
  decomp/                  submódulo kh1-decomp, commit fixado pelo port
  host/                    código do Vita, renderer, áudio, controles e saves
  host/include/            cabeçalhos próprios do port
  tools/                   ferramentas originais do port
  scripts/                 build local, perfil PT-BR e verificações
  config/                  perfis normal.txt e debug.txt
  runtime/ux0/data/kh1/     ISO, config, pasta de saves e cache do aparelho
  build/work/              todos os intermediários do novo port
  build/VPK/               somente VPKs versionados
  build/logs/              logs de compilação por versão
  build/reports/           hashes, auditorias e resultados de testes
  build/legacy-port-0.0.1/  cópia dos fontes e organização anteriores
  build/source/            área gerada antiga, preservada para referência
```

`src`, `include`, `ovl`, tabelas e ferramentas compartilhadas são os links nativos do repositório para `decomp/`. `out` e `decomp/out` apontam para `build/work/`, mantendo as saídas separadas dos fontes. A pasta irmã `../kh1-decomp` anterior também foi preservada, mas o novo port usa o próprio submódulo fixado. `../vdpm`, `../vitaGL` e `$HOME/vitasdk` permanecem separados.

A ISO é `runtime/ux0/data/kh1/kh1.iso`, disponível tanto para o port quanto para um emulador de PS2 no PC. A ISO e todo `build/` estão fora do Git. O VPK 0.0.1 foi preservado.

## Compilar e versionar

```sh
make deps
make vpk
# ou escolha uma versão ainda não utilizada:
make vpk RELEASE=0.0.4
```

O primeiro build com vitaGL é **0.0.4**. A versão automática incrementa o último pacote existente. Nenhum VPK existente é sobrescrito. Os pacotes ficam em `build/VPK/KH-Vita-x.y.z.vpk`; `APP_VER` do Vita usa um contador independente, registrado no relatório.

O Makefile usa o Python 3.12 local encontrado no runtime; também é possível passar `PYTHON=/caminho/python3.11` (3.11 ou superior). `VITASDK` tem padrão `$HOME/vitasdk`. `make deps` compila a biblioteca irmã `../vitaGL`, um checkout do fork [ggdrn/vitaGL-KH1](https://github.com/ggdrn/vitaGL-KH1) (branch `master`) com as extensões do KH1, sem instalar no SDK. O port liga diretamente esse `libvitaGL.a`; o backend GXM legado e libvita2d ficam fora do link. As opções de compilação e os hashes da biblioteca ficam em `build/deps/vitagl.json`. Veja o [plano e mapeamento](docs/VITAGL-MIGRATION.md).

`make import` valida o submódulo e organiza os links. `make vpk` extrai o ELF e o driver de áudio da própria ISO, confere o perfil PT-BR e as 52 referências de texto ocidental, gera os dados e compila o port. O mapa de dados é obtido dos objetos ARM reais com verificação de sobreposições, sem exigir o compilador PS2 Linux no Mac. Os dados do jogo não são versionados.

## Logs, saves e shaders

Veja [DEBUG.md](docs/DEBUG.md) para as opções e limitações. Resumo:

- **Log:** `ux0:data/kh1/kh1.log`, criado ao abrir o port e substituído a cada execução.
- **Save:** `ux0:data/kh1/mc0/BISLPS-25198-NN/`, com os arquivos originais do cartão de PS2; não é um `kh1.sav` único.
- **Shaders:** compilados no aparelho por SceShaccCg/vitaShaRK e guardados pelo vitaGL em `ux0:data/kh1/shaders-vitagl/`. O cache GXM anterior em `shaders/` é preservado.
- **Diagnóstico adicional:** `shaderlog=1` registra resultado e tempo de preparação dos shaders. O polling GXM de `gputime=1` está indisponível neste backend; tempos de submissão e `glFinish` continuam registrados.

A compilação do VPK não pré-compila todos os shaders no PC. O port prepara alguns no início e compila novas variantes conforme aparecem; o cache reduz recompilações, mas não garante ausência de pausas. O renderer precisa de `ur0:data/libshacccg.suprx` no aparelho.

## Instalação e validação

Leia [INSTALACAO.md](docs/INSTALACAO.md). A ISO e a configuração já estão organizadas em `runtime/ux0/data/kh1/` para copiar ao console.

O port está em desenvolvimento. O executável PT-BR fixado é `b447ee707f1f3ad36d70b4b3c2909632e69b242f6d6fcaabaa0d5a48f1c82485`; seus dados são incorporados ao build e o caminho de texto ocidental é ativado apenas para essa imagem. Onze overlays têm os hashes originais reconhecidos; `wm.x` da tradução ainda exige validação específica, sem desativar suas verificações.

Testes locais de saves passaram com 26 verificações, e os de geração de shaders, com 32. A geração do VPK e esses testes não substituem uma execução no Vita/Vita3K. Os detalhes originais do port estão em `docs/vita-build.md`; a migração está em [ORGANIZACAO.md](docs/ORGANIZACAO.md).

Código sob MIT; dependências mantêm suas licenças. Os builds contêm dados extraídos da ISO local e ficam fora do Git.

## Performance build 0.0.3

[PERFORMANCE.md](docs/PERFORMANCE.md) documents the received Vita log, internal render sizes, SDK/library selection and the optimizations selected from those measurements. The new normal profile enables the existing native renderer and batches watchdog writes. Copy the updated `config/normal.txt` to the device when testing; `config/baseline-gs.txt` provides a comparison profile. No device FPS improvement is claimed until a new capture is available.
