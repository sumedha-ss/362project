#ifndef PINS_H
#define PINS_H
/*
 * Every GPIO the game uses, in one place: ECE 362 Proton board (RP2350B)
 * on the breadboard. Change a number here and rebuild if you wire differently.
 */
#include "pico.h"

/* ---- TFT LCD (ILI9341) on SPI1 ---- */
/* CHECKOFF: SPI1 pin mapping; CS, DC and reset are ordinary GPIO outputs. */
#define LCD_SPI        spi1
#define LCD_SPI_HZ     24000000u   /* actual rate ends up ~18.75 MHz; lower if the screen glitches */
#define LCD_PIN_SCK    10   /* SPI1 SCK -> LCD SCK         */
#define LCD_PIN_MOSI   11   /* SPI1 TX  -> LCD SDI (MOSI)  */
#define LCD_PIN_MISO   12   /* SPI1 RX  <- LCD SDO (MISO)  */
#define LCD_PIN_CS     13   /* GPIO     -> LCD CS          */
#define LCD_PIN_DC     14   /* GPIO     -> LCD DC/RS       */
#define LCD_PIN_RST    15   /* GPIO     -> LCD RESET       */
                            /* LCD LED  -> power           */

/* ---- Speaker: PWM pin -> 1k -> NPN base, speaker on collector ---- */
/* CHECKOFF: PWM speaker output. */
#define SPEAKER_PIN    16   /* PWM slice 0, channel A */

/* ---- Joystick: power it from 3.3 V, NOT 5 V (ADC pins are not 5 V tolerant) ---- */
/* CHECKOFF: GPIO button and ADC input mapping. */
#define JOY_PIN_BUTTON 38   /* SW, active low, internal pull-up */
#define JOY_PIN_X      40   /* VRx -> ADC0 */
#define JOY_PIN_Y      41   /* VRy -> ADC1 */

/* ---- EEPROM (24AA32 / 24LC32) on I2C0 ---- */
/* CHECKOFF: I2C0 pin mapping. */
#define EEPROM_I2C       i2c0
#define EEPROM_I2C_SDA   28   /* I2C0 SDA */
#define EEPROM_I2C_SCL   29   /* I2C0 SCL */

#endif
