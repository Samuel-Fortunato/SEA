# Compilar e gravar — ESP-IDF 5.5.2

## Preparação (Windows e Linux)

Instalar o ESP-IDF **v5.5.2**, incluindo a toolchain para ESP32-C6, seguindo o [guia oficial da Espressif](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32c6/get-started/index.html).

- Windows: abrir o terminal ESP-IDF disponibilizado pelo instalador, ou o terminal da extensão ESP-IDF para VS Code.
- Linux: ativar o ambiente ESP-IDF da instalação local (por exemplo, executar `source /caminho/para/esp-idf/export.sh` numa shell compatível).
- Confirmar com `idf.py --version`. Usar a toolchain instalada pelo ESP-IDF, não o GCC do sistema.

Não é necessário um editor específico. Todos os projetos e componentes próprios estão neste repositório.

## Compilação e gravação

Cada pasta `codigo/test_*` ou `codigo/firmware_*` é um projeto ESP-IDF independente. Entrar na pasta pretendida, por exemplo, a partir da raiz do repositório:

```sh
cd codigo/test_protocol
idf.py build
```

O target ESP32-C6 e a flash de 8 MB estão definidos nos projetos através de `sdkconfig.defaults`. Não copiar o sdkconfig gerado por outro computador. Os componentes que usam enums C23 já têm GNU23 configurado em CMake; não é necessário alterar a configuração para compilar.

Ligar a placa por USB e identificar a porta série (Gestor de Dispositivos no Windows; dispositivos /dev/ttyACM* ou /dev/ttyUSB* no Linux).

**Windows (exemplo):**
```powershell
idf.py -p COM3 flash monitor
```

**Linux (exemplo):**
```sh
idf.py -p /dev/ttyACM0 flash monitor
```

Substituir pela porta real; no Linux, garantir permissões de acesso à porta. Ctrl+] sai do monitor. Se for necessário gerar a base de dados de compilação para o editor, executar `idf.py reconfigure` (ficheiro `build/compile_commands.json`).

Para os testes de periféricos, consultar [testes-perifericos.md](testes-perifericos.md). Para o firmware final, consultar [pinout.md](pinout.md) e [contratos-firmware.md](contratos-firmware.md).
