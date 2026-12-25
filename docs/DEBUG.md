# Logs, saves e shaders

## kh1.log

O port abre `ux0:data/kh1/kh1.log` em `host/vita/main.c` e redireciona stdout/stderr pelo módulo `vpk_log`. O arquivo é substituído ao iniciar outra execução: copie-o antes de reabrir o jogo se quiser preservar o problema observado.

O watchdog registra a cada dois segundos frames, leituras do disco, filas de carregamento, estado das threads, áudio, tempos de CPU, esperas, trabalho do renderer, uploads e contadores dos caches de textura. Os clocks de CPU/barramento/GPU são registrados na inicialização. Isso fornece tempos e contadores; não é um monitor completo de porcentagem de uso de cada componente nem uma captura de todas as texturas em imagem.

O perfil `config/normal.txt` mantém os logs e FPS, sem o perfilamento adicional de GPU e shaders. Para investigar uma pausa, copie `config/debug.txt` como `ux0:data/kh1/config.txt` e execute o mesmo percurso. Depois recolha `kh1.log` e volte ao perfil normal. `gputime=1` adiciona medição por cenas e pode reduzir o FPS durante o diagnóstico. `trace=2` pode ser usado para logs de DMA mais verbosos, com custo adicional; não é o padrão dos perfis.

## Saves

A camada `host/port/mc_dir.c` representa o cartão de PS2 por uma pasta. O cartão 1 usa `ux0:data/kh1/mc0`, e a pasta precisa existir. O jogo grava por sua própria rotina de save, não simplesmente ao abrir o aplicativo.

Um slot tem esta estrutura:

```text
mc0/
  BISLPS-25198-01/
    BISLPS-25198-01
    system.bin
    icon.sys
    ... arquivos de ícones do save ...
```

Não há `kh1.sav` único nem autosave novo acrescentado por esta adaptação. Para backup ou troca de build, preserve **toda** a pasta `mc0`. O repositório também contém `tools/host/ps2mc.py` para extrair saves de imagens de cartão PS2; verifique o formato antes de importar um save próprio.

## Shaders e pausas

`host/port/shadergen.c` gera Cg; `host/vita/vitagl.c` compila e liga esses programas pela API vitaGL. As 21 variantes de vertex shader são preparadas na inicialização. As variantes de fragmento são criadas conforme o jogo as pede. `shaderlog=1` registra falhas e o tempo de preparação (cache ou compilador). O cache da biblioteca fica em `ux0:data/kh1/shaders-vitagl/`; o cache GXM anterior em `shaders/` é preservado e não é reutilizado.

É necessário `ur0:data/libshacccg.suprx` no aparelho. Não há pré-compilação completa no PC; novas variantes ainda podem causar pausas. Preserve ambos os caches e `mc0/` ao trocar builds.

O polling por cena de `gputime=1` dependia de notificações GXM diretas e está desativado no backend vitaGL, com uma mensagem explícita no log. `kh1_vita_us_gpu` continua sendo tempo de CPU de submissão; não é tempo exclusivo de GPU. Os contadores de `finish`, esperas e uploads pendentes continuam ativos. Os uploads pendentes usam blocos mapeados sincronizados pela CPU; `pendgpu=1` informa a indisponibilidade desse caminho e usa a implementação CPU. Veja [VITAGL-MIGRATION.md](VITAGL-MIGRATION.md).

## Verificações locais

`build/reports/memory-card-test.log`: `mc_test: PASS (26 checks)` e `ps2mc_test: PASS`, com dados sintéticos, sem alterar saves reais.

`build/reports/shader-test.log`: `shadergen_test: PASS (32 checks)`, conferindo a geração de Cg. Isso não executa o compilador Sony nem comprova o comportamento no hardware.

Cada VPK possui relatório próprio em `build/reports/<versão>.json`. Os arquivos de execução do Vita são criados no aparelho; não são logs de hardware já coletados neste computador.

## Build 0.0.3: watchdog I/O and native rendering

The normal/debug profiles now select `renderer=native`, `natvb=1` (removed on 2026-12-25: the default, 2, applies) and `logbatch=1`. Copy the updated external config when installing the new VPK. The watchdog groups its report into fewer writes; other threads still log immediately. Set `logbatch=0` for the old behavior. `config/baseline-gs.txt` restores the GS renderer and unbatched reports for comparison. See [PERFORMANCE.md](PERFORMANCE.md) for the received log's measurements and an A/B procedure.

## Where a new config key goes

`config.txt`'s keys are parsed by subsystem (#342). `host/vita/main.c`'s `config_key` takes only the keys that set
main.c's own state (`iso=`, `title=`, `frames=`, `gpu=`, `gsq=`, `gametime=`, `wide=`, ...); every other line goes to
each subsystem's table in turn (main.c `key_tables`), and a line no table takes goes to the mod menu
(`host/vita/menu.c`). The tables are in `host/vita/keys/`:

| File | Keys of |
| --- | --- |
| `keys_natobj.c` | the native object renderer (`natobj*`, `objstat`) |
| `keys_natmap.c` | the native map renderer and the native grid (`natmap*`, `natgrid*`, `natfar`, ...) |
| `keys_vu.c` | VU1 (translated, native draws, Gummi), VU0, the b3870 mesh, the NEON override mask |
| `keys_dma.c` | the DMA / VIF1 walk's native hand-overs, GIF, the HUD |
| `keys_ppp.c` | the particle effects (`ppp*`) |
| `keys_gs.c` | the GS model and worker, the texture cache, the command recorder (natvb, natjc), the pipes |
| `keys_gpu.c` | the Vita's GPU renderer (vitagl.c, gxm.c) and the Vita threads beside it |
| `keys_audio.c` | the sound (audio.c, spu2.c, iop.c) |
| `keys_game.c` | the disc reads and the event scenes' timing |
| `keys_debug.c` | diagnostics and opt-in profiling, `goto=`, `pad=`, `shot=`, `fdump=` |

To add a key:

1. Put its handler in its subsystem's function (`kh1_keys_<subsystem>`), as an `else if (strcmp(line, "key") == 0)`
   line before the final `else return 0;`. Declare the variable it sets `extern` there, or in `keys.h` when several
   files read it.
2. Put its usage entry in that file's head comment, in the same form as the others (`key=VALUE` at column 8, the text
   at column 30), with its default.
3. Only a key that sets a `static` of main.c stays in main.c's `config_key` (and its entry in main.c's head comment).
   A new subsystem is a new `keys_<name>.c` with its function declared in `keys.h` and listed in main.c's
   `key_tables`; `tools/vita/build.py` compiles every file in `host/vita/keys/`.

A key's watchdog lines live in its subsystem's file too: `kh1_keys_<subsystem>_log_window(PART)`, which main.c's
watchdog calls every 2 s at the place each part had in the watchdog, so the log keeps its order. A new line of a
subsystem's key goes in its part (or a new `case` with a call at its place in the watchdog). Lines that read main.c's
own state (the window's header, the thread and sound lines, the frame parts) stay in main.c.

`python3 tools/vita/keydump.py` dumps every key's name, handler, the default of each variable it sets, the usage
entries and the log formats from main.c and these files, sorted, so a dump before and after a move of keys between
files is byte-identical; it fails when a key has two different handlers or an exact key would be taken by a prefix
rule (`natp5`..`natp16`).
