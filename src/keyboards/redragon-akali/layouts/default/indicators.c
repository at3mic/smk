#include "indicators.h"
#include "kbdef.h"
#include "gpio.h"
#include "pwm.h"
#include "user_matrix.h"

// The stock LED matrix is the key matrix transposed: the 20 column lines are
// the LED common sinks (one column at a time), and the 21 PWM channels are
// seven rows x RGB.  Words 0-17 of a slot are the six keycap rows in RGB
// order (row 0 RGB, row 1 RGB, ...); words 18-20 are the side light strip.
#define LED_COLS MATRIX_COLS
#define LED_ROWS 7
#define LED_WORDS (LED_ROWS * 3)

// The stock firmware adds a per-channel bias to the duty value, so every
// channel gets its own DUTY1/DUTY2 phase offset.  Match that exactly: the
// channel index is the framebuffer word index (0-20), and the bias is
// 0x26 + index.  A zero colour becomes DUTY1 == DUTY2, which leaves the pin
// at the inactive level.
#define LED_WORD_DUTY(word, value) ((uint16_t)(0x26 + (word) + (uint16_t)(value) * 4u))

#define PALETTE_SIZE 8

// Effects are computed in the main loop into led_fb, never in the 400 us LED
// interrupt.  The interrupt then only copies 21 duty values out of the
// framebuffer, which is the same amount of work as a static colour build.
static __xdata uint8_t led_fb[LED_COLS][LED_WORDS];

// 32-step hue wheel, 11.25 degrees per step.
static __code const uint8_t wheel[32][3] = {
    {255, 0, 0},   {255, 48, 0},  {255, 96, 0},  {255, 143, 0}, {255, 191, 0}, {255, 239, 0},
    {223, 255, 0}, {175, 255, 0}, {128, 255, 0}, {80, 255, 0},  {32, 255, 0},  {0, 255, 16},
    {0, 255, 64},  {0, 255, 112}, {0, 255, 159}, {0, 255, 207}, {0, 255, 255}, {0, 207, 255},
    {0, 159, 255}, {0, 112, 255}, {0, 64, 255},  {0, 16, 255},  {32, 0, 255},  {80, 0, 255},
    {128, 0, 255}, {175, 0, 255}, {223, 0, 255}, {255, 0, 239}, {255, 0, 191}, {255, 0, 143},
    {255, 0, 96},  {255, 0, 48},
};

// white, red, orange, yellow, green, cyan, blue, purple
static __code const uint8_t palette[PALETTE_SIZE][3] = {
    {255, 255, 255}, {255, 0, 0}, {255, 96, 0},   {255, 255, 0},
    {0, 255, 0},     {0, 255, 255}, {0, 0, 255}, {255, 0, 255},
};

// col * 32 / 20: spreads one full hue wheel across the 20 columns.
static __code const uint8_t col_hue[LED_COLS] = {
    0, 1, 3, 4, 6, 8, 9, 11, 12, 14, 16, 17, 19, 20, 22, 24, 25, 27, 28, 30,
};

// Triangle breathe curve, 12% to 100%.
static __code const uint8_t breath_lut[32] = {
    32,  47,  62,  77,  92,  107, 122, 137, 152, 167, 182, 197, 212, 227, 242, 255,
    255, 242, 227, 212, 197, 182, 167, 152, 137, 122, 107, 92,  77,  62,  47,  32,
};

// Raised cosine: bright band for moving waves.
static __code const uint8_t wave_lut[32] = {
    255, 253, 247, 236, 222, 205, 186, 165, 143, 122, 101, 82, 65, 51, 40, 34,
    32,  34,  40,  51,  65,  82,  101, 122, 143, 165, 186, 205, 222, 236, 247, 253,
};

// Flicker levels for the fire effect.
static __code const uint8_t fire_lut[32] = {
    255, 190, 230, 160, 245, 200, 175, 250, 215, 185, 240, 205, 165, 235, 195, 255,
    180, 225, 155, 245, 210, 190, 250, 170, 230, 200, 160, 240, 185, 220, 255, 175,
};

