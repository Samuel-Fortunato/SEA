#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <errno.h>
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/gpio.h"
#include "driver/spi_common.h"
#include "driver/sdspi_host.h"

// Provisional wiring for an isolated SPI SD card test.
static const gpio_num_t PIN_MOSI = GPIO_NUM_18;
static const gpio_num_t PIN_MISO = GPIO_NUM_19;
static const gpio_num_t PIN_SCLK = GPIO_NUM_20;
static const gpio_num_t PIN_CS   = GPIO_NUM_21;
#define MOUNT "/sdcard"

void app_main(void)
{
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    spi_bus_config_t bus = {
        .mosi_io_num = PIN_MOSI, .miso_io_num = PIN_MISO,
        .sclk_io_num = PIN_SCLK, .quadwp_io_num = GPIO_NUM_NC, .quadhd_io_num = GPIO_NUM_NC,
        .max_transfer_sz = 4000
    };
    ESP_ERROR_CHECK(spi_bus_initialize(host.slot, &bus, SPI_DMA_CH_AUTO));
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = PIN_CS;
    slot.host_id = host.slot;
    esp_vfs_fat_sdmmc_mount_config_t cfg = {
        .format_if_mount_failed = false, .max_files = 2,
        .allocation_unit_size = 16 * 1024
    };
    sdmmc_card_t *card;
    ESP_ERROR_CHECK(esp_vfs_fat_sdspi_mount(MOUNT, &host, &slot, &cfg, &card));
    sdmmc_card_print_info(stdout, card);

    // Append a test record, preserving other files and previous records.
    const char *path = MOUNT "/sea_test.txt";
    const char *message = "SEA SD test OK\n";
    FILE *f = fopen(path, "a+");
    if (!f) {
        printf("Open failed: %s\n", strerror(errno));
    } else {
        int ok = fseek(f, 0, SEEK_END) == 0;
        long pos = ftell(f);
        ok = ok && pos >= 0 && fputs(message, f) >= 0 && fflush(f) == 0;
        if (fclose(f) != 0) ok = 0;
        char line[64] = {0};
        f = fopen(path, "r");
        ok = ok && f && fseek(f, pos, SEEK_SET) == 0
            && fgets(line, sizeof(line), f) && strcmp(line, message) == 0;
        if (f) fclose(f);
        printf("Readback: %sResult: %s\n", line, ok ? "PASS" : "FAIL");
    }
    esp_vfs_fat_sdcard_unmount(MOUNT, card);
    spi_bus_free(host.slot);
    puts("SD unmounted");
}
