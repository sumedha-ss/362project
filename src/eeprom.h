#ifndef EEPROM_H
#define EEPROM_H

#include <stdint.h>
#include <stdbool.h>

// SDA GPIO28
#define EEPROM_I2C_SDA 28
// SCL GPIO29
#define EEPROM_I2C_SCL 29

// EEPROM Characteristics
#define EEPROM_ADDR 0x50u // A2-0 = 0 -> 7 bit address
#define EEPROM_BAUD_HZ 400000u // Place Holder rn (400 kHz)
#define EEPROM_PAGE_SIZE 32u // 32 bytes

// Golf Game Data Storage
#define GOLF_SAVE_ADDR 0x0000u 
#define GOLF_MAX_HOLES 8u
#define VALID_GOLF_DATA0 'G'
#define VALID_GOLF_DATA1 'F'

typedef struct {
    char valid[2]; // GF if valid data
    uint8_t games_played; // total number games completed/played
    uint8_t best_stroke[GOLF_MAX_HOLES]; // best strokes per hole 
} golf_save_t;

void init_i2c(void);
void eeprom_write(uint16_t loc, const char *data, uint8_t len);
void eeprom_read(uint16_t loc, char data[], uint8_t len);
void golf_load_save(golf_save_t *out);
void golf_record_hole_score(uint8_t hole_num, uint8_t strokes, bool round_done);

#endif
