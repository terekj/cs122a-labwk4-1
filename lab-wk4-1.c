#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"

uint8_t count = 0b0000;

void disp_val(uint8_t val) {
    const uint32_t mask_leds = (1 << 2) | (1 << 3) | (1 << 4) | (1 << 5);

    uint32_t reversed_val = 0;
    if (val & 0x01) {
        reversed_val |= (1 << 3);
    }
    if (val & 0x02) {
        reversed_val |= (1 << 2);
    }
    if (val & 0x04) {
        reversed_val |= (1 << 1); 
    }
    if (val & 0x08) {
        reversed_val |= (1 << 0);
    }

    uint32_t final_value = (reversed_val << 2);
    gpio_put_masked(mask_leds, final_value);
}

long map(long x, long in_min, long in_max, long out_min, long out_max) {
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

enum states {SM_Start, SM_s0, SM_s1, SM_s2} state; 

bool Tick(struct repeating_timer *t) {
    bool left_btn = gpio_get(6);
    bool right_btn = gpio_get(7);

    // printf("Btns - Left(6): %d, Right(7): %d | ", left_btn, right_btn);
    switch(state) {
        case SM_Start:
            state = SM_s0;
            break;
        case SM_s0:
            if (!left_btn && right_btn) {
                state = SM_s1;
                if (count < 15) count++;
            } else if (left_btn && !right_btn) {
                state = SM_s2;
                if (count > 0) count--;
            }
            break;
        case SM_s1:
            if (right_btn) {
                state = SM_s1;
                if (count < 15) count++;
            } else {
                state = SM_s0;
            }
            break;
        case SM_s2:
            if (left_btn) {
                state = SM_s2;
                if (count > 0) count--; 
            } else {
                state = SM_s0;
            }
            break;
    }
    switch (state) {
        case SM_Start:
            printf("Lab 4 started!");
            break;
        case SM_s0:
            // printf("STATE 0 count: %u\n", count);
            disp_val(count);
            break;
        case SM_s1:
            // printf("STATE 1 count: %u\n", count);
            disp_val(count);
            break;
        case SM_s2:
            // printf("STATE 2 count: %u\n", count);
            disp_val(count);
            break;
        default:
            break;
    }
    return true;
}

int main()
{
    stdio_init_all();

    uint32_t mask_output = (1 << 2) | (1 << 3) | (1 << 4) | (1 << 5); 
    gpio_init_mask(mask_output);
    gpio_set_dir_out_masked(mask_output);

    gpio_init(6);
    gpio_init(7);
    gpio_set_dir(6, GPIO_IN);
    gpio_set_dir(7, GPIO_IN);
    
    gpio_pull_down(6);
    gpio_pull_down(7);

    adc_init();
    adc_gpio_init(26);
    adc_select_input(0);


    printf("Everything set up!");

    struct repeating_timer timer;
    add_repeating_timer_ms(-500, Tick, NULL, &timer);

    while (true) {
        // printf("running loop\n");
        // Ex 1 
        // if (gpio_get(6)) {
        //     printf("left button pressed!");
        //     if (count > 0) count--;
        // }
        // if (gpio_get(7)) {
        //     printf("right button pressed!");
        //     if (count < 15) count++;
        // }
        
        long raw = adc_read();
        int mapped = map(raw, 0, 4095, 0, 15);
        count = mapped;

        printf("count, %i\n", count);

        disp_val(count);
        sleep_ms(100);
    }
}