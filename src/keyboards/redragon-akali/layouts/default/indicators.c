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

// The stock firmware adds a per-channel bias to the duty value, so every
// channel gets its own DUTY1/DUTY2 phase offset.  Match that exactly: the
// channel index is the framebuffer word index (0-20), and the bias is
// 0x26 + index.  A zero colour becomes DUTY1 == DUTY2, which leaves the pin
// at the inactive level.
#define LED_WORD_DUTY(word, value) ((uint16_t)(0x26 + (word) + (uint16_t)(value) * 4u))

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} led_rgb_t;

// Colours selected with Fn+Space (keys) and Fn+Z (side strip).
static const led_rgb_t palette[] = {
    {255, 255, 255}, // white
    {255, 0, 0},     // red
    {255, 96, 0},    // orange
    {255, 255, 0},   // yellow
    {0, 255, 0},     // green
    {0, 255, 255},   // cyan
    {0, 0, 255},     // blue
    {255, 0, 255},   // purple
};

#define PALETTE_SIZE (sizeof(palette) / sizeof(palette[0]))

// 24-step hue wheel, 15 degrees per entry.
static const led_rgb_t wheel[] = {
    {255, 0, 0},   {255, 64, 0},  {255, 128, 0}, {255, 191, 0},
    {255, 255, 0}, {191, 255, 0}, {128, 255, 0}, {64, 255, 0},
    {0, 255, 0},   {0, 255, 64},  {0, 255, 128}, {0, 255, 191},
    {0, 255, 255}, {0, 191, 255}, {0, 128, 255}, {0, 64, 255},
    {0, 0, 255},   {64, 0, 255},  {128, 0, 255}, {191, 0, 255},
    {255, 0, 255}, {255, 0, 191}, {255, 0, 128}, {255, 0, 64},
};

#define WHEEL_SIZE (sizeof(wheel) / sizeof(wheel[0]))

// 16-step breathing curve, 12% to 100%.
static const uint8_t breathe_scale[16] = {
    32, 56, 84, 116, 150, 184, 214, 238,
    255, 238, 214, 184, 150, 116, 84, 56,
};

enum {
    MODE_SOLID = 0,
    MODE_BREATHE,
    MODE_RAINBOW,
    MODE_AURORA,
    MODE_SUNSET,
    MODE_NEON,
    MODE_OCEAN,
    MODE_FIRE,
    MODE_COUNT,
};

static uint8_t key_mode;
static uint8_t side_mode;
static uint8_t key_color;
static uint8_t side_color;
static uint8_t led_col;
static uint8_t frame;
static uint8_t wheel_shift;

void indicators_cycle_key_color(void)
{
    key_color = (uint8_t)((key_color + 1) % PALETTE_SIZE);
}

void indicators_cycle_side_color(void)
{
    side_color = (uint8_t)((side_color + 1) % PALETTE_SIZE);
}

void indicators_cycle_key_mode(void)
{
    key_mode = (uint8_t)((key_mode + 1) % MODE_COUNT);
}

void indicators_cycle_side_mode(void)
{
    side_mode = (uint8_t)((side_mode + 1) % MODE_COUNT);
}

static led_rgb_t scale_rgb(const led_rgb_t *color, uint8_t scale)
{
    led_rgb_t out;
    out.r = (uint8_t)(((uint16_t)color->r * scale) >> 8);
    out.g = (uint8_t)(((uint16_t)color->g * scale) >> 8);
    out.b = (uint8_t)(((uint16_t)color->b * scale) >> 8);
    return out;
}

static uint8_t wheel_index(uint8_t base, uint8_t span, uint8_t slot, uint8_t shift)
{
    uint16_t idx = (uint16_t)base + shift;

    idx += (uint16_t)span * slot / LED_COLS;
    while (idx >= WHEEL_SIZE) {
        idx -= WHEEL_SIZE;
    }
    return (uint8_t)idx;
}

