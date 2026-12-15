/*
 * main.c - teste do rx_settings.c do firmware_rx (defaults, validação e NVS).
 *
 * Compila o ficheiro firmware_rx/main/rx_settings.c tal como está, mas com o
 * namespace NVS "sea_rx_test" (definido no CMakeLists.txt), para nunca mexer na
 * configuração real do RX ("sea_rx").
 *
 * Como usar (só a placa, sem nada ligado):
 *   1. Gravar e abrir o monitor. 1.º arranque: lê os defaults, grava um exemplo,
 *      relê-o e testa configurações inválidas. Tudo deve dar PASS.
 *   2. Carregar em RESET. Deve aparecer "Saved settings (persistence confirmed)".
 *   Para voltar ao estado inicial, descomentar o bloco "RESET" em app_main.
 */
#include <stdio.h>          // printf, puts
#include "nvs_flash.h"      // nvs_flash_init
#include "nvs.h"            // nvs_open, nvs_erase_key (bloco RESET comentado)
#include "rx_settings.h"      // código a testar

/*
 * same_config
 * O que faz: compara duas configurações campo a campo (não se usa memcmp porque
 *   as structs têm bytes de padding com lixo).
 * Parâmetros:
 *   a, b - configurações a comparar.
 * Devolve: true se todos os campos forem iguais.
 */
static bool same_config(const rx_settings_t *a, const rx_settings_t *b)
{
    for (unsigned i = 0; i < SERVO_COUNT; i++) {
        if (a->servos[i].min_us != b->servos[i].min_us ||
                a->servos[i].center_us != b->servos[i].center_us ||
                a->servos[i].max_us != b->servos[i].max_us ||
                a->servos[i].inverted != b->servos[i].inverted)
            return false;
    }
    for (unsigned c = 0; c < CH_COUNT; c++) {
        if (a->curves[c].type != b->curves[c].type ||
                a->curves[c].intensity != b->curves[c].intensity)
            return false;
    }
    for (unsigned s = 0; s < SERVO_COUNT; s++)
        for (unsigned c = 0; c < CH_COUNT; c++)
            if (a->mixing[s][c] != b->mixing[s][c])
                return false;
    return true;
}

/*
 * check_invalid
 * O que faz: confirma que uma configuração inválida é recusada por
 *   rx_settings_valid() e por rx_settings_save(), e imprime PASS/FAIL.
 * Parâmetros:
 *   name   - descrição do caso (para o monitor).
 *   config - configuração inválida.
 * Devolve: true se foi recusada nas duas funções.
 */
static bool check_invalid(const char *name, const rx_settings_t *config)
{
    bool rejected = !rx_settings_valid(config) &&
                    rx_settings_save(config) == ESP_ERR_INVALID_ARG;
    printf("Invalid config rejected (%s): %s\n", name, rejected ? "PASS" : "FAIL");
    return rejected;
}

/*
 * app_main
 * O que faz: executa todos os testes e imprime o resultado final.
 * Parâmetros: nenhum. Devolve: nada.
 */
