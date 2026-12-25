# Plano de migração GXM → vitaGL

Branch existente: `feat-vitaGL`. A biblioteca é o submódulo `third_party/vitaGL` (fork ggdrn/vitaGL-KH1, fixado no commit `d9bf1b6` da `master`); `VITAGL=` aponta para outro checkout. Não fazer commits nela.

## Sequência

1. Inventariar APIs, recursos e as 12 operações da lista de comandos.
2. Implementar um backend vitaGL para essa lista, mantendo os modelos testados de geometria, materiais, textura, blending, profundidade e DATE.
3. Substituir a apresentação e a UI vita2d para usar o mesmo contexto vitaGL.
4. Compilar a biblioteca local e ligar o port a ela, excluindo o backend GXM anterior do VPK.
5. Rodar testes, verificar o link e gerar o VPK 0.0.4, preservando 0.0.3 como referência.
6. Comparar no hardware: cena/save/câmera idênticos, cache aquecido, FPS real, tempos de CPU, waits, memória e regressões visuais.

## Mapeamento das operações

| Operação atual | Implementação vitaGL |
| --- | --- |
| BEGIN_SCENE | FBO + textura RGBA8, depth/stencil compartilhado, viewport |
| END_SCENE | submissão/flush da cena pela biblioteca |
| TEX_UPLOAD | textura GL, formatos RGBA/1555/indexados e cache |
| PAL_FILL | paletas das texturas indexadas |
| PAL_READBACK | sincronização + leitura do target e conversão CLUT |
| TARGET_UPLOAD | atualização dos blocos GS que pertencem ao target |
| BLIT | cópia de retângulos entre targets, com sincronização explícita |
| SET_PROGRAMS | shaders Cg pela vitaGL, programas GL e estados fixos |
| SET_TEXTURE | texture binding, filtro e endereçamento |
| SET_REGION | glScissor |
| SET_UNIFORMS | uniforms de fragmento, transformação e matrizes nativas |
| DRAW | atributos dos vértices, glDrawArrays/glDrawElements U16/U32 |

## Outros recursos

| GXM/vita2d atual | vitaGL |
| --- | --- |
| shader patcher | glCreateShader(Cg), glCompileShader, glLinkProgram |
| cache GXP do port | cache vitaGL separado, preservando o anterior |
| blend program variants | glBlendEquationSeparate, glBlendFuncSeparate, glColorMask |
| depth compare/write | glDepthFunc, glDepthMask |
| DATE | stencil clear/setup/test e amostragem da cor anterior |
| GS programmable blend/FBMSK | Cg __nativecolor, preservando semântica; não substituir silenciosamente por blend aproximado |
| vertex streams | atributos intercalados e buffers GL |
| 3 buffers de profundidade | renderbuffers compartilhados por grupo de targets |
| GPU memory/vertex cache | alocadores vitaGL, com fences/finish antes de reutilizar |
| apresentação/vblank | vglSwapBuffers; pacing do jogo preservado |
| FPS/menu/textos de UI | primitivas GL e rasterização PGF do SDK |
| watchdog/screenshots | mesmos contadores; medições não disponíveis devem ser identificadas, nunca inventadas |

## Pontos que exigem cuidado

- vitaGL usa GXM internamente; a migração elimina as chamadas diretas do backend do port, não o driver do console.
- Só um contexto deve controlar renderer, apresentação e UI. As threads precisam serializar sequências GL inteiras.
- O eixo Y, o intervalo de Z e WPOS precisam manter o resultado dos shaders e das leituras dos targets.
- Anexar o mesmo renderbuffer deve compartilhar profundidade de fato. A implementação local atual precisa ser auditada: o descriptor de renderbuffer, por si só, não basta.
- Texturas indexadas e alpha de PS2 não podem ser expandidos com regras diferentes das do renderer existente.
- Não habilitar fast-math na lógica do jogo nem speedhacks de descarte de pixels como parte da migração.
- Um VPK compilado não comprova correção gráfica nem melhora de FPS no aparelho.

## Validação exigida

Cobertura das 12 operações; shaders e geometria nativa; transferências/alpha/CLUT; UI; defaults do build; link com vitaGL local; ausência do objeto GXM legado no link; integridade do VPK; saves e dados preservados. As alterações da vitaGL ficam no fork `ggdrn/vitaGL-KH1` (commitadas em branch própria e integradas na `master` por PR). O commit usado fica em `build/deps/vitagl.json`.

## Implementação 0.0.4

`host/vita/vitagl.c` executa as 12 operações pela API vitaGL. Os nomes `KH1Gxm*` e `kh1_vita_gxm_*` permanecem como ABI do recorder e dos contadores. `host/vita/gxm.c` é referência histórica e continua disponível para testes antigos, mas é excluído do alvo Vita. A UI em `vgl_ui.c` conserva nomes de funções `vita2d_*` por compatibilidade dos chamadores; são implementações GL próprias. Apenas o rasterizador PGF/atlas CPU de libvita2d foi reaproveitado, em `third_party/vita2d-font`, com licença MIT. Não há link com libvita2d.

A saída permanece 960×544 sem MSAA. Os tamanhos internos continuam definidos pelo recorder (no log de referência: main 678×384 e display 678×448). A migração não reduz a resolução nem altera a lógica de emulação VU1. Há pools vitaGL de 48 MiB de RAM e 48 MiB de CDRAM, ring de vértices mapeado e arena nativa de 16 MiB. O contexto é serializado entre a thread do renderer e a apresentação/UI.

As texturas mantêm RGBA8, 1555, P8/P4 e CLUT nativos. FBOs usam texturas lineares com stride consultado na biblioteca. Cópias, readbacks, snapshots DATE e feedback de target usam sincronização explícita. O adaptador de Cg separa uniforms de vertex/fragment e aplica escala das views sem expandir texturas indexadas. Os shaders conservam `__nativecolor` para blending programável/FBMSK. A correção desses shaders no compilador e GPU do Vita ainda precisa ser observada.

### Alterações locais da biblioteca

