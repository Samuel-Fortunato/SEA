/*
 * rx_settings.c - defaults, validação e persistência (NVS) da configuração do RX.
 *
 * Segue o mesmo esquema do tx_settings.c do Samuel:
 *   - namespace NVS próprio ("sea_rx"; o teste usa "sea_rx_test");
 *   - uma única chave "config_v1" com a struct inteira guardada como blob
 *     (é um dado LOCAL da placa, não é um pacote do protocolo ESP-NOW);
 *   - ler para uma variável temporária e só copiar para o chamador se for válida;
 *   - nunca apagar a NVS automaticamente.
 */
#include <string.h>     // memcpy (para ler o byte de um bool vindo da flash)
#include "rx_settings.h"  // rx_settings_t, RX_SERVO_SAFE_*, protótipos deste ficheiro
#include "nvs.h"        // nvs_open, nvs_get_blob, nvs_set_blob, nvs_commit, nvs_close

/*
 * RX_SETTINGS_NVS_NAMESPACE
 * Namespace NVS da configuração RX (máx. 15 caracteres). O test_rx_config e o
 * test_task_actuation definem outro valor no CMake para não mexer na configuração real.
 */
#ifndef RX_SETTINGS_NVS_NAMESPACE
#define RX_SETTINGS_NVS_NAMESPACE "sea_rx"
#endif

/*
 * config_key
 * Nome da chave NVS onde fica o blob. Se a struct rx_settings_t mudar, mudar a
 * versão da chave (config_v2, ...) para não ler um blob antigo com outro formato.
 */
static const char *const config_key = "config_v1";

/*
 * rx_settings_defaults
 * O que faz: escreve em *config a configuração inicial segura.
 * Parâmetros:
 *   config - [saída] configuração a preencher; se for NULL não faz nada.
 * Devolve: nada.
 * Passos:
 *   1. Pôr tudo a zero (curvas lineares com intensidade 0, mixing todo a 0).
 *   2. Servos: 500 / 1500 / 2500 us, sem inversão (curso todo, confirmado no painel).
 *   3. Mixing (1000 = 1,0): S1 = +Roll, S2 = -Roll (ailerons em sentidos
 *      opostos), S3 = +Pitch (profundor), S4 = +Yaw (leme).
 */
void rx_settings_defaults(rx_settings_t *config)
{
    if (!config)
        return;

    // 1. Zero em tudo: CURVE_LINEAR vale 0, intensidade 0, coeficientes 0
    *config = (rx_settings_t) { 0 };

    // 2. Pulsos iniciais = limites mecânicos confirmados no painel (15/12)
    for (unsigned i = 0; i < SERVO_COUNT; i++) {
        config->servos[i] = (servo_config_t) {
            .min_us = RX_SERVO_SAFE_MIN_US,
            .center_us = 1500,
            .max_us = RX_SERVO_SAFE_MAX_US,
            .inverted = false,
        };
    }

    // 3. Matriz de mixing inicial [servo][canal]
    config->mixing[0][CH_ROLL] = MIX_SCALE;     // servo 1 - aileron esquerdo
    config->mixing[1][CH_ROLL] = -MIX_SCALE;    // servo 2 - aileron direito
    config->mixing[2][CH_PITCH] = MIX_SCALE;    // servo 3 - profundor
    config->mixing[3][CH_YAW] = MIX_SCALE;      // servo 4 - leme
}

/*
 * rx_settings_valid
 * O que faz: verifica se a configuração pode ser usada com segurança.
 * Parâmetros:
 *   config - configuração a verificar (pode ser NULL).
 * Devolve: true se válida, false caso contrário.
 * Passos:
 *   1. Recusar NULL.
 *   2. Para cada servo: limites dentro da gama segura fixa, min < centro < max,
 *      e o byte do bool "inverted" tem de ser 0 ou 1 (protege contra um blob
 *      corrompido lido da flash).
 *   3. Para cada canal: tipo de curva conhecido e intensidade 0..100.
 *   Os coeficientes de mixing não são limitados: a atuação usa int64_t e satura.
 */
