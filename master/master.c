#include <stdio.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/spi.h"

// =====================
//  Pin assignments
// =====================
//  Master LEDs: GPIO 2, 3, 4, 5  (4 LEDs)
//  DIP switch : GPIO 6           (selects animation)
//  Pot (ADC0) : GPIO 26
//
//  SPI0:
//    SCK  -> GPIO 18
//    MOSI -> GPIO 19
//    CS for FPGA      -> GPIO 16  (manual GPIO_OUT)
//    CS for slave Pico-> GPIO 17  (manual GPIO_OUT)
// =====================

#define LED_MASK   ((1u << 2) | (1u << 3) | (1u << 4) | (1u << 5))
#define DIP_PIN    6
#define POT_PIN    26

#define SPI_PORT    spi0
#define PIN_SCK     18
#define PIN_MOSI    19
#define PIN_CS_FPGA 16
#define PIN_CS_PICO 17

// =====================
//  Shared state between SMs (volatile: written and read from different
//  timer callbacks)
// =====================
static volatile int32_t  period_ms = 500;   // pot SM writes,  SPI/LED SMs read
static volatile uint8_t  anim      = 0;     // DIP SM writes,  SPI SM reads
static volatile uint16_t pattern   = 0;     // SPI SM writes,  LED SM reads

static struct repeating_timer pot_timer;
static struct repeating_timer dip_timer;
static struct repeating_timer spi_timer;
static struct repeating_timer led_timer;

static bool PotTick(struct repeating_timer *t);
static bool DipTick(struct repeating_timer *t);
static bool SpiTick(struct repeating_timer *t);
static bool LedTick(struct repeating_timer *t);

