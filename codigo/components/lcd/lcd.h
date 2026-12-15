#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#define LCD_ADDRESS_AUTO 0 /**< Procura automaticamente o endereço do PCF8574 */
#define LCD_CUSTOM_CHARS 8 /**< Numero de carateres personalizados de 5x8 */

/** @brief Direção do avanço do endereço após escrever um caráter */
typedef enum {
    LCD_ENTRY_INCREMENT,
    LCD_ENTRY_DECREMENT
} lcd_entry_direction_t;

/** @brief Direção do movimento do cursor ou do display */
typedef enum {
    LCD_SHIFT_LEFT,
    LCD_SHIFT_RIGHT
} lcd_shift_direction_t;

/**
 * @brief Configuração do LCD
 *
 * @note Driver para PCF8574/PCF8574A com ligação ao HD44780 em 4 bits.
 */
typedef struct {
    uint8_t address; /**< Endereço I2C de 7 bits ou LCD_ADDRESS_AUTO */
    unsigned cols; /**< Numero de colunas (até 40 para 2 linhas, 20 para 4) */
    unsigned rows; /**< 2 ou 4 linhas físicas */
    bool backlight;
    bool display;
    bool cursor;
    bool blink;
    lcd_entry_direction_t entry_direction;
    bool entry_shift; /**< Desloca display automaticamente durante a escrita */
} lcd_config_t;

/** @brief Retorna a config inicial para o LCD 20x4 do projeto */
lcd_config_t lcd_default_config(void);

/**
 * @brief Inicializa o I2C, encontra o LCD e configura o display
 *
 * @param[in,out] shared_bus Pointer para o handle I2C da aplicação (NULL inicial ou handle válido).
 * @param bus_config Config do bus (port, SDA, SCL, pull-ups, etc.). Pode ser NULL se o bus já existir.
 * @param config Config do LCD a aplicar
 * @note Se *shared_bus for NULL, cria o bus e guarda o handle na variável da aplicação.
 * O bus pertence à aplicação, mesmo que a inicialização do LCD falhe depois de o criar.
 * Libertar os dispositivos antes de chamar i2c_del_master_bus() e colocar o handle a NULL.
 * Inicializar e libertar os drivers sequencialmente.
 * @return ESP_OK se tudo bem, ESP_ERR_NOT_FOUND se não encontrar LCD, senão erro
 * @note Suporta um LCD de cada vez. Chamar as funções do driver por uma task
 * ou proteger as operações completas com um mutex externo.
 */
esp_err_t lcd_init(i2c_master_bus_handle_t *shared_bus,
                   const i2c_master_bus_config_t *bus_config,
                   const lcd_config_t *config);

/**
 * @brief Liberta o dispositivo I2C do LCD, sem libertar o bus partilhado
 *
 * @return ESP_OK se tudo bem, senão erro
 * @note Não apaga o LCD nem desliga a alimentação.
 */
esp_err_t lcd_deinit(void);

/** @brief Verifica a presença do PCF8574; invalida o LCD se não responder. */
esp_err_t lcd_probe(void);

/**
 * @brief Reinicializa o LCD após falha de comunicação, mantendo o dispositivo I2C.
 * @note Requer uma inicialização anterior bem sucedida. Não altera o bus partilhado.
 */
esp_err_t lcd_recover(void);

/**
 * @brief Limpa a DDRAM e retorna o cursor e display à posição inicial
 *
 * @return ESP_OK se tudo bem, senão erro
 */
esp_err_t lcd_clear(void);

/**
 * @brief Retorna o cursor e display à posição inicial sem apagar texto
 *
 * @return ESP_OK se tudo bem, senão erro
 */
esp_err_t lcd_home(void);

/**
 * @brief Define posição de escrita na DDRAM (antes de qualquer display shift)
 *
 * @param row Linha a partir de 0
 * @param col Coluna a partir de 0
 * @return ESP_OK se tudo bem, ESP_ERR_INVALID_ARG se posição inválida, senão erro
 */
esp_err_t lcd_set_cursor(unsigned row, unsigned col);

/**
 * @brief Configura display, cursor e blink sem alterar o conteúdo da DDRAM
 *
 * @param display Liga/desliga o display
 * @param cursor Mostra/esconde o cursor
 * @param blink Liga/desliga o blink
 * @return ESP_OK se tudo bem, senão erro
 */
esp_err_t lcd_set_display(bool display, bool cursor, bool blink);

/**
 * @brief Liga/desliga o backlight sem enviar comandos ao HD44780
 *
 * @param enabled Estado do backlight
 * @return ESP_OK se tudo bem, senão erro
 */
esp_err_t lcd_set_backlight(bool enabled);

/**
 * @brief Configura a direção da escrita e o deslocamento automático do display
 *
 * @param direction Incrementa ou decrementa o endereço após escrever
 * @param shift Se true, desloca também o display ao escrever na DDRAM
 * @return ESP_OK se tudo bem, senão erro
 */
esp_err_t lcd_set_entry_mode(lcd_entry_direction_t direction, bool shift);

/**
 * @brief Desloca o cursor uma posição sem escrever carateres
 *
 * @param direction Direção do movimento
 * @return ESP_OK se tudo bem, senão erro
 */
esp_err_t lcd_move_cursor(lcd_shift_direction_t direction);

/**
 * @brief Desloca o display uma posição sem modificar a DDRAM
 *
 * @param direction Direção do movimento
 * @return ESP_OK se tudo bem, senão erro
 */
esp_err_t lcd_shift_display(lcd_shift_direction_t direction);

/**
 * @brief Escreve bytes a partir da posição atual, respeitando o entry mode
 *
 * @param data Array de bytes (inclui códigos 0-7 dos carateres personalizados)
 * @param len Numero de bytes a escrever
 * @return ESP_OK se tudo bem, senão erro
 * @note Não faz wrap automático para a próxima linha física.
 */
esp_err_t lcd_write_bytes(const uint8_t *data, size_t len);

/**
 * @brief Escreve texto a partir da posição atual, até encontrar '\0'
 *
 * @param text String a escrever (códigos de carateres do LCD, não UTF-8)
 * @return ESP_OK se tudo bem, senão erro
 */
esp_err_t lcd_write(const char *text);

/**
 * @brief Escreve uma linha completa, cortando ou preenchendo texto com espaços
 *
 * @param row Linha a partir de 0
 * @param text String a escrever
 * @return ESP_OK se tudo bem, senão erro
 * @note Usa temporariamente incremento sem shift e depois repõe o entry mode.
 * Não repõe o endereço anterior nem a posição de um display deslocado.
 */
esp_err_t lcd_line(unsigned row, const char *text);

/**
 * @brief Guarda um caráter personalizado de 5x8 na CGRAM
 *
 * @param slot Posição na CGRAM (0-7)
 * @param pixels Array de 8 linhas, cada uma com 5 bits de pixels
 * @return ESP_OK se tudo bem, senão erro
 * @note Repõe o entry mode e coloca o cursor na posição (0,0) da DDRAM.
 * Usar lcd_write_bytes() para escrever o código do caráter.
 */
esp_err_t lcd_create_char(unsigned slot, const uint8_t pixels[8]);
