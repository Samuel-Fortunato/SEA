# Contratos do firmware

## Controlo e configuração

- C23 (GNU23); enums de largura fixa. Canais int16_t simétricos, CONTROL_BITS=16; Flaps/Gear nos extremos.
- Ordem: Roll, Pitch, Yaw, AUX, Flaps, Gear. Joystick 1 X/Y → Roll/Pitch; joystick 2 X/Y → Yaw/AUX. IMU substitui apenas Roll/Pitch.
- TX guarda modo/calibração/dead zones na NVS; Flaps/Gear são estado volátil. UI detém cópia RX em RAM, obtida por consulta.
- RX guarda curvas por canal, mixing 4×6, inversão/centro/limites por servo. Sem sensibilidade independente.
- Curvas: linear x; expo (1-a)x+a x³; S (1-a)x+a(3x-x³)/2, a=intensidade/100. Aritmética inteira (usar int64_t para produtos cúbicos e mixing, rever overflow se mudar resolução).
- Ordem RX: curva → mixing (1000=1) → saturação → inversão → PWM assimétrico em torno do centro. Limites físicos seguros fixos no driver; limites configuráveis dentro deles.
- Flaps/Gear são transmitidos nos extremos. Antes das curvas e do mixing, o RX interpreta Flaps OFF como 0 e ON como +CONTROL_MAX; Gear mantém -CONTROL_MAX/+CONTROL_MAX. Testar antes de ligar a mecânica.

## Presets de mixing

Menu RX settings → Mixing presets. Os presets substituem apenas a matriz 4×6; preservam os centros, limites, inversões e curvas. Coeficientes em percentagem (100% = 1000 no firmware). Zero significa ausência de contribuição.

### One to one

| Servo | Roll | Pitch | Yaw | AUX | Flaps | Gear |
|---|---:|---:|---:|---:|---:|---:|
| S1 | 100 | 0 | 0 | 0 | 0 | 0 |
| S2 | 0 | 100 | 0 | 0 | 0 | 0 |
| S3 | 0 | 0 | 100 | 0 | 0 | 0 |
| S4 | 0 | 0 | 0 | 100 | 0 | 0 |

### Sum / cancel

| Servo | Roll | Pitch | Yaw | AUX | Flaps | Gear |
|---|---:|---:|---:|---:|---:|---:|
| S1 | 50 | 0 | 50 | 0 | 0 | 0 |
| S2 | 0 | 50 | 0 | 50 | 0 | 0 |
| S3 | 0 | 0 | 50 | 0 | 0 | 0 |
| S4 | 0 | 0 | 0 | 50 | 0 | 0 |

### Flaperons

| Servo | Roll | Pitch | Yaw | AUX | Flaps | Gear |
|---|---:|---:|---:|---:|---:|---:|
| S1 | 100 | 0 | 0 | 0 | 30 | 0 |
| S2 | -100 | 0 | 0 | 0 | 30 | 0 |
| S3 | 0 | 100 | 0 | 0 | 0 | 0 |
| S4 | 0 | 0 | 100 | 0 | 0 | 0 |

### Elevons

| Servo | Roll | Pitch | Yaw | AUX | Flaps | Gear |
|---|---:|---:|---:|---:|---:|---:|
| S1 | 50 | 50 | 0 | 0 | 0 | 0 |
| S2 | -50 | 50 | 0 | 0 | 0 | 0 |
| S3 | 0 | 0 | 0 | 100 | 0 | 0 |
| S4 | 0 | 0 | 100 | 0 | 0 | 0 |

### Flaps / Gear

| Servo | Roll | Pitch | Yaw | AUX | Flaps | Gear |
|---|---:|---:|---:|---:|---:|---:|
| S1 | 0 | 0 | 0 | 0 | 0 | 0 |
| S2 | 0 | 0 | 0 | 0 | 50 | 0 |
| S3 | 0 | 0 | 0 | 0 | 0 | 0 |
| S4 | 0 | 0 | 0 | 0 | 0 | 100 |

