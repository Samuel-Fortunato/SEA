#include <stdint.h>
#include <stdio.h>
#include "mpu6050.h"
#include "esp_check.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t dev;
static esp_err_t reg_write(uint8_t reg, uint8_t value)
{
    uint8_t bytes[] = {reg, value};
    return i2c_master_transmit(dev, bytes, 2, 100);
}
static int16_t be16(const uint8_t *p)
{
    return (int16_t)(((uint16_t)p[0] << 8) | p[1]);
}
esp_err_t mpu6050_init(void)
{
    i2c_master_bus_config_t b = {
        .i2c_port = I2C_NUM_0, .sda_io_num = 6, .scl_io_num = 7,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&b, &bus), "MPU6050", "Failed to create I2C bus (SDA=%d, SCL=%d)", b.sda_io_num, b.scl_io_num);
    uint8_t addr = 0x68;
    if (i2c_master_probe(bus, addr, 100) != ESP_OK) addr = 0x69;
    i2c_device_config_t d = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr,
        .scl_speed_hz = 100000
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &d, &dev), "MPU6050", "Failed to add I2C device at 0x%02x", (unsigned)addr);
    uint8_t reg = 0x75, id = 0;
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(dev, &reg, 1, &id, 1, 100), "MPU6050", "Failed to read WHO_AM_I at I2C address 0x%02x", (unsigned)addr);
    printf("I2C address=0x%02x WHO_AM_I=0x%02x\n", addr, id);
    ESP_RETURN_ON_FALSE(id == 0x68, ESP_ERR_INVALID_RESPONSE, "MPU6050",
                        "Unexpected WHO_AM_I: 0x%02x (expected 0x68)", (unsigned)id);
    ESP_RETURN_ON_ERROR(reg_write(0x6B, 0x01), "MPU6050", "Failed to wake sensor (PWR_MGMT_1, 0x6B)");
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_RETURN_ON_ERROR(reg_write(0x1B, 0), "MPU6050", "Failed to configure gyroscope range (+/-250 deg/s)");
    ESP_RETURN_ON_ERROR(reg_write(0x1C, 0), "MPU6050", "Failed to configure accelerometer range (+/-2 g)");
    return ESP_OK;
}
esp_err_t mpu6050_read(mpu6050_sample_t *s)
{
    uint8_t reg = 0x3B, b[14];
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(dev, &reg, 1, b, sizeof(b), 100),
                        "MPU6050", "Failed to read accelerometer, temperature and gyroscope registers");
    *s = (mpu6050_sample_t){
        be16(b)/16384.0f, be16(b+2)/16384.0f, be16(b+4)/16384.0f,
        be16(b+8)/131.0f, be16(b+10)/131.0f, be16(b+12)/131.0f,
        be16(b+6)/340.0f+36.53f
    };
    return ESP_OK;
}
