#include "joystick.h"
#include "pins.h"
#include "pico/stdlib.h"
#include "hardware/adc.h"

// ADC channel = GPIO - first ADC pin (40 on the RP2350B Proton, so GPIO40 = ADC0)
#ifndef ADC_BASE_PIN
#define ADC_BASE_PIN 40
#endif
#define X_CH (JOY_PIN_X - ADC_BASE_PIN)
#define Y_CH (JOY_PIN_Y - ADC_BASE_PIN)
#define DEBOUNCE_MS 20

static int center_x = 2048, center_y = 2048;
static bool stable, candidate;
static uint32_t changed;

// Average 8 conversions (first one after switching channel is thrown away)
/* ADC acquisition: select channel, discard first conversion after switching, average eight 12-bit samples to reduce noise. */
static uint16_t raw(unsigned ch)
{
    adc_select_input(ch);
    (void)adc_read();
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++) sum += adc_read();
    return (uint16_t)(sum / 8);
}

// Leave the stick centered during startup: its resting position becomes 2048
/* ADC calibration: average 64 readings per axis with stick centered; reject implausible center values. */
void joystick_calibrate(void)
{
    uint32_t x = 0, y = 0;
    for (int i = 0; i < 64; i++) { x += raw(X_CH); y += raw(Y_CH); sleep_ms(2); }
    center_x = (int)(x / 64);
    center_y = (int)(y / 64);
    if (center_x < 512 || center_x > 3583) center_x = 2048;
    if (center_y < 512 || center_y > 3583) center_y = 2048;
}

/* ADC setup: RP2350B GPIO40=ADC0 and GPIO41=ADC1. adc_gpio_init configures analog inputs. GPIO38 is a separate digital active-low button with pull-up. */
void joystick_init(void)
{
    adc_init();
    adc_gpio_init(JOY_PIN_X);
    adc_gpio_init(JOY_PIN_Y);
    gpio_init(JOY_PIN_BUTTON);
    gpio_set_dir(JOY_PIN_BUTTON, GPIO_IN);
    gpio_pull_up(JOY_PIN_BUTTON);
    sleep_ms(5);
    stable = candidate = !gpio_get(JOY_PIN_BUTTON);
    changed = to_ms_since_boot(get_absolute_time());
    sleep_ms(20);
    joystick_calibrate();
}

// Map a raw reading so the calibrated center is exactly 2048 and the ends are 0 / 4095
/* ADC scaling: piecewise linear mapping preserves endpoints 0/4095 and maps measured center to 2048. */
static uint16_t normalize(int v, int center)
{
    int n = v >= center ? 2048 + (v - center) * 2047 / (4095 - center)
                        : v * 2048 / center;
    if (n < 0) n = 0;
    if (n > 4095) n = 4095;
    return (uint16_t)n;
}

uint16_t adc_read_x(void) { return normalize(raw(X_CH), center_x); }
uint16_t adc_read_y(void) { return normalize(raw(Y_CH), center_y); }

// The game applies its own radial dead zone.
/* GPIO and time: active-low switch is accepted only after candidate state stays unchanged for 20 ms. */
bool button_down(void)
{
    bool now = !gpio_get(JOY_PIN_BUTTON);
    uint32_t ms = to_ms_since_boot(get_absolute_time());
    if (now != candidate) { candidate = now; changed = ms; }
    if (ms - changed >= DEBOUNCE_MS) stable = candidate;
    return stable;
}
