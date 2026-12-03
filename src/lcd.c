#include "lcd.h"
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include <stdlib.h>
#include <stddef.h>
#define LCD_SPI spi1
#define SCK 10
#define MOSI 11
#define MISO 12
#define CS 13
#define DC 14
#define RST 15
#define W 320
#define H 240
static void command(uint8_t cmd,const uint8_t *data,size_t n) {
    gpio_put(CS,0); gpio_put(DC,0);
    spi_write_blocking(LCD_SPI,&cmd,1);
    if(n){gpio_put(DC,1);spi_write_blocking(LCD_SPI,data,n);}
    gpio_put(CS,1);
}
void lcd_init(void) {
    spi_init(LCD_SPI, 16000000);
    spi_set_format(LCD_SPI,8,SPI_CPOL_0,SPI_CPHA_0,SPI_MSB_FIRST);
    gpio_set_function(SCK,GPIO_FUNC_SPI);
    gpio_set_function(MOSI,GPIO_FUNC_SPI);
    gpio_set_function(MISO,GPIO_FUNC_SPI);
    const uint pins[]={CS,DC,RST};
    for(unsigned i=0;i<3;i++){gpio_init(pins[i]);gpio_put(pins[i],1);gpio_set_dir(pins[i],GPIO_OUT);}
    gpio_put(RST,0);sleep_ms(20);gpio_put(RST,1);sleep_ms(120);
    command(0x01,NULL,0);sleep_ms(150);
    command(0x28,NULL,0);
    command(0xCF,(uint8_t[]){0x00,0xC1,0x30},3);
    command(0xED,(uint8_t[]){0x64,0x03,0x12,0x81},4);
    command(0xE8,(uint8_t[]){0x85,0x00,0x78},3);
    command(0xCB,(uint8_t[]){0x39,0x2C,0x00,0x34,0x02},5);
    command(0xF7,(uint8_t[]){0x20},1);
    command(0xEA,(uint8_t[]){0x00,0x00},2);
    command(0xC0,(uint8_t[]){0x23},1);
    command(0xC1,(uint8_t[]){0x10},1);
    command(0xC5,(uint8_t[]){0x3E,0x28},2);
    command(0xC7,(uint8_t[]){0x86},1);
    command(0x36,(uint8_t[]){0x28},1); // landscape, BGR
    command(0x3A,(uint8_t[]){0x55},1); // RGB565
    command(0xB1,(uint8_t[]){0x00,0x18},2);
    command(0xB6,(uint8_t[]){0x08,0x82,0x27},3);
    command(0x11,NULL,0);sleep_ms(120);
    command(0x29,NULL,0);sleep_ms(20);
    lcd_fill_rect(0,0,W,H,0);
}
static void window(int x,int y,int w,int h){
    int x1=x+w-1,y1=y+h-1;
    command(0x2A,(uint8_t[]){x>>8,x,x1>>8,x1},4);
    command(0x2B,(uint8_t[]){y>>8,y,y1>>8,y1},4);
    gpio_put(CS,0);gpio_put(DC,0);uint8_t c=0x2C;
    spi_write_blocking(LCD_SPI,&c,1);gpio_put(DC,1);
}
void lcd_fill_rect(int x,int y,int w,int h,uint16_t color){
    if(w<=0||h<=0||x>=W||y>=H)return;
    if(x<0){w+=x;x=0;}if(y<0){h+=y;y=0;}
    if(w>W-x)w=W-x;if(h>H-y)h=H-y;
    if(w<=0||h<=0)return;
    uint8_t buf[256];for(int i=0;i<256;i+=2){buf[i]=color>>8;buf[i+1]=color;}
    window(x,y,w,h);int n=w*h;
    while(n){int k=n>128?128:n;spi_write_blocking(LCD_SPI,buf,2*k);n-=k;}
    gpio_put(CS,1);
}
void lcd_fill_circle(int cx,int cy,int r,uint16_t color){
    if(r<0)return;
    for(int y=-r;y<=r;y++){int x=r;while(x*x+y*y>r*r)x--;lcd_fill_rect(cx-x,cy+y,2*x+1,1,color);}
}
void lcd_draw_line(int x0,int y0,int x1,int y1,uint16_t color){
    int dx=abs(x1-x0),sx=x0<x1?1:-1,dy=-abs(y1-y0),sy=y0<y1?1:-1,err=dx+dy;
    for(;;){lcd_fill_rect(x0,y0,1,1,color);if(x0==x1&&y0==y1)break;int e=2*err;if(e>=dy){err+=dy;x0+=sx;}if(e<=dx){err+=dx;y0+=sy;}}
}
// Compact 5x7 font, row masks, uppercase letters and digits.
static const uint8_t font[36][7]={
{14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14},
{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},{17,17,10,4,4,4,4},{31,1,2,4,8,16,31}};
static uint8_t glyph(char c,int r){
    if(c>='a'&&c<='z')c-=32;
    if(c>='0'&&c<='9')return font[c-'0'][r];
    if(c>='A'&&c<='Z')return font[10+c-'A'][r];
    switch(c){case ':':return (r==2||r==5)?4:0;case '!':return r<5||r==6?4:0;case '/':return (uint8_t)(1u<<(r*4/6));case '(':return r==0||r==6?2:4;case ')':return r==0||r==6?8:4;case '-':return r==3?14:0;default:return 0;}
}
void lcd_draw_text(int x,int y,const char *s,uint16_t fg,uint16_t bg){
    for(;*s;s++,x+=6){
        if(x>=W)break;
        if(x<0||y<0||x+6>W||y+8>H)continue;
        uint8_t pixels[96];int i=0;
        for(int r=0;r<8;r++){uint8_t bits=r<7?glyph(*s,r):0;for(int c=0;c<6;c++){uint16_t p=(c<5&&(bits&(16>>c)))?fg:bg;pixels[i++]=p>>8;pixels[i++]=p;}}
        window(x,y,6,8);spi_write_blocking(LCD_SPI,pixels,sizeof pixels);gpio_put(CS,1);
    }
}
