#include <stdio.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"

// =====================
//  Pin assignments (Slave Pico)
// =====================
//  LEDs : GPIO 2, 3, 4, 5
//
//  SPI0 slave:
//    SCK  -> GPIO 18  (from master)
//    MOSI -> GPIO 19  (from master)
//    CS   -> GPIO 17  (default for spi0; using gpio_set_function lets the
//                       hardware do CS edge detection automatically, so we
//                       can leave SSPCLKOUT phase in mode 0)
//
//  We don't drive MISO since master doesn't read back.
// =====================

#define LED_MASK ((1u << 2) | (1u << 3) | (1u << 4) | (1u << 5))

#define SPI_PORT spi0
#define PIN_SCK  18
#define PIN_MOSI 19
#define PIN_CS   17

// Same convention as master: bit 0 of nibble -> leftmost LED.
static void disp_val(uint8_t val) {
    uint32_t reversed_val = 0;
    if (val & 0x01) reversed_val |= (1u << 3);
    if (val & 0x02) reversed_val |= (1u << 2);
    if (val & 0x04) reversed_val |= (1u << 1);
    if (val & 0x08) reversed_val |= (1u << 0);
    uint32_t final_value = (reversed_val << 2);
    gpio_put_masked(LED_MASK, final_value);
}

int main() {
    stdio_init_all();

    // LEDs
    gpio_init_mask(LED_MASK);
    gpio_set_dir_out_masked(LED_MASK);

    // SPI slave init
    spi_init(SPI_PORT, 1 * 1000 * 1000);
    spi_set_slave(SPI_PORT, true);
    gpio_set_function(PIN_SCK,  GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(PIN_CS,   GPIO_FUNC_SPI);

    printf("Slave ready\n");

    while (true) {
        if (spi_is_readable(SPI_PORT)) {
            uint8_t rx = 0;
            spi_read_blocking(SPI_PORT, 0, &rx, 1);
            disp_val(rx & 0xF);
            // printf("rx=0x%02X\n", rx);
        }
    }
}