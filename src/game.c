/*
 * Lets Go Golfing - mini golf game logic (no peripheral drivers)
 *
 * You provide the functions in the "PERIPHERAL HOOKS" section (SPI LCD, ADC,
 * GPIO button, PWM sound, I2C EEPROM, delay). Everything else is here.
 *
 * Usage:
 *     game_init();
 *     game_run();          // never returns; calls game_tick() at ~60 Hz
 *
 * Screen: 320x240 landscape. Top 216 rows are the course, bottom 24 are the HUD.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

/* ===================== PERIPHERAL HOOKS (you implement) ===================== */

/* Joystick (12-bit ADC, 0..4095) and button (true while pressed) */
extern uint16_t adc_read_x(void);
extern uint16_t adc_read_y(void);
extern bool     button_down(void);

/* LCD drawing over SPI. Colors are RGB565. */
extern void lcd_fill_rect(int x, int y, int w, int h, uint16_t color);
extern void lcd_fill_circle(int cx, int cy, int r, uint16_t color);
extern void lcd_draw_line(int x0, int y0, int x1, int y1, uint16_t color);
extern void lcd_draw_text(int x, int y, const char *s, uint16_t fg, uint16_t bg);

/* Sound effects (PWM) */
typedef enum { SND_PUTT, SND_BOUNCE, SND_WATER, SND_HOLE, SND_HOLE_IN_ONE } Sound;
extern void sound_play(Sound s);

/* EEPROM (I2C). Addresses are byte offsets within the EEPROM. */
extern void eeprom_read(uint16_t addr, uint8_t *buf, uint16_t len);
extern void eeprom_write(uint16_t addr, const uint8_t *buf, uint16_t len);

extern void delay_ms(uint32_t ms);

/* ============================ TUNING CONSTANTS ============================== */

#define SCREEN_W        320
#define SCREEN_H        240
#define PLAY_H          216          /* course height; HUD is below this */

#define BALL_R          4
#define HOLE_R          7

#define FRICTION        0.985f       /* velocity multiplier per tick */
#define WALL_BOUNCE     0.80f        /* fraction of speed kept after a bounce */
#define STOP_SPEED      0.15f        /* below this the ball is stopped */
#define CAPTURE_SPEED   3.0f         /* faster than this skips over the hole */
#define MAX_SPEED       9.0f         /* px per tick at full power */
#define MIN_POWER       0.05f
#define POWER_RATE      0.02f        /* power change per tick while charging */

#define ADC_CENTER      2048
#define DEADZONE        500
#define FLIP_X          0            /* set to 1 if aim is mirrored left/right */
#define FLIP_Y          0            /* set to 1 if aim is mirrored up/down   */

#define AIM_MIN_LEN     20.0f
#define AIM_EXTRA_LEN   40.0f

#define C_GRASS         0x0400
#define C_WALL          0x8410
#define C_WATER         0x001F
#define C_HOLE          0x0000
#define C_BALL          0xFFFF
#define C_AIM           0xFFE0
#define C_HUD           0x2104
#define C_TEXT          0xFFFF
#define C_BAR           0xF800

/* ================================= LEVELS =================================== */

typedef enum { R_WALL, R_WATER } RectType;

typedef struct {
    int16_t x, y, w, h;
    uint8_t type;
} Rect;

#define MAX_RECTS 6

typedef struct {
    float   tee_x, tee_y;
    float   hole_x, hole_y;
    uint8_t par;
    uint8_t n_rects;
    Rect    rects[MAX_RECTS];
} Level;

#define NUM_LEVELS 3

static const Level levels[NUM_LEVELS] = {
    /* 1: straight shot with a wall in the middle */
    { 40, 108, 280, 108, 2, 1,
      { { 150, 60, 12, 96, R_WALL } } },

    /* 2: pond in the way, go around the bottom */
    { 40, 180, 280, 40, 3, 1,
      { { 120, 0, 60, 150, R_WATER } } },

    /* 3: zig-zag walls plus a pond near the hole */
    { 40, 40, 280, 180, 3, 3,
      { { 100, 0, 12, 150, R_WALL },
        { 200, 66, 12, 150, R_WALL },
        { 230, 0, 60, 50, R_WATER } } },
};

/* ================================== STATE =================================== */

typedef enum { ST_AIM, ST_CHARGE, ST_ROLL, ST_HOLE_DONE } State;

static State state;
static int   level_idx;
static int   strokes;                 /* strokes on current hole */
static int   total_strokes;
static float bx, by, vx, vy;          /* ball position / velocity */
static float last_x, last_y;          /* where the last shot was taken from */
static float aim_angle;               /* radians, screen coordinates (y down) */
static float power;                   /* 0..1 */
static float power_dir;
static bool  btn_prev;
static bool  hud_dirty;

/* previous-frame draw positions, used to erase */
static int  prev_bx, prev_by;
static bool aim_drawn;
static int  prev_ax, prev_ay;

static uint8_t best[NUM_LEVELS];      /* best strokes per level, 0 = none yet */