enum {
    LED_MODE_SOLID = 0,
    LED_MODE_BREATHE,
    LED_MODE_RAINBOW,
    LED_MODE_AURORA,
    LED_MODE_SUNSET,
    LED_MODE_NEON,
    LED_MODE_OCEAN,
    LED_MODE_FIRE,
    LED_MODE_COUNT,
};

static uint8_t key_mode = LED_MODE_RAINBOW;
static uint8_t side_mode = LED_MODE_AURORA;
static uint8_t key_color;
static uint8_t side_color;
static uint8_t led_col;
static uint8_t anim;
static volatile bool render_dirty;

void indicators_cycle_key_color(void)
{
    key_color = (uint8_t)((key_color + 1) & (PALETTE_SIZE - 1));
    render_dirty = true;
}

void indicators_cycle_side_color(void)
{
    side_color = (uint8_t)((side_color + 1) & (PALETTE_SIZE - 1));
    render_dirty = true;
}

void indicators_cycle_key_mode(void)
{
    key_mode = (uint8_t)((key_mode + 1) % LED_MODE_COUNT);
    render_dirty = true;
}

void indicators_cycle_side_mode(void)
{
    side_mode = (uint8_t)((side_mode + 1) % LED_MODE_COUNT);
    render_dirty = true;
}

static uint8_t lut_lerp(const __code uint8_t *lut, uint8_t pos)
{
    const uint8_t idx  = (uint8_t)((pos >> 3) & 31);
    const uint8_t frac = (uint8_t)(pos & 7);
    const uint8_t a    = lut[idx];
    const uint8_t b    = lut[(uint8_t)((idx + 1) & 31)];

    return (uint8_t)(((uint16_t)a * (8 - frac) + (uint16_t)b * frac) >> 3);
}

// Smoothly blend between adjacent wheel entries.  pos is an 8-bit phase, so
// every effect moves in 1/256th of a hue step instead of jumping a whole table
// entry at a time.
static void wheel_lerp(uint8_t pos, uint8_t *r, uint8_t *g, uint8_t *b)
{
    const uint8_t idx  = (uint8_t)((pos >> 3) & 31);
    const uint8_t frac = (uint8_t)(pos & 7);
    const uint8_t inv  = (uint8_t)(8 - frac);
    const __code uint8_t *c0 = wheel[idx];
    const __code uint8_t *c1 = wheel[(uint8_t)((idx + 1) & 31)];

    *r = (uint8_t)(((uint16_t)c0[0] * inv + (uint16_t)c1[0] * frac) >> 3);
    *g = (uint8_t)(((uint16_t)c0[1] * inv + (uint16_t)c1[1] * frac) >> 3);
    *b = (uint8_t)(((uint16_t)c0[2] * inv + (uint16_t)c1[2] * frac) >> 3);
}

