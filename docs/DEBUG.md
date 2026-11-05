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

`host/port/shadergen.c` gera Cg para o estado gráfico. `host/vita/gxm.c` busca primeiro o programa compilado em `ux0:data/kh1/shaders/<hash>.gxp`. Em uma falta de cache, o Vita compila com SceShaccCg/vitaShaRK e grava o resultado. Os programas fundamentais são preparados na inicialização; outras variantes são criadas quando o jogo as pede.

É necessário `ur0:data/libshacccg.suprx` no aparelho para compilar shaders ainda ausentes. Ele não é incluído no repositório nem no VPK. Não há compilação completa dos shaders do jogo no PC, nem garantia de que todas as variantes já existam antes de jogar. Preserve o cache entre execuções; uma variante nova ainda pode causar uma pausa na primeira compilação.

A opção local **`shaderlog=1`** acrescenta linhas `kh1-shader:` com:

- hash e tipo (vertex/fragment);
- obtenção do cache e seu tempo;
- começo e fim da compilação, tamanho e tempo em microssegundos;
- totais de compilados, encontrados no cache e falhas;
- falhas ao gravar o arquivo de cache.

Compare esses eventos com as linhas do watchdog e com o percurso que provocou a pausa. Isso ajuda a separar compilação, I/O, conversão de texturas e esperas de CPU/GPU; não faz uma otimização automática nem elimina todos os travamentos. Não apague saves ou o cache para diagnosticar sem guardar uma cópia.

## Verificações locais

`build/reports/memory-card-test.log`: `mc_test: PASS (26 checks)` e `ps2mc_test: PASS`, com dados sintéticos, sem alterar saves reais.

`build/reports/shader-test.log`: `shadergen_test: PASS (32 checks)`, conferindo a geração de Cg. Isso não executa o compilador Sony nem comprova o comportamento no hardware.

Cada VPK possui relatório próprio em `build/reports/<versão>.json`. Os arquivos de execução do Vita são criados no aparelho; não são logs de hardware já coletados neste computador.

## Build 0.0.3: watchdog I/O and native rendering

The normal/debug profiles now select `renderer=native`, `natvb=1` and `logbatch=1`. Copy the updated external config when installing the new VPK. The watchdog groups its report into fewer writes; other threads still log immediately. Set `logbatch=0` for the old behavior. `config/baseline-gs.txt` restores the GS renderer and unbatched reports for comparison. See [PERFORMANCE.md](PERFORMANCE.md) for the received log's measurements and an A/B procedure.