Os nomes fixos das saídas são S1 Left wing, S2 Right wing, S3 Elevator/AUX e S4 Rudder. Nos presets aeronáuticos, o leme mantém-se no S4. Flaps OFF = 0 e ON = +100% antes do mixing; Gear OFF/ON = −100%/+100%. Os resultados são saturados entre −100% e +100% antes da inversão e conversão para PWM.

## Protocolo v1

Unicast bidirecional, MACs e canal a configurar na inicialização; canal inicial 1, power saving desligado. Serialização explícita little-endian, sem padding.

| Pacote | ID | Bytes | Payload |
|---|---:|---:|---|
| CONTROL | 1 | 20 | 6 × i16 |
| CONFIG_GET | 2 | 8 | — |
| CONFIG_RESPONSE | 3 | 96 | rx_settings_t serializada |
| CONFIG_SET | 4 | 96 | rx_settings_t serializada |
| CONFIG_ACK | 5 | 9 | status u8 |

Cabeçalho (8 B): versão u8, tipo u8, sequência u16, sessão u32 (gerada no arranque TX). Respostas repetem sessão/sequência do pedido. Contadores CONTROL e CONFIG independentes; comparar sequência modularmente. CONFIG: um pedido em curso, até 3 tentativas totais, timeout 250 ms, CONTROL continua a 50 Hz. Repetir ACK sem regravar configuração idêntica. Timeout SET significa estado desconhecido; consultar novamente.

Payload RX: 4 servos (min, centro, max: u16 cada; inversão u8 0/1), 6 curvas (tipo u8, intensidade u8), 24 coeficientes i16 em ordem servo/canal. ACK: 0 OK, 1 inválido, 2 erro NVS. Validar comprimento, versão, tipo, valores e MAC do peer. Validar configuração antes de persistir; só ativar e confirmar após sucesso. Nunca transmitir structs C por memcpy.

Callback Wi-Fi não bloqueia, copia dados para queue; task faz decode. Serializar envios (um esp_now_send em voo por placa; callback de envio notifica task). Não confundir resultado de envio do Wi-Fi com ACK aplicacional.

## Tasks e recursos

| Task | Período | Prioridade | Stack inicial (B) |
|---|---|---:|---:|
| TX transmissão | 20 ms | 6 | 4096 |
| TX joysticks | 10 ms | 5 | 3072 |
| TX IMU | 10 ms | 5 | 4096 |
| TX botões | Evento | 4 | 2048 |
| TX interface | Evento / 100 ms | 3 | 4096 |
| TX diagnóstico | 300 ms | 1 | 4096 |
| RX diagnóstico | 1000 ms | 1 | 4096 |
| RX atuação | Evento / timeout | 5 | 4096 |

Tick FreeRTOS: 1 kHz. ADC/IMU [1] overwrite/peek; botões [16]; pedidos remotos [1], respostas [2], resultados [1]; RX [16]. Eventos não bloqueantes no callback; contabilizar drops. Mutex TX para snapshots da configuração e Flaps/Gear; não manter durante I/O/NVS. Diagnóstico usa secções críticas curtas e imprime fora delas.

RX: centrar no arranque e após 200 ms sem CONTROL válido/novo. Usar timestamp de chegada, não de processamento; não atualizar timeout por CONFIG. TX suspende CONTROL se amostras necessárias inválidas ou antigas (limite de 100 ms). Verificar jitter durante gravação NVS e tráfego.

Pinout em pinout.md; divisão histórica em divisao-tarefas.md. Os headers definem as interfaces comuns; os valores temporais, stacks e queues acima correspondem ao firmware implementado.

Inicialização: o driver radio_init() já inicializa NVS, Wi-Fi e ESP-NOW. O contexto e as queues são criados antes de registar callbacks. Os MAC reais estão definidos no pinout. Não apagar NVS automaticamente em caso de erro.
