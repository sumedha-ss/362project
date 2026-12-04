#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"

#include "lcd.h"
#include "joystick.h"
#include "eeprom.h"
#include "speaker.h"

extern void game_init(void);
extern void game_run(void);

void delay_ms(uint32_t ms)
{
    sleep_ms(ms);
}

int main(void)
{
    stdio_init_all();
    lcd_init();
    joystick_init();
    init_i2c();

    game_init();

    game_run();

    return 0;
}