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

// white, red, orange, yellow, green, cyan, blue, purple
static const led_rgb_t palette[] = {
    {255, 255, 255},
    {255, 0, 0},
    {255, 96, 0},
    {255, 255, 0},
    {0, 255, 0},
    {0, 255, 255},
    {0, 0, 255},
    {255, 0, 255},
};

#define PALETTE_SIZE (sizeof(palette) / sizeof(palette[0]))

static uint8_t key_color;
static uint8_t side_color;
static uint8_t led_col;

void indicators_cycle_key_color(void)
{
    key_color = (uint8_t)((key_color + 1) % PALETTE_SIZE);
}

void indicators_cycle_side_color(void)
{
    side_color = (uint8_t)((side_color + 1) % PALETTE_SIZE);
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
    led_col = 0;
    set_slot_color(&palette[key_color], &palette[side_color]);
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

    set_slot_color(&palette[key_color], &palette[side_color]);
    indicators_pwm_enable();
    user_matrix_col_select(led_col);

    if (++led_col >= LED_COLS) {
        led_col = 0;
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
