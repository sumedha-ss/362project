#ifndef GAME_H
#define GAME_H

#define GAME_TICK_MS 16   /* ~60 Hz */

/* Call once after the LCD, joystick, speaker and I2C are initialised. */
void game_init(void);

/* Advance the game by one frame: read input, run physics, redraw. */
void game_tick(void);

#endif
