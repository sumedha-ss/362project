/*
 * speaker.c - sound effects for Lets Go Golfing
 *
 * Plays short tone sequences through a speaker driven by a PWM pin
 * (GPIO10 -> 1k -> NPN transistor -> speaker, as in the PCB spec).
 *
 * How it works:
 *   - The PWM slice is clocked at 1 MHz (system clock divided down, same idea
 *     as Lab 5), so a tone of F Hz needs a wrap value of 1,000,000 / F - 1.
 *   - Each tone is a 50% (or quieter) square wave. A "rest" is duty 0, which
 *     keeps the pin low and the transistor off.
 *   - Each sound effect is a list of (frequency, duration) notes. A repeating
 *     hardware-timer callback steps through the list in the background, so
 *     sound_play() never blocks the game loop.
 */

#include "speaker.h"
#include "pins.h"   //SPEAKER_PIN (GPIO16)

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "hardware/sync.h"

//settings
#define PWM_TICK_HZ 1000000u
#define SEQ_TICK_MS 5 //sequence resolution
#define VOLUME_PCT 50 //duty cycle / volume


//sounds
typedef struct {
    uint16_t freq_hz;
    uint16_t ms;
} Note;

typedef struct {
    const Note *notes;
    uint8_t len;
} Sequence;

//short low "thunk" falling in pitch
static const Note seq_putt[] = {
    { 400, 25 }, { 200, 45 },
};

//quick two-step "boing"
static const Note seq_bounce[] = {
    { 700, 25 }, { 500, 35 },
};

//falling splash
static const Note seq_water[] = {
    { 700, 45 }, { 600, 45 }, { 500, 45 }, { 400, 45 }, { 300, 45 }, { 200, 90 },
};

//rising C-E-G arpeggio
static const Note seq_hole[] = {
    { 523, 100 }, { 659, 100 }, { 784, 200 },
};

//longer fanfare: C-E-G-C, a pause, then a high held note
static const Note seq_hole_in_one[] = {
    { 523, 90 }, { 659, 90 }, { 784, 90 }, { 1047, 160 },
    { 0, 60 },
    { 784, 90 }, { 1047, 350 },
};

#define SEQ(a) { (a), (uint8_t)(sizeof(a) / sizeof((a)[0])) }

static const Sequence sequences[SND_COUNT] = {
    [SND_PUTT] = SEQ(seq_putt),
    [SND_BOUNCE] = SEQ(seq_bounce),
    [SND_WATER] = SEQ(seq_water),
    [SND_HOLE] = SEQ(seq_hole),
    [SND_HOLE_IN_ONE] = SEQ(seq_hole_in_one),
};

//state
static uint slice;
static uint channel;
static struct repeating_timer seq_timer;

static const Sequence *volatile current; //NULL when nothing is playing */
static volatile uint8_t note_idx;
static volatile int32_t ms_left;

//PWM helpers

//output a square wave at freq_hz, or silence if freq_hz == 0.
/* PWM: frequency = 1 MHz / (wrap + 1); compare level sets 50% duty. A zero-frequency note sets compare to zero for silence. */
static void set_tone(uint16_t freq_hz)
{
    if (freq_hz == 0) {
        pwm_set_chan_level(slice, channel, 0);
        return;
    }

    uint32_t wrap = PWM_TICK_HZ / freq_hz - 1;
    if (wrap > 65535) wrap = 65535;

    pwm_set_wrap(slice, (uint16_t)wrap);
    pwm_set_counter(slice, 0);
    pwm_set_chan_level(slice, channel, (uint16_t)((wrap + 1) * VOLUME_PCT / 100));
}

//begin the note at note_idx.
/* Load the next note frequency into PWM and its duration into the timer countdown. */
static void start_note(void)
{
    const Note *n = &current->notes[note_idx];
    set_tone(n->freq_hz);
    ms_left = n->ms;
}

//runs every SEQ_TICK_MS: counts down the current note and moves to the next.
/* TIMER: repeating callback every 5 ms decrements remaining duration, advances notes, and silences PWM at sequence end. */
static bool sequencer_cb(struct repeating_timer *t)
{
    (void)t;
    if (current == NULL) return true;

    ms_left -= SEQ_TICK_MS;
    if (ms_left > 0) return true;

    note_idx++;
    if (note_idx >= current->len) {
        current = NULL;
        set_tone(0);
    } else {
        start_note();
    }
    return true;
}

//public interface
/* PWM setup: actual pin comes from pins.h (GPIO16), not the older GPIO10 comment above. Determine slice/channel from GPIO; divide system clock to 1 MHz and enable PWM. */
void speaker_init(void)
{
    gpio_set_function(SPEAKER_PIN, GPIO_FUNC_PWM);
    slice = pwm_gpio_to_slice_num(SPEAKER_PIN);
    channel = pwm_gpio_to_channel(SPEAKER_PIN);

    //divide the system clock down to 1 MHz (150 MHz / 150 on the Proton).
    pwm_set_clkdiv(slice, (float)clock_get_hz(clk_sys) / (float)PWM_TICK_HZ);
    pwm_set_wrap(slice, 999);
    pwm_set_chan_level(slice, channel, 0);
    pwm_set_enabled(slice, true);

    current = NULL;
    /* TIMER setup: schedule the background note sequencer; game loop does not wait for notes. */
    add_repeating_timer_ms(SEQ_TICK_MS, sequencer_cb, NULL, &seq_timer);
}

/* PWM event interface: replace current sequence and start first note immediately. Interrupt masking protects shared state from timer callback. */
void sound_play(Sound s)
{
    if ((unsigned)s >= SND_COUNT) return;

    uint32_t irq_state = save_and_disable_interrupts();
    current = &sequences[s];
    note_idx = 0;
    start_note();
    restore_interrupts(irq_state);
}

/* Stop sequence and set PWM duty to zero while protecting shared state. */
void speaker_stop(void)
{
    uint32_t irq_state = save_and_disable_interrupts();
    current = NULL;
    set_tone(0);
    restore_interrupts(irq_state);
}