/* ============================== EEPROM SAVE ================================= */

#define SAVE_ADDR   0
#define SAVE_MAGIC  0xA5

static uint8_t save_checksum(const uint8_t *buf)
{
    uint8_t c = 0;
    for (int i = 0; i < NUM_LEVELS + 1; i++) c ^= buf[i];
    return c;
}

static void save_load(void)
{
    uint8_t buf[NUM_LEVELS + 2];
    eeprom_read(SAVE_ADDR, buf, sizeof buf);
    if (buf[0] == SAVE_MAGIC && buf[NUM_LEVELS + 1] == save_checksum(buf)) {
        memcpy(best, buf + 1, NUM_LEVELS);
    } else {
        memset(best, 0, sizeof best);
    }
}

static void save_store(void)
{
    uint8_t buf[NUM_LEVELS + 2];
    buf[0] = SAVE_MAGIC;
    memcpy(buf + 1, best, NUM_LEVELS);
    buf[NUM_LEVELS + 1] = save_checksum(buf);
    eeprom_write(SAVE_ADDR, buf, sizeof buf);
}

/* ================================ PHYSICS =================================== */

static bool circle_hits_rect(float cx, float cy, float r, const Rect *q)
{
    float nx = fmaxf((float)q->x, fminf(cx, (float)(q->x + q->w)));
    float ny = fmaxf((float)q->y, fminf(cy, (float)(q->y + q->h)));
    float dx = cx - nx, dy = cy - ny;
    return dx * dx + dy * dy < r * r;
}

static bool hits_wall(float cx, float cy)
{
    const Level *L = &levels[level_idx];
    if (cx < BALL_R || cx > SCREEN_W - BALL_R) return true;
    if (cy < BALL_R || cy > PLAY_H - BALL_R)   return true;
    for (int i = 0; i < L->n_rects; i++)
        if (L->rects[i].type == R_WALL &&
            circle_hits_rect(cx, cy, BALL_R, &L->rects[i]))
            return true;
    return false;
}

static bool in_water(float cx, float cy)
{
    const Level *L = &levels[level_idx];
    for (int i = 0; i < L->n_rects; i++)
        if (L->rects[i].type == R_WATER &&
            cx >= L->rects[i].x && cx <= L->rects[i].x + L->rects[i].w &&
            cy >= L->rects[i].y && cy <= L->rects[i].y + L->rects[i].h)
            return true;
    return false;
}

static float ball_speed(void) { return sqrtf(vx * vx + vy * vy); }

/* ================================ DRAWING =================================== */

static void draw_objects(void)
{
    const Level *L = &levels[level_idx];
    lcd_fill_circle((int)L->hole_x, (int)L->hole_y, HOLE_R, C_HOLE);
    for (int i = 0; i < L->n_rects; i++) {
        const Rect *q = &L->rects[i];
        lcd_fill_rect(q->x, q->y, q->w, q->h,
                      q->type == R_WALL ? C_WALL : C_WATER);
    }
}

static void draw_hud(void)
{
    char s[40];
    lcd_fill_rect(0, PLAY_H, SCREEN_W, SCREEN_H - PLAY_H, C_HUD);
    snprintf(s, sizeof s, "Hole %d/%d Par %d", level_idx + 1, NUM_LEVELS,
             levels[level_idx].par);
    lcd_draw_text(4, PLAY_H + 8, s, C_TEXT, C_HUD);
    snprintf(s, sizeof s, "Strokes %d", strokes);
    lcd_draw_text(240, PLAY_H + 8, s, C_TEXT, C_HUD);
    hud_dirty = false;
}

static void draw_power_bar(void)
{
    const int x = 130, y = PLAY_H + 6, w = 100, h = 12;
    lcd_fill_rect(x - 1, y - 1, w + 2, h + 2, C_TEXT);
    lcd_fill_rect(x, y, w, h, C_HUD);
    lcd_fill_rect(x, y, (int)(power * w), h, C_BAR);
}

static void draw_level_full(void)
{
    lcd_fill_rect(0, 0, SCREEN_W, PLAY_H, C_GRASS);
    draw_objects();
    draw_hud();
    aim_drawn = false;
    prev_bx = (int)bx;
    prev_by = (int)by;
}

static void render(void)
{
    /* erase last frame's ball and aim line */
    lcd_fill_circle(prev_bx, prev_by, BALL_R + 1, C_GRASS);
    if (aim_drawn)
        lcd_draw_line(prev_bx, prev_by, prev_ax, prev_ay, C_GRASS);
    aim_drawn = false;

    draw_objects();                       /* cheap: a few rects */
    lcd_fill_circle((int)bx, (int)by, BALL_R, C_BALL);
    prev_bx = (int)bx;
    prev_by = (int)by;

    if (state == ST_AIM || state == ST_CHARGE) {
        float len = AIM_MIN_LEN + power * AIM_EXTRA_LEN;
        prev_ax = (int)(bx + cosf(aim_angle) * len);
        prev_ay = (int)(by + sinf(aim_angle) * len);
        lcd_draw_line((int)bx, (int)by, prev_ax, prev_ay, C_AIM);
        aim_drawn = true;
        draw_power_bar();
    }

    if (hud_dirty) draw_hud();
}