static void paint(uint8_t mode, uint8_t color, uint8_t col, __xdata uint8_t *dst, uint8_t count)
{
    uint8_t scale = 255;
    uint8_t r     = 0;
    uint8_t g     = 0;
    uint8_t b     = 0;
    uint8_t hue;

    switch (mode) {
    case LED_MODE_SOLID:
        r = palette[color][0];
        g = palette[color][1];
        b = palette[color][2];
        break;

    case LED_MODE_BREATHE:
        r     = palette[color][0];
        g     = palette[color][1];
        b     = palette[color][2];
        scale = lut_lerp(breath_lut, anim);
        break;

    case LED_MODE_RAINBOW:
        hue = (uint8_t)(anim + (uint16_t)col_hue[col] * 8u);
        wheel_lerp(hue, &r, &g, &b);
        break;

    case LED_MODE_AURORA:
        // Blue to violet, drifting slowly, with a travelling brightness wave.
        hue = (uint8_t)(18u * 8u + (anim >> 1) + (uint16_t)(col_hue[col] >> 2) * 8u);
        wheel_lerp(hue, &r, &g, &b);
        scale = lut_lerp(wave_lut, (uint8_t)(anim + (uint16_t)col * 24u));
        break;

    case LED_MODE_SUNSET:
        // Magenta through red to orange, drifting slowly.
        hue = (uint8_t)(27u * 8u + (anim >> 2) + (uint16_t)(col_hue[col] >> 2) * 8u);
        wheel_lerp(hue, &r, &g, &b);
        break;

    case LED_MODE_NEON:
        // Alternating cyan and magenta, rotating together.
        hue = (uint8_t)(16u * 8u + (anim >> 1) + ((col & 1) ? 8u * 8u : 0u));
        wheel_lerp(hue, &r, &g, &b);
        break;

    case LED_MODE_OCEAN:
        // Teal to blue with a travelling brightness wave.
        hue   = (uint8_t)(14u * 8u + (anim >> 3) + (uint16_t)(col_hue[col] >> 2) * 8u);
        scale = lut_lerp(wave_lut, (uint8_t)(anim + (uint16_t)col * 32u));
        wheel_lerp(hue, &r, &g, &b);
        break;

    case LED_MODE_FIRE:
        // Red to yellow with per-column flicker.
        hue   = (uint8_t)((anim >> 1) + (uint16_t)(col_hue[col] >> 2) * 8u);
        scale = fire_lut[((anim >> 2) + col * 7) & 31];
        wheel_lerp(hue, &r, &g, &b);
        break;

    default:
        break;
    }

    if (scale != 255) {
        r = (uint8_t)(((uint16_t)r * scale) >> 8);
        g = (uint8_t)(((uint16_t)g * scale) >> 8);
        b = (uint8_t)(((uint16_t)b * scale) >> 8);
    }

    while (count >= 3) {
        *dst++ = r;
        *dst++ = g;
        *dst++ = b;
        count = (uint8_t)(count - 3);
    }
}

void indicators_init(void)
{
    for (uint8_t col = 0; col < LED_COLS; col++) {
        for (uint8_t word = 0; word < LED_WORDS; word++) {
            led_fb[col][word] = 0;
        }
    }
    render_dirty = false;
}

void indicators_render(void)
{
    if (!render_dirty) {
        return;
    }
    render_dirty = false;

    for (uint8_t col = 0; col < LED_COLS; col++) {
        paint(key_mode, key_color, col, led_fb[col], 18);
        paint(side_mode, side_color, col, led_fb[col] + 18, 3);
    }
}

static void load_slot(uint8_t col)
{
    // Row 0 (words 0-2): PWM20-22
    SET_PWM_DUTY_2(PWM20, LED_WORD_DUTY(0, led_fb[col][0]));
    SET_PWM_DUTY_2(PWM21, LED_WORD_DUTY(1, led_fb[col][1]));
    SET_PWM_DUTY_2(PWM22, LED_WORD_DUTY(2, led_fb[col][2]));

    // Row 1 (words 3-5): PWM23-25
    SET_PWM_DUTY_2(PWM23, LED_WORD_DUTY(3, led_fb[col][3]));
    SET_PWM_DUTY_2(PWM24, LED_WORD_DUTY(4, led_fb[col][4]));
    SET_PWM_DUTY_2(PWM25, LED_WORD_DUTY(5, led_fb[col][5]));

    // Row 2 (words 6-8): PWM10-12
    SET_PWM_DUTY_2(PWM10, LED_WORD_DUTY(6, led_fb[col][6]));
    SET_PWM_DUTY_2(PWM11, LED_WORD_DUTY(7, led_fb[col][7]));
    SET_PWM_DUTY_2(PWM12, LED_WORD_DUTY(8, led_fb[col][8]));

    // Row 3 (words 9-11): PWM13-15
    SET_PWM_DUTY_2(PWM13, LED_WORD_DUTY(9, led_fb[col][9]));
    SET_PWM_DUTY_2(PWM14, LED_WORD_DUTY(10, led_fb[col][10]));
    SET_PWM_DUTY_2(PWM15, LED_WORD_DUTY(11, led_fb[col][11]));

    // Row 4 (words 12-14): PWM03-05
    SET_PWM_DUTY_2(PWM03, LED_WORD_DUTY(12, led_fb[col][12]));
    SET_PWM_DUTY_2(PWM04, LED_WORD_DUTY(13, led_fb[col][13]));
    SET_PWM_DUTY_2(PWM05, LED_WORD_DUTY(14, led_fb[col][14]));

    // Row 5 (words 15-17): PWM00-02
    SET_PWM_DUTY_2(PWM00, LED_WORD_DUTY(15, led_fb[col][15]));
    SET_PWM_DUTY_2(PWM01, LED_WORD_DUTY(16, led_fb[col][16]));
    SET_PWM_DUTY_2(PWM02, LED_WORD_DUTY(17, led_fb[col][17]));

    // Row 6 (words 18-20, side strip): PWM30-32
    SET_PWM_DUTY_2(PWM30, LED_WORD_DUTY(18, led_fb[col][18]));
    SET_PWM_DUTY_2(PWM31, LED_WORD_DUTY(19, led_fb[col][19]));
    SET_PWM_DUTY_2(PWM32, LED_WORD_DUTY(20, led_fb[col][20]));
}

