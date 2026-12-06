# Testes individuais — ESP32-C6


| Projeto | Ligações | Resultado esperado |
|---|---|---|
| test_joystick | J1 GPIO0/1; J2 GPIO2/3; 3,3 V/GND | Gráficos dos eixos filtrados e calibrados; calibração interativa pelo teclado |
| test_push_button | GPIO10, 11, 22, 23, 5, cada botão para GND | Eventos de pressão; simulação de landing gear, flaps e menu |
| test_mpu6050 | SDA6/SCL7, 3,3 V/GND, pull-ups 4,7 kΩ | WHO_AM_I 0x68; barras de aceleração e velocidade angular, temperatura, roll e pitch estimados |
| test_lcd | SDA6/SCL7, 3,3 V/GND | Dez testes guiados no LCD; carregar em `n` para avançar |
| test_servo | GPIO20–23; SG90 com fonte 5 V externa e GND comum | PWM contínuo a 50 Hz; seleção do canal e ajuste manual do pulso |
| test_espnow_tx | 1 ESP32-C6 | Envia número de sequência por segundo |
| test_espnow_rx | Outro ESP32-C6 | Recebe o número de sequência e RSSI |
| test_nvs | Apenas ESP32-C6 | Escreve e relê contador; aumenta após reset |
| test_sd_card | SPI: MOSI18, MISO19, SCLK20, CS21 (provisório) | Monta FAT, acrescenta e relê sea_test.txt, desmonta; nunca formata |

### Teclas do teste dos servos

| Tecla | Ação |
|---|---|
| `1`–`4` | Selecionar servo |
| `-` / `+` (ou `=`) | Diminuir / aumentar 25 us |
| `[` / `]` | Diminuir / aumentar 100 us |
| `r` | Repor pulso inicial do servo selecionado (1500 us) |

Cada servo mantém o último pulso definido. O PWM é gerado continuamente pelo LEDC, mesmo sem input no terminal. Os limites de exploração de 500–2500 us são configuráveis por canal e **não representam limites mecânicos validados**. Ensaiar sem carga, começar nos 1500 us e aproximar os extremos em passos pequenos; parar ao detetar esforço, vibração ou ausência de movimento adicional. Guardar os limites seguros de cada servo com margem.

### Teclas do teste dos joysticks

Usar `2`/`8` para selecionar o eixo, `1`/`3` para ajustar o mínimo, `4`/`6` para o centro, `7`/`9` para o máximo e `5` para repor a calibração do eixo. Os canais ADC1 e o número de amostras da média móvel são definidos na aplicação.


O projeto test_protocol testa a serialização isoladamente (ver [Diogo-protocol.md](Diogo-protocol.md)); ainda por implementar.

## Notas de execução

- ESP-NOW: gravar TX numa placa e RX noutra, no mesmo canal (1 nos testes). Os testes usam broadcast; o firmware final usa unicast. Confirmar a receção no monitor RX, não apenas o retorno do envio TX. Canal, power saving e potência máxima são argumentos de radio_init().
- LCD: backpack PCF8574/PCF8574A, endereços 0x20–0x27/0x38–0x3F; níveis I2C de 3,3 V.
- MPU6050: inclinação estimada pelo acelerómetro, principalmente válida em repouso.
- SD: cartão FAT já formatado e módulo SPI compatível com 3,3 V. NVS: namespace sea_test, sem apagar a flash.

Ver [compilar-e-gravar.md](compilar-e-gravar.md) para Windows e Linux.
