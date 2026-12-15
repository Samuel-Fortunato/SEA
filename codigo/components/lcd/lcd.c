#include "lcd.h"
#include <stdio.h>
#include <string.h>
#include "esp_check.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Pinos do PCF8574: P0=RS, P1=RW, P2=E, P3=BL, P4..7=D4..7
#define PCF_RS (1u << 0)
#define PCF_ENABLE (1u << 2)
#define PCF_BACKLIGHT (1u << 3)
#define PCF_DATA_MASK 0xF0

// Comandos do HD44780 (ver tabela de instruções do datasheet)
#define LCD_CMD_CLEAR 0x01
#define LCD_CMD_HOME 0x02
#define LCD_CMD_ENTRY 0x04
#define LCD_CMD_DISPLAY 0x08
#define LCD_CMD_SHIFT 0x10
#define LCD_CMD_FUNCTION 0x20
#define LCD_CMD_CGRAM 0x40
#define LCD_CMD_DDRAM 0x80

// Bits de configuração dos respetivos comandos
#define LCD_ENTRY_INC 0x02
#define LCD_ENTRY_SHIFT 0x01
#define LCD_DISPLAY_ON 0x04
#define LCD_CURSOR_ON 0x02
#define LCD_BLINK_ON 0x01
#define LCD_SHIFT_SCREEN 0x08
#define LCD_SHIFT_R 0x04
#define LCD_FUNCTION_8BIT 0x10
#define LCD_FUNCTION_2LINES 0x08

/** @brief Registo do LCD a selecionar com o bit RS */
typedef enum {
    LCD_RS_COMMAND = 0,
    LCD_RS_DATA = 1
} lcd_rs_t;

// Handles I2C e estado atual do LCD
static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t dev;
static bool ready;
static lcd_config_t cfg;

// Macro para error check: se expr falhar, imprime o erro e retorna da função
// #expr converte a expressão numa string para identificar onde falhou
#define TRY(expr) ESP_RETURN_ON_ERROR((expr), "LCD", #expr)

/**
 * @brief Envia bytes ao PCF8574 e invalida o estado do driver se falhar
 *
 * @param bytes Array de bytes a enviar
 * @param len Numero de bytes
 * @return ESP_OK se tudo bem, senão erro I2C
 */
static esp_err_t transmit(const uint8_t *bytes, size_t len)
{
    esp_err_t err = i2c_master_transmit(dev, bytes, len, 100);
    // Se falhar a meio de um pulso/nibble podemos perder a sincronização
    // É necessário fazer deinit e init antes de voltar a usar o LCD
    if (err != ESP_OK) {
        ready = false;
        ESP_LOGE("LCD", "I2C write to backpack 0x%02x failed: %s; reinitialize LCD before use",
                 (unsigned)cfg.address, esp_err_to_name(err));
    }
    return err;
}

/**
 * @brief Envia os 4 bits mais significativos de n para o LCD
 *
 * @param n Byte do qual queremos enviar o nibble superior
 * @param rs Registo de comandos ou de dados
 * @return ESP_OK se tudo bem, senão erro I2C
 */
static esp_err_t nibble(uint8_t n, lcd_rs_t rs)
{
    // Mantém os bits de dados e configura backlight e RS
    // RW fica a 0 porque apenas escrevemos no LCD
    uint8_t v = (n & PCF_DATA_MASK) |
        (cfg.backlight ? PCF_BACKLIGHT : 0) |
        (rs == LCD_RS_DATA ? PCF_RS : 0);

    // Pulso no enable (0 -> 1 -> 0), LCD lê no flanco descendente
    uint8_t bytes[] = {v, v | PCF_ENABLE, v};
    return transmit(bytes, sizeof(bytes));
}

/**
 * @brief Envia um byte completo em modo de 4 bits
 *
 * @param v Byte a enviar
 * @param rs Registo de comandos ou de dados
 * @return ESP_OK se tudo bem, senão erro
 */
static esp_err_t send(uint8_t v, lcd_rs_t rs)
{
    TRY(nibble(v, rs));
    // Shift do nibble inferior para os 4 bits superiores
    TRY(nibble((uint8_t)(v << 4), rs));

    // Clear e Home demoram mais a executar que os restantes comandos
    // Como RW está a 0, esperamos em vez de ler o busy flag do LCD
    esp_rom_delay_us(rs == LCD_RS_COMMAND &&
        (v == LCD_CMD_CLEAR || v == LCD_CMD_HOME) ? 2000 : 50);
    return ESP_OK;
}

// Wrappers para não termos de passar RS sempre que enviamos um byte
static esp_err_t command(uint8_t v)
{
    return send(v, LCD_RS_COMMAND);
}

