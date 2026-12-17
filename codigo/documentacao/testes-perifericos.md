# Testes individuais — ESP32-C6


| Projeto | Ligações | Resultado esperado |
|---|---|---|
| test_joystick | J1 X/Y GPIO1/0; J2 X/Y GPIO3/2; 3,3 V/GND | Gráficos dos eixos filtrados e calibrados; calibração interativa pelo teclado |
| test_push_button | GPIO19 Flaps, 20 Down, 21 OK, 22 Up, 23 Gear, cada botão para GND | Eventos de pressão; simulação de landing gear, flaps e menu |
| test_mpu6050 | SDA6/SCL7, 3,3 V/GND; pull-ups conforme montagem | WHO_AM_I 0x68; barras de aceleração e velocidade angular, temperatura, roll e pitch estimados |
| test_lcd | SDA6/SCL7, 3,3 V/GND | Dez testes guiados no LCD; carregar em `n` para avançar |
| test_servo | GPIO20–23; SG90 com fonte 5 V externa e GND comum | PWM contínuo a 50 Hz; seleção do canal e ajuste manual do pulso |
| test_espnow_tx | 1 ESP32-C6 | Envia número de sequência por segundo |
| test_espnow_rx | Outro ESP32-C6 | Recebe o número de sequência e RSSI |
| test_nvs | Apenas ESP32-C6 | Escreve e relê contador; aumenta após reset |
| test_sd_card | SPI: MOSI18, MISO19, SCLK20, CS21 | Monta FAT, acrescenta e relê sea_test.txt, desmonta; nunca formata. O SD não faz parte do pinout final (pinos em conflito com os botões) |

### Teclas do teste dos servos

| Tecla | Ação |
|---|---|
| `1`–`4` | Selecionar servo |
| `-` / `+` (ou `=`) | Diminuir / aumentar 25 us |
| `[` / `]` | Diminuir / aumentar 100 us |
| `r` | Repor pulso inicial do servo selecionado (1500 us) |

Cada servo mantém o último pulso definido. O PWM é gerado continuamente pelo LEDC, mesmo sem input no terminal. Os limites de 500–2500 us (centro 1500 us) foram confirmados no painel a 15/12 e são os valores por defeito do RX (`rx_settings_defaults`). Se a mecânica mudar, voltar a ensaiar sem carga, começar nos 1500 us e aproximar os extremos em passos pequenos; parar ao detetar esforço, vibração ou ausência de movimento adicional.

### Teclas do teste dos joysticks

Usar `2`/`8` para selecionar o eixo, `1`/`3` para ajustar o mínimo, `4`/`6` para o centro, `7`/`9` para o máximo e `5` para repor a calibração do eixo. Os canais ADC1 e o número de amostras da média móvel são definidos na aplicação.

## Testes dos módulos do firmware

Estes testes compilam os ficheiros reais de `firmware_tx` / `firmware_rx` (ou o componente `protocol`) e verificam-nos na placa. Todos usam printf, ESP_ERROR_CHECK e comparações diretas; só o test_protocol usa Unity.

| Projeto | Ligações | Resultado esperado | Estado |
|---|---|---|---|
| test_protocol | Apenas ESP32-C6 | 24 testes Unity de encode/decode do protocolo (ver [Diogo-protocol.md](Diogo-protocol.md)) | 24/24 PASS na placa (07/12) |
| test_task_buttons | Botões do TX (GPIO19–23, ver [pinout.md](pinout.md)) para GND | 10 s para carregar nos botões (a fila enche e os excessos contam como drops), depois esvazia por ordem FIFO | PASS na placa (07/12) |
| test_tx_config | Apenas ESP32-C6 | Defaults válidos, guardar/reler na NVS (namespace sea_tx_test), configuração inválida rejeitada; após reset confirma a persistência | — |
| test_task_joystick | Joysticks como no test_joystick | Valores bruto / filtrado / normalizado de cada eixo a cada 500 ms; centro 0, J2 Y invertido | — |
| test_task_imu | MPU-6050 em SDA6/SCL7 | Ângulos de roll/pitch e valor normalizado; neutro com roll +10°, curso total a ±45° | — |
| test_rx_config | Apenas ESP32-C6 | Defaults válidos, guardar/reler na NVS (namespace sea_rx_test, não mexe no sea_rx real), inválidos rejeitados; após reset confirma a persistência | PASS na placa (15/12) |
| test_task_actuation | Servos em GPIO20–23 opcionais (podem estar sem alimentação) | Curvas, mixing, PWM, failsafe de 200 ms e CONFIG GET/SET/ACK; 29 verificações PASS/FAIL (incluindo Flaps OFF/ON e saturação) | 25/25 PASS na placa (15/12, versão anterior); versão atual compilada, por validar na placa |
| test_task_diagnostics | Apenas ESP32-C6 | Relatório "[RX] link=..." por segundo com contadores conhecidos; confirma fila intacta e stack suficiente | PASS na placa (15/12) |
| test_rx_fake_tx | 2 placas: A com este teste (TX falso), B com o firmware_rx | Ciclo de ~13 s: CONTROL a 50 Hz, GET, SET (servo 4 invertido, ACK 0), SET original, SET inválido (ACK 1), pausa de 1 s com FAILSAFE | PASS na placa, 6 ciclos (15/12) |

O sistema completo (firmware_tx na placa A + firmware_rx na placa B) foi testado a 15/12 e funcionou. Na integração foram também confirmados pela equipa a reconexão, o failsafe, a persistência, o IMU e as curvas de resposta.

### Revisão final (16–17/12)

| Verificação | Estado |
|---|---|
| Compilação do TX e RX após atualização dos presets e Flaps | PASS |
| Interface TX: cinco presets, menus, nomes das saídas e layout do LCD | PASS em simulação de host |
| RX: Flaps sem offset em OFF, +30% em ON, saturação e Gear inalterado | PASS em teste de host |
| Versões finais gravadas nas duas placas e ensaio dos cinco presets | Pendente de validação física |

Os testes de host usam funções reais do firmware com dependências simuladas; não substituem o ensaio físico. A demonstração final usa os quatro servos diretamente, sem maquete.

## Notas de execução

- ESP-NOW: gravar TX numa placa e RX noutra, no mesmo canal (1 nos testes). Os testes test_espnow_* usam broadcast; o firmware final usa unicast. Confirmar a receção no monitor RX, não apenas o retorno do envio TX. Canal, power saving e potência máxima são argumentos de radio_init().
- MACs: placa TX 20:6E:F1:18:C1:F4, placa RX 48:F6:EE:D3:E8:E4 (ver [pinout.md](pinout.md)).
- LCD: backpack PCF8574/PCF8574A, endereços 0x20–0x27/0x38–0x3F; níveis I2C de 3,3 V.
- MPU6050: inclinação estimada pelo acelerómetro, principalmente válida em repouso.
- Servos: fonte 5 V externa (limite de corrente ~2 A para 4 SG90) com GND comum à placa.
- SD: cartão FAT já formatado e módulo SPI compatível com 3,3 V. NVS: namespace sea_test, sem apagar a flash.
- NVS do RX: o firmware_rx guarda a configuração em sea_rx. Para voltar aos valores por defeito, apagar a flash (`idf.py -p COMx erase-flash`) e voltar a gravar.

Ver [compilar-e-gravar.md](compilar-e-gravar.md) para Windows e Linux.