static led_rgb_t color_for_mode(uint8_t mode, uint8_t color, uint8_t slot)
{
    led_rgb_t out;

    switch (mode) {
    case MODE_BREATHE:
        return scale_rgb(&palette[color], breathe_scale[(frame >> 4) & 15]);
    case MODE_RAINBOW:
        return wheel[wheel_index(0, WHEEL_SIZE, slot, wheel_shift)];
    case MODE_AURORA:
        // Cyan through blue to violet.
        return wheel[wheel_index(10, 8, slot, wheel_shift >> 1)];
    case MODE_SUNSET:
        // Magenta through red to orange.
        return wheel[wheel_index(20, 8, slot, wheel_shift >> 1)];
    case MODE_NEON:
        // Alternating magenta and cyan, slowly rotating.
        out = wheel[wheel_index((slot & 1) ? 20 : 12, 0, slot, wheel_shift >> 2)];
        return out;
    case MODE_OCEAN:
        // Cyan through blue.
        return wheel[wheel_index(12, 6, slot, wheel_shift >> 1)];
    case MODE_FIRE:
        // Red through orange to yellow, with a little per-column flicker.
        out = wheel[wheel_index(0, 4, slot, wheel_shift >> 1)];
        return scale_rgb(&out, (uint8_t)(200u + ((frame * 13u + slot * 29u) & 55u)));
    case MODE_SOLID:
    default:
        return palette[color];
    }
}

static void set_slot_color(const led_rgb_t *key, const led_rgb_t *side)
{
    // Row 0 (words 0-2): PWM20-22
    SET_PWM_DUTY_2(PWM20, LED_WORD_DUTY(0, key->r));
    SET_PWM_DUTY_2(PWM21, LED_WORD_DUTY(1, key->g));
    SET_PWM_DUTY_2(PWM22, LED_WORD_DUTY(2, key->b));

    // Row 1 (words 3-5): PWM23-25
    SET_PWM_DUTY_2(PWM23, LED_WORD_DUTY(3, key->r));
    SET_PWM_DUTY_2(PWM24, LED_WORD_DUTY(4, key->g));
    SET_PWM_DUTY_2(PWM25, LED_WORD_DUTY(5, key->b));

    // Row 2 (words 6-8): PWM10-12
    SET_PWM_DUTY_2(PWM10, LED_WORD_DUTY(6, key->r));
    SET_PWM_DUTY_2(PWM11, LED_WORD_DUTY(7, key->g));
    SET_PWM_DUTY_2(PWM12, LED_WORD_DUTY(8, key->b));

    // Row 3 (words 9-11): PWM13-15
    SET_PWM_DUTY_2(PWM13, LED_WORD_DUTY(9, key->r));
    SET_PWM_DUTY_2(PWM14, LED_WORD_DUTY(10, key->g));
    SET_PWM_DUTY_2(PWM15, LED_WORD_DUTY(11, key->b));

    // Row 4 (words 12-14): PWM03-05
    SET_PWM_DUTY_2(PWM03, LED_WORD_DUTY(12, key->r));
    SET_PWM_DUTY_2(PWM04, LED_WORD_DUTY(13, key->g));
    SET_PWM_DUTY_2(PWM05, LED_WORD_DUTY(14, key->b));

    // Row 5 (words 15-17): PWM00-02
    SET_PWM_DUTY_2(PWM00, LED_WORD_DUTY(15, key->r));
    SET_PWM_DUTY_2(PWM01, LED_WORD_DUTY(16, key->g));
    SET_PWM_DUTY_2(PWM02, LED_WORD_DUTY(17, key->b));

    // Row 6 (words 18-20, side strip): PWM30-32
    SET_PWM_DUTY_2(PWM30, LED_WORD_DUTY(18, side->r));
    SET_PWM_DUTY_2(PWM31, LED_WORD_DUTY(19, side->g));
    SET_PWM_DUTY_2(PWM32, LED_WORD_DUTY(20, side->b));
}

void indicators_start(void)
{
    // Boot with a theme rather than a flat colour. Both sides stay
    // independently cyclable with the Fn controls.
    key_mode    = MODE_AURORA;
    side_mode   = MODE_NEON;
    led_col     = 0;
    frame       = 0;
    wheel_shift = 0;

    {
        led_rgb_t key  = color_for_mode(key_mode, key_color, 0);
        led_rgb_t side = color_for_mode(side_mode, side_color, 0);
        set_slot_color(&key, &side);
    }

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
    led_rgb_t key;
    led_rgb_t side;

    keyboard;
    current_step;

    key  = color_for_mode(key_mode, key_color, led_col);
    side = color_for_mode(side_mode, side_color, led_col);
    set_slot_color(&key, &side);

    indicators_pwm_enable();
    user_matrix_col_select(led_col);

    if (++led_col >= LED_COLS) {
        led_col = 0;
        frame++;
        if ((frame & 7) == 0) {
            wheel_shift++;
            if (wheel_shift >= WHEEL_SIZE) {
                wheel_shift = 0;
            }
        }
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
