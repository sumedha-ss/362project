#ifndef LCD_DRIVER_H
#define LCD_DRIVER_H
#include <stdint.h>

#define LCD_W 320
#define LCD_H 240

void lcd_init(void);
void lcd_fill_rect(int x, int y, int w, int h, uint16_t color);
void lcd_fill_circle(int cx, int cy, int r, uint16_t color);
void lcd_draw_line(int x0, int y0, int x1, int y1, uint16_t color);
// 6x8 pixel characters (5x7 glyphs). Letters are drawn upper case.
void lcd_draw_text(int x, int y, const char *s, uint16_t fg, uint16_t bg);
// Same, each pixel blown up to scale x scale (1..4)
void lcd_draw_text_scaled(int x, int y, const char *s, uint16_t fg, uint16_t bg, int scale);
#endif
