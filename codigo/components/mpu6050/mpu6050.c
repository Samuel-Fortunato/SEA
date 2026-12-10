#include <stdint.h>
#include <stdio.h>
#include "mpu6050.h"
#include "esp_check.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Handle do dispositivo I2C (o bus pertence à aplicação)
static i2c_master_dev_handle_t dev;
/**
 * @brief Escreve um valor num registo do MPU6050
 *
 * @param reg Endereço do registo
 * @param value Valor a escrever
 * @return ESP_OK se tudo bem, senão erro.
 */
static esp_err_t register_write(uint8_t reg, uint8_t value)
{
    // Primeiro byte indica o registo, segundo byte é o valor a escrever
    uint8_t bytes[] = {reg, value};
    return i2c_master_transmit(dev, bytes, 2, 100);
}
/**
 * @brief Converte 2 bytes em big endian num inteiro de 16 bits com sinal
 *
 * @param p Pointer para o primeiro byte (MSB)
 * @return Valor raw de 16 bits
 */
static int16_t big_endian16(const uint8_t *p)
{
    // Desloca o MSB 8 bits para a esquerda e junta o LSB com um OR
    return (int16_t)(((uint16_t)p[0] << 8) | p[1]);
}
esp_err_t mpu6050_init(i2c_master_bus_handle_t *shared_bus,
                       const i2c_master_bus_config_t *bus_config)
{
    ESP_RETURN_ON_FALSE(!dev, ESP_ERR_INVALID_STATE, "MPU6050",
                        "MPU6050 already initialized; call mpu6050_deinit first");
    ESP_RETURN_ON_FALSE(shared_bus && (*shared_bus || bus_config), ESP_ERR_INVALID_ARG, "MPU6050",
                        "NULL I2C handle pointer or missing bus configuration");

    // Cria o bus apenas se a aplicação ainda não tiver um handle.
    if (!*shared_bus) {
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(bus_config, shared_bus), "MPU6050",
                            "Failed to create I2C bus (SDA=%d, SCL=%d)",
                            bus_config->sda_io_num, bus_config->scl_io_num);
    }
    i2c_master_bus_handle_t bus = *shared_bus;
    esp_err_t ret;

    // O endereço I2C depende do estado do pino AD0 (0x68 ou 0x69)
	 // Deteta automaticamente o sensor nos dois endereços
    uint8_t addr = 0x68;
    ret = i2c_master_probe(bus, addr, 100);
    if (ret == ESP_ERR_NOT_FOUND) {
        addr = 0x69;
        ret = i2c_master_probe(bus, addr, 100);
    }
    ESP_RETURN_ON_ERROR(ret, "MPU6050", "Failed to find MPU6050 at 0x68 or 0x69");

    // Adiciona o sensor ao bus, comunicação a 100 kHz
    i2c_device_config_t d = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr,
        .scl_speed_hz = 100000
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &d, &dev), "MPU6050", "Failed to add I2C device at 0x%02x", (unsigned)addr);

    // WHO_AM_I (0x75) permite confirmar que estamos a comunicar com um MPU6050
    uint8_t reg = 0x75, id = 0;
    ESP_GOTO_ON_ERROR(i2c_master_transmit_receive(dev, &reg, 1, &id, 1, 100), fail, "MPU6050", "Failed to read WHO_AM_I at I2C address 0x%02x", (unsigned)addr);
    printf("I2C address=0x%02x WHO_AM_I=0x%02x\n", addr, id);
    ESP_GOTO_ON_FALSE(id == 0x68, ESP_ERR_INVALID_RESPONSE, fail, "MPU6050",
                        "Unexpected WHO_AM_I: 0x%02x (expected 0x68)", (unsigned)id);

    // Retira o sensor do sleep e seleciona o PLL do giroscópio X como clock
    ESP_GOTO_ON_ERROR(register_write(0x6B, 0x01), fail, "MPU6050", "Failed to wake sensor (PWR_MGMT_1, 0x6B)");
    vTaskDelay(pdMS_TO_TICKS(100));

    // Configura os ranges: giroscópio +/-250 deg/s e acelerómetro +/-2 g
    ESP_GOTO_ON_ERROR(register_write(0x1B, 0), fail, "MPU6050", "Failed to configure gyroscope range (+/-250 deg/s)");
    ESP_GOTO_ON_ERROR(register_write(0x1C, 0), fail, "MPU6050", "Failed to configure accelerometer range (+/-2 g)");
    return ESP_OK;

fail:
    // Preserva o erro original, sem libertar o bus partilhado
    if (mpu6050_deinit() != ESP_OK)
        ESP_LOGE("MPU6050", "Failed to clean up I2C device");
    return ret;
}

esp_err_t mpu6050_deinit(void)
{
    if (dev) {
        ESP_RETURN_ON_ERROR(i2c_master_bus_rm_device(dev), "MPU6050",
                            "Failed to remove I2C device");
        dev = NULL;
    }
    return ESP_OK;
}

esp_err_t mpu6050_read(mpu6050_sample_t *s)
{
    ESP_RETURN_ON_FALSE(dev, ESP_ERR_INVALID_STATE, "MPU6050", "MPU6050 not initialized");
    ESP_RETURN_ON_FALSE(s, ESP_ERR_INVALID_ARG, "MPU6050", "NULL sample pointer");

    // Lê 14 bytes consecutivos a partir de ACCEL_XOUT_H (0x3B)
    uint8_t reg = 0x3B, buffer[14];
    // A aplicação contabiliza os erros de leitura; evitar logs a cada amostra.
    esp_err_t err = i2c_master_transmit_receive(dev, &reg, 1, buffer, sizeof(buffer), 100);
    if (err != ESP_OK)
        return err;

    // Ordem dos registos: AX, AY, AZ, TEMP, GX, GY, GZ (2 bytes cada)
    // Converte os valores raw usando a sensibilidade dos ranges configurados
    *s = (mpu6050_sample_t){
        // Acelerómetro: 16384 LSB/g
        big_endian16(&buffer[0])/16384.0f, big_endian16(&buffer[2])/16384.0f, big_endian16(&buffer[4])/16384.0f,
        // Giroscópio: 131 LSB/(deg/s)
        big_endian16(&buffer[8])/131.0f, big_endian16(&buffer[10])/131.0f, big_endian16(&buffer[12])/131.0f,
        // Temperatura: conversão indicada no datasheet
        big_endian16(&buffer[6])/340.0f+36.53f
    };
    return ESP_OK;
}
