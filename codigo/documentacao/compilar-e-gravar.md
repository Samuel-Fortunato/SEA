# Compilar e gravar — ESP-IDF 5.5.2

Cada pasta test_* ou firmware_* é um projeto independente. Os drivers estão em components/.


No NixOS, entrar na pasta `SEA` (onde estão `flake.nix` e `.envrc`) para ativar o ambiente através do direnv, ou executar `nix develop` nessa pasta. A partir de `codigo/`, o flake está em `../..`.

Entrar na pasta do teste e executar:

```sh
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

O target ESP32-C6 está definido nos `sdkconfig.defaults`. O porto série pode variar (por exemplo, /dev/ttyUSB0); Ctrl+] sai do monitor. O GCC compila o firmware e gera `build/compile_commands.json`, também usado pelo clangd. Para gerar apenas a compilation database, executar `idf.py reconfigure`. No clangd, usar `--query-driver` com o caminho do compilador `riscv32-esp-elf-gcc` (e `riscv32-esp-elf-g++` para C++); o ficheiro `.clangd` na raiz ignora as opções específicas do GCC apenas durante a análise.

ESP-NOW: gravar TX numa placa e RX noutra. Ambas devem usar o mesmo canal (1 por default nos testes). O canal, power saving e potência máxima de transmissão são argumentos de `radio_init()`. O teste usa broadcast e não requer MAC manual. A confirmação de receção é a mensagem no monitor RX, não o enqueue TX. Este broadcast aplica-se apenas aos testes; o firmware final usa unicast.

Notas: o LCD assume backpack PCF8574/PCF8574A com mapeamento comum e procura os endereços 0x20–0x27/0x38–0x3F. Usar níveis I2C compatíveis com 3,3 V. O gráfico de inclinação do MPU6050 é estimado apenas pelo acelerómetro, principalmente válido em repouso. Usar cartão SD FAT já formatado e módulo SPI compatível com 3,3 V. NVS usa namespace sea_test e não apaga a flash.
