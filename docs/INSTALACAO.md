# Instalação do port kh1-vita PT-BR

> Este documento descreve o build PT-BR (`make vita LANG=ptbr`). O build padrão em inglês está no [README](../README.md).

O primeiro pacote com vitaGL é `build/VPK/KH-Vita-0.0.4.vpk`. Os pacotes anteriores foram preservados para comparação.

1. Copie o VPK da versão desejada para o Vita e instale pelo VitaShell. O identificador é `KHDC00001`.
2. Copie `runtime/ux0/data/kh1` para `ux0:data/`. A ISO fica em **`ux0:data/kh1/kh1.iso`**, e a configuração, em `ux0:data/kh1/config.txt`.
3. Preserve a pasta **`ux0:data/kh1/mc0/`**: ela contém os saves. Instalar outro build não exige apagar os dados de `ux0:data/kh1`.
4. Tenha **`ur0:data/libshacccg.suprx`** disponível para o renderer compilar os shaders. O módulo não está no VPK.
5. Abra o jogo e recolha `ux0:data/kh1/kh1.log` antes de outra execução, caso encontre um problema.

O config normal mostra FPS, ativa áudio, tela larga e câmera no analógico direito. O padrão de confirmação é círculo; `swapox=1` troca círculo e cruz.

Para diagnóstico, use `config/debug.txt` no lugar do config do aparelho. Ele ativa `shaderlog=1`, com custo de desempenho. O `gputime=1` é reconhecido mas desativado pelo backend vitaGL, que não expõe o polling GXM por cena. Volte a `config/normal.txt` para comparar. Veja [DEBUG.md](DEBUG.md).

A ISO local também pode ser selecionada em um emulador de PS2 no PC. Para testar o próprio port no Vita3K, instale o VPK e copie `runtime/ux0/` para a unidade virtual correspondente. Nenhuma instalação no Vita3K nem teste de hardware foi realizada nesta migração.

O port ainda está em desenvolvimento. O overlay PT-BR `wm.x` tem hash não reconhecido e exige validação específica. Desempenho, filmes e progressão completa precisam de testes, conforme as limitações da base descritas em `docs/vita-build.md`.

## Performance build 0.0.3

Use `build/VPK/KH-Vita-0.0.3.vpk` and copy the updated `config/normal.txt` as `ux0:data/kh1/config.txt`. The new profile selects the native renderer, full-word vertex hashing and batched watchdog reports. For comparison, use `config/baseline-gs.txt`. Preserve `mc0/` and `shaders/`. See [PERFORMANCE.md](PERFORMANCE.md).
