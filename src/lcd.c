/*
 * lcd.c - ILI9341 240x320 TFT driver over SPI (used in landscape, 320x240).
 * Colors are RGB565.
 */
#include "lcd.h"
#include "pins.h"
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include <stdlib.h>
#include <stddef.h>

#define W LCD_W
#define H LCD_H

/* SPI: CS low selects the LCD; DC low means command, DC high means data. Blocking SPI sends bytes before returning. */
static void command(uint8_t cmd, const uint8_t *data, size_t n)
{
    gpio_put(LCD_PIN_CS, 0);
    gpio_put(LCD_PIN_DC, 0);
    spi_write_blocking(LCD_SPI, &cmd, 1);
    if (n) { gpio_put(LCD_PIN_DC, 1); spi_write_blocking(LCD_SPI, data, n); }
    gpio_put(LCD_PIN_CS, 1);
}

#define CMD(c, ...) do { static const uint8_t d_[] = { __VA_ARGS__ }; command((c), d_, sizeof d_); } while (0)

/* SPI setup: SPI1, requested 24 MHz, 8-bit frames, mode 0 (CPOL=0, CPHA=0), MSB first. GPIO10/11/12 are SCK/TX/RX; CS/DC/reset are software GPIO outputs. */
void lcd_init(void)
{
    spi_init(LCD_SPI, LCD_SPI_HZ);
    spi_set_format(LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(LCD_PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(LCD_PIN_MOSI, GPIO_FUNC_SPI);
    if (LCD_PIN_MISO >= 0) gpio_set_function(LCD_PIN_MISO, GPIO_FUNC_SPI);

    const uint pins[] = { LCD_PIN_CS, LCD_PIN_DC, LCD_PIN_RST };
    for (unsigned i = 0; i < 3; i++) {
        gpio_init(pins[i]);
        gpio_put(pins[i], 1);
        gpio_set_dir(pins[i], GPIO_OUT);
    }

    // hardware reset, then software reset
    gpio_put(LCD_PIN_RST, 0); sleep_ms(20);
    gpio_put(LCD_PIN_RST, 1); sleep_ms(120);
    command(0x01, NULL, 0); sleep_ms(150);

    /* LCD controller configuration: power, orientation and RGB565 format; sleep-out and display-on complete initialization. */
    command(0x28, NULL, 0);                    // display off
    CMD(0xCF, 0x00, 0xC1, 0x30);               // power control B
    CMD(0xED, 0x64, 0x03, 0x12, 0x81);         // power on sequence
    CMD(0xE8, 0x85, 0x00, 0x78);               // driver timing A
    CMD(0xCB, 0x39, 0x2C, 0x00, 0x34, 0x02);   // power control A
    CMD(0xF7, 0x20);                           // pump ratio
    CMD(0xEA, 0x00, 0x00);                     // driver timing B
    CMD(0xC0, 0x23);                           // power control 1
    CMD(0xC1, 0x10);                           // power control 2
    CMD(0xC5, 0x3E, 0x28);                     // VCOM 1
    CMD(0xC7, 0x86);                           // VCOM 2
    CMD(0x36, 0x28);                           // MADCTL: landscape (MV), BGR panel
    CMD(0x3A, 0x55);                           // 16 bits/pixel
    CMD(0xB1, 0x00, 0x18);                     // frame rate
    CMD(0xB6, 0x08, 0x82, 0x27);               // display function control
    command(0x11, NULL, 0); sleep_ms(120);     // sleep out
    command(0x29, NULL, 0); sleep_ms(20);      // display on

    lcd_fill_rect(0, 0, W, H, 0);
}

// Set the drawing window and leave CS low / DC high, ready for pixel data
/* SPI addressing: 0x2A selects columns, 0x2B selects rows, 0x2C starts writing pixels. */
static void window(int x, int y, int w, int h)
{
    int x1 = x + w - 1, y1 = y + h - 1;
    uint8_t ca[4] = { (uint8_t)(x >> 8), (uint8_t)x, (uint8_t)(x1 >> 8), (uint8_t)x1 };
    uint8_t ra[4] = { (uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(y1 >> 8), (uint8_t)y1 };
    command(0x2A, ca, 4);   // column address set
    command(0x2B, ra, 4);   // row address set
    uint8_t c = 0x2C;       // memory write
    gpio_put(LCD_PIN_CS, 0);
    gpio_put(LCD_PIN_DC, 0);
    spi_write_blocking(LCD_SPI, &c, 1);
    gpio_put(LCD_PIN_DC, 1);
}

/* SPI pixel transfer: clip to screen, pack each RGB565 color as two bytes (high byte first), send repeated blocks. */
void lcd_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (w <= 0 || h <= 0 || x >= W || y >= H) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (w > W - x) w = W - x;
    if (h > H - y) h = H - y;
    if (w <= 0 || h <= 0) return;

    uint8_t buf[256];
    for (int i = 0; i < 256; i += 2) { buf[i] = (uint8_t)(color >> 8); buf[i + 1] = (uint8_t)color; }
    window(x, y, w, h);
    int n = w * h;
    while (n) {
        int k = n > 128 ? 128 : n;
        spi_write_blocking(LCD_SPI, buf, 2 * k);
        n -= k;
    }
    gpio_put(LCD_PIN_CS, 1);
}

/* Graphics abstraction: horizontal spans reuse the SPI rectangle primitive. */
void lcd_fill_circle(int cx, int cy, int r, uint16_t color)
{
    if (r < 0) return;
    for (int y = -r; y <= r; y++) {
        int x = r;
        while (x * x + y * y > r * r) x--;
        lcd_fill_rect(cx - x, cy + y, 2 * x + 1, 1, color);
    }
}

// Bresenham line
/* Bresenham algorithm chooses pixels; each pixel is written through the SPI rectangle primitive. */
void lcd_draw_line(int x0, int y0, int x1, int y1, uint16_t color)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        lcd_fill_rect(x0, y0, 1, 1, color);
        if (x0 == x1 && y0 == y1) break;
        int e = 2 * err;
        if (e >= dy) { err += dy; x0 += sx; }
        if (e <= dx) { err += dx; y0 += sy; }
    }
}