void indicators_start(void)
{
    led_col      = 0;
    anim         = 0;
    render_dirty = true;

    indicators_render();
    indicators_pwm_disable();
}

void indicators_pre_update(void)
{
    // The matrix scan leaves the column pins as inputs. Take them back and
    // blank the previous column before the next subframe is loaded.
    user_matrix_scan_pre();
    indicators_pwm_disable();
}

bool indicators_update_step(keyboard_state_t *keyboard, uint8_t current_step)
{
    keyboard;
    current_step;

    load_slot(led_col);
    indicators_pwm_enable();
    user_matrix_col_select(led_col);

    if (++led_col >= LED_COLS) {
        led_col = 0;
        anim++;
        render_dirty = true;
        return true;
    }

    return false;
}

void indicators_post_update(void) {}

void indicators_pwm_enable(void)
{
    PWM00CON = (uint8_t)(PWM_MODE_ENABLE | PWM_SS | PWM_CLK_DIV_4);
    PWM01CON = PWM_SS;
    PWM02CON = PWM_SS;
    PWM03CON = PWM_SS;
    PWM04CON = PWM_SS;
    PWM05CON = PWM_SS;

    PWM10CON = (uint8_t)(PWM_MODE_ENABLE | PWM_SS | PWM_CLK_DIV_4);
    PWM11CON = PWM_SS;
    PWM12CON = PWM_SS;
    PWM13CON = PWM_SS;
    PWM14CON = PWM_SS;
    PWM15CON = PWM_SS;

    PWM20CON = (uint8_t)(PWM_MODE_ENABLE | PWM_SS | PWM_CLK_DIV_4);
    PWM21CON = PWM_SS;
    PWM22CON = PWM_SS;
    PWM23CON = PWM_SS;
    PWM24CON = PWM_SS;
    PWM25CON = PWM_SS;

    PWM30CON = (uint8_t)(PWM_MODE_ENABLE | PWM_SS | PWM_CLK_DIV_4);
    PWM31CON = PWM_SS;
    PWM32CON = PWM_SS;
    PWM33CON = 0;
}

void indicators_pwm_disable(void)
{
    user_matrix_cols_deselect_all();

    PWM00CON = PWM_CON_PARKED;
    PWM01CON = 0;
    PWM02CON = 0;
    PWM03CON = 0;
    PWM04CON = 0;
    PWM05CON = 0;

    PWM10CON = PWM_CON_PARKED;
    PWM11CON = 0;
    PWM12CON = 0;
    PWM13CON = 0;
    PWM14CON = 0;
    PWM15CON = 0;

    PWM20CON = PWM_CON_PARKED;
    PWM21CON = 0;
    PWM22CON = 0;
    PWM23CON = 0;
    PWM24CON = 0;
    PWM25CON = 0;

    PWM30CON = PWM_CON_PARKED;
    PWM31CON = 0;
    PWM32CON = 0;
    PWM33CON = 0;
}