bool rx_settings_valid(const rx_settings_t *config)
{
    // 1.
    if (!config)
        return false;

    // 2.
    for (unsigned i = 0; i < SERVO_COUNT; i++) {
        const servo_config_t *servo = &config->servos[i];  // servo i
        uint8_t inverted_byte;                              // byte bruto do bool

        if (servo->min_us < RX_SERVO_SAFE_MIN_US || servo->max_us > RX_SERVO_SAFE_MAX_US)
            return false;
        if (servo->min_us >= servo->center_us || servo->center_us >= servo->max_us)
            return false;

        memcpy(&inverted_byte, &servo->inverted, 1);
        if (inverted_byte > 1)
            return false;
    }

    // 3.
    for (unsigned c = 0; c < CH_COUNT; c++) {
        const curve_config_t *curve = &config->curves[c];   // curva do canal c

        if (curve->type != CURVE_LINEAR && curve->type != CURVE_EXPONENTIAL &&
                curve->type != CURVE_SIGMOID)
            return false;
        if (curve->intensity > 100)
            return false;
    }

    return true;
}

/*
 * rx_settings_load
 * O que faz: lê a configuração da NVS para *config.
 * Parâmetros:
 *   config - [saída] onde escrever a configuração.
 * Devolve: ESP_OK (lida ou defaults), ESP_ERR_INVALID_ARG (NULL ou guardada
 *   inválida), ESP_ERR_INVALID_SIZE (blob com outro tamanho) ou erro da NVS.
 * Passos:
 *   1. Abrir o namespace só para leitura. Se ainda não existir (primeiro
 *      arranque), devolver os defaults sem escrever nada.
 *   2. Ler o blob para uma variável temporária (stored).
 *   3. Chave inexistente -> defaults. Tamanho errado ou config inválida -> erro.
 *   4. Só no fim copiar para *config (em caso de erro *config fica igual).
 */
esp_err_t rx_settings_load(rx_settings_t *config)
{
    if (!config)
        return ESP_ERR_INVALID_ARG;

    // 1.
    nvs_handle_t handle;    // identificador do namespace aberto
    esp_err_t err = nvs_open(RX_SETTINGS_NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        rx_settings_defaults(config);
        return ESP_OK;
    }
    if (err != ESP_OK)
        return err;

    // 2.
    rx_settings_t stored;             // cópia temporária
    size_t size = sizeof(stored);   // entrada: espaço disponível; saída: bytes lidos
    err = nvs_get_blob(handle, config_key, &stored, &size);
    nvs_close(handle);

    // 3.
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        rx_settings_defaults(config);
        return ESP_OK;
    }
    if (err == ESP_ERR_NVS_INVALID_LENGTH)
        return ESP_ERR_INVALID_SIZE;
    if (err != ESP_OK)
        return err;
    if (size != sizeof(stored))
        return ESP_ERR_INVALID_SIZE;
    if (!rx_settings_valid(&stored))
        return ESP_ERR_INVALID_ARG;

    // 4.
    *config = stored;
    return ESP_OK;
}

/*
 * rx_settings_save
 * O que faz: valida e grava a configuração na NVS.
 * Parâmetros:
 *   config - configuração a gravar.
 * Devolve: ESP_OK após o commit; ESP_ERR_INVALID_ARG se inválida; ou erro da NVS.
 * Passos:
 *   1. Recusar configurações inválidas (nada é escrito).
 *   2. Abrir o namespace para escrita, gravar o blob e fazer commit.
 *   3. Fechar sempre o handle e devolver o primeiro erro.
 */
esp_err_t rx_settings_save(const rx_settings_t *config)
{
    // 1.
    if (!rx_settings_valid(config))
        return ESP_ERR_INVALID_ARG;

    // 2.
    nvs_handle_t handle;
    esp_err_t err = nvs_open(RX_SETTINGS_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;

    err = nvs_set_blob(handle, config_key, config, sizeof(*config));
    if (err == ESP_OK)
        err = nvs_commit(handle);   // só depois do commit fica mesmo na flash

    // 3.
    nvs_close(handle);
    return err;
}
