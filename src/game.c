/*
 * Lets Go Golfing - mini golf game logic
 *
 *   SPI  (lcd.c)      : course, ball, aim line, power meter, obstacles, HUD
 *   ADC  (joystick.c) : stick direction = where the ball goes,
 *                       stick distance from center = how hard (power)
 *   PWM  (speaker.c)  : putt / bounce / water / hole / hole-in-one sounds
 *   I2C  (eeprom.c)   : games played, best + last round, best score per hole
 *
 * Controls:
 *   Push the stick toward where you want the ball to go. The further you push,
 *   the longer the aim line and the fuller the power meter. Press and hold the
 *   joystick button to lock the shot (aim line turns orange), release it to putt.
 *
 * Screen: 320x240 landscape. Top 216 rows are the course, bottom 24 are the HUD.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "game.h"
#include "lcd.h"
#include "joystick.h"
#include "speaker.h"
#include "eeprom.h"

/* ============================ TUNING CONSTANTS ============================== */

#define SCREEN_W        LCD_W
#define SCREEN_H        LCD_H
#define PLAY_H          216          /* course height; HUD is below this */

#define BALL_R          4
#define HOLE_R          7

#define FRICTION_GRASS  0.985f       /* velocity multiplier per tick */
#define FRICTION_SAND   0.90f        /* sand slows the ball down a lot */
#define WALL_BOUNCE     0.80f        /* fraction of speed kept after a bounce */
#define STOP_SPEED      0.15f        /* below this the ball is stopped */
#define CAPTURE_SPEED   3.0f         /* faster than this skips over the hole */
#define MAX_SPEED       9.0f         /* px per tick at full power */
#define MIN_POWER       0.06f        /* a press with less power than this is ignored */
#define BOUNCE_SND_SPEED 0.6f        /* quieter bounces than this make no sound */
#define MAX_STROKES     10           /* pick up the ball after this many */

/* Joystick (values are 0..4095, 2048 = centered after calibration) */
#define ADC_CENTER      2048
#define DEADZONE        300          /* ignore small wiggles around center */
#define FULL_DEFLECT    1900         /* this far from center = 100% power */
#define STICK_SMOOTH    0.5f         /* low-pass filter on the stick, 0..1 */
#define LATCH_TICKS     6            /* on press, use the aim from ~100 ms earlier */
#define FLIP_X          0            /* set to 1 if aim is mirrored left/right */
#define FLIP_Y          1            /* set to 1 if aim is mirrored up/down   */

#define AIM_MIN_LEN     14.0f
#define AIM_EXTRA_LEN   56.0f

#define TWO_PI          6.28318531f
#define PI_F            3.14159265f
#define ROUND(v)        ((int)((v) + 0.5f))   /* all screen coords are >= 0 */

#define RESET_HOLD_TICKS (3000 / GAME_TICK_MS)   /* hold 3 s on title = clear save */

/* Colors (RGB565) */
#define C_GRASS         0x0400
#define C_SAND          0xDDEF
#define C_WALL          0x8AC5
#define C_WATER         0x34BF
#define C_HOLE          0x0000
#define C_RIM           0xC618
#define C_BALL          0xFFFF
#define C_AIM           0xFFE0
#define C_AIM_LOCK      0xFD20
#define C_HUD           0x2104
#define C_TEXT          0xFFFF
#define C_TITLE         0xFFE0
#define C_BAR_LO        0x07E0
#define C_BAR_MID       0xFFE0
#define C_BAR_HI        0xF800

/* HUD layout */
#define BAR_X           130
#define BAR_Y           (PLAY_H + 7)
#define BAR_W           100
#define BAR_H           10

/* ================================= LEVELS =================================== */

typedef enum { R_WALL, R_WATER, R_SAND } RectType;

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
    Rect    rects[MAX_RECTS];   /* drawn in order: put sand before walls */
} Level;

#define NUM_LEVELS 5

