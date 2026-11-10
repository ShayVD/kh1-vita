# Instruções do projeto

- Trabalhe na branch `feat-vitaGL` durante a migração para vitaGL.
- Faça um commit ao concluir cada input do usuário, registrando o trabalho realizado.
- Escreva todas as mensagens de commit em inglês.
- Write new development documentation and technical reports in English.
- Enable new performance improvements by default for Vita testing; retain explicit off switches for comparisons. Keep intrusive profiling opt-in. The user guides future hardware gameplay measurements.
- The user uploads and installs new VPKs. Do not remotely install packages or replace application executables; read-only log/dump collection and agreed measurement triggers remain available.
- Preserve os VPKs anteriores e mantenha os novos pacotes em `build/VPK/`, com versões distintas.
- Mantenha a ISO, os saves e os arquivos gerados em `runtime/` e `build/`, fora do Git.
- O vitaGL é o submódulo `third_party/vitaGL`, fixado num commit do `master` do fork `https://github.com/ggdrn/vitaGL-KH1.git` (o vitaGL original fica como `upstream`). O port compila a partir desse submódulo (`make deps`). Para desenvolver, a cópia irmã `../vitaGL` pode ser usada com `VITAGL=../vitaGL`.
- Alterações necessárias na vitaGL são commitadas no fork, numa branch própria (por exemplo, `kh1-port`), com mensagens em inglês, e enviadas com push para o `origin`. O usuário abre o PR para a `master` do fork. Não faça commit direto na `master` do fork nem push para o `upstream`.
- Depois que o PR for integrado, aponte `third_party/vitaGL` para o commit de merge no `master` do fork, commite o novo ponteiro do submódulo e recompile com `make deps`; o commit usado fica registrado em `build/deps/vitagl.json`.
