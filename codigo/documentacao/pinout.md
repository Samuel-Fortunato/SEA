# Pinout definitivo — SEA

06/12/2026 · Esquemas elétricos fornecidos pela equipa.

## TX — Comando remoto

| Periférico | Sinal | GPIO | Alimentação |
|---|---|---:|---|
| Joystick 1 | X / Y (ADC0/1) | 0 / 1 | 3,3 V |
| Joystick 2 | X / Y (ADC2/3) | 2 / 3 | 3,3 V |
| MPU-6050 e LCD 20×4 | SDA / SCL | 6 / 7 | 3,3 V (ambos) |
| 5 botões | Entrada ativa a zero | 19–23 | Pull-up interno; botão para GND |

I²C partilhado: SDA e SCL com pull-ups de 4,7 kΩ para 3,3 V; bus a 100 kHz.

**LCD:** alimentação a 3,3 V confirmada pela equipa (06/12/2026); o desenho anterior indicava 5 V. Não ligar pull-ups a 5 V ao bus.

Botões sob o LCD, da esquerda para a direita: Flaps/Back (GPIO19), Down (GPIO21), OK (GPIO23), Up (GPIO22), Gear/Home (GPIO20). As legendas ocupam cinco zonas de quatro caracteres na última linha. A atribuição lógica dos GPIO mantém-se no header de pinout.

## RX — Módulo de atuação

| Servo | PWM | GPIO |
|---|---|---:|
| 1 — Aileron esquerdo | 0 | 20 |
| 2 — Aileron direito | 1 | 21 |
| 3 — Profundor | 2 | 22 |
| 4 — Leme | 3 | 23 |

PWM a 50 Hz. Fonte externa de 5 V para os quatro SG90, GND comum com o ESP32. Não alimentar os servos pela DevKit. Limites mecânicos seguros por servo a validar.

SD não incluído no pinout definitivo. Os GPIO dos testes individuais podem diferir.


## ESP-NOW — endereços Wi-Fi Station

| Placa | MAC |
|---|---|
| TX (Samuel) | `20:6E:F1:18:C1:F4` |
| RX | `48:F6:EE:D3:E8:E4` (BASE MAC lido por esptool; confirmar na placa RX) |

Canal 1, unicast bidirecional. Usar o MAC Station de 48 bits, não o endereço IEEE 802.15.4 de 64 bits. O TX imprime o seu MAC no arranque; o RX deve registar o MAC TX como peer.
