# Migração para kh1-vita — 2026-11-05

> Este documento descreve o build PT-BR (`make vita LANG=ptbr`). O build padrão em inglês está no [README](../README.md).

A pasta KH-Vita passou a usar o clone de `https://github.com/ShayVD/kh1-vita.git`, commit `61d8778f0a3071dd61910f32262ac27f857f2ba0`, com seu histórico e remoto. O submódulo `decomp/` foi clonado e colocado no commit exigido pelo port: `b86dfbeb756b7c52a6d574ea918d662ff5e25421`.

A organização anterior e seu Git local foram preservados em `build/legacy-port-0.0.1/`; a antiga área importada está em `build/source/`. O VPK 0.0.1 e seu relatório não foram substituídos. A decompilação irmã `../kh1-decomp` continua intacta, como referência; a base ativa agora é o submódulo separado do clone.

Foram reaplicados apenas o perfil da ISO PT-BR, a auditoria das referências de texto, a geração do mapa de dados ARM, as dependências locais e o armazenamento de VPKs por versão. O alvo japonês do submódulo não foi alterado. A extração PT-BR usa `scripts/cut_ptbr_pieces.py`, com o hash autorizado explicitamente, sem modificar a ferramenta da decompilação.

Os links originais do port separam os fontes compartilhados em `decomp/` dos fontes em `host/` e `tools/`. Os links `out` e `decomp/out` direcionam toda saída nova a `build/work/`. O link local de saída é excluído apenas no Git local do submódulo, sem mudar seu commit. Nenhum arquivo do VitaSDK global foi alterado.

O caminho nativo de saves e o cache de shaders foram mantidos. A opção local `shaderlog=1` registra tempos e hashes da obtenção/compilação dos shaders. Os perfis `config/normal.txt` e `config/debug.txt` permitem alternar o diagnóstico sem trocar o VPK.

A ISO e os dados do aparelho permanecem em `runtime/ux0/data/kh1/`; builds, relatórios e arquivos do jogo estão ignorados pelo Git. Nenhum push foi feito.