static const Level levels[NUM_LEVELS] = {
    /* 1: straight shot with a wall in the middle */
    { 40, 108, 280, 108, 2, 1,
      { { 150, 60, 12, 96, R_WALL } } },

    /* 2: pond in the way, go around the bottom */
    { 40, 180, 280, 40, 3, 1,
      { { 120, 0, 60, 150, R_WATER } } },

    /* 3: narrow gap, then a sand trap guarding the hole */
    { 40, 108, 275, 108, 3, 3,
      { { 180, 70, 60, 76, R_SAND },
        { 110, 0, 12, 76, R_WALL },
        { 110, 140, 12, 76, R_WALL } } },

    /* 4: zig-zag walls plus a pond near the hole */
    { 40, 40, 280, 180, 3, 3,
      { { 100, 0, 12, 150, R_WALL },
        { 200, 66, 12, 150, R_WALL },
        { 230, 0, 60, 50, R_WATER } } },

    /* 5: over the top of the wall, past the bunker, don't fall in the pond */
    { 40, 180, 270, 50, 4, 4,
      { { 150, 0, 40, 90, R_SAND },
        { 90, 60, 12, 156, R_WALL },
        { 200, 110, 120, 40, R_WATER },
        { 150, 150, 12, 66, R_WALL } } },
};

_Static_assert(NUM_LEVELS <= GOLF_MAX_HOLES, "EEPROM save only has room for GOLF_MAX_HOLES holes");

/* ================================== STATE =================================== */

typedef enum {
    ST_TITLE,       /* title screen with saved stats */
    ST_AIM,         /* stick sets aim + power */
    ST_READY,       /* button held: shot locked, release to putt */
    ST_ROLL,        /* ball moving */
    ST_HOLE_DONE,   /* hole finished, waiting for a press */
    ST_ROUND_OVER   /* all holes done, waiting for a press */
} State;

static State state;
static int   level_idx;
static int   strokes;                 /* strokes on current hole */
static int   total_strokes;
static float bx, by, vx, vy;          /* ball position / velocity */
static float last_x, last_y;          /* where the last shot was taken from */

static float stick_x, stick_y;        /* filtered joystick, centered on 0 */
static float aim_angle;               /* radians, screen coordinates (y down) */
static float power;                   /* 0..1, from stick deflection */
static float hist_angle[LATCH_TICKS], hist_power[LATCH_TICKS];
static int   hist_i;
static float shot_angle, shot_power;  /* locked in while the button is held */

static bool  btn_prev;
static bool  title_armed;             /* button has been released since entering title */
static int   title_hold;

static golf_save_t save;              /* RAM copy of what is in the EEPROM */

/* what is currently on screen, so we only redraw what changed */
static bool     ball_drawn;
static int      drawn_bx, drawn_by;
static bool     aim_drawn;
static int      drawn_ax, drawn_ay;
static uint16_t drawn_aim_color;
static int      drawn_bar;            /* power bar width in px, -1 = redraw */
static bool     hud_dirty;

/* ================================ PHYSICS =================================== */

static bool circle_hits_rect(float cx, float cy, float r, const Rect *q)
{
    float nx = cx < q->x ? (float)q->x : (cx > q->x + q->w ? (float)(q->x + q->w) : cx);
    float ny = cy < q->y ? (float)q->y : (cy > q->y + q->h ? (float)(q->y + q->h) : cy);
    float dx = cx - nx, dy = cy - ny;
    return dx * dx + dy * dy < r * r;
}

static bool hits_wall(float cx, float cy)
{
    const Level *L = &levels[level_idx];
    if (cx < BALL_R || cx > SCREEN_W - 1 - BALL_R) return true;
    if (cy < BALL_R || cy > PLAY_H - 1 - BALL_R)   return true;
    for (int i = 0; i < L->n_rects; i++)
        if (L->rects[i].type == R_WALL &&
            circle_hits_rect(cx, cy, BALL_R, &L->rects[i]))
            return true;
    return false;
}

/* true if the ball's center is inside a rect of the given type */
static bool on_terrain(float cx, float cy, RectType t)
{
    const Level *L = &levels[level_idx];
    for (int i = 0; i < L->n_rects; i++) {
        const Rect *q = &L->rects[i];
        if (q->type == t &&
            cx >= q->x && cx <= q->x + q->w &&
            cy >= q->y && cy <= q->y + q->h)
            return true;
    }
    return false;
}

