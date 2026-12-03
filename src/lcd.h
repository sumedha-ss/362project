#ifndef LCD_H
#define LCD_H
#include <stdint.h>
void lcd_init(void);
void lcd_fill_rect(int x,int y,int w,int h,uint16_t color);
void lcd_fill_circle(int cx,int cy,int r,uint16_t color);
void lcd_draw_line(int x0,int y0,int x1,int y1,uint16_t color);
void lcd_draw_text(int x,int y,const char *s,uint16_t fg,uint16_t bg);
#endif
