#include "joystick.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"
#define X_PIN 26
#define Y_PIN 27
#define BUTTON_PIN 17
static int center_x=2048,center_y=2048;
static bool stable, candidate;
static uint32_t changed;
static uint16_t raw(unsigned ch){
    adc_select_input(ch);(void)adc_read();
    uint32_t sum=0;for(int i=0;i<8;i++)sum+=adc_read();return sum/8;
}
void joystick_calibrate(void){
    uint32_t x=0,y=0;
    for(int i=0;i<64;i++){x+=raw(0);y+=raw(1);sleep_ms(2);}
    center_x=x/64;center_y=y/64;
    if(center_x<512||center_x>3583)center_x=2048;
    if(center_y<512||center_y>3583)center_y=2048;
}
void joystick_init(void){
    adc_init();adc_gpio_init(X_PIN);adc_gpio_init(Y_PIN);
    gpio_init(BUTTON_PIN);gpio_set_dir(BUTTON_PIN,GPIO_IN);gpio_pull_up(BUTTON_PIN);
    stable=candidate=!gpio_get(BUTTON_PIN);changed=to_ms_since_boot(get_absolute_time());
    sleep_ms(20);joystick_calibrate(); // leave stick centered during startup
}
static uint16_t normalize(int v,int center){
    int n=v>=center?2048+(v-center)*2047/(4095-center):v*2048/center;
    if(n<0)n=0;if(n>4095)n=4095;return (uint16_t)n;
}
uint16_t adc_read_x(void){return normalize(raw(0),center_x);}
uint16_t adc_read_y(void){return normalize(raw(1),center_y);}
// Game already applies a radial dead zone of 500 ADC counts.
bool button_down(void){
    bool now=!gpio_get(BUTTON_PIN);uint32_t ms=to_ms_since_boot(get_absolute_time());
    if(now!=candidate){candidate=now;changed=ms;}
    if(ms-changed>=20)stable=candidate;
    return stable;
}
