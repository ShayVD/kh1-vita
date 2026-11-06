# Instruções do projeto

- Trabalhe na branch `feat-vitaGL` durante a migração para vitaGL.
- Faça um commit ao concluir cada input do usuário, registrando o trabalho realizado.
- Escreva todas as mensagens de commit em inglês.
- Preserve os VPKs anteriores e mantenha os novos pacotes em `build/VPK/`, com versões distintas.
- Mantenha a ISO, os saves e os arquivos gerados em `runtime/` e `build/`, fora do Git.
- A biblioteca irmã `../vitaGL` é o fork `https://github.com/ggdrn/vitaGL-KH1.git` (remote `origin`; o vitaGL original fica como `upstream`). O port compila a partir da branch principal do fork (`master`).
- Alterações necessárias na vitaGL são commitadas no fork, numa branch própria (por exemplo, `kh1-port`), com mensagens em inglês, e enviadas com push para o `origin`. O usuário abre o PR para a `master` do fork. Não faça commit direto na `master` do fork nem push para o `upstream`.
- Depois que o PR for integrado, atualize `../vitaGL` para a `master` do fork e recompile com `make deps`; o commit usado fica registrado em `build/deps/vitagl.json`.