static esp_err_t data(uint8_t v)
{
    return send(v, LCD_RS_DATA);
}

// Verifica se o endereço pertence aos ranges do PCF8574 ou PCF8574A
static bool valid_address(uint8_t addr)
{
    return (addr >= 0x20 && addr <= 0x27) ||
           (addr >= 0x38 && addr <= 0x3F);
}

// Verifica se a direção de escrita é válida
static bool valid_entry(lcd_entry_direction_t direction)
{
    return direction == LCD_ENTRY_INCREMENT || direction == LCD_ENTRY_DECREMENT;
}

// Verifica se a direção de deslocamento é válida
static bool valid_shift(lcd_shift_direction_t direction)
{
    return direction == LCD_SHIFT_LEFT || direction == LCD_SHIFT_RIGHT;
}

// Constrói os comandos com os bits das opções fornecidas
static uint8_t display_command(bool display, bool cursor, bool blink)
{
    return LCD_CMD_DISPLAY | (display ? LCD_DISPLAY_ON : 0) |
        (cursor ? LCD_CURSOR_ON : 0) | (blink ? LCD_BLINK_ON : 0);
}

static uint8_t entry_command(lcd_entry_direction_t direction, bool shift)
{
    return LCD_CMD_ENTRY |
        (direction == LCD_ENTRY_INCREMENT ? LCD_ENTRY_INC : 0) |
        (shift ? LCD_ENTRY_SHIFT : 0);
}

// Procura o primeiro endereço que responde; ACK não identifica o tipo de chip
static esp_err_t find_address(uint8_t *addr)
{
    if (*addr != LCD_ADDRESS_AUTO)
        return i2c_master_probe(bus, *addr, 50);

    for (unsigned a = 0x20; a <= 0x3F; a++) {
        if (!valid_address(a)) continue;
        esp_err_t err = i2c_master_probe(bus, a, 50);
        if (err == ESP_OK) {
            *addr = a;
            return ESP_OK;
        }
        // Se o problema não for falta de ACK, não continuar a procura
        if (err != ESP_ERR_NOT_FOUND) return err;
    }
    return ESP_ERR_NOT_FOUND;
}

// Inicialização por instruções do HD44780, segundo o datasheet
static esp_err_t init_controller(void)
{
    // Tempo para o LCD estabilizar após ligar
    vTaskDelay(pdMS_TO_TICKS(100));

    // 3 vezes 0011 para sincronizar em 8 bits mesmo se estava em modo de 4 bits
    TRY(nibble(LCD_CMD_FUNCTION | LCD_FUNCTION_8BIT, LCD_RS_COMMAND));
    esp_rom_delay_us(5000);
    TRY(nibble(LCD_CMD_FUNCTION | LCD_FUNCTION_8BIT, LCD_RS_COMMAND));
    esp_rom_delay_us(5000);
    TRY(nibble(LCD_CMD_FUNCTION | LCD_FUNCTION_8BIT, LCD_RS_COMMAND));
    esp_rom_delay_us(200);

    // DL=0, passa para modo de 4 bits
    TRY(nibble(LCD_CMD_FUNCTION, LCD_RS_COMMAND));
    esp_rom_delay_us(50);

    // A partir daqui são necessários 2 nibbles por byte
    // 4 bits, 2 linhas internas de DDRAM e carateres de 5x8
    TRY(command(LCD_CMD_FUNCTION | LCD_FUNCTION_2LINES));
    TRY(command(display_command(false, false, false)));
    TRY(command(LCD_CMD_CLEAR));
    TRY(command(entry_command(cfg.entry_direction, cfg.entry_shift)));
    return command(display_command(cfg.display, cfg.cursor, cfg.blink));
}

lcd_config_t lcd_default_config(void)
{
    return (lcd_config_t){
        .address = LCD_ADDRESS_AUTO,
        .cols = 20,
        .rows = 4,
        .backlight = true,
        .display = true,
        .cursor = false,
        .blink = false,
        .entry_direction = LCD_ENTRY_INCREMENT,
        .entry_shift = false
    };
}

