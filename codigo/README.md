# SEA — Testes individuais (ESP32-C6 / ESP-IDF 5.5.2)

Cada pasta é um projeto independente, seguindo sample_project. Não é necessário ligar outros periféricos. As leituras são apresentadas no monitor série do computador (o LCD é testado separadamente).

| Projeto | Ligações | Resultado esperado |
|---|---|---|
| test_joystick | J1 GPIO0/1; J2 GPIO2/3; 3,3 V/GND | Quatro valores ADC variam ao mover eixos; testar cada eixo separadamente |
| test_buttons | GPIO19–23, cada botão para GND | Press/release por GPIO, com pull-up e debounce |
| test_mpu6050 | SDA6/SCL7, 3,3 V/GND, pull-ups 4,7k | WHO_AM_I 0x68, aceleração, giroscópio e temperatura |
| test_lcd | SDA6/SCL7, alimentação 5 V, GND; adaptação de níveis se necessária | 4 linhas visíveis; contador muda a cada segundo |
| test_servo | GPIO20–23; SG90 com fonte 5 V externa e GND comum | Cada servo move-se sequencialmente, 1100–1900 us, 50 Hz |
| test_espnow_tx | 1 ESP32-C6 | Número de sequência por segundo |
| test_espnow_rx | Outro ESP32-C6 | Recebe o número de sequência e RSSI |
| test_nvs | Apenas ESP32-C6 | Escreve e relê contador; aumenta após reset |
| test_sd_card | SPI: MOSI18, MISO19, SCLK20, CS21 (provisório) | Monta FAT, escreve e relê sea_test.txt, desmonta; nunca formata |

## Executar
A partir de codigo, entrar na pasta de um teste e usar:
```sh
idf.py set-target esp32c6
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```
Ambiente Nix: se não estiver no devShell, a partir de codigo: `nix develop ../../projects` (flake original). O porto série pode variar; Ctrl+] sai do monitor. ESP-NOW: gravar TX numa placa e RX noutra, ambas no canal 1. O teste usa broadcast e não requer MAC manual. A confirmação de receção é a mensagem no monitor RX, não o enqueue TX.

Notas: usar resistências I2C externas e níveis compatíveis com 3,3 V; o LCD assume backpack PCF8574 com mapeamento comum e procura endereços 0x20–0x27/0x38–0x3F. SD não consta do esquema; confirmar modelo, tensão lógica e pinagem antes de ligar. Usar cartão FAT já formatado e módulo SPI compatível com 3,3 V. Servos: ensaiar sem carga, não alimentar pelo pino 5 V da DevKit. ADC: valores raw, extremos podem saturar. NVS usa namespace sea_test e não apaga a flash. Os testes não constituem o firmware final.
