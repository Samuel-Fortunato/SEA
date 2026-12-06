#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.h"

// Lê uma tecla sem bloquear a task
static bool next_pressed(void)
{
    char key;
    return read(STDIN_FILENO, &key, 1) == 1 && (key == 'n' || key == 'N');
}

// Espera pelo n, sem alterar o que está no LCD
static void next_step(void)
{
    while (!next_pressed()) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

// Mostra uma página de instruções no próprio LCD
// Repõe o entry mode e o cursor para não depender do teste anterior
static void page(const char *title, const char *line1, const char *line2,
                 const char *line3)
{
    ESP_ERROR_CHECK(lcd_set_display(true, false, false));
    ESP_ERROR_CHECK(lcd_set_backlight(true));
    ESP_ERROR_CHECK(lcd_set_entry_mode(LCD_ENTRY_INCREMENT, false));
    ESP_ERROR_CHECK(lcd_clear());
    ESP_ERROR_CHECK(lcd_line(0, title));
    ESP_ERROR_CHECK(lcd_line(1, line1));
    ESP_ERROR_CHECK(lcd_line(2, line2));
    ESP_ERROR_CHECK(lcd_line(3, line3));
}

// Verifica se os argumentos inválidos são rejeitados
static void test_invalid_args(void)
{
    page("01/10  Argumentos", "A testar limites", "e argumentos NULL", "");
    ESP_ERROR_CHECK(lcd_set_cursor(4, 0) == ESP_ERR_INVALID_ARG ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(lcd_set_cursor(0, 20) == ESP_ERR_INVALID_ARG ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(lcd_line(0, NULL) == ESP_ERR_INVALID_ARG ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(lcd_create_char(8, NULL) == ESP_ERR_INVALID_ARG ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(lcd_init(NULL, NULL, NULL) == ESP_ERR_INVALID_STATE ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(lcd_line(1, "PASS: erros validos"));
    ESP_ERROR_CHECK(lcd_line(2, "5 casos rejeitados"));
    ESP_ERROR_CHECK(lcd_line(3, "n: proximo teste"));
    next_step();
}

// Verifica as 20 colunas, posicionamento e limpeza do texto antigo
static void test_text(void)
{
    page("02/10  Texto", "12345678901234567890", "Posicao 13:         ", "n: encurtar linha");
    ESP_ERROR_CHECK(lcd_set_cursor(2, 12));
    ESP_ERROR_CHECK(lcd_write("OK"));
    next_step();

    // lcd_line preenche o resto da linha com espaços
    ESP_ERROR_CHECK(lcd_line(1, "Texto curto"));
    ESP_ERROR_CHECK(lcd_line(2, "Sem texto antigo?"));
    ESP_ERROR_CHECK(lcd_line(3, "n: proximo teste"));
    next_step();
}

// Verifica blink e movimento do cursor usando a mesma escala
static void test_cursor(void)
{
    page("03/10  Cursor", "01234567890123456789", "     ^ Blink em 5", "n: mover +2");
    ESP_ERROR_CHECK(lcd_set_cursor(1, 5));
    ESP_ERROR_CHECK(lcd_set_display(true, true, true));
    next_step();

    // Escreve as instruções antes de mover o cursor, para não alterar a posição
    ESP_ERROR_CHECK(lcd_set_display(true, false, false));
    ESP_ERROR_CHECK(lcd_line(2, "       ^ Cursor 7"));
    ESP_ERROR_CHECK(lcd_line(3, "n: mover -1"));
    ESP_ERROR_CHECK(lcd_set_cursor(1, 5));
    ESP_ERROR_CHECK(lcd_move_cursor(LCD_SHIFT_RIGHT));
    ESP_ERROR_CHECK(lcd_move_cursor(LCD_SHIFT_RIGHT));
    ESP_ERROR_CHECK(lcd_set_display(true, true, false));
    next_step();

    ESP_ERROR_CHECK(lcd_set_display(true, false, false));
    ESP_ERROR_CHECK(lcd_line(2, "      ^ Cursor 6"));
    ESP_ERROR_CHECK(lcd_line(3, "n: proximo teste"));
    ESP_ERROR_CHECK(lcd_set_cursor(1, 7));
    ESP_ERROR_CHECK(lcd_move_cursor(LCD_SHIFT_LEFT));
    ESP_ERROR_CHECK(lcd_set_display(true, true, false));
    next_step();
}

// Verifica que desligar o display não apaga a DDRAM
static void test_display(void)
{
    page("04/10  Display", "n: apagar / ligar", "Texto deve voltar", "3o n: proximo teste");
    next_step();

    // O LCD não consegue mostrar instruções enquanto está desligado
    ESP_ERROR_CHECK(lcd_set_display(false, false, false));
    next_step();
    ESP_ERROR_CHECK(lcd_set_display(true, false, false));

    // Mantém a página original para verificar que o texto reaparece
    next_step();
}

// Verifica o backlight sem desligar o controlador do LCD
static void test_backlight(void)
{
    page("05/10  Backlight", "n: apagar luz", "Texto fica guardado", "n de novo: ligar");
    next_step();
    ESP_ERROR_CHECK(lcd_set_backlight(false));
    next_step();
    ESP_ERROR_CHECK(lcd_set_backlight(true));
    // Mantém o texto original para verificar que não foi apagado
    ESP_ERROR_CHECK(lcd_line(1, "Luz ligada de novo"));
    ESP_ERROR_CHECK(lcd_line(3, "n: proximo teste"));
    next_step();
}

// Verifica escrita da direita para a esquerda e reposição do entry mode
static void test_entry(void)
{
    page("06/10  Direcao", "EDCBA ->", "lcd_line: normal", "n: proximo teste");
    ESP_ERROR_CHECK(lcd_set_entry_mode(LCD_ENTRY_DECREMENT, false));
    ESP_ERROR_CHECK(lcd_set_cursor(1, 13));
    // Escreve EDCBA da direita para a esquerda, deve aparecer ABCDE
    ESP_ERROR_CHECK(lcd_write("EDCBA"));

    // lcd_line deve escrever normalmente e manter o entry mode invertido
    ESP_ERROR_CHECK(lcd_line(2, "Normal:"));
    ESP_ERROR_CHECK(lcd_set_cursor(2, 13));
    ESP_ERROR_CHECK(lcd_write("EDCBA"));
    next_step();
    ESP_ERROR_CHECK(lcd_set_entry_mode(LCD_ENTRY_INCREMENT, false));
}

// Verifica o deslocamento automático durante a escrita
static void test_auto_shift(void)
{
    // Margem para as instruções continuarem visíveis durante os 4 shifts
    page("    07/10 Auto shift", "    |", "    n: +1 estrela", "    4x, n: Home");
    ESP_ERROR_CHECK(lcd_set_cursor(1, 5));
    ESP_ERROR_CHECK(lcd_set_entry_mode(LCD_ENTRY_INCREMENT, true));
    for (unsigned i = 0; i < 4; i++) {
        next_step();
        ESP_ERROR_CHECK(lcd_write("*"));
    }
    // Mostra a próxima ação sem repor a posição do display
    ESP_ERROR_CHECK(lcd_set_entry_mode(LCD_ENTRY_INCREMENT, false));
    ESP_ERROR_CHECK(lcd_line(3, "    n: Home"));
    next_step();

    // Home repõe a posição original sem apagar as estrelas
    ESP_ERROR_CHECK(lcd_home());
    ESP_ERROR_CHECK(lcd_line(2, "Home: pos. original"));
    ESP_ERROR_CHECK(lcd_line(3, "n: proximo teste"));
    next_step();
}

// Verifica deslocamento manual do display nos dois sentidos
static void test_shift(void)
{
    // Margem para manter as instruções visíveis mesmo com o display deslocado
    page("    08/10 Shift", "    |1234567890|", "    Shift: 0", "    n: esquerda");

    // Atualiza as instruções na DDRAM sem repor o shift do display
    char line[21];
    for (unsigned i = 1; i <= 3; i++) {
        next_step();
        ESP_ERROR_CHECK(lcd_shift_display(LCD_SHIFT_LEFT));
        snprintf(line, sizeof(line), "    Shift: -%u", i);
        ESP_ERROR_CHECK(lcd_line(2, line));
    }
    ESP_ERROR_CHECK(lcd_line(3, "    n: direita"));
    for (unsigned i = 2; i >= 1; i--) {
        next_step();
        ESP_ERROR_CHECK(lcd_shift_display(LCD_SHIFT_RIGHT));
        snprintf(line, sizeof(line), "    Shift: -%u", i);
        ESP_ERROR_CHECK(lcd_line(2, line));
    }

    // Testa Home com o display ainda deslocado uma posição
    ESP_ERROR_CHECK(lcd_line(3, "    n: Home"));
    next_step();
    ESP_ERROR_CHECK(lcd_home());
    ESP_ERROR_CHECK(lcd_line(2, "Home: Shift 0"));
    ESP_ERROR_CHECK(lcd_line(3, "n: proximo teste"));
    next_step();
}

// Verifica criação e escrita de carateres personalizados
static void test_custom_chars(void)
{
    page("09/10 Carat. custom", "Coracao Seta Coracao", "", "n: proximo teste");

    // 1 bit por pixel, 5 pixels por linha e 8 linhas por caráter
    const uint8_t heart[8] = {
        0x00, 0x0A, 0x1F, 0x1F, 0x0E, 0x04, 0x00, 0x00
    };
    const uint8_t arrow[8] = {
        0x04, 0x06, 0x1F, 0x1F, 0x06, 0x04, 0x00, 0x00
    };
    ESP_ERROR_CHECK(lcd_create_char(0, heart));
    ESP_ERROR_CHECK(lcd_create_char(1, arrow));
    ESP_ERROR_CHECK(lcd_set_cursor(2, 3));
    // O código 0 é um caráter válido, não um terminador de string
    const uint8_t h = 0, a = 1;
    ESP_ERROR_CHECK(lcd_write_bytes(&h, 1));
    ESP_ERROR_CHECK(lcd_set_cursor(2, 12));
    ESP_ERROR_CHECK(lcd_write_bytes(&a, 1));
    ESP_ERROR_CHECK(lcd_set_cursor(2, 17));
    ESP_ERROR_CHECK(lcd_write_bytes(&h, 1));
    next_step();
}

// Verifica libertação dos recursos, reinicialização e escrita contínua
static void test_reinit(i2c_master_bus_handle_t *bus, const lcd_config_t *config)
{
    page("10/10  Reinit", "n: deinit + init", "Deve voltar a ligar", "");
    next_step();
    i2c_master_bus_handle_t previous_bus = *bus;
    ESP_ERROR_CHECK(lcd_deinit());
    ESP_ERROR_CHECK(*bus == previous_bus ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(lcd_clear() == ESP_ERR_INVALID_STATE ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(lcd_init(bus, NULL, config));
    ESP_ERROR_CHECK(*bus == previous_bus ? ESP_OK : ESP_FAIL);

    page("10/10  Contador", "Reinit OK", "", "n: repetir testes");
    unsigned n = 0;
    while (1) {
        char line[21];
        snprintf(line, sizeof(line), "Counter: %u", n++);
        ESP_ERROR_CHECK(lcd_line(2, line));

        // Atualiza a cada segundo, mas continua a aceitar input
        TickType_t start = xTaskGetTickCount();
        while (xTaskGetTickCount() - start < pdMS_TO_TICKS(1000)) {
            if (next_pressed()) return;
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}

void app_main(void)
{
    // Configura stdin para ler teclas sem bloquear a task
    int flags = fcntl(STDIN_FILENO, F_GETFL);
    ESP_ERROR_CHECK(flags < 0 || fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK) < 0
          ? ESP_FAIL : ESP_OK);

    // Config do bus partilhado (o primeiro driver a inicializar cria-o)
    i2c_master_bus_handle_t bus = NULL;
    i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0, .sda_io_num = GPIO_NUM_6, .scl_io_num = GPIO_NUM_7,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true
    };
    lcd_config_t config = lcd_default_config();
    ESP_ERROR_CHECK(lcd_init(&bus, &bus_config, &config));

    // Todos os testes são guiados pelo LCD, só é preciso carregar em n
    while (1) {
        page("SEA - LCD 20x4", "10 testes guiados", "Olha para o LCD", "n: comecar");
        next_step();
        test_invalid_args();
        test_text();
        test_cursor();
        test_display();
        test_backlight();
        test_entry();
        test_auto_shift();
        test_shift();
        test_custom_chars();
        test_reinit(&bus, &config);
    }
}
