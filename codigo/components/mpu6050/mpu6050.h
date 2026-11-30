#pragma once
#include "esp_err.h"
#include "driver/i2c_master.h"

/**
 * @brief Estrutura que representa uma leitura do MPU6050
 *
 * Aceleração em g, velocidade angular em deg/s e temperatura em graus Celsius.
 * Os eixos são os eixos físicos do sensor, sem transformação nem calibração.
 */
typedef struct {
	float ax,
	ay,
	az,
	gx,
	gy,
	gz,
	temp;
} mpu6050_sample_t;

/**
 * @brief Inicializa ou reutiliza o bus I2C, identifica o MPU6050 e configura os ranges
 *
 * @param[in,out] shared_bus Pointer para o handle I2C da aplicação (NULL inicial ou handle válido).
 * @param bus_config Config do bus (port, SDA, SCL, pull-ups, etc.). Pode ser NULL se o bus já existir.
 * @return ESP_OK se tudo bem, senão erro.
 * @note Se *shared_bus for NULL, cria o bus e guarda o handle na variável da aplicação.
 * O bus pertence à aplicação, mesmo que a inicialização do MPU falhe depois de o criar.
 * Libertar os dispositivos antes de chamar i2c_del_master_bus() e colocar o handle a NULL.
 * Inicializar e libertar os drivers sequencialmente.
 */
esp_err_t mpu6050_init(i2c_master_bus_handle_t *shared_bus,
                       const i2c_master_bus_config_t *bus_config);
/**
 * @brief Liberta o dispositivo I2C do MPU6050, sem libertar o bus partilhado
 *
 * @return ESP_OK se tudo bem, senão erro.
 */
esp_err_t mpu6050_deinit(void);
/**
 * @brief Lê os registos do MPU6050 e converte os valores raw para unidades físicas
 *
 * @param[out] sample Struct onde são colocadas as leituras dos 6 eixos e temperatura
 * @return ESP_OK se tudo bem, senão erro.
 */
esp_err_t mpu6050_read(mpu6050_sample_t *sample);