esp_err_t lcd_init(i2c_master_bus_handle_t *shared_bus,
                   const i2c_master_bus_config_t *bus_config,
                   const lcd_config_t *config)
{
    // Não criar outros handles se já houver um LCD inicializado
    ESP_RETURN_ON_FALSE(!bus && !dev, ESP_ERR_INVALID_STATE, "LCD",
                        "LCD already initialized or resources still allocated; call lcd_deinit first");
    if (!config || (config->rows != 2 && config->rows != 4) ||
        config->cols == 0 || config->cols > 80 / config->rows ||
        !valid_entry(config->entry_direction) ||
        (config->address != LCD_ADDRESS_AUTO && !valid_address(config->address)))
    {
        ESP_LOGE("LCD", "Invalid LCD configuration (check dimensions, I2C address and entry direction)");
        return ESP_ERR_INVALID_ARG;
    }

    cfg = *config;

    // Cria o bus apenas se a aplicação ainda não tiver um handle.
    ESP_RETURN_ON_FALSE(shared_bus && (*shared_bus || bus_config), ESP_ERR_INVALID_ARG, "LCD",
                        "NULL I2C handle pointer or missing bus configuration");
    if (!*shared_bus) {
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(bus_config, shared_bus), "LCD",
                            "Failed to create I2C bus (SDA=%d, SCL=%d)",
                            bus_config->sda_io_num, bus_config->scl_io_num);
    }
    bus = *shared_bus;

    // Em caso de erro, libertar apenas os recursos do LCD; o bus é da aplicação.
    esp_err_t err = find_address(&cfg.address);
    if (err != ESP_OK) {
        if (cfg.address == LCD_ADDRESS_AUTO)
            ESP_LOGE("LCD", "No response during I2C auto-detection (0x20-0x27, 0x38-0x3F): %s",
                     esp_err_to_name(err));
        else
            ESP_LOGE("LCD", "I2C probe failed at 0x%02x: %s",
                     (unsigned)cfg.address, esp_err_to_name(err));
        goto fail;
    }

    ESP_LOGI("LCD", "Backpack address: 0x%02x", (unsigned)cfg.address);
    // PCF8574 usa Standard-mode (100 kHz)
    i2c_device_config_t d = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = cfg.address,
        .scl_speed_hz = 100000
    };
    err = i2c_master_bus_add_device(bus, &d, &dev);
    if (err != ESP_OK) {
        ESP_LOGE("LCD", "Failed to add I2C device at 0x%02x: %s",
                 (unsigned)cfg.address, esp_err_to_name(err));
        goto fail;
    }

    err = init_controller();
    if (err != ESP_OK) {
        ESP_LOGE("LCD", "Failed to initialize HD44780 controller: %s", esp_err_to_name(err));
        goto fail;
    }

    ready = true;
    return ESP_OK;

fail:
    // Preserva o erro original, mesmo se a libertação de recursos falhar
    esp_err_t cleanup = lcd_deinit();
    if (cleanup != ESP_OK)
        ESP_LOGE("LCD", "Cleanup failed: %s", esp_err_to_name(cleanup));
    return err;
}

esp_err_t lcd_deinit(void)
{
    ready = false;
    // Remove apenas o dispositivo, o bus pode estar a ser usado por outros drivers
    if (dev) {
        TRY(i2c_master_bus_rm_device(dev));
        dev = NULL;
    }
    bus = NULL;
    return ESP_OK;
}

esp_err_t lcd_probe(void)
{
    if (!ready)
        return ESP_ERR_INVALID_STATE;
    esp_err_t err = i2c_master_probe(bus, cfg.address, 50);
    if (err != ESP_OK)
        ready = false;
    return err;
}

esp_err_t lcd_recover(void)
{
    if (!bus || !dev)
        return ESP_ERR_INVALID_STATE;

    ready = false;
    esp_err_t err = i2c_master_probe(bus, cfg.address, 50);
    if (err != ESP_OK)
        return err;
    err = init_controller();
    ready = err == ESP_OK;
    return err;
}

esp_err_t lcd_clear(void)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    TRY(command(LCD_CMD_CLEAR));
    // Clear força incremento do endereço (I/D=1), pelo que repomos o entry mode
    return command(entry_command(cfg.entry_direction, cfg.entry_shift));
}

esp_err_t lcd_home(void)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    return command(LCD_CMD_HOME);
}

esp_err_t lcd_set_cursor(unsigned row, unsigned col)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    ESP_RETURN_ON_FALSE(row < cfg.rows && col < cfg.cols, ESP_ERR_INVALID_ARG, "LCD",
                        "Cursor position (%u, %u) outside display (%u rows, %u columns)",
                        row, col, (unsigned)cfg.rows, (unsigned)cfg.cols);

    // DDRAM organizada em 2 linhas internas de 40 carateres
    // Num LCD 20x4 os offsets das linhas são 0x00, 0x40, 0x14, 0x54
    const unsigned offsets[] = {0, 0x40, cfg.cols, 0x40 + cfg.cols};
    return command(LCD_CMD_DDRAM | (offsets[row] + col));
}

esp_err_t lcd_set_display(bool display, bool cursor, bool blink)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    TRY(command(display_command(display, cursor, blink)));
    cfg.display = display;
    cfg.cursor = cursor;
    cfg.blink = blink;
    return ESP_OK;
}

