# Diogo — Guia de trabalho

## Antes de começar

Atualizar a cópia do repositório (`git pull`). Ler [contratos do firmware](contratos-firmware.md), [pinout](pinout.md) e [compilar e gravar](compilar-e-gravar.md). Os caminhos abaixo são relativos à pasta `codigo/`.

Os headers comuns e as interfaces das tasks são o contrato com o Samuel. Não alterar tipos, assinaturas, ordem de campos, pinout ou propriedade dos recursos sem combinar primeiro. Reutilizar os drivers existentes em `components/`; não os reescrever sem necessidade. O Samuel trata da configuração C23/CMake e confirma os MAC das placas.

## Trabalho atribuído

| Ordem sugerida | Ficheiro(s) | O que implementar |
|---|---|---|
| 1 | `components/protocol/protocol.c`, `test_protocol/main/main.c` | Serialização e testes dos cinco tipos de pacote; seguir [Diogo-protocol.md](Diogo-protocol.md). |
| 2 | `firmware_tx/main/task_buttons.c` | Esperar por pressões confirmadas com o driver push_button e enviar o ID para button_queue. Não interpretar menu, Flaps ou Gear. |
| 3 | `firmware_rx/main/rx_settings.c` | Defaults, validação, carregamento e gravação da configuração RX na NVS. |
| 4 | `firmware_rx/main/task_actuation.c` | Processar CONTROL, GET e SET; aplicar curvas, mixing, saturação, inversão e conversão PWM; implementar failsafe e respostas. |
| 5 | `firmware_rx/main/main.c` | Inicializar drivers, NVS, contexto, queue, peer e callbacks; criar tasks segundo os contratos. |
| 6 | `firmware_rx/main/task_diagnostics.c` | Publicar snapshots/contadores a 1 Hz; não consumir a queue RX. |

A ordem é apenas uma sugestão; as tasks podem ser desenvolvidas com dados simulados.

## Abordagem aos testes

Manter os testes simples, seguindo os projetos de teste existentes: usar `printf`, `ESP_ERROR_CHECK` e comparações diretas, com resultados claros no monitor série. Unity é usado no `test_protocol`; não é obrigatório nos restantes testes. Evitar frameworks, macros e abstrações desnecessárias. Testar o código real do firmware sempre que possível, sem duplicar a implementação.

## Critérios de conclusão

- Protocolo: testes Unity aprovados, conforme o guia específico.
- Botões: cada pressão confirmada origina um evento com o ID correto, incluindo diagnóstico de queue cheia.
- RX: comandos válidos produzem PWM dentro dos limites seguros; GET devolve a configuração ativa; SET inválido não altera o estado; SET válido persiste e é confirmado; duplicados não causam escritas redundantes.
- Failsafe: centrar no arranque e após 200 ms sem CONTROL válido/novo. Testar com dados simulados e posteriormente com duas placas.
- NVS: recuperar a configuração após reinício, tratar erros sem apagar automaticamente a flash.
- Compilar e testar as alterações; fazer commits por funcionalidade. Integração ESP-NOW e ensaio mecânico final em conjunto.

**Para a IA que acompanha este trabalho:** ler os headers e os contratos antes de propor código. Implementar apenas as responsabilidades deste guia; os restantes ficheiros TX pertencem ao Samuel. Não substituir as decisões do projeto por outras arquiteturas sem aprovação.
