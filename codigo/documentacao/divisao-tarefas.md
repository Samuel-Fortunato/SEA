# Divisão de tarefas — SEA

06/12/2026

| Samuel | Diogo |
|---|---|
| Task joysticks | Task botões (TX) |
| Task IMU | Task atuação RX (curvas, mixing, PWM, failsafe) |
| Interface e menu LCD | Task diagnóstico RX |
| Task transmissão (TX) | Inicialização e NVS RX |
| Task diagnóstico TX | Serialização comum e testes unitários |
| Inicialização e NVS TX; configuração C23/CMake; confirmação dos MAC | |

**Em conjunto:** contratos, integração e testes ESP-NOW/hardware.

A transmissão poderá passar para o Diogo se a carga do Samuel for excessiva. Cada responsável testa a sua própria implementação.

## Dependências

- Headers comuns e interfaces das tasks: base partilhada antes do trabalho autónomo.
- Serialização: testar isoladamente, sem depender das tasks (bytes esperados, round-trip, limites, tipos e tamanhos inválidos).
- Interface e transmissão: usar amostras/respostas simuladas enquanto necessário.
- Integração: testar ambos os firmwares, consulta/alteração remota, reinícios, perda de ligação e persistência.

Guias individuais: [Diogo — tarefas](Diogo-tarefas.md), [Diogo — protocolo](Diogo-protocol.md) e [Samuel — tarefas](Samuel-tarefas.md). A ordem das funções dos botões mantém-se provisória.
