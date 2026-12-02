# SEA — Testes individuais (ESP32-C6 / ESP-IDF 5.5.2)

Cada pasta `test_*` é um projeto ESP-IDF independente. Os drivers reutilizáveis estão em `components/`. Os testes são executados separadamente e não constituem o firmware final.

## Testes dos periféricos

| Projeto | Ligações | Resultado esperado |
|---|---|---|
| test_joystick | J1 GPIO0/1; J2 GPIO2/3; 3,3 V/GND | Gráficos dos eixos filtrados e calibrados; calibração interativa pelo teclado |
| test_buttons | GPIO19–23, cada botão para GND | Eventos press/release com pull-up e debounce (driver antigo) |
| test_push_button | GPIO10, 11, 22, 23, 5, cada botão para GND | Eventos de pressão; simulação de landing gear, flaps e menu (driver experimental, a rever) |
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

## Pinout previsto para o firmware final

### TX — Comando remoto

| Periférico | Sinal | GPIO | Alimentação |
|---|---|---|---|
| Joystick 1 | X / Y | 0 / 1 | 3,3 V |
| Joystick 2 | X / Y | 2 / 3 | 3,3 V |
| LCD SBC-LCD20x4 + MPU6050 | SDA / SCL | 6 / 7 | 3,3 V (ambos) |
| Botões 1–5 | Entrada digital | 19–23 | Pull-up interno; botão para GND |

LCD e MPU6050 partilham o bus I2C, com pull-ups externos de 4,7 kΩ de SDA e SCL para 3,3 V. O LCD foi testado a 3,3 V. A aplicação passa o mesmo handle I2C aos dois drivers; o primeiro cria o bus, o segundo reutiliza-o. A aplicação é responsável por libertar o bus após remover ambos os dispositivos.

Os GPIO do teste experimental `test_push_button` diferem do esquema final. A atribuição definitiva das funções dos cinco botões será feita quando o driver for revisto.

### RX — Módulo de atuação

| Periférico | Sinal | GPIO | Alimentação |
|---|---|---|---|
| Servo 1 | PWM0 | 20 | 5 V externa |
| Servo 2 | PWM1 | 21 | 5 V externa |
| Servo 3 | PWM2 | 22 | 5 V externa |
| Servo 4 | PWM3 | 23 | 5 V externa |

Ligar o GND da fonte dos servos ao GND do ESP32. Não alimentar os servos pela DevKit. TX e RX são placas distintas, pelo que a repetição de GPIO entre os dois módulos não é um conflito. O SD ainda não tem pinout definitivo no esquema.

## Executar

No NixOS, entrar na pasta `SEA` (onde estão `flake.nix` e `.envrc`) para ativar o ambiente através do direnv, ou executar `nix develop` nessa pasta. A partir de `codigo/`, o flake está em `../..`.

Entrar na pasta do teste e executar:

```sh
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

O target ESP32-C6 está definido nos `sdkconfig.defaults`. O porto série pode variar (por exemplo, /dev/ttyUSB0); Ctrl+] sai do monitor. O GCC compila o firmware e gera `build/compile_commands.json`, também usado pelo clangd. Para gerar apenas a compilation database, executar `idf.py reconfigure`. No clangd, usar `--query-driver` com o caminho do compilador `riscv32-esp-elf-gcc` (e `riscv32-esp-elf-g++` para C++); o ficheiro `.clangd` na raiz ignora as opções específicas do GCC apenas durante a análise.

ESP-NOW: gravar TX numa placa e RX noutra. Ambas devem usar o mesmo canal (1 por default nos testes). O canal, power saving e potência máxima de transmissão são argumentos de `radio_init()`. O teste usa broadcast e não requer MAC manual. A confirmação de receção é a mensagem no monitor RX, não o enqueue TX.

Notas: o LCD assume backpack PCF8574/PCF8574A com mapeamento comum e procura os endereços 0x20–0x27/0x38–0x3F. Usar níveis I2C compatíveis com 3,3 V. O gráfico de inclinação do MPU6050 é estimado apenas pelo acelerómetro, principalmente válido em repouso. Usar cartão SD FAT já formatado e módulo SPI compatível com 3,3 V. NVS usa namespace sea_test e não apaga a flash.