/* ============================== GAME FLOW =================================== */

static void start_level(int idx)
{
    level_idx = idx;
    strokes   = 0;
    bx = last_x = levels[idx].tee_x;
    by = last_y = levels[idx].tee_y;
    vx = vy = 0;
    power = 0;
    power_dir = 1;
    state = ST_AIM;
    draw_level_full();
}

static void update_aim(void)
{
    float jx = (float)((int)adc_read_x() - ADC_CENTER);
    float jy = (float)((int)adc_read_y() - ADC_CENTER);
    if (FLIP_X) jx = -jx;
    if (FLIP_Y) jy = -jy;
    if (jx * jx + jy * jy > (float)DEADZONE * DEADZONE)
        aim_angle = atan2f(jy, jx);       /* keep last angle when centered */
}

static void launch(void)
{
    if (power < MIN_POWER) power = MIN_POWER;
    float speed = power * MAX_SPEED;
    vx = cosf(aim_angle) * speed;
    vy = sinf(aim_angle) * speed;
    last_x = bx;
    last_y = by;
    strokes++;
    hud_dirty = true;
    sound_play(SND_PUTT);
    state = ST_ROLL;
}

static void finish_hole(void)
{
    char s[40];
    total_strokes += strokes;
    if (best[level_idx] == 0 || strokes < best[level_idx]) {
        best[level_idx] = (uint8_t)strokes;
        save_store();
    }
    sound_play(strokes == 1 ? SND_HOLE_IN_ONE : SND_HOLE);

    bx = levels[level_idx].hole_x;
    by = levels[level_idx].hole_y;
    render();
    if (strokes == 1)
        snprintf(s, sizeof s, "Hole in one!");
    else
        snprintf(s, sizeof s, "Strokes: %d (par %d)", strokes,
                 levels[level_idx].par);
    lcd_draw_text(90, 100, s, C_TEXT, C_GRASS);
    lcd_draw_text(90, 120, "Press button", C_TEXT, C_GRASS);
    state = ST_HOLE_DONE;
}

static void roll_ball(void)
{
    const Level *L = &levels[level_idx];

    /* move one axis at a time so we can bounce off walls cleanly */
    float nx = bx + vx;
    if (hits_wall(nx, by)) { vx = -vx * WALL_BOUNCE; sound_play(SND_BOUNCE); }
    else                   { bx = nx; }

    float ny = by + vy;
    if (hits_wall(bx, ny)) { vy = -vy * WALL_BOUNCE; sound_play(SND_BOUNCE); }
    else                   { by = ny; }

    vx *= FRICTION;
    vy *= FRICTION;

    if (in_water(bx, by)) {                /* penalty: reset and add a stroke */
        sound_play(SND_WATER);
        bx = last_x;
        by = last_y;
        vx = vy = 0;
        strokes++;
        hud_dirty = true;
        state = ST_AIM;
        return;
    }

    float dx = bx - L->hole_x, dy = by - L->hole_y;
    if (dx * dx + dy * dy < (float)HOLE_R * HOLE_R && ball_speed() < CAPTURE_SPEED) {
        finish_hole();
        return;
    }

    if (ball_speed() < STOP_SPEED) {
        vx = vy = 0;
        power = 0;
        state = ST_AIM;
    }
}

/* ============================= PUBLIC INTERFACE ============================= */

void game_init(void)
{
    save_load();
    total_strokes = 0;
    aim_angle = 0;
    btn_prev = button_down();
    start_level(0);
}

void game_tick(void)
{
    bool down    = button_down();
    bool pressed = down && !btn_prev;
    btn_prev = down;

    switch (state) {
    case ST_AIM:
        update_aim();
        if (pressed) {
            power = 0;
            power_dir = 1;
            state = ST_CHARGE;
        }
        break;

    case ST_CHARGE:
        update_aim();                      /* can still adjust while charging */
        power += power_dir * POWER_RATE;
        if (power >= 1.0f) { power = 1.0f; power_dir = -1; }
        if (power <= 0.0f) { power = 0.0f; power_dir =  1; }
        if (!down) launch();               /* release = shoot */
        break;

    case ST_ROLL:
        roll_ball();
        break;

    case ST_HOLE_DONE:
        if (pressed) {
            if (level_idx + 1 < NUM_LEVELS) {
                start_level(level_idx + 1);
            } else {
                char s[40];
                snprintf(s, sizeof s, "Round over! Total: %d", total_strokes);
                lcd_draw_text(70, 140, s, C_TEXT, C_GRASS);
                delay_ms(2500);
                total_strokes = 0;
                start_level(0);
            }
        }
        break;
    }

    if (state != ST_HOLE_DONE) render();
}

void game_run(void)
{
    for (;;) {
        game_tick();
        delay_ms(16);                      /* ~60 Hz */
    }
}