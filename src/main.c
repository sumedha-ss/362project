/*
 * Lets Go Golfing - ECE 362 final project
 *
 *   SPI : TFT LCD (lcd.c)
 *   ADC : joystick aim + power (joystick.c)
 *   PWM : speaker sound effects (speaker.c)
 *   I2C : EEPROM save data (eeprom.c)
 *
 * Pin assignments are in pins.h.
 */
#include <stdio.h>
#include "pico/stdlib.h"

#include "lcd.h"
#include "joystick.h"
#include "speaker.h"
#include "eeprom.h"
#include "game.h"

int main(void)
{
    stdio_init_all();

    /* PERIPHERAL STARTUP: SPI LCD, ADC joystick/GPIO button, PWM speaker/timer, then I2C EEPROM. */
    lcd_init();        // SPI
    joystick_init();   // ADC + button (leave the stick centered while it calibrates)
    speaker_init();    // PWM
    init_i2c();        // I2C EEPROM

    printf("Lets Go Golfing started\n");

    game_init();

    /* TIMER: absolute deadlines pace game ticks at nominal 16 ms; slow frames are not replayed. */
    absolute_time_t next = get_absolute_time();
    for (;;) {
        game_tick();

        // fixed ~60 Hz frame rate; if a frame ran long, don't try to catch up
        next = delayed_by_ms(next, GAME_TICK_MS);
        if (absolute_time_diff_us(get_absolute_time(), next) < 0)
            next = get_absolute_time();
        sleep_until(next);
    }
}
