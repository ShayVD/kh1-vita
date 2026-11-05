# Plano de migração GXM → vitaGL

Branch existente: `feat-vitaGL`. A biblioteca local é `../vitaGL`; não fazer commits nela.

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

Cobertura das 12 operações; shaders e geometria nativa; transferências/alpha/CLUT; UI; defaults do build; link com vitaGL local; ausência do objeto GXM legado no link; integridade do VPK; saves e dados preservados. As alterações locais da vitaGL devem ser registradas como patch/metadados no port, sem commit na biblioteca.