static float ball_speed(void) { return sqrtf(vx * vx + vy * vy); }

/* ================================ DRAWING =================================== */

static uint16_t rect_color(uint8_t type)
{
    switch (type) {
    case R_WALL:  return C_WALL;
    case R_WATER: return C_WATER;
    default:      return C_SAND;
    }
}

static void draw_hole(void)
{
    const Level *L = &levels[level_idx];
    lcd_fill_circle((int)L->hole_x, (int)L->hole_y, HOLE_R + 1, C_RIM);
    lcd_fill_circle((int)L->hole_x, (int)L->hole_y, HOLE_R, C_HOLE);
}

/* Redraw the parts of obstacles / hole that fall inside the box (x,y,w,h). */
static void restore_objects(int x, int y, int w, int h)
{
    const Level *L = &levels[level_idx];
    for (int i = 0; i < L->n_rects; i++) {
        const Rect *q = &L->rects[i];
        int x0 = x > q->x ? x : q->x;
        int y0 = y > q->y ? y : q->y;
        int x1 = (x + w) < (q->x + q->w) ? (x + w) : (q->x + q->w);
        int y1 = (y + h) < (q->y + q->h) ? (y + h) : (q->y + q->h);
        if (x1 > x0 && y1 > y0)
            lcd_fill_rect(x0, y0, x1 - x0, y1 - y0, rect_color(q->type));
    }
    int hx = (int)L->hole_x, hy = (int)L->hole_y, hr = HOLE_R + 1;
    if (x < hx + hr + 1 && x + w > hx - hr && y < hy + hr + 1 && y + h > hy - hr)
        draw_hole();
}

/* Paint grass over a box of the course, then put back whatever belongs there. */
static void redraw_area(int x, int y, int w, int h)
{
    if (y + h > PLAY_H) h = PLAY_H - y;
    if (w <= 0 || h <= 0) return;
    lcd_fill_rect(x, y, w, h, C_GRASS);
    restore_objects(x, y, w, h);
}

/* SPI application: render course and obstacles using LCD drawing functions. */
static void draw_course(void)
{
    const Level *L = &levels[level_idx];
    lcd_fill_rect(0, 0, SCREEN_W, PLAY_H, C_GRASS);
    for (int i = 0; i < L->n_rects; i++) {
        const Rect *q = &L->rects[i];
        lcd_fill_rect(q->x, q->y, q->w, q->h, rect_color(q->type));
    }
    draw_hole();
}

static uint16_t bar_color(int px)
{
    if (px < BAR_W / 2)      return C_BAR_LO;
    if (px < BAR_W * 4 / 5)  return C_BAR_MID;
    return C_BAR_HI;
}

static void draw_power_bar(int px)
{
    if (px < 0) px = 0;
    if (px > BAR_W) px = BAR_W;
    if (px > 0) lcd_fill_rect(BAR_X, BAR_Y, px, BAR_H, bar_color(px));
    if (px < BAR_W) lcd_fill_rect(BAR_X + px, BAR_Y, BAR_W - px, BAR_H, C_HUD);
    drawn_bar = px;
}

/* SPI application: render power meter, strokes, par and saved scores. */
static void draw_hud(void)
{
    char s[40];
    lcd_fill_rect(0, PLAY_H, SCREEN_W, SCREEN_H - PLAY_H, C_HUD);

    snprintf(s, sizeof s, "HOLE %d/%d PAR %d", level_idx + 1, NUM_LEVELS, levels[level_idx].par);
    lcd_draw_text(4, PLAY_H + 3, s, C_TEXT, C_HUD);
    if (save.best_stroke[level_idx])
        snprintf(s, sizeof s, "BEST %d", save.best_stroke[level_idx]);
    else
        snprintf(s, sizeof s, "BEST -");
    lcd_draw_text(4, PLAY_H + 13, s, C_TEXT, C_HUD);

    lcd_draw_text(BAR_X - 34, PLAY_H + 8, "PWR", C_TEXT, C_HUD);
    lcd_fill_rect(BAR_X - 1, BAR_Y - 1, BAR_W + 2, BAR_H + 2, C_TEXT);
    draw_power_bar(drawn_bar < 0 ? 0 : drawn_bar);

    snprintf(s, sizeof s, "STROKES %d", strokes);
    lcd_draw_text(240, PLAY_H + 3, s, C_TEXT, C_HUD);
    snprintf(s, sizeof s, "TOTAL %d", total_strokes + strokes);
    lcd_draw_text(240, PLAY_H + 13, s, C_TEXT, C_HUD);
    hud_dirty = false;
}

