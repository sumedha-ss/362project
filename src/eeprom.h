#ifndef EEPROM_H
#define EEPROM_H

#include <stdint.h>
#include <stdbool.h>
#include "pins.h"   // EEPROM_I2C, EEPROM_I2C_SDA, EEPROM_I2C_SCL

// EEPROM Characteristics (24AA32 / 24LC32 from the lab kit)
#define EEPROM_ADDR 0x50u        // A2-0 = 0 -> 7 bit address
#define EEPROM_BAUD_HZ 400000u   // 400 kHz fast mode
#define EEPROM_PAGE_SIZE 32u     // 32 bytes
#define EEPROM_TIMEOUT_US 20000u // give up instead of hanging if the chip is missing

// Golf Game Data Storage (one 32-byte page at address 0)
#define GOLF_SAVE_ADDR 0x0000u
#define GOLF_MAX_HOLES 8u
#define VALID_GOLF_DATA0 'G'
#define VALID_GOLF_DATA1 'F'

typedef struct {
    char valid[2];                       // GF if valid data
    uint8_t games_played;                // total number of rounds completed
    uint8_t best_stroke[GOLF_MAX_HOLES]; // best strokes per hole, 0 = never finished
    uint8_t best_round;                  // fewest total strokes for a full round, 0 = none
    uint8_t last_round;                  // total strokes of the most recent round, 0 = none
} golf_save_t;

_Static_assert(sizeof(golf_save_t) <= EEPROM_PAGE_SIZE, "save must fit in one EEPROM page");

void init_i2c(void);
bool eeprom_write(uint16_t loc, const char *data, uint8_t len);
bool eeprom_read(uint16_t loc, char data[], uint8_t len);

// High level save helpers used by the game
void golf_load_save(golf_save_t *out);
void golf_store_save(const golf_save_t *save);
void golf_clear_save(golf_save_t *out);
void golf_record_hole_score(uint8_t hole_num, uint8_t strokes, bool round_done);

#endif