void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());

    // Descomentar para apagar a configuração de teste - RESET
    // nvs_handle_t handle;
    // ESP_ERROR_CHECK(nvs_open("sea_rx_test", NVS_READWRITE, &handle));
    // ESP_ERROR_CHECK(nvs_erase_key(handle, "config_v1"));
    // ESP_ERROR_CHECK(nvs_commit(handle));
    // nvs_close(handle);

    rx_settings_t defaults, config, stored;   // defaults, lida no arranque, relida
    rx_settings_defaults(&defaults);

    puts("\n---------- RX configuration test ----------");

    // 1. Os defaults têm de ser válidos e coerentes com o documentado
    bool defaults_ok = rx_settings_valid(&defaults) &&
                       defaults.servos[0].center_us == 1500 &&
                       defaults.mixing[0][CH_ROLL] == MIX_SCALE &&
                       defaults.mixing[1][CH_ROLL] == -MIX_SCALE &&
                       defaults.mixing[2][CH_PITCH] == MIX_SCALE &&
                       defaults.mixing[3][CH_YAW] == MIX_SCALE &&
                       defaults.mixing[0][CH_FLAPS] == 0 &&
                       defaults.mixing[0][CH_GEAR] == 0;
    printf("Default configuration is valid: %s\n", defaults_ok ? "PASS" : "FAIL");

    // 2. Exemplo com valores diferentes em cada servo/canal (deteta trocas de ordem)
    rx_settings_t example = defaults;
    for (unsigned i = 0; i < SERVO_COUNT; i++) {
        example.servos[i].min_us = 900 + 10 * i;
        example.servos[i].center_us = 1450 + 20 * i;
        example.servos[i].max_us = 2100 - 10 * i;
        example.servos[i].inverted = i % 2 != 0;
    }
    for (unsigned c = 0; c < CH_COUNT; c++) {
        example.curves[c].type = (curve_type_t)(c % 3);
        example.curves[c].intensity = 10 * c + 5;
    }
    for (unsigned s = 0; s < SERVO_COUNT; s++)
        for (unsigned c = 0; c < CH_COUNT; c++)
            example.mixing[s][c] = (int16_t)((s % 2 ? -1 : 1) * (100 * s + 10 * c + 1));
    example.mixing[3][5] = INT16_MIN;   // extremos do int16 também são aceites
    example.mixing[3][4] = INT16_MAX;

    // 3. No 1.º arranque lê os defaults; depois de RESET lê o exemplo guardado
    ESP_ERROR_CHECK(rx_settings_load(&config));
    bool boot_defaults = same_config(&config, &defaults);
    bool boot_saved = same_config(&config, &example);
    printf("Configuration loaded at boot: %s\n",
           boot_saved ? "Saved settings (persistence confirmed)" :
           boot_defaults ? "Default settings (no saved configuration)" :
                           "Unexpected configuration");

    // 4. Gravar uma vez e voltar a ler da NVS
    printf("Example configuration is valid: %s\n", rx_settings_valid(&example) ? "PASS" : "FAIL");
    if (!boot_saved)
        ESP_ERROR_CHECK(rx_settings_save(&example));
    ESP_ERROR_CHECK(rx_settings_load(&stored));
    bool readback_ok = same_config(&example, &stored);
    printf("Modified settings saved and read back: %s\n", readback_ok ? "PASS" : "FAIL");

    // 5. Configurações inválidas: cada caso altera um único campo do exemplo
    bool invalid_ok = true;
    config = example; config.servos[0].min_us = RX_SERVO_SAFE_MIN_US - 1;
    invalid_ok &= check_invalid("min below safe limit", &config);
    config = example; config.servos[1].max_us = RX_SERVO_SAFE_MAX_US + 1;
    invalid_ok &= check_invalid("max above safe limit", &config);
    config = example; config.servos[2].center_us = config.servos[2].min_us;
    invalid_ok &= check_invalid("center == min", &config);
    config = example; config.servos[3].center_us = config.servos[3].max_us;
    invalid_ok &= check_invalid("center == max", &config);
    config = example; config.servos[0].min_us = 2200; config.servos[0].max_us = 1000;
    invalid_ok &= check_invalid("min > max", &config);
    config = example; config.curves[CH_YAW].type = (curve_type_t)3;
    invalid_ok &= check_invalid("unknown curve type", &config);
    config = example; config.curves[CH_GEAR].intensity = 101;
    invalid_ok &= check_invalid("curve intensity 101", &config);
    invalid_ok &= !rx_settings_valid(NULL) && rx_settings_save(NULL) == ESP_ERR_INVALID_ARG &&
                  rx_settings_load(NULL) == ESP_ERR_INVALID_ARG;
    printf("NULL arguments rejected: %s\n", invalid_ok ? "PASS" : "FAIL");

    // 6. Limites aceites: exatamente os limites seguros e intensidade 100
    config = example;
    config.servos[0].min_us = RX_SERVO_SAFE_MIN_US;
    config.servos[0].max_us = RX_SERVO_SAFE_MAX_US;
    config.curves[CH_ROLL].intensity = 100;
    bool limits_ok = rx_settings_valid(&config);
    printf("Safe limits and intensity 100 accepted: %s\n", limits_ok ? "PASS" : "FAIL");

    // 7. Nenhuma tentativa inválida pode ter alterado o que está guardado
    ESP_ERROR_CHECK(rx_settings_load(&stored));
    bool preserved = same_config(&example, &stored);
    printf("Saved settings unchanged after invalid saves: %s\n", preserved ? "PASS" : "FAIL");

    puts("\n-------------------------------------------");
    printf("TEST RESULT: %s\n", defaults_ok && (boot_defaults || boot_saved) && readback_ok &&
           invalid_ok && limits_ok && preserved ? "PASS" : "FAIL");
    if (!boot_saved)
        puts("Press RESET to confirm persistence.");
}