/* centered text at scale 1 */
static void text_center(int y, const char *s, uint16_t fg, uint16_t bg)
{
    lcd_draw_text(SCREEN_W / 2 - (int)strlen(s) * 3, y, s, fg, bg);
}

/* A message box in the middle of the course */
static void draw_panel(const char *title, const char *l1, const char *l2, const char *l3)
{
    const int x = 50, y = 54, w = 220, h = 108;
    lcd_fill_rect(x - 2, y - 2, w + 4, h + 4, C_TEXT);
    lcd_fill_rect(x, y, w, h, C_HUD);
    int tw = (int)strlen(title) * 12;
    lcd_draw_text_scaled(SCREEN_W / 2 - tw / 2, y + 10, title, C_TITLE, C_HUD, 2);
    if (l1) text_center(y + 38, l1, C_TEXT, C_HUD);
    if (l2) text_center(y + 54, l2, C_TEXT, C_HUD);
    if (l3) text_center(y + 70, l3, C_TEXT, C_HUD);
    text_center(y + 90, "PRESS BUTTON", C_AIM, C_HUD);
}

/* Shorten the aim line so it never leaves the course */
static float clip_len(float x, float y, float a, float len)
{
    while (len > 0) {
        float ex = x + cosf(a) * len, ey = y + sinf(a) * len;
        if (ex >= 0 && ex <= SCREEN_W - 1 && ey >= 0 && ey <= PLAY_H - 1) break;
        len -= 2.0f;
    }
    return len < 0 ? 0 : len;
}

