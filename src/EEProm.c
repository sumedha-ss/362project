#include "eeprom.h"
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"


//-----------------------------------------------------------------------------

static i2c_inst_t *get_eeprom_i2c_inst(void) 
{
    if ((EEPROM_I2C_SDA % 4u) == 0u || (EEPROM_I2C_SDA % 4u) == 1u)
    {
        return i2c0;
    }
    return i2c1;
}

void init_i2c(void)
{
    i2c_inst_t *i2c = get_eeprom_i2c_inst();

    // Initialise I2C
    i2c_init(i2c, EEPROM_BAUD_HZ);
    // Set GPIO Pins
    gpio_set_function(EEPROM_I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(EEPROM_I2C_SCL, GPIO_FUNC_I2C);

    // For External 2k Resistors
    gpio_disable_pulls(EEPROM_I2C_SDA);
    gpio_disable_pulls(EEPROM_I2C_SCL);
}

void eeprom_write(uint16_t loc, const char *data, uint8_t len)
{
    if (len == 0u || data == NULL)
    {
        return;
    }
    if (len > EEPROM_PAGE_SIZE)
    {
        len = EEPROM_PAGE_SIZE;
    }

    // Help prevent wrap arounds, keep on page
    uint8_t page_offset = (uint8_t)(loc % EEPROM_PAGE_SIZE);
    if ((uint16_t)page_offset + len > EEPROM_PAGE_SIZE)
    {
        len = (uint8_t)(EEPROM_PAGE_SIZE - page_offset);
    }

    i2c_inst_t *i2c = get_eeprom_i2c_inst();

    // data to send to memory address split up into 2 16bit address
    uint8_t pgbuf[2u + EEPROM_PAGE_SIZE];
    pgbuf[0] = (uint8_t)((loc >> 8) & 0xFFu); // high byte
    pgbuf[1] = (uint8_t)(loc & 0xFFU); // low byte
    memcpy(&pgbuf[2], data, len);

    // Error if negative num
    int ret = i2c_write_blocking(i2c, EEPROM_ADDR, pgbuf, (size_t)(2u + len), false);
    if (ret < 0)
    {
        printf("EEPROM write error at 0x%04x\n", loc);
        return;
    }

    busy_wait_ms(5);
}

void eeprom_read(uint16_t loc, char data[], uint8_t len)
{
    if (len == 0u || data == NULL)
    {
        return;
    }
    if (len > EEPROM_PAGE_SIZE)
    {
        len = EEPROM_PAGE_SIZE;
    }

    i2c_inst_t *i2c = get_eeprom_i2c_inst();

    // target memory address 
    uint8_t addr_buf[2] = {(uint8_t)((loc >> 8) & 0xFFu), (uint8_t)(loc & 0xFFu)};

    // repeated start for 2 bytes
    int w_ret = i2c_write_blocking(i2c, EEPROM_ADDR, addr_buf, 2, true);
    if (w_ret != 2) 
    {
        printf("EEPROM address error at 0x%04x\n", loc);
        memset(data, 0, len);
        return;
    }

    // read from EEPROM into data
    int r_ret = i2c_read_blocking(i2c, EEPROM_ADDR, (uint8_t *)data, len, false);
    if (r_ret < 0)
    {
        printf("EEPROM read error at 0x%04x\n", loc);
        memset(data, 0, len);
    }
}

void golf_load_save(golf_save_t *out)
{
    if (out == NULL)
    {
        return;
    }

    char raw[EEPROM_PAGE_SIZE];
    eeprom_read(GOLF_SAVE_ADDR, raw, EEPROM_PAGE_SIZE);

    // if data not equal 'GF' then get clean default save state
    memcpy(out, raw, sizeof(golf_save_t));
    if (out->valid[0] != VALID_GOLF_DATA0 || out->valid[1] != VALID_GOLF_DATA1)
    {
        memset(out, 0, sizeof(*out));
        out->valid[0] = VALID_GOLF_DATA0;
        out->valid[1] = VALID_GOLF_DATA1;
    }
}

void golf_record_hole_score(uint8_t hole_num, uint8_t strokes, bool round_done)
{
    if (hole_num >= GOLF_MAX_HOLES || strokes == 0u)
    {
        return;
    }

    golf_save_t save;
    golf_load_save(&save);

    if (save.best_stroke[hole_num] == 0u || strokes < save.best_stroke[hole_num])
    {
        save.best_stroke[hole_num] = strokes;
    }
    if (round_done && save.games_played < 255u)
    {
        save.games_played++;
    }

    char raw[EEPROM_PAGE_SIZE];
    memset(raw, 0, sizeof(raw));
    memcpy(raw, &save, sizeof(save));
    eeprom_write(GOLF_SAVE_ADDR, raw, EEPROM_PAGE_SIZE);
}
