#ifndef JOYSTICK_H
#define JOYSTICK_H
#include <stdint.h>
#include <stdbool.h>
void joystick_init(void);
void joystick_calibrate(void);
uint16_t adc_read_x(void);
uint16_t adc_read_y(void);
bool button_down(void);
#endif
