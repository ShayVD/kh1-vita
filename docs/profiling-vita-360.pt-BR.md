# Profiling do KH no Vita 3.60

CPU PMU e amostragem de hardware da GPU foram adaptados e testados neste console.
As mudanças no KH são instrumentação opcional; PPP, texturas e renderer não foram otimizados.

## Validação

- CPU: contagens de software exatas nos núcleos 0-2 após dez pausas por thread.
- KH 0.0.70: jogo, GS Worker e submissão gráfica inicializaram os contadores e produziram 22 janelas analisadas.
- GPU no KH: 2.048 tentativas, 2.046 leituras válidas e dois retornos transitórios de ocupado.
- Captura da GPU: frames 6.503-7.137, aproximadamente 11,66 segundos; aquisição mediana de 72 microssegundos.
- Relógio: aproximadamente 13,84060 ticks por microssegundo com GPU observada a 222 MHz, consistente com a calibração.
- Os 16 testes locais da biblioteca de GPU passaram. O modo normal do port compila sem imports de profiling.

## Referência de desempenho

Percurso automático inicial até Destiny Islands, com personagem parado na janela analisada, frames 6.500-8.900:

| Execução | Mediana de quadros apresentados/s | Janelas |
| --- | ---: | ---: |
| 0.0.68 original | 26,973 | 21 |
| 0.0.70 com coleta | 26,973 | 21 |
| Mesmo executável 0.0.70 sem coleta | 26,973 | 21 |

Não foi observada diferença nessa resolução de medição e nessa cena. Isso não significa custo zero em outros cenários.
Este trecho é mais leve que o cenário com muitos efeitos do relatório inicial; não representa uma melhora de desempenho.

Nas 22 janelas de CPU da execução instrumentada, a thread do jogo apresentou a maior contagem de ciclos por tempo decorrido:
medianas de aproximadamente 342,2 ciclos/us para jogo, 227,2 para GS Worker e 268,2 para submissão gráfica.
As medidas incluem chamadas nativas e custos da própria instrumentação. Não são tempos exclusivos de funções.

A captura da GPU observa identidade/atividade amostral de fragmentos por núcleo. Não mede utilização exclusiva nem fornece
ranking validado por shader. Não se pode concluir um gargalo de preenchimento apenas com a fração de sinais ativos.

## Estado final

O executável 0.0.68 e a configuração originais foram restaurados e conferidos por leitura de volta. O Vita foi reiniciado;
as duas assinaturas originais de CPU e os 14 pontos verificados do driver gráfico foram confirmados. Os profilers não estão
no boot. O Vitacompanion 1.07 continua instalado e acessível por Wi-Fi.

Próximas medições de gameplay: o usuário guia o jogo, com a janela de captura combinada. Nenhum novo percurso automático
deve ser iniciado sem essa orientação. O cenário com muitos efeitos ainda precisa ser medido dessa forma antes das otimizações.

Os logs, CSVs, o ELF exato e a verificação da restauração ficam em
[`build/hw/profiling-0.0.70/`](../build/hw/profiling-0.0.70/), fora do Git.
Código em `329eac5` do port, `5e98d02` do libperf e `8249ebe` do profiler de GPU.

O VPK 0.0.70 é uma build de diagnóstico: inclui a instrumentação opcional e os módulos de profiling.
Não inclui as otimizações de PPP ou cache de texturas do roadmap, nem mostrou ganho de FPS nesta medição.
No encerramento dos testes, o console voltou ao executável 0.0.68 original.