Base: `e119b3ec158067725659a25b650ebb8f537d1e8f`. Até a 0.0.20, estas alterações eram um patch sem commit (`patches/vitagl-kh1.patch`). Agora estão no fork [ggdrn/vitaGL-KH1](https://github.com/ggdrn/vitaGL-KH1), no commit `1b4f1c3` da branch `kh1-port` (PR para a `master`). A `kh1-port` foi mesclada na `master` (`d9bf1b6`), o commit fixado pelo submódulo `third_party/vitaGL`.

- `vglBindSharedDepthBuffer`: três grupos de profundidade/stencil compartilhados entre FBOs; evita liberar a memória como se cada FBO a possuísse. Passes de profundidade descartável usam o grupo auxiliar.
- `vglTexturePalettePointer`: paleta mapeada emprestada, sem transferir sua propriedade ao objeto de textura.
- `vglGetBufferDataPointer`: acesso CPU ao VBO para o cache nativo, evitando recópia da arena a cada draw.
- `vglGetTextureStride`: stride real das texturas RGBA/A8 mapeadas.
- `glFlush`: encerra a cena sem reabrir uma vazia. `glFinish` aguarda também as cenas já submetidas.
- `glViewport`: preserva os meios pixels em dimensões ímpares.

`STORE_DEPTH_STENCIL=1`, `SAFE_UNIFORMS=1` e `HAVE_SHADER_CACHE=1` são necessários. A 0.0.40 compilou a biblioteca com `SAFE_DRAW=0` e `HAVE_VERTEX_LAYOUT_CACHE=1`. No aparelho, cada draw ficou mais lento e o Dive mostrou triângulos esticados. A 0.0.41 voltou a `SAFE_DRAW=1`; `KH1_VGL_SAFE_DRAW=0 make deps` só para experimentos. `HAVE_UNFLIPPED_FBOS=0` mantém o eixo Y esperado pelos shaders Cg nativos. O backend usa `glDepthRangef(-1,1)` com o comportamento desta versão local de vitaGL para conservar offset 0/escala 1 do Z nativo; não é uma suposição portátil para qualquer implementação GL.

### Mapeamento completo e verificações

`python3 scripts/audit_vitagl_backend.py --elf out/vita/kh1.elf` inventaria as 41 APIs GXM diretas usadas pelo backend anterior, verifica as 12 operações e as extensões (lista `EXTENSIONS` do script) exportadas pela biblioteca local, e identifica a origem dos símbolos gráficos no executável. Também recusa qualquer chamada `sceGxm` direta em `host/vita` fora da lista `ALLOWED` do script (`bigpool_make`, o encerramento do display e o player de filmes em `movie.c`). Com `--source-only`, verifica só os fontes, sem o toolchain do Vita; `make test` roda esse modo (#509). O relatório detalhado fica em `build/reports/vitagl-audit.json`. Passaram os testes do adaptador de shaders, gerador Cg, formatos de textura, geometria nativa e agrupamento de logs. O teste do adaptador verifica amostragem, nomes de uniforms, preservação de `__nativecolor` e limites de buffer.

### Limites e próximo teste no aparelho

Os uploads pendentes usam o caminho CPU por blocos GS, preservando máscaras e swizzle. O caminho GPU antigo (`pendgpu`) não foi reimplementado nesta etapa. O polling de notificações por cena (`gputime`) foi desativado explicitamente; o log mantém tempos de CPU de submissão/finish e contadores de espera. Isso exige comparação real com 0.0.3 e pode afetar performance.

No Vita: conferir inicialização/UI, ordem e orientação dos targets, texto/CLUT, DATE/transparências, profundidade/sombras e modelos com skinning. Repetir a mesma cena de 0.0.3 com cache frio e aquecido e guardar `kh1.log` antes de reiniciar. Compilar/ligar/empacotar não demonstra aumento de FPS. O hash do overlay PT-BR `wm.x` continua exigindo validação própria.

### Callbacks da fila de exibição (0.0.6)

`vglSetDisplayCallback` e `display_queue_callback` rodam na thread do sistema `SceGxmDisplayQueue`, que tem só 4 KiB de pilha. A 0.0.5 registrava a amostragem do framebuffer exibido a partir dela. `kh1_vita_log` → `vpk_logv` reserva 4,6 KiB na pilha para a mensagem, e por isso o jogo travava no primeiro quadro. O psp2core mostrou data abort em `vsnprintf` nessa thread, com SP abaixo da base da pilha. Nesses callbacks é proibido fazer log, `printf`, `vsnprintf` ou usar buffers grandes na pilha. O callback só grava o resultado. `kh1_vgl_flush_samples` (chamado em `vita2d_swap_buffers`) publica a amostra. O erro de `sceDisplaySetFrameBuf` é registrado em `vglSwapBuffers`.

Para analisar um `psp2core-*.psp2dmp`: ele é um ELF core em gzip. Na nota `THREAD_INFO`, cada thread usa 0xC8 bytes. O motivo da parada fica em +0x74 (0x30004 = data abort) e o PC em +0x9C. A nota `THREAD_REG_INFO` contém r0–r15. Subtraia do PC/LR a diferença entre a base de código informada no `kh1.log` e 0x81000000, e use `arm-vita-eabi-addr2line` com `build/work/vita/kh1.elf`.

### Performance: fences por cena (0.0.7)

Log da 0.0.6 no aparelho: em cenas 3D, a mediana foi de 21,6 quadros/s (a 0.0.3, com GXM legado, ficava em 16,8). Por janela de 2 s:

| Thread (núcleo) | Ocupada | Esperando |
| --- | ---: | ---: |
| jogo (0) | ~1290 ms | ~500 ms pelo GS worker |
| GS worker (1) | ~1970 ms | ~470 ms pela thread da GPU |
| GPU / gravação (2) | ~2015 ms (saturada) | — |

Na thread da GPU, `submit` ocupa ~1450 ms. Desses, ~560 ms são esperas por **leitura da CLUT** (uma por quadro, ~12 ms cada). O backend vitaGL usava `glFinish()` em `wait_scene`. Isso esperava todas as cenas 3D enviadas, e não só a cena que desenhou a CLUT. O backend legado esperava apenas aquela cena, por notificação (session 151).

0.0.7: o vitaGL expõe `vglGetSceneFence`/`vglSceneFenceDone`/`vglWaitSceneFence`. Eles usam o `query_fence`, que a própria vitaGL já grava ao fim de cada cena. O backend guarda o fence de cada número de cena em `END_SCENE`. `wait_scene` e `snapshot_of` esperam só a cena necessária (se ela ainda estiver aberta, fazem `glFlush` antes). Os draws DATE agora marcam `snapshot.used`. Antes, o `glFinish` encobria a falta dessa marcação. `gpu parts` agora mede também a montagem da lista de chamadas (part 0) e a cópia do ring de vértices (part 1).

Próximo gargalo esperado: o GS worker (~1500 ms de trabalho real por 2 s: `w_block`, `w_qwords`, `w_load*`, a busca de texturas). Esse trabalho não é da vitaGL.

### Resultado da 0.0.7 no aparelho e 0.0.8

Comparação entre a 0.0.6 e a 0.0.7 em cenas 3D (`analyze_vita_log.py`; 130 e 154 janelas): a mediana subiu de **21,6 para 24,4 imagens/s** (+13%), e o mínimo foi de 6,0 para 13,9. As esperas por leitura da CLUT caíram de ~560 ms para 0–100 ms a cada 2 s. Parte delas passou para o início do quadro (0–100 ms), como esperado.

As janelas lentas da 0.0.7 continuam com a thread da GPU (~2000 ms) e o GS worker (~1700–2000 ms) saturados. Por 2 s, na thread da GPU:

| Item | ms |
| --- | ---: |
| submit | ~1100–1300 |
| cópia do ring de vértices (memória sem cache) | 150–240 |
| draws | 200–400 |
| cenas | ~100 |
| transferências | ~200 |
| escrita das uploads em targets pela CPU (*slot capture*: ~64 mil blocos, o mesmo conteúdo a cada quadro) | ~370 |

Além disso, as threads de som (prioridade 0x9c, acima das do jogo) consomem ~700 ms de CPU a cada 2 s e preemptam a GPU e o GS worker.

0.0.8 (só o backend): a localização de `u_m[...]` fica em cache por programa (antes era `snprintf` mais uma busca por nome a cada draw nativo). Os estados `glUseProgram`, blend/depth/mask, stencil e cull só são reenviados quando mudam (o cache é zerado a cada quadro, porque a UI/apresentação mexe nesses estados entre quadros).

Ficou de fora: usar memória com cache para o ring de vértices. O SDK não oferece writeback de dcache em modo usuário, e sem isso a GPU pode ler vértices antigos.

### Resultado da 0.0.8 e 0.0.9

0.0.8 no aparelho (294 janelas 3D): mediana de **24,8 imagens/s** (contra 24,4 na 0.0.7). O tempo nos draws caiu de ~200–310 para ~170 ms a cada 2 s. Dois perfis de gargalo:

- **Cena estável (~24,8 fps), limitada pela thread do jogo:** nenhuma thread espera outra, e o jogo passa 1225 ms nos DMA walks mais 774 ms no código do jogo. O P13 (skinning) gasta 758 ms (501 mil vértices, 159 mil somados na CPU). O `natskin` foi desligado quando o GS worker e a thread da GPU eram o gargalo. Com `natref=1` e com essas threads folgadas, vale um novo A/B: `natskin=1` no `config.txt`.
- **Janelas lentas (20–23 fps):** a parte "scenes" sobe para ~525–585 ms, que são os `pend_flush` no início das cenas. São ~240 ms de escrita no *slot capture* e até ~310 ms esperando a GPU liberar esse target.

0.0.9:
- O ring de vértices é copiado em blocos NEON de 64 bytes. O log mostra `vertex copy: N KiB, M MB/s`.
- Amostragem de `pend_write` (1 bloco inteiro a cada 32): `pend split: read / convert+store / all of the flush` por bloco. Ela diz onde estão os ~4,5 µs por bloco antes de mudar o algoritmo.

### A/B do natskin (aparelho, build 0.0.8) e 0.0.10

As duas capturas são da 0.0.8; a 0.0.9 não foi instalada. Comparação só das janelas com P13 ≥ 200 ms (Sora na tela):

| | natskin=0 (63 janelas) | natskin=1 (36 janelas) |
| --- | ---: | ---: |
| imagens/s (mediana) | **24,8** | 23,8 |
| P13 na thread do jogo | 737 ms | 635 ms |
| cópia de vértices (thread da GPU) | 153 ms | 251 ms |
| thread da GPU | 1610 ms | 1991 ms |
| GS worker | 1783 ms | 1981 ms |

Com `natskin=1` o modelo do Sora fica corrompido no backend vitaGL. O trabalho só passa para as outras duas threads, que saturam. **Mantenha `natskin=0`.**

O P13 custa ~1,5 µs por vértice. Ele não é leitor do natchain (`nc_reader`: 18/11/10/0/4), então cada execução grava as unpacks retidas na memória da VU (`nc_flush`) antes do `nd_13`. Depois o `nd_13` relê da memória da VU, monta em `nd_buf` e copia para o GS worker. A 0.0.10 mede essa divisão nas execuções amostradas (`P13 split: N ms writing the held unpacks into VU memory, M ms nd_13`). Se a gravação na VU dominar, o próximo passo é fazer o P13 ler direto do chain, como os outros programas nativos.

### Medições da 0.0.9 (aparelho) e 0.0.11

Capturas da 0.0.9, nas janelas com P13 (Sora): `natskin=0` 23,9 contra `natskin=1` 22,8 imagens/s. O natskin continua mais lento e corrompe o modelo.

- **A cópia NEON piorou:** ~124 MB/s (~32 MB a cada 2 s, ~250 ms) contra ~153 ms do `memcpy` na 0.0.8. Revertida na 0.0.11.
- **`pend split`** (medianas): leitura ~1,95 µs, conversão+escrita ~3,7 µs, ~5,4 µs por bloco no flush inteiro (cada amostra inclui ~0,7 µs de leitura do relógio). A leitura era um `memcpy` de 256 bytes da cópia do GS (4 MB), dominado por misses de cache.

0.0.11: o `pend_write` lê o bloco direto na cópia (`kh1_gsmem_snap_block`, sem copiar para a pilha). O flush faz prefetch do bloco dois à frente (`kh1_gsmem_snap_prefetch`). Cada linha de 8 pixels vai para o target em duas escritas NEON de 16 bytes, no lugar de uma chamada `memcpy` de 32 bytes. Continuam as medições `pend split`, `vertex copy` e `P13 split`.

### 0.0.12 no aparelho e 0.0.13: o som no quarto núcleo

Log da 0.0.12 (o merge com a main): mediana de 24,4 imagens/s em 156 janelas 3D. A mediana muda de sessão para sessão conforme as cenas jogadas (a 0.0.11 deu 27,8 em outro trecho). Os ajustes de 5–10% numa thread não aparecem, porque **as três threads estão perto de 100%** e se revezam como gargalo. Nas 155 janelas classificadas:

| Gargalo | Janelas |
| --- | ---: |
| thread da GPU | 73 |
| thread do jogo (P13) | 33 |
| GS worker | 20 |
| limite de 30 fps (vblank) | 18 |
| GPU (hardware) | 11 |

A GPU fica quase sempre ociosa.

O som (ticks ~240, mixer ~420–500, saída ~55 ms a cada 2 s) roda **acima** da prioridade do jogo (`sndprio=-4`) e em qualquer um dos núcleos 0–2. São ~35% de um núcleo tirados das três threads saturadas (200–480 preempções por janela cada).

0.0.13:
- **`sndcore=3` (novo padrão):** as três threads de som vão para o quarto núcleo (`SCE_KERNEL_CPU_MASK_SYSTEM`, compartilhado com o sistema). Se o sistema recusar a máscara, voltam para os núcleos 0–2 e o log avisa. A linha `threads:` mostra o núcleo em que rodaram, e a linha `sound:` conta os buffers curtos. Se o som falhar, `sndcore=-1` volta ao comportamento anterior.
- **`pend_write` com NEON:** no formato CT32, cada par de linhas de um bloco são 16 palavras seguidas, então a conversão faz 4 pixels por vez, com o alfa calculado (2a, 2a−1, 255) e sem tabela. Validado no host contra o caminho escalar (200 mil blocos e os 256 alfas). Na inicialização confere o layout e a tabela; se não baterem, usa o caminho anterior. O log diz qual está em uso (`kh1-vgl: target uploads:`).

### 0.0.13 no aparelho e 0.0.14: teste de resolução e tempo de GPU

0.0.13:
- O núcleo 3 foi **recusado** (`0x80028025`), e o som voltou sozinho para os núcleos 0–2. Na 0.0.14 o padrão volta a ser `sndcore=-1`.
- A conversão NEON funcionou: conversão+escrita de ~3,7 → ~1,8 µs por bloco, e as escritas de ~300 → ~135 ms a cada 2 s.
- 200 das 377 janelas ficaram em ~15 imagens/s numa cena. Nela, a thread da GPU espera ~470 ms a cada 2 s para escrever no *slot capture* (61 esperas, ~7,6 ms cada), porque a cena que usou esse target ainda não terminou na GPU.

0.0.14:
- **`rscale=` no config.txt** (0,25–2,0; padrão 1,0): escala da resolução dos targets da vista (3D, display, Z como cor). O 3D hoje tem ~678×384, a resolução do PS2 com a vista larga. Só a apresentação é escalada para 960×544. O slot capture, o off-screen, o filme e a CLUT mantêm o tamanho do PS2, porque as uploads e os blits da CPU os endereçam por pixel do GS. O backend lê esses targets como textura com a escala (`Target.sc`).
- **`gputime=1`** passa a funcionar no vitaGL: uma thread consulta o fence a cada 0,5 ms, e o log mostra `gpu busy: N ms of the window with work queued`. Se ficar perto de 2000 ms, a GPU é o gargalo; se ficar bem abaixo, a espera vem da ordem das cenas.

### 0.0.14 no aparelho e 0.0.15: a CPU é o gargalo; uploads do slot capture pela GPU

Logs da 0.0.14 com `rscale=1`, `0.5` e `0.25`, no trecho inicial do jogo:
- **A resolução não muda nada.** Nas três escalas, a mediana de fps e os custos de cada faixa de fps são iguais (por exemplo, 28–29 fps nas janelas boas e 18–21 nas cenas pesadas). A GPU não limita o fill rate. O gargalo é a CPU e a ordem entre as threads.
- **`gputime=1` não rodou na 0.0.14:** `kh1_vita_gxm_init` zerava a opção. Corrigido na 0.0.15.
- **Carga por quadro a 30 fps** (trecho de ~29,8 fps):

  | Núcleo | Carga por quadro |
  |---|---|
  | 0 | jogo 27,1 + som (tick) 4,1 = 31,2 ms |
  | 1 | GS worker 26,9 + mixagem do som 6,6 = **33,5 ms** |
  | 2 | GPU/gravação 25,8 + saída de som 1,0 = 26,8 ms |

  O orçamento é de 33,3 ms por núcleo. O núcleo 1 está no limite, e o total fica em ~98% dos três núcleos.
- **Cenas a 18–21 fps:** a thread da GPU espera ~11,5 ms por quadro para escrever no slot capture (39 esperas a cada 2 s, 449 ms). O GS worker espera a thread da GPU (674 ms), e o jogo espera o GS worker (645 ms). A espera do slot capture trava as três threads em cadeia.

Previsão (a carga por quadro de cada núcleo, mais as esperas):
- Sem a espera do slot capture, a cena pesada fica limitada pelo núcleo 1: GS worker 30,8 + mixagem 6,6 = 37,4 ms, ou **~26–27 fps**. O núcleo 0 fica em ~34,6 ms (~29 fps).
- Para 30 fps estáveis nessa cena, faltam ~4 ms por quadro no núcleo 1. As opções:
  - mixagem do som no núcleo 3 (−6,6 ms; requer o plugin de kernel CapUnlocker, com `sndcore=3`);
  - menos trabalho no GS worker (`w_block` 507 ms, peças de imagem dos blocos guardados 243 ms a cada 2 s).

0.0.15:
- **`pendgpu=1` (padrão) no backend vitaGL:** quando o target ainda está em uso na GPU, os blocos inteiros pendentes são convertidos numa cópia de staging (três por target, reaproveitadas depois do fence) e desenhados no target por uma cena de cópia (`kh1_vgl_copy_tris`, shader de UI sem tint, sem blend). A cópia fica na fila da GPU depois da cena anterior, e a CPU não espera. Isso vale só no início do quadro e no início de uma cena; blocos parciais e targets escalados ficam no caminho da CPU. O log de uploads conta essas cópias em `uploads into targets the GPU wrote (pendgpu=1)`, e `pendgpu=0` volta ao caminho antigo.

### 0.0.15 no aparelho e 0.0.16

Rodada 1 (`pendgpu=1`) e rodada 3 (`pendgpu=1` + `sndcore=3` com o plugin CapUnlocker):
- **O caminho de upload pela GPU funcionou:** ~260 cópias pela GPU por sessão, **zero esperas** no slot capture e nenhum erro visual relatado.
- **Núcleo 3 liberado com o CapUnlocker:** as três threads de som rodam no núcleo 3 (`mask 80000`). A mediana de fps sobe de 24,8 (rodada 1) para 26,3, e 50% das janelas ficam em ≥26 fps (antes, 39%). Nas cenas boas, o thread do jogo agora sobra ~400 ms a cada 2 s em espera de vblank.
- **As janelas lentas restantes (18–24 fps) são as cenas com P13** (personagens com skinning de vários ossos). O limite é o thread do jogo, a ~44 ms por quadro:

  | Parte | Custo a cada 2 s |
  |---|---|
  | P13 | ~580–670 ms (escrita das unpacks na memória VU ~150; `nd_13` ~390–470, com ~60 de entrega) |
  | uploads grandes inalteradas (só a comparação) | ~230 ms |
  | P0 | ~200 ms |
  | código do jogo | ~800 ms |

  Nessas cenas, o GS worker (~1350 ms) e a thread da GPU (~1450 ms) ainda têm folga.
- **Previsão:** para 30 fps, o thread do jogo precisa cair ~11 ms por quadro. Levar o trabalho pesado do `nd_13` (as matrizes, a soma dos ossos e a montagem do payload) para o GS worker tiraria ~10 ms por quadro do jogo e poria ~8 ms no worker, ainda abaixo do limite: **~28–30 fps** nas cenas com P13.

0.0.16:
- `sndcore=3` volta a ser o padrão. Com o CapUnlocker o sistema aceita; sem ele, as threads voltam sozinhas para os núcleos 0–2.
- A linha `P13 split` passa a contar execuções, matrizes, inversas e produtos de referência do `nd_13`, para medir o peso da parte de matrizes antes de mover o trabalho para o worker.

### 0.0.17: o parse do P13 no GS worker (`natp13w=1`)

O motivo: nas cenas com P13, o thread do jogo era o limite (~44 ms por quadro, dos quais ~15 ms do P13), enquanto o GS worker e a thread da GPU ficavam ~30% ociosos.

- **Thread do jogo:** passa pelo stream em modo "seco" (`nd13_core` com `dry=1`). Calcula o estado que a execução deixa (os três slots, vi06/vi08/vi09, o tamanho exato do payload, a contagem de matrizes) e as checagens que os próprios bits decidem: contagem de ossos de 0 ou acima de 8, mais de 32 matrizes, peso ≤ 0 e buffer cheio. Ao mesmo tempo, marca num bitmap cada qword da memória VU que o parse completo leria. Depois reserva no pool o payload mais esses qwords (em trechos contíguos com o endereço) e enfileira o op `w_p13`.
- **GS worker:** `kh1_vu1_p13_build` reconstrói os trechos numa imagem própria da memória VU e roda o parse completo, com workspace próprio para matrizes, inversas e Q. Em seguida entrega o payload pelo caminho natdirect/natref (`nat_one`, o mesmo corpo de `w_native_dir`).
- **Falhas:** as que só a soma decide (referência sem inversa, v.w não positivo; nenhuma vista até hoje) descartam o desenho daquela execução no worker. O log as conta em `P13 on the GS worker: ... N failed`.
- **Sem pool**, com `KH1_HOST_NATCHECK` ou com `natp13w=0`, o parse fica no thread do jogo como antes.
- **Teste:** `tests/host/vu1p13w_test.c`, com 4000 execuções aleatórias (cargas de slot, base da paleta, índices, entradas de paleta, de 1 a 4 ossos e casos que devem falhar). Payload, slots, vi, I, tpc e memória VU ficam idênticos nos dois caminhos, NEON e escalar.
- **Previsão:** o thread do jogo deve cair ~8–10 ms por quadro nas cenas com P13. O worker ganha o parse (~350–400 ms a cada 2 s) e fica perto de 1750 ms, ainda abaixo do limite. Esperado: ~27–30 fps nessas cenas.

### 0.0.17 no aparelho: regressão, e 0.0.18

- **O erro da 0.0.17:** o lado do thread do jogo custou **~850–1080 ms** a cada 2 s nas cenas com P13, contra ~390–470 do parse inteiro na 0.0.16. O worker ainda gastou ~420–580 ms. Resultado: a cena inicial caiu de ~20 para ~16 fps.
- **Causas:**
  1. A maior parte do parse é percorrer o stream (ler ossos e índices, decidir as matrizes), não a matemática. Por execução são ~6 matrizes, ~0,5 inversa e ~3,4 produtos de referência, então mover a matemática para o worker tira pouco do thread do jogo.
  2. A passada seca marcava um bitmap a cada leitura da memória VU e varria 1024 bits duas vezes por execução.
  3. O contexto acessado por ponteiro (`x->m`, `x->dry`, `x->sl`) era relido depois de cada escrita no payload, por aliasing.
  4. Copiava ~30 MB a cada 2 s.

0.0.18:
- **`natp13w=0` volta a ser o padrão:** o parse fica no thread do jogo como na 0.0.16.
- **`nd13_core` sem aliasing:** a memória VU e o modo ficam em constantes locais, e os slots num array local copiado no fim.
- **`natp13w=1` reescrito:** sem bitmap, a passada seca registra três tipos de faixa (o stream de `top` ao registro final, os índices herdados de execuções anteriores e cada entrada de paleta carregada). O log divide o lado do jogo em `walking` e `copying`, para um A/B.
- **Teste:** `tests/host/vu1p13w_test.c` ganhou o caso dos índices herdados (vi08 = 900, sem stream próprio). Continuam 0 diferenças nos caminhos NEON e escalar.

Outras quedas do mesmo log (independentes do P13):
- **Batalha (quadros ~10.400–11.950, 20–21 fps):** P0 ~480 ms e P18 ~250 ms no jogo. A thread da GPU fica a ~1550–1840 ms, com 1100–1330 ms nos comandos GL, e o jogo espera o GS worker 160–400 ms. Ali o limite é a submissão GL.
- **Efeito de quebra no Dive (`xs_dh_break`, 16 fps):** ~83 mil envios GIF PACKED de ~15 qwords a cada 2 s. O GS worker fica a ~1790 ms (`w_block` ~920 ms) e o código do jogo a ~1270 ms.

### 0.0.18 no aparelho: o teto atual e o próximo passo estrutural

Os dois logs enviados rodaram com `natp13w=0`; o A/B do modo no worker não aconteceu. O P13 voltou ao nível da 0.0.16 (`nd_13` ~450–540 ms e escrita das unpacks ~140–175 ms a cada 2 s).

Distribuição (janelas de 2 s):

| Faixa | Janelas | Jogo | GS worker | GPU | Som (núcleo 3) |
|---|---|---|---|---|---|
| 20–26 fps | 44 | 1644 ms | 1346 ms | 1476 ms | ~730 ms |
| 29+ fps | 37 | — | — | — | — |

Nas cenas lentas, o thread do jogo divide-se entre ~1140 ms de DMA e programas VU1 (P13 ~700, P0, P18) e ~730 ms de código do jogo.

**O teto:** os três núcleos de usuário ficam entre 65% e 90%, e o thread do jogo é o primeiro limite. Já foram descartados o fill rate (`rscale`), o compilador (o2; o3lto medido sem ganho), as esperas de GPU (zeradas com `pendgpu`) e o som (já no núcleo 3). O que resta são cortes de alguns por cento em pontos isolados.

**O passo estrutural:** rodar o percurso das DMAs do VIF1 (com os programas VU1) numa thread própria, assíncrona como a DMA real do PS2.
- O jogo só esperaria quando lê o estado de uma DMA (D_STAT/CHCR) ou ao fim do quadro.
- Isso tira ~1100 ms a cada 2 s do thread do jogo nas cenas com P13 e de batalha.
- Exige uma fila única para o GS. Hoje o thread do jogo também põe uploads grandes na fila do GS worker, e a ordem tem de ser mantida.
- O worker dessa thread caberia no núcleo 3, com o som voltando para o núcleo 0.
- Previsão: ~27–30 fps nas cenas com P13. Nas batalhas, ~25–28, porque ali a thread da GPU (~1550–1840 ms) vira o próximo limite.

Observação: `gputime=1` cria uma thread que acorda a cada 0,5 ms acima da prioridade do jogo. É só para medir; nos testes de fps, deixe a opção desligada.

### 0.0.19: DMA assíncrona (`dmaasync=`)

No PS2, a DMA e o VU1 rodam em paralelo com o EE. No port, o percurso das DMAs (VIF1 com os programas VU1, e o GIF) rodava dentro do thread do jogo: ~1100 ms a cada 2 s nas cenas com P13 e de batalha.

**A fila do walker** (`gsqueue.c` `kh1_walkq_*`, um terceiro `KH1Q`):
- O thread do jogo põe cada envio (`PlatDmaSend`, `PlatDmaPutVif1Chcr`, `PlatDmaPutGifChcr`) como um job (canal, CHCR, TADR, quem enviou, a pilha do jogo). Também põe nessa ordem o seu próprio trabalho de GS: o pacote do `PutDrawEnv` copiado, as uploads pequenas com os bytes copiados, a op da upload grande inalterada e a op do quadro no vblank.
- O walker roda os jobs em ordem e passa a ser o **único produtor** da fila do GS e do pool. Ele publica a fila do GS antes de mover o fim de cada job, então quem vê o job concluído encontra a fila do GS livre.
- Os handlers do DMAC continuam imediatos no thread do jogo, como antes. A lista de desenho (`func_0015eb78`/`func_0015efc0`) corre sem esperar o percurso.

**Onde o jogo espera o walker** (`kh1_walk_sync`, contado por motivo na linha `walker` do log):
- `PlatGsSyncPath(0)`, porque os efeitos `ppp` e o `objdraw` reaproveitam o buffer depois dele;
- uma cadeia no scratchpad ou numa pilha, que é percorrida na hora pelo thread do jogo;
- uploads grandes com bytes novos e `StoreImage`;
- a visão (`hud_wide`), o menu e a saída;
- leituras do disco e o `sceDmaSync` dos overlays.

**Ritmo dos quadros:**
- `dmaasync=2` (padrão): no vblank, o jogo espera o walker terminar o quadro **anterior**. Assim, o walker pode percorrer o quadro N enquanto o jogo roda o N+1. As listas de pacotes do modelo são duplas (`D_00351BD0`).
- `dmaasync=1`: o vblank espera o próprio quadro, e a sobreposição acontece só dentro do quadro.
- `dmaasync=0`: como antes.

**Núcleo:** com `dmacore=3` (padrão) o walker vai para o núcleo 3, liberado pelo CapUnlocker, e o som para o núcleo 0, salvo `sndcore=` explícito. Se o núcleo for recusado, os envios continuam no thread do jogo.

**Previsão:** o thread do jogo cai de ~1650 para ~600–800 ms a cada 2 s nas cenas com P13/batalha (o código do jogo, mais o som no núcleo 0 a ~730 ms). O walker fica com ~1100 ms no núcleo 3. O limite passa a ser o GS worker (~1350–1500) e a thread da GPU (~1500–1840), o que dá ~27–30 fps nas cenas com P13 e ~25–28 nas batalhas.

**Risco:** um buffer que o jogo reescreve no quadro seguinte sem `SyncPath(0)` (por exemplo, matrizes de ossos atualizadas no lugar) seria lido atrasado. O sintoma seria um modelo tremendo ou vértices fora do lugar. Nesse caso, o teste é `dmaasync=1`.

**Não testado no host:** as filas exigem ponteiros de 32 bits (`q_init`), e o host do Mac é 64-bit.

### 0.0.19 no aparelho e 0.0.20

O log da 0.0.19 (`dmaasync=2`) mostrou texturas do Sora e das armas corrompidas no início do jogo e ~18–20 fps. Três causas:

- **`SyncPath(0)` em excesso:** ~1700 chamadas a cada 2 s (~30 por quadro desenhado, nos efeitos `ppp` e no `objdraw`). Cada uma esperou o walker terminar tudo o que havia na fila, inclusive o quadro anterior, e o jogo passou ~1600 ms a cada 2 s nessas esperas. O jogo usou só ~540–710 ms de CPU, e o walker virou o limite (~1800 ms ocupado).
- **Som no núcleo 3 junto com o walker:** o `sndcore=3` explícito, que sobrou de um teste anterior, deixou o mixer com prioridade acima do walker no mesmo núcleo. Na 0.0.20, o som nunca fica no núcleo do walker.
- **Texturas:** com um quadro de atraso, algum buffer de textura/CLUT do modelo é reescrito pelo jogo no quadro seguinte sem `SyncPath`. Esse é o risco previsto para `dmaasync=2`.

0.0.20: `dmaasync=0` volta a ser o padrão, com o comportamento da 0.0.18. O código fica disponível para teste.

**Conclusão:** para a DMA assíncrona render, o `SyncPath(0)` teria de deixar de esperar tudo. Isso exige copiar no envio as cadeias que o jogo reaproveita (os buffers de `ppp`/`objdraw`) e saber quais buffers de textura do modelo são simples. É trabalho de várias rodadas, sem garantia de ganho, porque o núcleo 3 é dividido com o sistema.

### 0.0.21 no aparelho: três perfis de queda, e a 0.0.22

O log da 0.0.21 (245 janelas) tem três perfis:

| Perfil | Quadros | fps | Limite | Sinal |
|---|---|---|---|---|
| Sora detalhado / P13 | 1700–2500, 5000–5400, 8000–9300, 16600–18100 | 20–25 | thread do jogo, ~1750 ms | P13 ~600 ms, P0 ~200 |
| Muitos passes e draws | 13000–16200, 18200–23400 | **5–18** | **thread da GPU, ~2000 ms** | 4–8 cenas e 100–460 draws por quadro de GPU; "scenes" 300–600 ms; "transfers" 370–500; o GS worker espera a GPU 650–1080 ms |
| Leves | – | 29–30 | – | – |

No fim do log, quando cai para 5 fps, aparecem também o programa VU1 P3 (~295 ms, traduzido, sem forma nativa) e um quadro de 254 ms.

O segundo perfil, o pior, é a submissão ao vitaGL: troca de render target (~2 ms por cena), draws (~15–35 µs cada, com 7 `glUniform4fv`) e uploads/conversões de textura. Ainda falta separar quanto disso é a CPU da thread da GPU e quanto é a GPU bloqueando o `sceGxmBeginScene`/`EndScene`.

0.0.22:
- **`unidedup=1` (padrão):** cada programa guarda os últimos valores de view, xf, fxf e u[0..3]. Um valor igual não chama `glUniform4fv`, e o vitaGL não recopia o buffer de uniforms. Como o GL mantém os uniforms por programa, o resultado é idêntico. Com `unidedup=0`, volta o comportamento anterior.
- **Log `gpu ops:`** com tempo e quantidade por operação do recorder, os KiB de textura convertidos e os uniforms enviados/mantidos.
- **Log `gpu passes:`** com o tempo de submissão, as cenas e os draws por tipo de target: display, Z as colour (efeito de ondulação/lente), movie, 3D, slot capture, off-screen (janelas de sombra 256×256), CLUT pass (animações de textura) e other.

Próximo passo, conforme o `gpu passes`: tornar mais leves os passes que pesarem (sombra e Z-as-colour a cada dois quadros ou em resolução menor, animação de CLUT em meia taxa), além de cache de conversão de texturas e uma forma nativa do P3.

### 0.0.22 no aparelho: o render target com uma cena por quadro, e a 0.0.23

O log da 0.0.22 (480 janelas, 219 delas abaixo de 20 fps) separou o custo da thread da GPU:

| Janelas | slot capture | `end` (`glFlush`) | Cenas 3D por quadro | off-screen | Thread da GPU |
|---|---|---|---|---|---|
| Lentas (~19 fps) | **~590 ms** (114 cenas de **1 desenho**, ~5 ms cada) | **~545 ms** | ~5 | 3 por quadro | 2000 ms (o GS worker espera 650 ms; o jogo, 490) |
| Rápidas (~30 fps) | ~44 ms (60 cenas, 0,7 ms cada) | ~30 ms | 1 | 1 por quadro | – |

- `pal readback` custa ~180–280 ms em todas as janelas (600–960 por janela, cada um esperando a GPU) e é um alvo para depois.
- `unidedup` manteve ~98% dos uniforms (por exemplo, 62 mil mantidos contra 76 enviados) e cortou a parte dos desenhos: `uniforms` 7 ms e `draw` ~210 ms para ~8,9 mil desenhos.

**A causa:** o vitaGL cria o render target de cada FBO com `scenesPerFrame = 1` (`gxm_fbo_rt_size`). Quando o grupo aparece (as janelas de sombra de cada personagem interrompem o 3D), o target 3D volta a ser usado ~5 vezes por quadro e o slot capture ~3. A cada reuso, o `sceGxm` faz a CPU esperar a GPU terminar a cena anterior daquele target. CPU e GPU ficam em série, e essa espera aparece no `sceGxmEndScene` da cena seguinte.

**0.0.23:** `rtscenes=8` (padrão; 1–8) chama `vglSetupRenderTargetScenesNum(1, 8)` antes do `vglInit`, então cada FBO aceita até 8 cenas por quadro sem espera. A chave é lida antes de o vídeo iniciar (`early_key`), e `rtscenes=1` volta ao comportamento anterior. O custo é mais memória de parâmetros por render target. Não há mudança no vitaGL.

**Previsão:** o `end` das janelas lentas cai de ~545 para ~50 ms, a thread da GPU de ~2000 para ~1500 ms, e as esperas do GS worker e do jogo somem. As cenas com o grupo devem ir de ~19 para ~25–30 fps, limitadas pelo jogo (~1300 ms) e pelo GS worker (~1200). Se a GPU estiver de fato ocupada, a espera muda de lugar, e `gputime=1` mostra isso.

### 0.0.22 no aparelho e 0.0.23: os readbacks de CLUT e as cenas do 3D

O log da 0.0.22 no aparelho (jogo manual, não o `dive_en.txt`) já tem as linhas `gpu ops:` e `gpu passes:`. A thread da GPU não passa de ~1.640 ms por janela; de 18300 a 19450 (15 fps) quem limita é a thread do jogo (P15 ~1.060 ms). Na thread da GPU, o que mais pesa:

| Operação | ms por janela | Por chamada |
|---|---|---|
| `end` (fim de cena: `glFlush` → `sceGxmEndScene`) | 93–366 | 0,4–1,15 ms |
| `pal readback` (CLUT lida de um target) | 150–290 | ~0,32 ms, 450–930 por janela |
| uploads em targets escritos pela CPU | 130–143 | — |
| `programs` (compilação/link de shader, janelas 5822, 6086, 11718) | 500–900 | — |

`fdump=` (abaixo) mostra a estrutura de um quadro de GPU no Vita3K (`dive_en.txt`): nas lutas, três cadeias de sombra por quadro (off-screen 256×256 → slot capture → 1 draw na cauda do 3D), e **14 readbacks de CLUT por quadro, todos do target do display** (o CBP cai nas páginas do display). Cada readback dividia o passe e encerrava a cena do 3D, que recomeçava com LOAD de cor e profundidade: até 4 cenas extras de 678×384 por quadro. Os 14 readbacks liam o mesmo target, sem nada escrito nele entre eles, e cada um lia 256 entradas uma a uma da memória da GPU (sem cache para a CPU).

0.0.23 (cada item com a sua chave no `config.txt`; o caminho anterior continua disponível):
- **`rbcache=1` (padrão):** o readback copia as 16 linhas de 16 entradas inteiras antes de permutá-las e é pulado quando o mesmo target foi lido por último e nada o escreveu desde então (`Target.wver`, incrementado por cena, upload, blit ou cópia da GPU). Vita3K, frames 18000–20800: 1 leitura e 13 repetições por quadro (40 lidos, 520 mantidos por janela). `rbcache=0`: entrada por entrada, sempre.
- **`rbjoin=1` (padrão no Vita; `kh1_cmd_rbjoin` em cmdbuf.h, 0 no host e no gxm.c):** um readback de outro target que não o do passe aberto não divide o passe (cmdbuf.c) nem encerra a cena (gxmrec.c); o próximo draw com textura volta a ligar a textura e a paleta. O vitagl.c dá a cada readback um buffer de um anel de 8 (as draws já gravadas na cena continuam com o seu) e espera pela última cena que **desenhou** o target (`Target.wused`), não pela última que o amostrou. Vita3K, frames 18000–20800: cenas do 3D 7.050 → 3.231; o quadro 18500 passa de 14 para 10 cenas. `rbjoin=0`: cada readback encerra a cena, como antes.
- **`attrcache=1` (padrão):** os ponteiros dos 7 atributos de vértice e o buffer de índices só são passados ao vitaGL quando mudam; um draw do anel de vértices passa o seu deslocamento como o `first` do `glDrawArrays`, então draws seguidos da mesma variante não refazem os ponteiros. Vita3K, frame 19000: 1.674 de 3.870 draws por janela mantêm os atributos. `attrcache=0`: tudo a cada draw.
- **`rtscenes=N` (1 a 8; padrão 8 desde o merge com a 0.0.24, pelo log da 0.0.23 no aparelho, acima; 1 é o do vitaGL):** cenas por quadro do render target GXM de cada FBO (`vglSetupRenderTargetScenesNum`). O 3D é desenhado em 3–6 cenas por quadro nas lutas e a off-screen e o slot capture em 3; passando de `scenesPerFrame`, a GXM faz a cena seguinte esperar pela GPU, o que explicaria o custo variável do `end`. Para A/B no aparelho.
- **`gxmrings=N` (1 a 8; padrão 1) e `parambuf=MB` (padrão 16):** os ring buffers VDM, de vértices e de fragmentos N vezes o padrão da GXM, e o parameter buffer. Um ring cheio faz `sceGxmDraw`/`sceGxmEndScene` esperarem pela GPU. Lidos pelo vgl_ui.c antes de o vitaGL iniciar. Para A/B no aparelho.
- **`fdump=PRIMEIRO[,PASSO[,QUANTOS]]`:** a estrutura de quadros de GPU no log (cenas com target, tamanho, loads/stores e draws; transferências e readbacks entre elas), pelos frames do jogo.
- **`gpu passes:`** passa a mostrar também o tempo do primeiro draw de cada cena (`first draws`): é onde o vitaGL chama `sceGxmBeginScene`.

Conferido no Vita3K (`dive_en.txt` até 20800): sem quedas; as capturas do display e do 3D (`shot=17000,1000,4`) são idênticas byte a byte entre `rbjoin=0 rbcache=0` e os padrões novos (com `attrcache=1`), e também com `rtscenes=8 gxmrings=4`. O tempo no Vita3K não serve para medir (a GPU emulada limita, ~1,7 s de espera por janela, e a velocidade varia 14–26 s por 1.000 frames entre execuções iguais).

Descartado: **sombra, Z-as-colour, slot capture e CLUT em meia taxa.** Foi implementado (pular a cena e manter a imagem anterior do target quando ele tem uma só cena no quadro e nada foi enviado a ele) e não pulou nenhuma cena em 0–20800: a off-screen e o slot capture são desenhados três vezes por quadro (uma cadeia por personagem), a off-screen recebe uploads 16×16 todo quadro, e o Z-as-colour e o CLUT pass não aparecem nessa rota. Pular uma cadeia exigiria uma cópia do slot por cadeia, uma cena a mais cada. **Cache de conversão de texturas:** `0 KiB of textures converted` nas lutas; o texcache já evita reenviar texturas iguais. **Forma nativa do P3:** fica para depois.

A/B no aparelho, `dive_en.txt` ou `fight_en.txt`, frames 13000–16200 e 18200–23400, alternando as execuções (0, 1, 0, 1):
1. `rbjoin=0 rbcache=0` contra os padrões: `pal readback` e `end` em `gpu ops:`, cenas do 3D em `gpu passes:`, ms da thread da GPU, quadros/s.
2. `rtscenes=8`: `end` e `first draws`.
3. `gxmrings=4`: `end` e `draw`.
4. `attrcache=0` contra o padrão: `draw` em `gpu ops:`.

### 0.0.23 no aparelho e 0.0.26: `rtscenes=8` passa a ser o padrão

Execuções sem ninguém no Vita (`tools/vita/hw_run.sh`, VPK 0.0.23, `dive_en.txt` até o frame 23600, `vu1=1 renderer=native wide=1`), 11 no total, alternando os pares. A rota do `dive_en.txt` não se repete exatamente no aparelho: em algumas execuções a luta perto do frame 19800 acaba antes e o jogo fica a 30 quadros/s até ~22600. Por isso as médias de 18200–23400 enganam; a tabela usa os trechos em que todas as execuções estão na mesma luta lenta. Médias por janela de 2 s:

| Execução | 13000–16200 | 18200–19250 | 22650–23300 | `end` nas lutas lentas (ms por janela) | Thread do jogo |
|---|---|---|---|---|---|
| `rbjoin=0 rbcache=0` (caminho anterior), 2× | 25,7 / 25,7 | 16,7 / 16,7 | 16,2 / 17,0 | ~480–520 | ~1.180 ms |
| padrões 0.0.23, 3× | 27,0 / 27,7 / 27,7 | 19,0 / 17,6 / 20,7 | 17,8 / 16,8 / 17,9 | ~270–500 | ~1.230–1.490 ms |
| `gxmrings=4` | 27,4 | 17,1 | 17,5 | ~490 | ~1.240 ms |
| `attrcache=0` | 27,5 | 17,3 | 17,4 | ~490 | ~1.250 ms |
| **`rtscenes=8`**, 3× | 27,7 / 27,7 / 27,7 | **23,9 / 21,9 / 23,6** | **21,5 / 21,4 / 22,1** | **38–66** | ~1.550–1.750 ms |

- **Padrões da 0.0.23 contra o caminho anterior:** ganham em todas as comparações, mas pouco: +1,6 quadros/s em 13000–16200 (tempo de `pal readback` ~35% menor, metade das cenas do 3D, ~10% menos tempo submetendo na thread da GPU) e +0,5–1 nas lutas lentas.
- **`rtscenes=8`:** o tempo de `end` (`sceGxmEndScene`) nas lutas lentas cai de ~480 ms por janela para 40–60 ms, e os quadros/s sobem ~5. O fim de cena esperava pela GPU porque o render target do 3D (e da off-screen e do slot capture) tinha `scenesPerFrame` 1. Com isso a thread do jogo passa a ser a mais ocupada (~1.550–1.750 ms por janela) e a thread da GPU sobe para ~1.400–1.780 ms (mais quadros). **Passa a ser o padrão na 0.0.26**; `rtscenes=1` volta ao padrão do vitaGL.
- **`gxmrings=4` e `attrcache=0`:** sem diferença mensurável. `attrcache` continua ligado e `gxmrings` continua 1.
- A execução `rtscenes=8 gxmrings=4` chegou ao frame 23340 (21,8 e 21,7 quadros/s nos dois trechos) e então o Vita parou de responder na rede; não dá para dizer se foi o jogo ou o vitacompanion (que já travou antes com consultas por FTP durante o jogo).
- Sem capturas no aparelho: a conferência de imagem do `rtscenes=8` é a do Vita3K (idêntica byte a byte, acima).

Logs: `runtime/hw-0.0.23/` (fora do Git).

No merge desta branch com a 0.0.24, as duas implementações se juntaram: o `rtscenes=` passou a ser lido só pelo `ring_config` do `vgl_ui.c` (junto com `gxmrings=` e `parambuf=`), com padrão 8, e o `early_key` do `main.c` saiu. O `pal readback` NEON da 0.0.24 (abaixo) deu lugar ao `rbcache`/`rbjoin`, que já copia as linhas inteiras, pula as repetições e não encerra a cena.

### 0.0.23 no aparelho: a GPU deixou de esperar; o gargalo passou para o P15 e as texturas, e a 0.0.24

O log da 0.0.23 (683 janelas) confirma o `rtscenes`. Nos trechos com o grupo, o `end` caiu para ~30 ms, e a thread da GPU fica em ~1650 ms com 93 cenas por janela a 29,8 fps. Restaram três perfis lentos:

| Perfil | Quadros | fps | Limite | Sinal |
|---|---|---|---|---|
| Darkside (`dh03`, `xa_ex_7010`) | 31600–39200, 56500–59200 | **11–20** | thread do jogo, ~1850 ms | **P15 1,2–1,6 s por janela** (5–8,6 mil execuções, 29–35 M pares de instruções VU), o walk em ~1750 ms |
| Muitos passes | 30250–31300, 55450, 60200–61000 | 21–23 | thread da GPU, ~2000 ms | `r_frame` ~460 ms, `r_nat_dir` ~570, `pal readback` ~230 ms (704) |
| Texturas novas (`dh06`, título) | 62000–63100 e quadros isolados | 4–16 | thread da GPU | **`tex upload` 0,3–1,1 s por janela**: 150 ms para uma textura de 128 KiB |

No log inteiro, o P15 somou **257 s** de thread do jogo, mais que P18 (110), P0 (70) e P13 (66) juntos.

0.0.24:
- **`natp15=1` (padrão):** o P15 é o P11 com o recortador de polígonos do VU (renderer-spec 2.3: bit 3, `Prm.x0 & 0x200`, para modelos grandes que cruzam a borda da tela). O microcódigo lê os mesmos registros (matrizes de 8 qwords, vértices de 3 qwords, `vf01` com a cor, `vi12` com a névoa), faz o mesmo teste de face traseira e só difere ao recortar contra a guard band e `w = 1`. Entra no pc 8 e termina no pc 8. O `nd_18` agora o entrega como payload do P11: o recorte fica com a GPU, como já acontece com o P11 (z sem clamp), e o descarte de face traseira fica ligado (o `vi13` com ADC, como no P11). O `nc_reader` mantém as unpacks do P15 retidas. Com `natp15=0`, volta o programa do VU.
  - **Conferido (teste local com o microcódigo do próprio usuário, sem dados do jogo no repositório):** em 1.500 execuções sem recorte, a saída GIF do P15 é idêntica byte a byte à do P11, inclusive as faces traseiras (ADC). O payload do `nd_18` para o P15 também é idêntico ao do P11, com tpc 8. Nas 500 execuções largas, o P15 recortou (mais kicks), que é a parte que a GPU assume.
- **`pal readback`:** o canto 16×16 do target é copiado com leituras NEON de 16 bytes e permutado na RAM. Antes eram 256 leituras de 32 bits, ~1,3 µs cada, na memória da GPU sem cache (~0,33 ms por leitura de paleta).
- **`tex upload`:** a conversão do `texture_store` passa a ser feita em faixas de linhas num buffer de 64 KiB em RAM com cache, e cada faixa é copiada inteira para a textura. Antes, o `memset`, as escritas byte a byte e a leitura-modificação-escrita do P4 iam direto para a memória da GPU. O resultado é o mesmo.
- O vitaGL passa a ser o submódulo `third_party/vitaGL` fixado em `d9bf1b6`, o merge do PR `kh1-port` no `master` do fork, com a mesma árvore do `1b4f1c3` usado na 0.0.23.

**Previsão:**
- **Darkside:** o P15 cai de ~1,3 s para ~0,15–0,25 s por janela (o parse do P11 custa ~25–30 µs por execução). A thread do jogo vai de ~1850 para ~800–1000 ms, e a cena deve sair de 11–20 para ~25–30 fps, agora limitada pela GPU e pelo GS worker.
- **`pal readback`:** de ~0,33 para ~0,08 ms por leitura, cerca de −170 ms por janela na thread da GPU nas lutas.
- **`tex upload`:** de ~150 ms para menos de 2 ms por textura de 128 KiB; os travamentos ao trocar de área devem sumir.

### 0.0.24 no aparelho: o P15 saiu do caminho, a thread da GPU voltou a ser o limite, e a 0.0.25 (merge com `feat/gpu-passes`)

O log da 0.0.24 (369 janelas, do título à cena `xa_di_1030_E` depois do Dive) mostra `natp15=1` funcionando: o P15 não aparece mais em `vu1 programs`, e nenhum modelo cortado foi relatado. Medianas por área, 0.0.23 → 0.0.24 (janelas com o jogo rodando):

| Área | fps | Thread do jogo | Thread da GPU | `pal readback` |
|---|---|---|---|---|
| `dh01_t011` (Dive, caminhada) | 25,8 → **29,1** | 1662 → 1571 | 1490 → 1390 | 242 → 186 |
| `eventse/dh_003` (luta com o Darkside) | 19,9 → **25,6** | 1779 → 1614 | 1539 → **1793** | 208 → 159 |
| `dh03_n011` | 22,4 → 23,4 | 1653 → 1701 | 2000 → 1737 | 230 → 149 |
| `xa_di_1030_E` (Ilhas, depois do Dive) | 15,9 → 16,4 | 1745 → 1792 | 1871 → 1873 | 115 → 84 |

- **Darkside:** a luta sai de 11–20 para 22–30 fps. Agora a thread da GPU fica saturada (1990–2000 ms por janela). Na janela do quadro 34677:
  - `r_nat_dir` 699 ms, dos quais 340 ms são "the joins": 21.224 runs do natvb juntados, cada um reescrevendo seus índices de 16 bits como 32 bits;
  - `r_frame` (submissão) 433 ms: `draw` 318, `pal readback` 148 (699 leituras), `begin`+`end` 164 (659 cenas), escritas da CPU no slot capture 181 ms (60.832 blocos);
  - na thread do jogo, o P18 consome 692 ms em 25.908 runs (21.402 deles vindos do cache).
- **Travadas de 7–8 fps** (janelas 326–327 e 352–354): `gpu waits: 865 ms for CLUT readbacks (50)`. Cada leitura de paleta espera ~17 ms pelo fim da GPU, porque o buffer da leitura anterior ainda está em uso (`pal_rb_used`).
- **`tex upload`:** caiu de 0,3–1,1 s para 25–160 ms por janela na `xa_di_1030_E`. Restam ~7 ms por textura de 64 KiB, que são a própria conversão (um `switch` e escritas de byte por texel).
- **`xa_di_1030_E`:** ~16 fps estáveis, com as duas threads cheias.
  - Thread do jogo, ~1800 ms: walk 1242 (P18 370, P3 191, P0 154, P11 92, P10 58) e código do jogo ~760.
  - Thread da GPU, ~1850 ms: submissão 824 ms (3D com ~480 draws por quadro), `r_nat_dir` 396, `nt_mark` 165.

**0.0.25:**
- **Merge de `feat/gpu-passes` (a Shay):**
  - `rbcache` pula as leituras de paleta repetidas (13 de 14 por quadro nas lutas, no Vita3K);
  - `rbjoin` dá a cada leitura um buffer de um anel de 8 e espera só pela última cena que **escreveu** o target (as esperas de 865 ms acima), sem dividir o passe nem encerrar a cena (3D: 7050 → 3231 cenas no Vita3K);
  - `attrcache` só passa os ponteiros de atributo quando eles mudam.
- **`rtscenes`:** fica só no `ring_config` do `vgl_ui.c`, com padrão 8, e o `early_key` do `main.c` sai.
- **Leitura de paleta:** o readback do `rbcache` usa as leituras NEON de 16 bytes da 0.0.24.
- **`kh1_texfmt_convert`:** um laço por formato, com escritas de palavra ou meia palavra e só o padding das linhas zerado.
  - 5.600 casos (14 PSMs, 16 larguras, 5 alturas, 5 alinhamentos) dão bytes idênticos ao conversor antigo, e o `texfmt_test` passa.
  - No host, ficou 8–13× mais rápido.

**Previsão:**
- **Lutas:** a thread da GPU cai ~200–300 ms por janela (`pal readback` −130, `begin`/`end` −80, esperas de CLUT eliminadas).
- **Travadas:** as quedas para 7–8 fps nas cenas com readback somem.
- **`tex upload`:** por volta de 1 ms por textura.
- **`xa_di_1030_E`:** continua limitada pelas duas threads (alvos abaixo).

**Próximos alvos, em ordem de ganho estimado:**
1. **Joins sem reescrever índices (thread da GPU, −250 a −300 ms nas lutas).**
   - Hoje, cada run juntado lê os índices de 16 bits na memória sem cache do natvb e grava índices de 32 bits no anel.
   - A proposta é gravar, já na criação da entrada (`kh1_natvb_learn`), os índices de 32 bits absolutos numa arena de índices contígua, na ordem em que as entradas são feitas, que é a ordem do desenho.
   - Assim, um run cuja entrada vem logo depois da do draw anterior só soma `nv`, e os outros copiam sem somar.
2. **P18 na thread do jogo (~690 ms nas lutas, 27 µs por run, mesmo com 83% vindo do cache).** Medir quanto do run em cache ainda é hash, `natchain` e entrega ao worker, e cortar o caminho de acerto.
3. **Escritas da CPU no slot capture (~180 ms nas lutas).** Pular os blocos inalterados (docs/native-plan.md, "The stores are not the price").
4. **P3 nativo (estágio 3, ~190 ms na `xa_di_1030_E`) e P0 (~150 ms).**
5. **Código do jogo (~600–760 ms; estágio 9: NEON nas funções quentes).**

### Como o port transforma o jogo em quadros, e por que o fps cai (log da 0.0.25 no aparelho, e a 0.0.26)

**A arquitetura.** No PS2, cada quadro do KH1 passa por três chips. O EE roda o jogo e monta listas de DMA. O VU1 transforma os vértices com microprogramas (P0, P3, P13, P18…). O GS rasteriza. No Vita, essas etapas viram três threads em linha de montagem, e a GPU do Vita faz o papel do GS:

| Thread (núcleo) | O que faz por quadro | Custo cresce com |
|---|---|---|
| **Jogo** (0) | O código C do jogo (lógica, câmera, esqueletos ~500–800 ms a cada 2 s), o walk das listas de DMA (VIF1/GIF) e, no lugar do VU1, os programas: nativos (P0/P4, P11/P15, P18, P13 em C, que entregam um payload para a GPU transformar) ou ainda emulados (P1, P2, P3, P10, traduzidos instrução por instrução, ~60–90 ns por par de instruções VU). | lotes de malha (cada run de programa), vértices skinned (P13) |
| **GS worker** (1) | Recebe o que o walk produz: pacotes GIF dos programas emulados (decodificados registro a registro), uploads de imagem (texturas que o jogo reenvia todo quadro, ~1 MB por quadro nas Ilhas), CLUTs e buscas de textura, e repassa os payloads nativos. | pacotes, imagens, texturas |
| **GPU** (2) | Grava os comandos (`r_nat_dir`/`r_nat_dend` montam e juntam os draws nativos, `r_strip` os do caminho GS) e os submete ao vitaGL: cenas, texturas, uniforms e `glDraw*` (~20 µs por draw). | draws, trocas de textura e estado, cenas |

Cada thread trabalha no quadro seguinte enquanto a próxima termina o anterior. O quadro sai no ritmo da **mais lenta**. Para 30 fps, cada uma tem ~33 ms por quadro, ou seja ~2000 ms numa janela de 2 s menos a margem. Acima disso o jogo perde a vez do vblank. Quando uma thread enche, as outras passam a esperá-la (`waiting for the GS worker`, `waiting for the GPU thread`).

**Por que cai "sem muitos detalhes" (tutorial, `dh01`).** As janelas a 30 fps e as a 22–24 fps têm o mesmo cenário. A diferença é o **P13**, o modelo detalhado e skinned do Sora que o jogo usa com a câmera perto:

| Janela | fps | Thread do jogo | P13 | Outros programas |
|---|---|---|---|---|
| quadro 4608 | 29,8 | 1583 ms | 0 | P0 260, P18 154 |
| quadro 6692 | 22,4 | 1741 ms | **730 ms** (10.250 runs, 455 mil vértices, 143 mil somados na CPU) | P0 62 |

O P13 sozinho leva ~37% da thread do jogo. O mesmo quadro passa a custar ~39 ms nessa thread, e o resto espera. O custo é do personagem, não do cenário.

**Por que Destiny Islands despenca (`xa_di_1030_E`).** As três threads ficam cheias ao mesmo tempo:
- jogo ~1800 ms;
- GS worker 1500–2000 ms;
- GPU 1800–2000 ms.

O que derruba de 16 para 9 fps é o volume. Quando a câmera enquadra mais da ilha, os lotes do mapa por quadro vão de ~290 para ~1350. Cada lote paga um custo fixo em todas as threads:

| Por janela de 2 s (quadro 31218, 9 fps, 19 quadros) | |
|---|---|
| Thread do jogo | P3 360 ms (o mar/reflexo, 4,2 M pares VU emulados), P0 328 ms (25.573 lotes, ~13 µs cada mesmo vindo do cache), walk do VIF ~370, código do jogo 462 |
| GS worker | blocos 446, buscas de textura 352 (13.579), payloads nativos 288, kicks do P3 272, espera pela GPU 141 |
| GPU | ~18.300 draws (~960 por quadro, 21 µs cada no vitaGL: 382 ms), gravação dos nativos ~650 ms, `r_strip` 170 (a saída do P3 emulado), trocas de textura/estado ~13 mil de cada |

Não há um único culpado: Destiny Islands precisa de várias reduções de custo por lote e por draw. Elas estão na ordem abaixo.

**0.0.26:**
- **`matdedup=1` (padrão; `vitagl.c`):**
  - **O problema:** todo draw nativo chamava `glUniform4fv` com as matrizes, e qualquer `glUniform` faz o vitaGL copiar o bloco **inteiro** de uniforms do programa (~2,2 KiB, quase todo `u_m[128]`) para a memória da GPU no draw seguinte.
  - **A mudança:** cada programa agora guarda as matrizes que já tem por slot e não as envia de novo. Draws seguidos de um mesmo objeto do mapa (a mesma matriz, só a textura muda) deixam de copiar o bloco.
  - **O log ganha** `native matrices N set, N kept (matdedup=1); N draws with a uniform upload` na linha `gpu ops:`. Esse contador mostra quantos draws ainda pagam a cópia.
  - **Uniform buffers (UBO)** tirariam a cópia de vez. Hoje eles derrubariam o segundo boot: o cache de shaders do vitaGL (`unserialize_shader`) não restaura a lista de blocos de uniform, e o link desreferencia um ponteiro nulo. Por isso ficam para uma correção no fork do vitaGL.
- **P13, `nd13_getq`:** o produto `Q = M_ref⁻¹ × M_i`, em double, ~34 mil por janela no tutorial, passa a somar as quatro linhas de uma coluna lado a lado. Antes era uma cadeia de 16 multiplicações-somas dependentes, e o VFP do A9 espera a latência de cada uma. A ordem das somas em cada elemento é a mesma: 2 milhões de produtos aleatórios deram bits idênticos com `-ffp-contract=off`, e `vu1p13w_test` passa (4000 runs, 0 diferenças).
- **`glUniform1i` do sampler:** passa a ser chamado uma vez por programa, não a cada troca de programa.

**Próximos alvos, por ganho estimado:**
1. **Destiny Islands, thread da GPU:**
   - **UBO para as matrizes:** corrigir `serialize_shader`/`unserialize_shader` no fork do vitaGL para guardar os blocos, e trocar `u_m` por `uniform KH1Mats { float4 u_m[128]; } : BUFFER[0]`, com o anel de uniforms copiado uma vez por quadro e `glBindBufferRange` por draw.
   - **Agrupar os lotes opacos do mapa por textura** dentro de um passe com Z, para cortar draws e trocas de estado.
2. **Destiny Islands, P3 nativo (estágio 3):** o P2 com névoa por vértice (`F = clamp(A + B/w)`) e os três modos de UV (fixo, rolagem por `qw(15+n)`, mapa de reflexo `0x11`). Tira ~300 ms da thread do jogo, ~270 do worker (kicks) e ~170 da GPU (`r_strip`) nas janelas de 9 fps.
3. **Custo fixo por lote P0:** medir e cortar o caminho do lote em cache (despacho, walk do VIF, entrega do payload). Hoje são ~13 µs por lote para ~1–2 µs de trabalho útil.
4. **P13:** o resto dos ~1,3 µs por vértice. Precisa de uma medição por parte no aparelho (o Mac não roda o jogo em `-m32`).
5. **Código do jogo** (estágio 9).

### 0.0.26 no aparelho e a 0.0.27: P2 e P3 nativos

**O log da 0.0.26:**
- **`matdedup`:** reaproveita 40–55% das matrizes em Destiny Islands (por exemplo, 7.247 mantidas e 8.643 enviadas). Mesmo assim, ~80% dos draws ainda copiam uniforms, e o `draw` continua em ~21 µs por chamada (385 ms em 18 mil draws). A cópia de uniforms não era o grosso do custo por draw, e o UBO deixa de ser prioridade.
- **Destiny Islands:** segue em 9–16 fps. O P3 consome 203–405 ms por janela na thread do jogo, e o P2 até 104 ms.

**0.0.27 (`natp23=1`, padrão):**
- O P2 (mapa com névoa) e o P3 (a camada translúcida das células: água, vidro, UV rolando) passam a ir como payload do P0, desenhados pela GPU.
- O F de cada vértice é calculado na thread do jogo com o próprio `w` do VU, e a rolagem de UV do P3 entra no ST.
- Lotes com vértice fora dos planos z do VU, ou com o mapa de reflexo do P3, voltam para o programa.
- Num teste no host contra os programas traduzidos (6.000 lotes, 118 mil vértices), posição, **névoa**, cor e ST deram iguais aos do programa; os detalhes estão em `docs/native-renderer.md` "P2 / P3".
- O log ganha a linha `natp23=`, com os lotes desenhados e os devolvidos.

**Previsão para Destiny Islands:**
- thread do jogo: −200 a −350 ms por janela (sai o P3 emulado, entram ~10–20 µs por lote nativo);
- GS worker: −~270 ms (os kicks do P3);
- GPU: −~170 ms de `r_strip`, mas com mais draws nativos.

Com as três threads mais leves, as janelas de 9–10 fps devem subir. As de 16 fps continuam limitadas pelo P0 e pela gravação dos draws na thread da GPU, que são os próximos alvos.

### 0.0.28: a 0.0.27 com o skinning do P13 na GPU (merge de `feat/p13-gpu-skin`)

A 0.0.28 junta a nossa 0.0.27 (P2/P3 nativos, `matdedup`, o produto Q do P13) com as entradas de cache do P13 da Shay, somadas pela GPU. A chave é `natvb13=2/3`, detalhada em `docs/native-plan.md` "P13's skinned runs on the GPU".

**O que mudou:** nenhum padrão. O `natvb13` continua 0. O plano pede uma conferência jogando antes de ligá-lo por padrão.

**Os números:**
- **Medição da Shay no aparelho,** num build que ela também chamou de "0.0.27" (outro build, não o nosso), com `natvb13=2`: +13% de imagens/s onde o P13 desenha, P13 −40% na thread do jogo, thread da GPU +10%.
- **No tutorial, no nosso log da 0.0.25,** o P13 consumia ~730 ms por janela e derrubava o jogo de 30 para 22 fps.

**Testes no host (Mac, arm64):**
- `natdraw_test`, `cmdbuf_test`, `shadergen_test` e `vu1p13w_test` passam no código mesclado.
- O `vu1p13vb_test` só vale em 32 bits (`gcc -m32`, como no `port_selftest.sh`): os payloads guardam ponteiros em palavras de 32 bits. Aqui ele acusa todos os 1532 acertos, também com o produto Q antigo.

**A/B no aparelho:** alternar `natvb13=0` e `natvb13=2` no tutorial (`dh01`), na luta com o Darkside e em Destiny Islands. Comparar:
- fps e a thread do jogo;
- o P13 em `vu1 programs` e a linha `natvb13=`;
- a thread da GPU e os draws, porque nas lutas e nas Ilhas a GPU já está no limite.

### 0.0.27 contra 0.0.28 no aparelho, e a 0.0.29: o início do mapa nativo

**A/B do usuário** (A = 0.0.27 com `natvb13=0`, C = 0.0.28 com `natvb13=2`; medianas por janela):
- **Trechos com P13 no tutorial:**
  - `dh02_t011`: 24,4 → 27,8 fps, P13 606 → 418 ms;
  - `dh03_n011`: 23,6 → 27,1 fps, P13 547 → 152 ms;
  - `dh01_t011`: janelas ≥ 28 fps de 17/39 para 39/51;
  - custo: thread da GPU +100–180 ms, draws +40–50%.
- **Luta com o Darkside:** o P13 quase não aparece. A diferença (25,8 → 23,4) é conteúdo: a partida C teve 21,7 mil runs do P18 contra 19 mil, e mais draws, com a GPU no limite nas duas.
- **`dh00_03` (personagens das Ilhas):**
  - P3 ~97% nativo (por exemplo 7.380 desenhados, 180 devolvidos), P2 100%, nenhum mapa de reflexo;
  - o custo do P3 caiu para 150–187 ms nos trechos piores (0.0.26: 360–405);
  - o fps ficou igual (~17 estável, 8–10 no pior): GPU ~2000 ms e GS worker 1700–1950.

**0.0.29:**
- **`natvb13=2` é o padrão no Vita** (`main.c`; o host continua 0). `natvb13=0` volta ao parse a cada quadro.
- **Contadores das seis cadeias da grade do mapa** (`dmawalk.c`), na linha `grid chains (native-plan stage 6):`. Por tipo (P0, P2, P3), eles medem envios, células, lotes, pacotes de textura, KiB e o tempo do walk na thread do jogo.
- **Nenhuma mudança de desenho.** O projeto do renderer nativo do mapa está em `docs/native-plan.md`, "Stage 6, first: the map's grid natively". A sala `dh00_03` usa ~13 páginas de textura, mas troca de textura ~1.300 vezes por quadro.

### 0.0.29 no aparelho e a 0.0.30: fase 1 do mapa nativo (células reproduzidas)

**O que a linha `grid chains` da 0.0.29 mostrou:** em `dh00_03` a 9 fps, o mapa custa à thread do jogo ~500 ms por janela nas células P0 (21–23 mil lotes) e ~233 ms nas P3. São ~750 ms dos ~1.700 da thread, ~23 µs por lote. Nas salas do Dive, o mapa custa 135–230 ms.

**0.0.30 (`natgrid=1`, padrão), em `host/port/natgrid.c`:**
- **Gravação:** uma célula do mapa (cadeia P0) cujos lotes acertam o cache do natvbmap é gravada durante o walk, com os pacotes de textura e, por lote, o que o acerto leu.
- **Reprodução:** nos quadros seguintes, se o hash amostrado da célula bater, a célula é reproduzida inteira sem ler o VIF nem despachar o VU. Os pacotes de textura, os marcadores PATH1, os payloads e o estado do VU/VIF que ela deixa são os mesmos do walk.
- **Volta ao walk:** qualquer outra coisa (célula alterada, entrada sumida, lote sem acerto) percorre a célula como antes.
- **No log:** a linha `natgrid=` mostra células reproduzidas, percorridas, guardadas e não guardadas, e o motivo.
- **Teste no host** com o P0 real e as 260 células do `dh00_03.bin`: a reprodução de cada célula dá um fluxo **idêntico byte a byte** ao do walk a partir do mesmo estado (38 células), e uma célula alterada volta ao walk. Detalhes em `docs/native-plan.md` "Stage 6, phase 1".

**Previsão:** as células P0 do mapa de `dh00_03` caem de ~500 para ~150–200 ms por janela na thread do jogo, se a maioria for guardada. O GS worker e a GPU recebem os mesmos ops; essa é a fase 2.

### 0.0.30 no aparelho e a 0.0.31: o cache do natvb consertado e a fase 2 começando

**O que o log da 0.0.30 mostrou:**
- **Sem glitches.**
- **No Dive,** quase todas as células do mapa foram reproduzidas, e o custo do mapa na thread do jogo caiu de 135–230 para 13–140 ms por janela. Mas esses trechos já estavam perto de 30 fps.
- **Em `dh00_03`,** só ~20% dos lotes foram reproduzidos. O natvbmap errava sempre os mesmos ~2.300–2.900 lotes por janela, então as células grandes nunca eram guardadas.
- **E as threads:** a GPU segue em ~2000 ms e o GS worker em 1700–1900 ms.

**0.0.31:**
- **A tabela de "segunda vista" do natvb,** que serve ao renderer B, ao P13 e ao natvbmap, passou de 1 posição por chave para 4 vias. No teste com o mapa `dh00_03`: 1.532 de 1.547 lotes aprendidos (antes ~345), e 246–251 de 260 células guardadas e reproduzidas.
- **`natgrid=2` (padrão), a primeira parte da fase 2:** numa célula reproduzida, os lotes entre dois pacotes de textura viram um único payload e uma única marcação PATH1 com contagem. O GS worker e a thread da GPU chegam ao mesmo resultado, com ~45% menos payloads para processar nesse mapa. `natgrid=1` volta ao comportamento da 0.0.30.
- **Teste no host:** a reprodução, comparada ao walk numa forma canônica, deu 0 diferenças em ~250 células, com o mesmo estado final.

**Previsão para `dh00_03`:**
- **thread do jogo:** o mapa P0 cai de ~500 para ~100–150 ms por janela;
- **GS worker e GPU:** alívio menor, pelos payloads a menos;
- **fps:** o ganho maior deve vir das próximas partes da fase 2 (um op por célula no worker, draws por sequência de textura).

### 0.0.31 no aparelho e a 0.0.32: o Sora no chão, o vitral e a porta

**O que o log da 0.0.31 mostrou:**
- **Tutorial `dh01` perto de 30 fps,** com espera de vblank sobrando em várias janelas: o ganho real das fases 1 e 2.
- **Glitch na abertura** (o Sora "absorvido" pelo chão, `dkmovie`): texturas erradas e um pedaço do braço sumindo. A suspeita principal é o `natgrid`. Com a correção da tabela de candidatos, muito mais células passaram a ser reproduzidas, e a validação da célula (1 qword em cada 8 da célula inteira) pode deixar de fora os arrays pequenos e os pacotes de textura (DIRECT). Um chão animado seria então reproduzido com dados velhos.
- **Vitral quebrando (`xs_dh_break`, quadros ~7000–7400), ~16 fps:** quase nada na tela (~45 draws por quadro), mas o rascunho do overlay manda os **2.500 cacos como 2.500 envios de DMA por quadro**, cada um com um `PlatGsSyncPath`. Por janela, isso dá:
  - walk do GIF: 634 ms, com 84,7 mil envios;
  - GS worker: ~920 ms em `w_block`;
  - thread da GPU: ~680 ms;
  - código do jogo: ~1.270 ms, a matemática de cada caco.
- **A porta translúcida (`eventse/dh_002`, quadros ~10800–11100), 20–25 fps:** a operação `texture` da thread da GPU leva **822 ms por janela**. A porta usa como textura o próprio target em que está desenhando, e cada uso fazia um snapshot inteiro, com uma espera pela GPU e uma cópia de todas as linhas pela CPU a partir da memória da GPU.

**0.0.32:**
- **`natgrid`, validação tão rigorosa quanto o walk:** antes de reproduzir uma célula, cada lote passa pela mesma checagem de hash do natvbmap (`kh1_natvb0_same`, amostrando cada array), e cada pacote DIRECT é comparado **byte a byte** com a cópia gravada. Teste no host com as 260 células de `dh00_03`:
  - um qword amostrado alterado, uma palavra de DIRECT alterada e um vértice fora da amostra da célula alterado foram todos detectados, e a célula voltou ao walk;
  - as ~250 reproduções seguem idênticas ao walk.
- **Vitral em lote:** uma cópia do rascunho `xs_dh_break` no port (`host/ovl/xs_dh_break/func_00f20288.c`) grava os cacos um depois do outro num buffer e envia 128 por vez. Os pacotes e a ordem são os mesmos: de 2.500 para ~20 envios por quadro.
  - O `decomp` (submódulo da Shay) não é alterado: o `tools/host/ovlnative.py` passou a aceitar `host/ovl/<overlay>/<arquivo>.c` no lugar do fonte de mesmo nome.
  - `DH_BREAK_BATCH=0` na compilação volta a um envio por caco.
- **Snapshot reaproveitado (`snapreuse=1`, padrão):** o snapshot só é copiado de novo quando o target recebeu algum desenho, limpeza, upload ou blit desde a cópia anterior (`ndraw` e `wver`). O resultado é o mesmo. A linha `gpu ops:` passa a contar os snapshots copiados, o tempo e os reaproveitados, o que mostra se a porta precisa de mais.

**Se o glitch da abertura continuar,** testar `natgrid=0` e depois `natvb13=0`, para isolar a causa.

### 0.0.32 no aparelho e a 0.0.33: a porta e o Shadow pela GPU, e as contas do VU0 em NEON

**O que o log da 0.0.32 mostrou:**
- **Abertura (Sora absorvido):** normal. A validação rigorosa do `natgrid` resolveu.
- **Vitral (`xs_dh_break`), 17 → 22 fps:** o walk caiu para ~300 ms com o lote. O que sobrou é o **código do próprio efeito**, ~1.650 ms por janela: para cada um dos 2.500 cacos, três rotações (seno e cosseno da libm), quatro produtos de matriz 4×4 e quatro pontos projetados, em ponto flutuante escalar.
- **A porta (janelas ~175–176) e o Shadow aparecendo no tutorial do R1 (~197–200, 20–22 fps):** são o mesmo tipo de efeito, que amostra o próprio target em que desenha. São **33–41 snapshots por janela, nenhum reaproveitado** (o efeito desenha entre um e outro), ~30 ms cada: ~1 s da thread da GPU por janela.
- **Shadow no início (janelas ~90–92):** o **P12**, renderer B com iluminação, ainda emulado, chega a 637 ms por janela. É o estágio 2 do plano.
- **Destiny Islands:** o mapa P0 na thread do jogo caiu para ~300 ms (era ~500), mas o **GS worker chegou ao limite** (~2.000 ms) e a GPU está em ~1.900 ms. A parte 2 da fase 2 (um op por célula no worker) e a fase 3 (P3 em cache) são as próximas.

**0.0.33:**
- **`snapgpu=1` (padrão):** sem cópia. Quando o efeito amostra o target em que desenha, a cena é encerrada (`glFlush`) e os draws seguintes amostram o próprio target. A GPU do Vita é tile-based e só escreve a memória do target quando os tiles de uma cena são gravados, então lê o target como a cena anterior o deixou, o mesmo conteúdo da cópia, sem espera e sem cópia pela CPU. `snapgpu=0` volta à cópia (com `snapreuse`). O log conta os snapshots feitos por quebra de cena.
- **`libvu0` em NEON (estágio 9):** `sceVu0ApplyMatrix`, `sceVu0MulMatrix` e as rotações calculam 4 componentes por instrução, mantendo a ordem das somas (`((m0·x + m1·y) + m2·z) + m3·w`, multiplicação e soma arredondadas separadamente). O resultado tem os mesmos bits, salvo denormais. As rotações guardam seno e cosseno por ângulo exato numa tabela de 4.096 posições (mesmo argumento, mesmo resultado da libm). Teste no host: 2,4 milhões de casos, 0 diferenças. Vale para todo o código do jogo que usa essas funções, não só para o vitral.

### 0.0.34: o P12 nativo (os modelos com iluminação)

**O que é o P12:** o programa VU1 do renderer B para modelos rígidos **com iluminação**: objetos, inimigos e o primeiro Shadow do tutorial. Até a 0.0.33 ele rodava emulado na thread do jogo (até ~640 ms por janela quando o Shadow aparece). Ele é o P18 (matriz por slot, posição, STQ) com duas coisas a mais:
- **Iluminação por vértice:** cada slot carrega, junto com a matriz, 3 linhas de luz. A normal passa por elas, cada componente é limitada a ≥ 0, e o resultado combina as 3 cores das luzes mais a ambiente (`vf01`–`vf04`). Depois limita em 255 e converte para inteiro (`FTOI0`). O alfa é o `w` da ambiente.
- **Guard band (`CLIPW`), como o P11:** triângulos fora da faixa são descartados pelo VU. No caminho nativo, a GPU recorta.

**0.0.34 (`natp12=1`, padrão; host `KH1_HOST_NATP12`):**
- **`nd_12` (`host/port/vu1_draw.h`):** lê o stream (da memória do VU ou direto do unpack retido do `natchain`), calcula a cor de cada vértice com as mesmas operações e na mesma ordem do microcódigo, e entrega o payload do P11 (GPU recorta, z sem clamp). Cada registro leva a flag `KH1_NAT_VCOL` e a cor do vértice no lugar da cor do cabeçalho (`natdraw.c kh1_nat_tris_at`). A transformação, o culling e o fog seguem o caminho do P11, já validado.
- **Sem cache `natvb`:** a cor depende das luzes, que mudam a cada quadro, então esses runs são analisados todo quadro (o custo é o parse com 3 produtos escalares por vértice, em vez da emulação do programa inteiro).
- **Teste no host contra o programa traduzido do disco (`tr_12`):** 8.000 runs aleatórios, 352.976 vértices. As cores saíram **idênticas bit a bit**, assim como os registradores dos slots e o PC ao final, tanto pela memória do VU quanto pelo unpack retido.
- **No log:** a linha `natp12=` mostra os runs desenhados e os devolvidos ao programa por janela. `natp12=0` volta ao programa do VU.

### 0.0.34 no aparelho, a 0.0.35 (merge do natcall) e a 0.0.36: listras nas transições e o diagnóstico de Destiny Islands

**O que o log da 0.0.34 mostrou:**
- **P12 nativo funcionando:** 1.485 a 5.940 runs por janela desenhados pelo caminho nativo, nenhum devolvido ao programa. O tutorial com o Shadow ficou em 28–31 fps. O parse custa ~74 µs por run (o P18 em cache, ~18 µs), porque a cor depende das luzes e o run é lido todo quadro. Levar a iluminação para o shader permitiria o cache.
- **Listras pretas finas nas transições:** as quebras de cena do `snapgpu=1` (0.0.33) aparecem em rajadas de 7 a 60 por janela exatamente nos cortes de câmera e na entrada do Shadow. Com `snapgpu=1`, o efeito amostra o target que a própria cena está escrevendo. A GPU grava cada tile quando termina, então um draw que lê pixels de outro tile (imagem deslocada ou escalada, filtro na borda do tile) pode ler pixels já redesenhados.
- **`eventse/dh_003` (24–26 fps):** o cache `natvb` passou ~18 s quase sem criar entradas. Foram ~8.000 misses por janela e até 4.909 alocações sem espaço, com só 6,8 de 16 MB da memória da GPU em uso. Com isso, o P18 sobe para 500–780 ms por janela. O limite foi o anel da CPU ou o número de entradas; o log da 0.0.36 diz qual.
- **Destiny Islands (`xa_di_1030_E`), 19–20 fps e 10–11 fps no fim:** as três threads estão no limite ao mesmo tempo (~1,8–1,9 s de 2 s cada).
  - Na janela de 10 fps, a câmera mostra 133 células P0 e 285 P3 por quadro (eram 29 e 77 na de 19 fps).
  - **GS worker:** `w_native_dir` leva ~1 s por janela (31.520 payloads), sendo 524 ms de buscas de textura (~45 µs cada).
  - **GPU:** `r_frame` (o submit da vitaGL, ~470 draws por quadro) leva ~920 ms, e a montagem dos registros nativos (`r_nat_dir` + `r_nat_dend`) ~700 ms.
  - **Jogo:** walk de 1.235 ms (P18 em cache 281 ms, P3 211 ms, grid P0 254 ms e P3 304 ms) mais 765 ms do código do jogo.

**0.0.35:** merge de `feat/stage5-native-calls` (natcall: as mesh chains do renderer B enviadas ao VIF1/VU1 sem o walk). Os parses `nd_12`/`nd_23` e o grid também passam a considerar os unpacks devidos do natcall (`NC_ANY`).

**0.0.36:**
- **`snapgpu=2` (padrão):** a mesma quebra de cena, mas o target é copiado pela GPU para a textura do snapshot (`glBlitNamedFramebuffer`, uma cena de um draw, sem espera nem cópia pela CPU). O efeito amostra a cópia, não o target que está sendo escrito. `snapgpu=1` volta ao comportamento da 0.0.33/0.0.34, e `snapgpu=0` à cópia pela CPU.
- **Diagnóstico do `natvb`:** a linha `natvb=` mostra o que faltou em cada alocação sem espaço (memória da GPU, anel da CPU, entradas, entrada mais antiga ainda em uso), além do uso do anel da CPU e o número de entradas. Uma tentativa de liberar entradas antigas em bloco foi testada no host e piorou quando o conjunto em uso excede a capacidade (30 mil remoções, menos reproduções), então não entrou.

### 0.0.36 no aparelho e a 0.0.37: o GS worker de Destiny Islands

**O que o log da 0.0.36 mostrou:**
- **`snapgpu=2` funcionando:** 3 a 58 cópias pela GPU por janela nas transições, sem draws extras pulados.
- **`natvb`:** toda alocação sem espaço faltou no anel da CPU (2 MiB, sempre cheio), com 7,5 a 11,5 dos 16 MB de GPU em uso. O anel passou para 4 MiB.
- **Destiny Islands na visão aberta (10 fps):**
  - **GPU:** 2.004 ms. ~430 draws por quadro, e a execução da lista do quadro leva 1.890 ms.
  - **GS worker:** 1.890 ms, sendo 167 ms esperando a GPU.
  - **Jogo:** 1.699 ms, sendo 322 ms esperando o worker.
- **O maior custo do worker é a textura que o mapa reenvia todo quadro.** Cada célula traz os pacotes de textura (DIRECT) junto, ~27 MB por janela. Esses bytes são:
  1. comparados exatamente com a cópia do natgrid na thread do jogo, com o `memcmp` da newlib;
  2. copiados para o ring do worker;
  3. comparados byte a byte (238 ms) ou passados por hash de bloco (93 ms) no worker, para saber se são os mesmos de antes.
- **Buscas de textura:** 398 ms (26 µs cada) na visão aberta, contra 126 ms (15 µs) na fechada.

**0.0.37:**
- **`natgridref=1` (padrão):** no replay, os pacotes de textura vão ao worker por referência, apontando para a cópia gravada do natgrid, sem cópia no ring. Essa cópia não muda enquanto a geração do natgrid (`kh1_natgrid_gen`) se mantém, e o reset do natgrid espera o worker (`kh1_gsq_sync`) antes de reaproveitar a memória.
  - No worker, cada upload desses bytes recebe uma identidade: endereço, tamanho e geração (`kh1_gsmem_stable_id`). Com ela, "os mesmos bytes no mesmo retângulo" vira uma comparação de inteiros, e o hash de bloco é calculado uma vez por imagem.
  - `natgridref=0` volta ao caminho anterior.
- **A checagem exata do natgrid** usa a comparação NEON (`kh1_bytes_same`) no lugar do `memcmp`.
- **Buscas de textura:**
  - as listas de páginas e blocos por layout passam de 64 para 1.024 entradas;
  - o slot da textura vem direto do cache, sem a segunda varredura de 128 posições;
  - o log divide o tempo das buscas em partes (stamp das páginas, `get` do cache, resto) e conta as listas refeitas.
- **Testes no host:**
  - **Uploads A, B, A no `gsmem`:** 3.000 passos, com escritas no meio e resets do natgrid com bytes trocados. A memória GS ficou idêntica ao caminho de comparação em todos os passos, com cada imagem passando pelo hash uma única vez.
  - **Replay do natgrid:** idêntico ao walk, e as três mutações (palavra amostrada, palavra de DIRECT e palavra fora da amostra) foram detectadas.
  - **`texcache_test`:** passou.
- **No log:**
  - a linha `natgridref=` mostra os DIRECTs por referência, os KiB não copiados e os uploads (bytes novos e com hash);
  - a linha `texture lookups' parts` mostra as partes da busca de textura.

### 0.0.37 no aparelho e a 0.0.38: o P1 nativo e o cache de texturas do GS worker

**O que o log da 0.0.37 mostrou:**
- **`natgridref` quase não pegou:** só 535 KiB por janela passaram por referência. As texturas de Destiny Islands (~31 MB por janela) não vêm nos pacotes das células, e sim de envios diretos do jogo pelo canal GIF (PATH3). A mudança fica, mas o ganho esperado não veio dela.
- **A busca de textura gasta 472 ms no `get` do cache** (~35 µs cada), contra 14 ms no stamp das páginas. Quase tudo são acertos por stamp, mas cada um varre as chaves dos 128 slots: ~256 linhas de cache que os ~30 MB de imagens por janela tiram do cache.
- **Programas VU1 ainda emulados, somando o log inteiro:**

  | Programa | Pares VU executados | Tempo |
  |---|---|---|
  | **P1** | 128,9 milhões (todos) | 7,5 s |
  | P3 (lotes devolvidos) | 22,8 milhões | — |
  | P10 (em parte) | 21,6 milhões | — |

  P18 (38,9 s) já é nativo; o custo dele é o parse e o hit por run.

**0.0.38:**
- **P1 nativo (`natp1=1`, padrão; host `KH1_HOST_NATP1`):** o P1 é o programa do renderer A com STQ em float (os receptores de sombra projetada). Pelo microcódigo do disco, ele é o P0 com quatro diferenças:
  - a posição traz w;
  - a cor vem em float (`FTOI0` direto);
  - o STQ vem em float, com a flag de kick no w;
  - não há teste de face traseira.

  O `nd_1` (`vu1_draw.h`) entrega o payload do P0 (a matriz P × W, a GPU recorta a guard band), com o q real no vértice (o shader divide ST por q) e a flag como "desenha pelos dois lados". Um lote com w ≠ 1 volta ao programa. Teste no host contra o `tr_1`: 5.647 runs e 146.933 vértices, com cor exata, S/Q e T/Q, posição na tela dentro de 1/8 de pixel e ADC iguais, além do PC e das devoluções corretos.
- **Cache de texturas:** um índice por layout (TEX0) guarda o último slot usado e é testado primeiro, com o mesmo teste da varredura. A varredura fica para o resto. Teste no host: 400 mil buscas com as mesmas respostas da varredura, e 86% dos acertos atendidos pelo índice. `texcache_test` passa.

### 0.0.39: o P3/P2 que cruzam os planos z, nativos; o P10

**P10:** o desenho já era nativo (`nd_10`). Os "pares" que o log atribui a ele vêm de duas fontes:
- **Registros com menos de 3 vértices:** o contador do laço dá a volta e o programa faz 65.536 iterações. Isso roda no `nat_10`, o port em C escrito à mão e bit-exato do programa (`vu1_nat.h`), que soma pares só como estatística.
- **O setup de 5 instruções em `pc 0`,** que faz o kick do RGBAQ.

Não há mais parte emulada que valha trocar.

**P3/P2 nos planos z (`natp23clip=1`, padrão; host `KH1_HOST_NATP23CLIP`):**
- **O problema:** um lote com vértice fora dos planos z do VU voltava inteiro ao programa traduzido. No log da 0.0.37 foram 22,8 milhões de pares, todos em Destiny Islands.
- **O que o microcódigo mostra** (`find_vu1.py --disasm 3`): o recortador do programa usa cinco planos (próximo z ≥ −w, x± e y±) e **não recorta no plano distante**.
- **Agora:**
  - um vértice além do plano distante é desenhado como no P0 nativo (a GPU recorta ali);
  - cada triângulo desenhado com um vértice à frente da câmera (w > 0) mas antes do plano próximo é recortado em C nesse plano, no espaço de clip do VU. Nos pontos novos, posição, cor e ST são interpolados, e o F é calculado pelo w do próprio ponto, como faz o estágio de saída do programa. Os triângulos resultantes vão como registros extras de 3 vértices no mesmo payload, e o triângulo original sai da tira com a flag zerada.
  - Um vértice atrás da câmera (w ≤ 0) continua indo ao programa: o `CLIPW` do VU compara com |w|, e o PS2 desenha esse caso do jeito dele.
- **Teste no host contra o `tr_2`/`tr_3`:**
  - os lotes antes do plano próximo agora são nativos;
  - F e cor são idênticos em todos os pontos que o programa também gera (3.099);
  - a área desenhada é igual em 244 lotes;
  - a tira dá os mesmos triângulos de antes (2 só do programa, como no baseline).
- **Limite do teste:** a leitura dos leques de 4 vértices do programa não ficou confiável, o que gerou áreas "enormes" ou zero nas comparações. Além do plano distante, a saída do próprio programa é degenerada.
- **No log:** a linha `natp23clip=` mostra os lotes recortados e os triângulos gerados. `natp23clip=0` volta ao comportamento anterior.

### 0.0.40: o custo por draw na vitaGL

Em Destiny Islands, na visão aberta, a thread da GPU é a que limita: ~17 mil draws por janela de 2 s, a ~20 µs cada só na chamada da vitaGL.

- **vitaGL com `SAFE_DRAW=0` e `HAVE_VERTEX_LAYOUT_CACHE=1`** (`scripts/prepare_vitagl.py`; só a configuração de compilação muda, o commit do fork é o mesmo).
  - **Antes:** o `SAFE_DRAW=1` (`STRICT_DRAW_COMPLIANCE`) desligava o cache de layout de vértices. A cada draw, a biblioteca realinhava os atributos, um stream por atributo, e procurava o programa de vértice já preparado.
  - **Agora:** os vértices do port ficam intercalados num VBO por draw, então um draw usa um único stream, e o layout fica em cache por programa e VAO (versionado: muda quando o port troca os atributos).
  - **Se aparecer glitch de geometria,** recompilar com `KH1_VGL_SAFE_DRAW=1 make deps` e gerar o VPK de novo volta à configuração anterior.
- **Junções do `natvb`:** a conversão dos índices de 16 para 32 bits soma em NEON, oito por vez, com os mesmos valores (teste no host: 20 mil casos, 0 diferenças).
- **Para comparar com a 0.0.39 em Destiny Islands:** `gpu ops` (o `draw` em ms e por chamada), `recording`, a thread da GPU em `threads:` e o fps na visão aberta.

### 0.0.40 no aparelho e a 0.0.41: os gráficos quebrados e o cache de texturas

**O que a 0.0.40 mostrou** (log e prints):
- **Dive:** triângulos enormes, sem textura e com cores saturadas, em várias cenas.
- **Destiny Islands:**
  - a água ficou com um padrão em xadrez;
  - o desempenho não mudou (~10 fps na visão aberta);
  - cada draw passou de ~20,5 µs (0.0.37) para **~29 µs** (452 ms em 15.503 draws).
- **Causas e correções:**
  - **vitaGL com `SAFE_DRAW=0` e cache de layout:** mais lenta e a suspeita principal do lixo geométrico, por ser a única mudança que mexe em todos os draws. Voltou para `SAFE_DRAW=1` (`scripts/prepare_vitagl.py`).
  - **P2/P3 além do plano distante (0.0.39):** desenhados nativamente, eram cortados pela GPU no plano distante, que o programa não recorta. Os triângulos cortados viravam o xadrez da água. Esses lotes voltam ao programa. Só o plano próximo é recortado nativamente.
  - **P1 (0.0.38):** por precaução, só tiras (PRIM do tag igual a 4, com PRE) são desenhadas nativamente; o resto volta ao programa. O log conta os lotes por tipo de primitiva.
- **Busca de textura:** os ~1.300 misses de stamp por janela custavam ~290 µs cada, varrendo os 128 slots (~8 KB frios) até três vezes. Agora:
  - as varreduras leem um vetor compacto de chaves (2 × 128 palavras), e o slot só é lido quando a chave bate;
  - todas começam pelo slot que o índice do layout indica.

  A resposta é a mesma: um layout só tem um slot que bate por stamp, versão ou assinatura. A linha `texture cache` mostra os acertos pelo índice.
