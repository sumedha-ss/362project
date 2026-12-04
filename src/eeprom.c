#include "eeprom.h"
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"


//-----------------------------------------------------------------------------

static i2c_inst_t *get_eeprom_i2c_inst(void)
{
    return EEPROM_I2C;
}

/* I2C setup: I2C0, 400 kHz, GPIO28 SDA and GPIO29 SCL, pull-ups for open-drain bus. EEPROM address is 0x50 (7-bit). */
void init_i2c(void)
{
    i2c_inst_t *i2c = get_eeprom_i2c_inst();

    // Initialise I2C
    i2c_init(i2c, EEPROM_BAUD_HZ);
    // Set GPIO Pins
    gpio_set_function(EEPROM_I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(EEPROM_I2C_SCL, GPIO_FUNC_I2C);

    // Use external pull-ups (2k-4.7k to 3.3V) on SDA/SCL; the internal pull-ups
    // are left on too so the bus idles high even if they are missing.
    gpio_pull_up(EEPROM_I2C_SDA);
    gpio_pull_up(EEPROM_I2C_SCL);
}

// Wait for the internal write cycle to finish: the chip NAKs its address
// until it is done (ACK polling, datasheet section 7.0). Max ~5 ms.
/* I2C ACK polling: EEPROM may NACK during its internal write cycle; retry with bounded timeout. */
static void eeprom_wait_ready(i2c_inst_t *i2c)
{
    uint8_t dummy;
    for (int i = 0; i < 20; i++)
    {
        if (i2c_read_timeout_us(i2c, EEPROM_ADDR, &dummy, 1, false, 1000) == 1)
        {
            return;
        }
        sleep_us(500);
    }
}

/* I2C write: enforce 32-byte page boundary; send two-byte memory address followed by payload in one transaction. */
bool eeprom_write(uint16_t loc, const char *data, uint8_t len)
{
    if (len == 0u || data == NULL)
    {
        return false;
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

    // 16-bit memory address (high byte, low byte) followed by the data
    uint8_t pgbuf[2u + EEPROM_PAGE_SIZE];
    pgbuf[0] = (uint8_t)((loc >> 8) & 0xFFu); // high byte
    pgbuf[1] = (uint8_t)(loc & 0xFFu);        // low byte
    memcpy(&pgbuf[2], data, len);

    // Error if negative num / short write
    int ret = i2c_write_timeout_us(i2c, EEPROM_ADDR, pgbuf, (size_t)(2u + len), false, EEPROM_TIMEOUT_US);
    if (ret != (int)(2u + len))
    {
        printf("EEPROM write error at 0x%04x (%d)\n", loc, ret);
        return false;
    }

    eeprom_wait_ready(i2c);
    return true;
}

/* I2C random read: send memory address without STOP, then repeated START and read payload; timeouts avoid hanging. */
bool eeprom_read(uint16_t loc, char data[], uint8_t len)
{
    if (len == 0u || data == NULL)
    {
        return false;
    }

    i2c_inst_t *i2c = get_eeprom_i2c_inst();

    // target memory address
    uint8_t addr_buf[2] = {(uint8_t)((loc >> 8) & 0xFFu), (uint8_t)(loc & 0xFFu)};

    // write the address, then repeated start (nostop = true) into the read
    int w_ret = i2c_write_timeout_us(i2c, EEPROM_ADDR, addr_buf, 2, true, EEPROM_TIMEOUT_US);
    if (w_ret != 2)
    {
        printf("EEPROM address error at 0x%04x (%d)\n", loc, w_ret);
        memset(data, 0, len);
        return false;
    }

    // read from EEPROM into data
    int r_ret = i2c_read_timeout_us(i2c, EEPROM_ADDR, (uint8_t *)data, len, false, EEPROM_TIMEOUT_US);
    if (r_ret != (int)len)
    {
        printf("EEPROM read error at 0x%04x (%d)\n", loc, r_ret);
        memset(data, 0, len);
        return false;
    }
    return true;
}

/* EEPROM application: reset score data and store GF validity marker. */
void golf_clear_save(golf_save_t *out)
{
    golf_save_t blank;
    memset(&blank, 0, sizeof(blank));
    blank.valid[0] = VALID_GOLF_DATA0;
    blank.valid[1] = VALID_GOLF_DATA1;
    golf_store_save(&blank);
    if (out != NULL)
    {
        *out = blank;
    }
}

/* EEPROM application: load saved statistics; invalid marker means initialize blank RAM data. */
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

/* EEPROM application: serialize score structure into one 32-byte page at address zero. */
void golf_store_save(const golf_save_t *save)
{
    if (save == NULL)
    {
        return;
    }
    char raw[EEPROM_PAGE_SIZE];
    memset(raw, 0, sizeof(raw));
    memcpy(raw, save, sizeof(*save));
    eeprom_write(GOLF_SAVE_ADDR, raw, EEPROM_PAGE_SIZE);
}

/* Optional score helper; game.c also updates its RAM save and calls golf_store_save directly. */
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

    golf_store_save(&save);
}