// Compact 5x7 font, row masks (bit 4 = leftmost column), digits then A-Z.
static const uint8_t font[36][7] = {
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},
    {31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14},
    {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},
    {31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},{7,2,2,2,2,18,12},
    {17,18,20,24,20,18,17},{16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},{17,17,10,4,4,4,4},
    {31,1,2,4,8,16,31}};

static uint8_t glyph(char c, int r)
{
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c >= '0' && c <= '9') return font[c - '0'][r];
    if (c >= 'A' && c <= 'Z') return font[10 + c - 'A'][r];
    switch (c) {
    case ':': return (r == 2 || r == 5) ? 4 : 0;
    case '!': return (r < 5 || r == 6) ? 4 : 0;
    case '.': return r == 6 ? 4 : 0;
    case ',': return r == 5 ? 4 : (r == 6 ? 8 : 0);
    case '\'': return r < 2 ? 4 : 0;
    case '/': return (uint8_t)(1u << (r * 4 / 6));
    case '(': return (r == 0 || r == 6) ? 2 : 4;
    case ')': return (r == 0 || r == 6) ? 8 : 4;
    case '-': return r == 3 ? 14 : 0;
    case '+': return (r == 3) ? 14 : ((r >= 1 && r <= 5) ? 4 : 0);
    case '=': return (r == 2 || r == 4) ? 14 : 0;
    default:  return 0;
    }
}

/* Font row masks become foreground/background RGB565 pixels sent over SPI. */
void lcd_draw_text_scaled(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale)
{
    if (scale < 1) scale = 1;
    if (scale > 4) scale = 4;
    const int cw = 6 * scale, ch = 8 * scale;
    uint8_t line[6 * 4 * 2];               // one pixel row of a glyph, up to scale 4

    for (; *s; s++, x += cw) {
        if (x >= W) break;
        if (x < 0 || y < 0 || x + cw > W || y + ch > H) continue;
        window(x, y, cw, ch);
        for (int r = 0; r < 8; r++) {
            uint8_t bits = r < 7 ? glyph(*s, r) : 0;
            int i = 0;
            for (int c = 0; c < 6; c++) {
                uint16_t p = (c < 5 && (bits & (16 >> c))) ? fg : bg;
                for (int k = 0; k < scale; k++) { line[i++] = (uint8_t)(p >> 8); line[i++] = (uint8_t)p; }
            }
            for (int k = 0; k < scale; k++) spi_write_blocking(LCD_SPI, line, (size_t)i);
        }
        gpio_put(LCD_PIN_CS, 1);
    }
}

void lcd_draw_text(int x, int y, const char *s, uint16_t fg, uint16_t bg)
{
    lcd_draw_text_scaled(x, y, s, fg, bg, 1);
}
