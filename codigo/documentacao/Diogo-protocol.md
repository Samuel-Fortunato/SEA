# Diogo — Implementação e testes do protocolo

## Objetivo

Ler primeiro [Diogo-tarefas.md](Diogo-tarefas.md), [contratos-firmware.md](contratos-firmware.md) e [compilar-e-gravar.md](compilar-e-gravar.md). Os caminhos de código deste guia são relativos a codigo/.

Implementar `components/protocol/protocol.c`, respeitando `protocol.h` e `control_types.h`. O componente só converte estruturas C em bytes e vice-versa. Não gere ESP-NOW, queues, NVS, callbacks ou tasks.

Samuel trata da configuração C23/CMake. Não alterar os contratos públicos sem combinar com o Samuel.

## 1. Implementação

1. Criar funções auxiliares privadas (static) para ler/escrever u8, u16, u32 e i16 em little-endian. Para i16 negativo, codificar o padrão de 16 bits via conversão para uint16_t; ao ler, recuperar o valor com sinal.
2. Implementar `protocol_encode(packet, buffer, capacity, written)`: verificar argumentos, versão, tipo, valores e espaço disponível; escrever cabeçalho, seguido do payload; indicar tamanho em *written e devolver ESP_OK. Não escrever para além da capacidade.
3. Implementar `protocol_decode(buffer, length, packet)`: verificar argumentos e comprimento antes de ler; ler cabeçalho, validar versão/tipo e comprimento exato; descodificar o payload e validar valores. Devolver ESP_OK apenas quando válido.
4. Usar esp_err_t: ESP_ERR_INVALID_ARG para argumentos/valores inválidos, ESP_ERR_INVALID_SIZE para comprimento/capacidade incorretos, ESP_ERR_NOT_SUPPORTED para versão/tipo desconhecido. O chamador só usa o output em caso de ESP_OK.
5. Não usar memcpy de structs, casts de ponteiros para tipos inteiros ou sizeof(struct) como tamanho de pacote. Não alterar a ordem dos campos.

## 2. Formato binário v1

| Offset | Campo | Tipo |
|---:|---|---|
| 0 | version (1) | u8 |
| 1 | type | u8 |
| 2 | sequence | u16 LE |
| 4 | session_id | u32 LE |

| Tipo | ID | Comprimento total | Payload a partir do offset 8 |
|---|---:|---:|---|
| CONTROL | 1 | 20 | Roll, Pitch, Yaw, AUX, Flaps, Gear: 6 × i16 LE |
| CONFIG_GET | 2 | 8 | Sem payload |
| CONFIG_RESPONSE | 3 | 96 | Configuração RX |
| CONFIG_SET | 4 | 96 | Configuração RX |
| CONFIG_ACK | 5 | 9 | status u8 (0 OK, 1 inválido, 2 erro NVS) |

Configuração RX, tanto SET como RESPONSE:

| Offset | Campo |
|---:|---|
| 8–35 | 4 servos × 7 B: min_us u16, center_us u16, max_us u16, inverted u8 (0/1) |
| 36–47 | 6 curvas × 2 B: type u8 (0 linear, 1 expo, 2 S), intensity u8 (0–100) |
| 48–95 | 24 coeficientes mixing i16 LE, primeiro todos os canais do servo 1, depois servo 2, 3, 4 |

Validar canais em CONTROL_MIN..CONTROL_MAX; Flaps/Gear só nos extremos. Validar enum e booleanos antes de converter, intensidade 0–100. A validação física/semântica da configuração (min < centro < max, limites seguros, etc.) pertence a rx_settings_valid(), não à serialização. Se um SET puder ser associado a um pedido válido mas contiver campos inválidos, a atuação deve responder CONFIG_ERR_INVALID (quando conseguir validar o cabeçalho); não aplicar a configuração.

## 3. Testes unitários — projeto test_protocol

Escrever os testes em `test_protocol/main/main.c`, usando Unity (TEST_ASSERT_*, RUN_TEST). Cada teste chama diretamente encode/decode; não precisa de Wi-Fi, servos ou segundo ESP32. A utilização de Unity é específica deste teste; não é um requisito para os restantes projetos de teste.

| Teste | O que verificar |
|---|---|
| Cabeçalho e CONTROL | Comparar todos os bytes com vetor conhecido abaixo; descodificar vetor e verificar cada campo |
| CONFIG_GET | Exatamente 8 bytes, sem payload |
| CONFIG_SET e RESPONSE | Comparar com vetor esperado independente; verificar 4 servos, 6 curvas e 24 coeficientes, incluindo negativos |
| CONFIG_ACK | Exatamente 9 bytes; testar os três estados |
| Round-trip | Para os cinco tipos: encode → decode; comparar campos (não memcmp de structs com padding) |
| Limites | CONTROL_MIN, 0, CONTROL_MAX; sequence 0/65535; session_id 0/UINT32_MAX; curva 0/100; mixing INT16_MIN/MAX no formato |
| Pacotes inválidos | Versão/tipo desconhecido, tamanho curto e excessivo, enum/booleano inválido, intensidade 101, CONTROL fora do intervalo, Flaps/Gear intermédios |
| Argumentos e buffers | NULL, capacidade insuficiente, sentinela depois do buffer não alterada |

Exemplo CONTROL (versão 1, sequência 0x1234, sessão 0x12345678, canais [32767, -32767, 0, -100, -32767, 32767]):

```text
01 01 34 12 78 56 34 12 FF 7F 01 80 00 00 9C FF 01 80 FF 7F
```

Usar valores de configuração diferentes em cada servo/canal para detetar trocas de ordem. Não gerar o vetor esperado chamando o próprio encode: um erro simétrico poderia passar no round-trip.

## 4. Executar e entregar

A partir de codigo/test_protocol, num terminal com o ESP-IDF 5.5.2 ativo:

```sh
idf.py build
```

Para gravar e executar os testes, seguir [compilar-e-gravar.md](compilar-e-gravar.md), que contém os comandos para Windows e Linux.

Usar a porta da placa. Esperado: Unity reporta todos os testes aprovados, zero falhas. Uma placa basta; os testes não usam hardware externo. A lógica também pode ser testada no PC com um compilador C23 e um harness adequado, mas não é necessário preparar esse ambiente.

Entrega: protocol.c implementado, testes em test_protocol/main/main.c, compilação e execução confirmadas. Commit separado. Não considerar a tarefa concluída apenas porque compila. O teste ESP-NOW entre placas será feito em conjunto mais tarde.