esp_err_t lcd_set_backlight(bool enabled)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");

    // Muda apenas o estado do BL, sem gerar pulso no enable
    uint8_t v = enabled ? PCF_BACKLIGHT : 0;
    TRY(transmit(&v, 1));
    cfg.backlight = enabled;
    return ESP_OK;
}

esp_err_t lcd_set_entry_mode(lcd_entry_direction_t direction, bool shift)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    ESP_RETURN_ON_FALSE(valid_entry(direction), ESP_ERR_INVALID_ARG, "LCD", "Invalid entry direction: %d", (int)direction);
    TRY(command(entry_command(direction, shift)));
    cfg.entry_direction = direction;
    cfg.entry_shift = shift;
    return ESP_OK;
}

esp_err_t lcd_move_cursor(lcd_shift_direction_t direction)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    ESP_RETURN_ON_FALSE(valid_shift(direction), ESP_ERR_INVALID_ARG, "LCD", "Invalid shift direction: %d", (int)direction);
    return command(LCD_CMD_SHIFT | (direction == LCD_SHIFT_RIGHT ? LCD_SHIFT_R : 0));
}

esp_err_t lcd_shift_display(lcd_shift_direction_t direction)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    ESP_RETURN_ON_FALSE(valid_shift(direction), ESP_ERR_INVALID_ARG, "LCD", "Invalid shift direction: %d", (int)direction);
    // S/C=1 para deslocar todo o display, sem alterar a DDRAM
    return command(LCD_CMD_SHIFT | LCD_SHIFT_SCREEN |
        (direction == LCD_SHIFT_RIGHT ? LCD_SHIFT_R : 0));
}

esp_err_t lcd_write_bytes(const uint8_t *bytes, size_t len)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    ESP_RETURN_ON_FALSE(bytes || !len, ESP_ERR_INVALID_ARG, "LCD", "NULL byte buffer with nonzero length");
    for (size_t i = 0; i < len; i++) {
        TRY(data(bytes[i]));
    }
    return ESP_OK;
}

esp_err_t lcd_write(const char *text)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    ESP_RETURN_ON_FALSE(text, ESP_ERR_INVALID_ARG, "LCD", "NULL text pointer");
    // Envia tudo até ao terminador da string (não envia o próprio terminador)
    return lcd_write_bytes((const uint8_t *)text, strlen(text));
}

esp_err_t lcd_line(unsigned row, const char *text)
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    ESP_RETURN_ON_FALSE(row < cfg.rows && text, ESP_ERR_INVALID_ARG, "LCD", "Invalid line row %u or NULL text pointer", row);

    // Para escrever uma linha inteira queremos avançar da esquerda para a direita
    // sem deslocar o display, mesmo que o utilizador tenha outro entry mode
    bool restore = cfg.entry_direction != LCD_ENTRY_INCREMENT || cfg.entry_shift;
    if (restore) TRY(command(entry_command(LCD_ENTRY_INCREMENT, false)));
    TRY(lcd_set_cursor(row, 0));

    // Escreve uma linha completa, preenchendo com espaços se o texto for curto
    for (unsigned i = 0; i < cfg.cols; i++) {
        TRY(data(*text ? (uint8_t)*text++ : ' '));
    }

    if (restore) TRY(command(entry_command(cfg.entry_direction, cfg.entry_shift)));
    return ESP_OK;
}

esp_err_t lcd_create_char(unsigned slot, const uint8_t pixels[8])
{
    ESP_RETURN_ON_FALSE(ready, ESP_ERR_INVALID_STATE, "LCD", "LCD not ready; initialize or reinitialize first");
    ESP_RETURN_ON_FALSE(slot < LCD_CUSTOM_CHARS && pixels, ESP_ERR_INVALID_ARG, "LCD",
                        "Invalid custom character slot %u or NULL pixel buffer", slot);
    for (unsigned i = 0; i < 8; i++) {
        ESP_RETURN_ON_FALSE(pixels[i] <= 0x1F, ESP_ERR_INVALID_ARG, "LCD",
                            "Custom character row %u exceeds 5 bits (0x%02x)", i, (unsigned)pixels[i]);
    }

    // Cada caráter ocupa 8 endereços na CGRAM, 1 byte por linha de 5 pixels
    bool restore = cfg.entry_direction != LCD_ENTRY_INCREMENT || cfg.entry_shift;
    if (restore) TRY(command(entry_command(LCD_ENTRY_INCREMENT, false)));
    TRY(command(LCD_CMD_CGRAM | (slot * 8)));
    TRY(lcd_write_bytes(pixels, 8));

    if (restore) TRY(command(entry_command(cfg.entry_direction, cfg.entry_shift)));
    // Volta à DDRAM, senão as próximas escritas alteravam a CGRAM
    return lcd_set_cursor(0, 0);
}
