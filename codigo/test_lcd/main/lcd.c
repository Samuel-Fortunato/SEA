#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include "lcd.h"
#include "esp_check.h"
#include "driver/i2c_master.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Common PCF8574 backpack: P0=RS, P1=RW, P2=E, P3=BL, P4..7=D4..7.
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t dev;
#define TRY(expr) ESP_RETURN_ON_ERROR((expr), "LCD", #expr)

static esp_err_t nibble(uint8_t n, bool rs)
{
    uint8_t v = (n & 0xF0) | 0x08 | (rs ? 1 : 0);
    uint8_t bytes[] = {v, v | 4, v};
    esp_err_t e = i2c_master_transmit(dev, bytes, sizeof(bytes), 100);
    esp_rom_delay_us(50);
    return e;
}
static esp_err_t send(uint8_t v, bool rs)
{
    TRY(nibble(v, rs));
    return nibble(v << 4, rs);
}
esp_err_t lcd_init(void)
{
    i2c_master_bus_config_t b = {
        .i2c_port = I2C_NUM_0, .sda_io_num = 6, .scl_io_num = 7,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7
    };
    TRY(i2c_new_master_bus(&b, &bus));
    uint8_t addr = 0;
    for (int a = 0x20; a <= 0x3F; a++) {
        if (a > 0x27 && a < 0x38) continue;
        if (i2c_master_probe(bus, a, 50) == ESP_OK) {
            addr = a; break;
        }
    }
    if (!addr) return ESP_ERR_NOT_FOUND;
    printf("LCD backpack address: 0x%02x\n", addr);
    i2c_device_config_t d = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr,
        .scl_speed_hz = 100000
    };
    TRY(i2c_master_bus_add_device(bus, &d, &dev));
    vTaskDelay(pdMS_TO_TICKS(100));
    TRY(nibble(0x30, false)); esp_rom_delay_us(5000);
    TRY(nibble(0x30, false)); esp_rom_delay_us(5000);
    TRY(nibble(0x30, false)); esp_rom_delay_us(200);
    TRY(nibble(0x20, false));
    TRY(send(0x28, false)); // 4-bit, two internal lines
    TRY(send(0x08, false));
    TRY(send(0x01, false)); esp_rom_delay_us(2000);
    TRY(send(0x06, false));
    return send(0x0C, false);
}
esp_err_t lcd_line(unsigned row, const char *text)
{
    const uint8_t offsets[] = {0, 0x40, 0x14, 0x54};
    if (row > 3 || !text) return ESP_ERR_INVALID_ARG;
    TRY(send(0x80 | offsets[row], false));
    for (int i = 0; i < 20; i++) {
        char c = *text ? *text++ : ' ';
        TRY(send(c, true));
    }
    return ESP_OK;
}