static long map_l(long x, long in_min, long in_max, long out_min, long out_max) {
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

// bit 0 of nibble -> leftmost LED (same trick as lab 4)
static void disp_val(uint8_t val) {
    uint32_t reversed_val = 0;
    if (val & 0x01) reversed_val |= (1u << 3);
    if (val & 0x02) reversed_val |= (1u << 2);
    if (val & 0x04) reversed_val |= (1u << 1);
    if (val & 0x08) reversed_val |= (1u << 0);
    uint32_t final_value = (reversed_val << 2);
    gpio_put_masked(LED_MASK, final_value);
}

// 12-bit pattern: bit 0 = leftmost master LED, bit 11 = rightmost slave LED
// anim 0: chase across all 12   anim 1: alternating blink
static uint16_t compute_pattern(uint8_t a, uint32_t frame) {
    if (a == 0) {
        return (uint16_t)(1u << (frame % 12));
    } else {
        return (frame & 1) ? 0xAAA : 0x555;
    }
}

static void spi_send_to(uint cs_pin, uint8_t data) {
    gpio_put(cs_pin, 0);
    spi_write_blocking(SPI_PORT, &data, 1);
    gpio_put(cs_pin, 1);
}

// =====================
//  SM 1: Potentiometer reader (50ms tick)
//  Reads ADC, maps to 100..1000ms, re-arms the SPI/LED timers when the
//  speed changes.
// =====================
enum pot_states { POT_Start, POT_Read } pot_state;

static int32_t read_period_ms(void) {
    uint16_t raw = adc_read();              // 0..4095
    long step = map_l(raw, 0, 4095, 0, 9);  // 0..9
    if (step < 0) step = 0;
    if (step > 9) step = 9;
    // step 0 -> 100ms (fastest), step 9 -> 1000ms (slowest)
    return (int32_t)((step + 1) * 100);
}

static bool PotTick(struct repeating_timer *t) {
    switch (pot_state) {
        case POT_Start:
            pot_state = POT_Read;
            break;
        case POT_Read:
            // stay
            break;
    }

    switch (pot_state) {
        case POT_Start:
            break;
        case POT_Read: {
            int32_t new_period = read_period_ms();
            if (new_period != period_ms) {
                period_ms = new_period;
                cancel_repeating_timer(&spi_timer);
                cancel_repeating_timer(&led_timer);
                add_repeating_timer_ms(-period_ms, SpiTick, NULL, &spi_timer);
                add_repeating_timer_ms(-period_ms, LedTick, NULL, &led_timer);
            }
            break;
        }
    }
    return true;
}

// =====================
//  SM 2: DIP switch reader (50ms tick)
//  Updates `anim`.
// =====================
enum dip_states { DIP_Start, DIP_Off, DIP_On } dip_state;

static bool DipTick(struct repeating_timer *t) {
    bool dip = gpio_get(DIP_PIN);

    switch (dip_state) {
        case DIP_Start:
            dip_state = dip ? DIP_On : DIP_Off;
            break;
        case DIP_Off:
            if (dip) dip_state = DIP_On;
            break;
        case DIP_On:
            if (!dip) dip_state = DIP_Off;
            break;
    }

    switch (dip_state) {
        case DIP_Start:
            break;
        case DIP_Off:
            anim = 0;
            break;
        case DIP_On:
            anim = 1;
            break;
    }
    return true;
}

// =====================
//  SM 3: SPI sender (period_ms tick — one tick = one animation frame)
//  Owns the frame counter, computes the 12-bit pattern, and ships the
//  upper two nibbles to FPGA and slave Pico.
// =====================
enum spi_states { SPI_Start, SPI_Send } spi_state;
static uint32_t frame = 0;

static bool SpiTick(struct repeating_timer *t) {
    switch (spi_state) {
        case SPI_Start:
            spi_state = SPI_Send;
            break;
        case SPI_Send:
            // stay
            break;
    }

    switch (spi_state) {
        case SPI_Start:
            break;
        case SPI_Send: {
            // Advance frame, compute pattern, publish for LED SM.
            frame++;
            pattern = compute_pattern(anim, frame);

            uint8_t fpga_nib = (pattern >> 4) & 0xF;
            uint8_t pico_nib = (pattern >> 8) & 0xF;
            spi_send_to(PIN_CS_FPGA, fpga_nib);
            spi_send_to(PIN_CS_PICO, pico_nib);
            break;
        }
    }
    return true;
}

// =====================
//  SM 4: LED output (period_ms tick)
//  Reads the shared pattern and displays the master's nibble [3:0].
// =====================
enum led_states { LED_Start, LED_Show } led_state;

static bool LedTick(struct repeating_timer *t) {
    switch (led_state) {
        case LED_Start:
            led_state = LED_Show;
            break;
        case LED_Show:
            // stay
            break;
    }

    switch (led_state) {
        case LED_Start:
            break;
        case LED_Show: {
            uint8_t master_nib = pattern & 0xF;
            disp_val(master_nib);
            break;
        }
    }
    return true;
}

// =====================
//  main
// =====================
int main() {
    stdio_init_all();

    // LEDs
    gpio_init_mask(LED_MASK);
    gpio_set_dir_out_masked(LED_MASK);

    // DIP switch
    gpio_init(DIP_PIN);
    gpio_set_dir(DIP_PIN, GPIO_IN);
    gpio_pull_down(DIP_PIN);

    // ADC
    adc_init();
    adc_gpio_init(POT_PIN);
    adc_select_input(0);

    // SPI master
    spi_init(SPI_PORT, 1 * 1000 * 1000);
    gpio_set_function(PIN_SCK,  GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);

    // Manual CS lines, idle high.
    gpio_init(PIN_CS_FPGA);
    gpio_set_dir(PIN_CS_FPGA, GPIO_OUT);
    gpio_put(PIN_CS_FPGA, 1);
    gpio_init(PIN_CS_PICO);
    gpio_set_dir(PIN_CS_PICO, GPIO_OUT);
    gpio_put(PIN_CS_PICO, 1);

    // Init SM states
    pot_state = POT_Start;
    dip_state = DIP_Start;
    spi_state = SPI_Start;
    led_state = LED_Start;

    period_ms = read_period_ms();

    // 4 timers, one per SM.
    add_repeating_timer_ms(-50,        PotTick, NULL, &pot_timer);
    add_repeating_timer_ms(-50,        DipTick, NULL, &dip_timer);
    add_repeating_timer_ms(-period_ms, SpiTick, NULL, &spi_timer);
    add_repeating_timer_ms(-period_ms, LedTick, NULL, &led_timer);

    printf("Master ready, period=%ldms\n", period_ms);

    while (true) {
        tight_loop_contents();
    }
}