/* SPI: redraw only changed ball/aim/HUD regions to reduce display traffic. */
static void render(void)
{
    int nbx = (int)ROUND(bx), nby = (int)ROUND(by);

    bool show_aim = (state == ST_AIM || state == ST_READY);
    float a = state == ST_READY ? shot_angle : aim_angle;
    float p = state == ST_READY ? shot_power : power;
    uint16_t col = state == ST_READY ? C_AIM_LOCK : C_AIM;
    int ax = nbx, ay = nby;
    if (show_aim) {
        float len = clip_len(bx, by, a, AIM_MIN_LEN + p * AIM_EXTRA_LEN);
        ax = (int)ROUND(bx + cosf(a) * len);
        ay = (int)ROUND(by + sinf(a) * len);
    }

    bool aim_changed  = show_aim != aim_drawn ||
                        (show_aim && (ax != drawn_ax || ay != drawn_ay || col != drawn_aim_color));
    bool ball_changed = !ball_drawn || nbx != drawn_bx || nby != drawn_by;

    /* erase */
    if (aim_drawn && (aim_changed || ball_changed)) {
        lcd_draw_line(drawn_bx, drawn_by, drawn_ax, drawn_ay, C_GRASS);
        int x0 = drawn_bx < drawn_ax ? drawn_bx : drawn_ax;
        int y0 = drawn_by < drawn_ay ? drawn_by : drawn_ay;
        int x1 = drawn_bx > drawn_ax ? drawn_bx : drawn_ax;
        int y1 = drawn_by > drawn_ay ? drawn_by : drawn_ay;
        restore_objects(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
        aim_drawn = false;
    }
    if (ball_drawn && ball_changed) {
        redraw_area(drawn_bx - BALL_R - 1, drawn_by - BALL_R - 1, 2 * BALL_R + 3, 2 * BALL_R + 3);
        ball_drawn = false;
    }

    /* draw */
    if (show_aim && !aim_drawn) {
        lcd_draw_line(nbx, nby, ax, ay, col);
        drawn_ax = ax; drawn_ay = ay; drawn_aim_color = col;
        aim_drawn = true;
    }
    if (!ball_drawn || aim_changed) {
        lcd_fill_circle(nbx, nby, BALL_R, C_BALL);
        drawn_bx = nbx; drawn_by = nby;
        ball_drawn = true;
    }

    if (hud_dirty) draw_hud();
    int px = show_aim ? (int)(p * BAR_W + 0.5f) : 0;
    if (px != drawn_bar) draw_power_bar(px);
}

static void draw_title(void)
{
    char s[32];
    lcd_fill_rect(0, 0, SCREEN_W, SCREEN_H, C_GRASS);
    lcd_draw_text_scaled(SCREEN_W / 2 - 7 * 9, 24, "LETS GO", C_TITLE, C_GRASS, 3);
    lcd_draw_text_scaled(SCREEN_W / 2 - 7 * 9, 54, "GOLFING", C_TITLE, C_GRASS, 3);

    /* little ball rolling to a hole for decoration */
    lcd_fill_circle(110, 96, HOLE_R + 1, C_RIM);
    lcd_fill_circle(110, 96, HOLE_R, C_HOLE);
    lcd_draw_line(140, 96, 196, 96, C_AIM);
    lcd_fill_circle(204, 96, BALL_R, C_BALL);

    lcd_fill_rect(40, 116, 240, 58, C_HUD);
    snprintf(s, sizeof s, "GAMES PLAYED: %d", save.games_played);
    text_center(122, s, C_TEXT, C_HUD);
    if (save.best_round) snprintf(s, sizeof s, "BEST ROUND:   %d", save.best_round);
    else                 snprintf(s, sizeof s, "BEST ROUND:   -");
    text_center(138, s, C_TEXT, C_HUD);
    if (save.last_round) snprintf(s, sizeof s, "LAST ROUND:   %d", save.last_round);
    else                 snprintf(s, sizeof s, "LAST ROUND:   -");
    text_center(154, s, C_TEXT, C_HUD);

    text_center(190, "PRESS BUTTON TO PLAY", C_AIM, C_GRASS);
    text_center(206, "HOLD 3 SEC TO RESET SCORES", C_TEXT, C_GRASS);
}

/* ============================== GAME FLOW =================================== */

static int total_par(void)
{
    int p = 0;
    for (int i = 0; i < NUM_LEVELS; i++) p += levels[i].par;
    return p;
}

static void enter_title(void)
{
    state = ST_TITLE;
    title_armed = false;
    title_hold = 0;
    draw_title();
}

static void start_level(int idx)
{
    level_idx = idx;
    strokes   = 0;
    bx = last_x = levels[idx].tee_x;
    by = last_y = levels[idx].tee_y;
    vx = vy = 0;
    power = 0;
    state = ST_AIM;

    draw_course();
    ball_drawn = false;
    aim_drawn  = false;
    drawn_bar  = 0;
    draw_hud();
}

static void start_round(void)
{
    total_strokes = 0;
    start_level(0);
}

/* Joystick -> aim angle + power. Called every tick while aiming. */
/* ADC application: center readings, smooth them, compute magnitude for power and atan2 for direction; dead zone ignores small movements. */
static void read_stick(void)
{
    float jx = (float)((int)adc_read_x() - ADC_CENTER);
    float jy = (float)((int)adc_read_y() - ADC_CENTER);
    if (FLIP_X) jx = -jx;
    if (FLIP_Y) jy = -jy;
    stick_x += (jx - stick_x) * STICK_SMOOTH;
    stick_y += (jy - stick_y) * STICK_SMOOTH;

    float mag = sqrtf(stick_x * stick_x + stick_y * stick_y);
    if (mag > DEADZONE) {
        float a = atan2f(stick_y, stick_x);
        float p = (mag - DEADZONE) / (float)(FULL_DEFLECT - DEADZONE);
        if (p > 1.0f) p = 1.0f;
        /* small hysteresis so the line doesn't shimmer from ADC noise */
        float d = a - aim_angle;
        if (d > PI_F)  d -= TWO_PI;
        if (d < -PI_F) d += TWO_PI;
        if (fabsf(d) > 0.015f) aim_angle = a;
        if (fabsf(p - power) > 0.01f || p >= 1.0f) power = p;
    } else {
        power = 0;            /* keep the last angle when centered */
    }

    hist_angle[hist_i] = aim_angle;
    hist_power[hist_i] = power;
    hist_i = (hist_i + 1) % LATCH_TICKS;
}

/* Clicking the stick can nudge it, so lock in the aim from a moment before the press */
static void latch_shot(void)
{
    /* hist_i now points at the oldest entry */
    shot_angle = hist_angle[hist_i];
    shot_power = hist_power[hist_i];
    if (shot_power < power * 0.5f) {   /* pressed right after moving: use current */
        shot_angle = aim_angle;
        shot_power = power;
    }
}

/* PWM application: play putt sound when locked shot is released. */
static void launch(void)
{
    float speed = shot_power * MAX_SPEED;
    vx = cosf(shot_angle) * speed;
    vy = sinf(shot_angle) * speed;
    last_x = bx;
    last_y = by;
    strokes++;
    hud_dirty = true;
    sound_play(SND_PUTT);
    state = ST_ROLL;
}

static const char *score_name(int diff)
{
    switch (diff) {
    case -3: return "ALBATROSS!";
    case -2: return "EAGLE!";
    case -1: return "BIRDIE!";
    case  0: return "PAR";
    case  1: return "BOGEY";
    case  2: return "DOUBLE BOGEY";
    default: return diff < 0 ? "AMAZING!" : "IN THE HOLE";
    }
}

/* I2C application: persist improved hole score; PWM application: play completion or penalty sound. */
static void finish_hole(bool sunk)
{
    char l1[32], l2[32];
    const char *title;
    const Level *L = &levels[level_idx];
    bool record = false;

    total_strokes += strokes;
    hud_dirty = true;

    if (sunk) {
        bx = L->hole_x;
        by = L->hole_y;
        if (save.best_stroke[level_idx] == 0 || strokes < save.best_stroke[level_idx]) {
            save.best_stroke[level_idx] = (uint8_t)strokes;
            golf_store_save(&save);
            record = true;
        }
        sound_play(strokes == 1 ? SND_HOLE_IN_ONE : SND_HOLE);
        title = strokes == 1 ? "HOLE IN ONE!" : score_name(strokes - L->par);
    } else {
        sound_play(SND_WATER);
        title = "PICKED UP";
    }

    render();
    if (hud_dirty) draw_hud();

    snprintf(l1, sizeof l1, "STROKES: %d   PAR: %d", strokes, L->par);
    if (record)
        snprintf(l2, sizeof l2, "NEW BEST FOR THIS HOLE!");
    else if (save.best_stroke[level_idx])
        snprintf(l2, sizeof l2, "HOLE BEST: %d", save.best_stroke[level_idx]);
    else
        l2[0] = 0;
    draw_panel(title, l1, l2[0] ? l2 : NULL, NULL);
    state = ST_HOLE_DONE;
}

/* I2C application: persist games played, last round and best round; PWM fanfare for a record. */
static void finish_round(void)
{
    char l1[32], l2[32], l3[32];
    int par = total_par();
    int total = total_strokes > 255 ? 255 : total_strokes;
    bool record = save.best_round == 0 || total < save.best_round;

    if (save.games_played < 255) save.games_played++;
    save.last_round = (uint8_t)total;
    if (record) save.best_round = (uint8_t)total;
    golf_store_save(&save);

    snprintf(l1, sizeof l1, "TOTAL: %d   PAR: %d", total, par);
    if (total == par)     snprintf(l2, sizeof l2, "EVEN PAR");
    else if (total < par) snprintf(l2, sizeof l2, "%d UNDER PAR", par - total);
    else                  snprintf(l2, sizeof l2, "%d OVER PAR", total - par);
    if (record) snprintf(l3, sizeof l3, "NEW BEST ROUND!");
    else        snprintf(l3, sizeof l3, "BEST ROUND: %d", save.best_round);

    if (record) sound_play(SND_HOLE_IN_ONE);
    draw_panel("ROUND OVER", l1, l2, l3);
    state = ST_ROUND_OVER;
}

/* PWM application: wall collisions above speed threshold and water hazards trigger sound effects. */
static void roll_ball(void)
{
    const Level *L = &levels[level_idx];

    /* move one axis at a time so we can bounce off walls cleanly */
    float nx = bx + vx;
    if (hits_wall(nx, by)) {
        if (fabsf(vx) > BOUNCE_SND_SPEED) sound_play(SND_BOUNCE);
        vx = -vx * WALL_BOUNCE;
    } else {
        bx = nx;
    }

    float ny = by + vy;
    if (hits_wall(bx, ny)) {
        if (fabsf(vy) > BOUNCE_SND_SPEED) sound_play(SND_BOUNCE);
        vy = -vy * WALL_BOUNCE;
    } else {
        by = ny;
    }

    /* terrain: sand is much slower than grass */
    float f = on_terrain(bx, by, R_SAND) ? FRICTION_SAND : FRICTION_GRASS;
    vx *= f;
    vy *= f;

    if (on_terrain(bx, by, R_WATER)) {     /* penalty: back to last spot, +1 stroke */
        sound_play(SND_WATER);
        bx = last_x;
        by = last_y;
        vx = vy = 0;
        strokes++;
        hud_dirty = true;
        power = 0;
        state = ST_AIM;
        return;
    }

    float dx = bx - L->hole_x, dy = by - L->hole_y;
    if (dx * dx + dy * dy < (float)HOLE_R * HOLE_R && ball_speed() < CAPTURE_SPEED) {
        finish_hole(true);
        return;
    }

    if (ball_speed() < STOP_SPEED) {
        vx = vy = 0;
        power = 0;
        if (strokes >= MAX_STROKES) {
            finish_hole(false);
            return;
        }
        state = ST_AIM;
    }
}

/* ============================= PUBLIC INTERFACE ============================= */

/* I2C loads saved scores at startup; GPIO reads initial button state; SPI draws title. */
void game_init(void)
{
    golf_load_save(&save);
    total_strokes = 0;
    aim_angle = 0;
    stick_x = stick_y = 0;
    btn_prev = button_down();
    enter_title();
}

/* GPIO button edges drive state transitions; ADC updates aim, PWM plays events, I2C saves scores, SPI renders changes. */
void game_tick(void)
{
    bool down     = button_down();
    bool pressed  = down && !btn_prev;
    bool released = !down && btn_prev;
    btn_prev = down;

    switch (state) {
    case ST_TITLE:
        if (!down) {
            if (title_armed && title_hold > 0 && title_hold < RESET_HOLD_TICKS) {
                start_round();
                break;
            }
            title_armed = true;
            title_hold = 0;
        } else if (title_armed) {
            if (++title_hold == RESET_HOLD_TICKS) {
                golf_clear_save(&save);
                sound_play(SND_WATER);
                draw_title();
                title_armed = false;       /* wait for release, don't start a game */
            }
        }
        break;

    case ST_AIM:
        read_stick();
        if (pressed) {
            latch_shot();
            if (shot_power >= MIN_POWER) state = ST_READY;
        }
        break;

    case ST_READY:
        if (released) launch();
        break;

    case ST_ROLL:
        roll_ball();
        break;

    case ST_HOLE_DONE:
        if (pressed) {
            if (level_idx + 1 < NUM_LEVELS) start_level(level_idx + 1);
            else                            finish_round();
        }
        break;

    case ST_ROUND_OVER:
        if (pressed) enter_title();
        break;
    }

    if (state == ST_AIM || state == ST_READY || state == ST_ROLL) render();
}
