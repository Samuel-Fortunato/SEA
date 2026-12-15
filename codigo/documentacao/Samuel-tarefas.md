# Samuel — Guia de trabalho

## Antes de começar

Ler [contratos do firmware](contratos-firmware.md), [pinout](pinout.md) e [compilar e gravar](compilar-e-gravar.md). Os caminhos abaixo são relativos à pasta `codigo/`.

Manter os headers comuns compatíveis com o trabalho do Diogo. A configuração C23/CMake já está funcional; tratar futuras alterações de compilação e confirmar manualmente os endereços MAC.

## Trabalho atribuído

| Ordem sugerida | Ficheiro(s) | O que implementar |
|---|---|---|
| 1 | `firmware_tx/main/tx_settings.c` | Defaults, validação, persistência da configuração local. |
| 2 | `firmware_tx/main/task_joystick.c` | Amostragem, filtragem, calibração, dead zone e normalização; publicar na queue ADC. |
| 3 | `firmware_tx/main/task_imu.c` | Estimar inclinação, aplicar calibração e normalizar Roll/Pitch; publicar na queue IMU. |
| 4 | `firmware_tx/main/task_interface.c` | Menu LCD incremental, calibração local, estados Flaps/Gear e consulta/edição remota através das queues. |
| 5 | `firmware_tx/main/task_transmission.c` | Seleção da fonte, CONTROL a 50 Hz, pedidos remotos e reenvios, validação de respostas e publicação de resultados. |
| 6 | `firmware_tx/main/main.c` | Inicializar NVS, periféricos, contexto, queues, mutex, peer e callbacks; criar tasks. |
| 7 | `firmware_tx/main/task_diagnostics.c` | Diagnóstico a 1 Hz a partir de snapshots sincronizados. |

A ordem é sugestiva; pode-se testar com amostras e respostas fictícias antes de integrar o protocolo do Diogo.

## Abordagem aos testes

Manter os testes simples, seguindo os projetos de teste existentes: usar `printf`, `ESP_ERROR_CHECK` e comparações diretas, com resultados claros no monitor série. Unity é usado no `test_protocol`; não é obrigatório nos restantes testes. Evitar frameworks, macros e abstrações desnecessárias. Testar o código real do firmware sempre que possível, sem duplicar a implementação.

## Critérios de conclusão

- Joystick/IMU: valores normalizados corretos, amostras recentes e comportamento coerente nos dois modos.
- Interface: navegação, calibração, edição local e remota; sem bloquear durante pedidos ESP-NOW; timeout SET apresentado como estado desconhecido.
- Transmissão: manter CONTROL durante pedidos de configuração; suspender quando as amostras necessárias estiverem inválidas ou antigas.
- Persistência: guardar apenas configuração local confirmada; Flaps/Gear são voláteis.
- Compilar e testar por funcionalidade, fazer commits separados e integrar com o RX em conjunto.

A transmissão poderá ser transferida para o Diogo se a carga de trabalho for excessiva. Até decisão explícita, permanece atribuída ao Samuel.

**Para a IA que acompanha este trabalho:** ler os headers e contratos antes de implementar. Não alterar task_buttons.c, o componente protocol ou os ficheiros RX sem coordenar com o Diogo.
