#include "indicators.h"
#include "badapple_data.h"
#include "kbdef.h"
#include "gpio.h"
#include "pwm.h"
#include "settings.h"
#include "tick.h"
#include "user_matrix.h"
#if DEBUG == 1
#    include "debug.h"
#endif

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

// Crossfade support: when a mode or colour changes, copy the frame that is
// currently on the LEDs aside and blend it out over the next 16 main-loop
// frames.  This stays entirely in the main loop; the LED interrupt still only
// sees the finished framebuffer.
#define FADE_STEPS 16
#define FADE_SHIFT 4

static __xdata uint8_t led_prev[LED_COLS][LED_WORDS];
static uint8_t fade_key;
static uint8_t fade_side;
#if DEBUG == 1
static uint8_t fade_key_start;
static uint8_t fade_side_start;
#endif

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

enum {
    LED_MODE_SOLID = 0,
    LED_MODE_BREATHE,
    LED_MODE_RAINBOW,
    LED_MODE_SUNSET,
    LED_MODE_NEON,
    LED_MODE_OCEAN,
    LED_MODE_BAD_APPLE,
    LED_MODE_COUNT,
};

// The side strip cycles the animated effects only; Bad Apple is a keycap mode.
#define SIDE_MODE_COUNT LED_MODE_BAD_APPLE

// The selected modes and colours live in the persistent settings record, so
// they survive a power cycle.  The field names are shared with other boards.
#define KEY_MODE        user_settings.led_effect
#define KEY_COLOR       user_settings.led_color
#define KEY_SPEED       user_settings.led_speed
#define KEY_BRIGHTNESS  user_settings.led_brightness
#define SIDE_MODE       user_settings.ul_effect
#define SIDE_COLOR      user_settings.ul_color
#define SIDE_SPEED      user_settings.ul_speed
#define SIDE_BRIGHTNESS user_settings.ul_brightness

#define LED_SPEED_MIN          1
#define LED_SPEED_MAX          8
#define LED_SPEED_DEFAULT      1
#define LED_BRIGHTNESS_DEFAULT 255

// brightness steps cycled by Fn+comma, brightest first
static __code const uint8_t brightness_levels[] = {255, 192, 128, 64, 0};

static uint8_t led_col;
static uint8_t anim;
static uint8_t key_phase;
static uint8_t side_phase;
static uint16_t ba_frame;
static uint8_t ba_sub;
static uint8_t ba_need;
static volatile bool render_dirty;

static void snapshot_key(void)
{
    for (uint8_t col = 0; col < LED_COLS; col++) {
        for (uint8_t word = 0; word < 18; word++) {
            led_prev[col][word] = led_fb[col][word];
        }
    }
    fade_key = FADE_STEPS;
#if DEBUG == 1
    fade_key_start = anim;
#endif
}

static void snapshot_side(void)
{
    for (uint8_t col = 0; col < LED_COLS; col++) {
        for (uint8_t word = 18; word < LED_WORDS; word++) {
            led_prev[col][word] = led_fb[col][word];
        }
    }
    fade_side = FADE_STEPS;
#if DEBUG == 1
    fade_side_start = anim;
#endif
}

void indicators_cycle_key_color(void)
{
    snapshot_key();
    KEY_COLOR = (uint8_t)((KEY_COLOR + 1) & (PALETTE_SIZE - 1));
    settings_mark_dirty();
    render_dirty = true;
}

void indicators_cycle_side_color(void)
{
    snapshot_side();
    SIDE_COLOR = (uint8_t)((SIDE_COLOR + 1) & (PALETTE_SIZE - 1));
    settings_mark_dirty();
    render_dirty = true;
}

void indicators_cycle_key_mode(void)
{
    snapshot_key();
    KEY_MODE = (uint8_t)((KEY_MODE + 1) % LED_MODE_COUNT);
    if (KEY_MODE == LED_MODE_BAD_APPLE) {
        ba_frame = 0;
        ba_sub   = 0;
        ba_need  = 1;
    }
    settings_mark_dirty();
    render_dirty = true;
}

void indicators_cycle_side_mode(void)
{
    snapshot_side();
    SIDE_MODE = (uint8_t)((SIDE_MODE + 1) % SIDE_MODE_COUNT);
    settings_mark_dirty();
    render_dirty = true;
}

void indicators_cycle_key_speed(void)
{
    KEY_SPEED = KEY_SPEED >= LED_SPEED_MAX ? LED_SPEED_MIN : (uint8_t)(KEY_SPEED + 1);
    settings_mark_dirty();
}

void indicators_cycle_side_speed(void)
{
    SIDE_SPEED = SIDE_SPEED >= LED_SPEED_MAX ? LED_SPEED_MIN : (uint8_t)(SIDE_SPEED + 1);
    settings_mark_dirty();
}

void indicators_cycle_brightness(void)
{
    uint8_t level = 1;

    for (uint8_t i = 0; i < sizeof(brightness_levels); i++) {
        if (KEY_BRIGHTNESS == brightness_levels[i]) {
            level = (uint8_t)((i + 1) % sizeof(brightness_levels));
            break;
        }
    }

    KEY_BRIGHTNESS  = brightness_levels[level];
    SIDE_BRIGHTNESS = brightness_levels[level];
    settings_mark_dirty();
    render_dirty = true;
}

void indicators_apply_defaults(void)
{
    KEY_MODE            = LED_MODE_RAINBOW;
    KEY_COLOR           = 0;
    KEY_SPEED           = LED_SPEED_DEFAULT;
    KEY_BRIGHTNESS      = LED_BRIGHTNESS_DEFAULT;
    SIDE_MODE           = LED_MODE_OCEAN;
    SIDE_COLOR          = 0;
    SIDE_SPEED          = LED_SPEED_DEFAULT;
    SIDE_BRIGHTNESS     = LED_BRIGHTNESS_DEFAULT;
}

void indicators_validate_settings(void)
{
    if (KEY_MODE >= LED_MODE_COUNT) {
        KEY_MODE = LED_MODE_RAINBOW;
    }
    if (SIDE_MODE >= SIDE_MODE_COUNT) {
        SIDE_MODE = LED_MODE_OCEAN;
    }
    if (KEY_COLOR >= PALETTE_SIZE) {
        KEY_COLOR = 0;
    }
    if (SIDE_COLOR >= PALETTE_SIZE) {
        SIDE_COLOR = 0;
    }
    if (KEY_SPEED < LED_SPEED_MIN || KEY_SPEED > LED_SPEED_MAX) {
        KEY_SPEED = LED_SPEED_DEFAULT;
    }
    if (SIDE_SPEED < LED_SPEED_MIN || SIDE_SPEED > LED_SPEED_MAX) {
        SIDE_SPEED = LED_SPEED_DEFAULT;
    }
}

// SDCC widens every 8x8 product to a 16-bit __mulint call.  At 2 MIPS that
// costs tens of milliseconds per fade frame, so the LED math takes the 8051
// hardware multiplier directly; the operands go through IDATA scratch.
static __data uint8_t mul_a;
static __data uint8_t mul_b;

static uint16_t mul8(void) __naked
{
    (void)mul_a;
    (void)mul_b;
    __asm
        mov  a, _mul_a
        mov  b, _mul_b
        mul  ab
        mov  dpl, a
        mov  dph, b
        ret
    __endasm;
}

static uint8_t mix8(uint8_t a, uint8_t wa, uint8_t b, uint8_t wb, uint8_t shift)
{
    mul_a       = a;
    mul_b       = wa;
    uint16_t sum = mul8();
    mul_a        = b;
    mul_b        = wb;
    sum += mul8();

    return (uint8_t)(sum >> shift);
}

static uint8_t scale8(uint8_t value, uint8_t scale)
{
    mul_a = value;
    mul_b = scale;
    return (uint8_t)(mul8() >> 8);
}

static uint8_t lut_lerp(const __code uint8_t *lut, uint8_t pos)
{
    const uint8_t idx  = (uint8_t)((pos >> 3) & 31);
    const uint8_t frac = (uint8_t)(pos & 7);
    const uint8_t a    = lut[idx];
    const uint8_t b    = lut[(uint8_t)((idx + 1) & 31)];

    return mix8(a, (uint8_t)(8 - frac), b, frac, 3);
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

    *r = mix8(c0[0], inv, c1[0], frac, 3);
    *g = mix8(c0[1], inv, c1[1], frac, 3);
    *b = mix8(c0[2], inv, c1[2], frac, 3);
}

static void paint(uint8_t mode, uint8_t color, uint8_t col, uint8_t phase, uint8_t brightness,
                  __xdata uint8_t *dst, uint8_t count)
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
        scale = lut_lerp(breath_lut, phase);
        break;

    case LED_MODE_RAINBOW:
        hue = (uint8_t)(phase + (uint16_t)col_hue[col] * 8u);
        wheel_lerp(hue, &r, &g, &b);
        break;

    case LED_MODE_SUNSET:
        // Magenta through red to orange, drifting slowly.
        hue = (uint8_t)(27u * 8u + (phase >> 2) + (uint16_t)(col_hue[col] >> 2) * 8u);
        wheel_lerp(hue, &r, &g, &b);
        break;

    case LED_MODE_NEON:
        // Alternating cyan and magenta, rotating together.
        hue = (uint8_t)(16u * 8u + (phase >> 1) + ((col & 1) ? 8u * 8u : 0u));
        wheel_lerp(hue, &r, &g, &b);
        break;

    case LED_MODE_OCEAN:
        // Teal to blue with a travelling brightness wave.
        hue   = (uint8_t)(14u * 8u + (phase >> 3) + (uint16_t)(col_hue[col] >> 2) * 8u);
        scale = lut_lerp(wave_lut, (uint8_t)(phase + (uint16_t)col * 32u));
        wheel_lerp(hue, &r, &g, &b);
        break;

    default:
        break;
    }

    if (scale != 255) {
        r = scale8(r, scale);
        g = scale8(g, scale);
        b = scale8(b, scale);
    }

    if (brightness != 255) {
        r = scale8(r, brightness);
        g = scale8(g, brightness);
        b = scale8(b, brightness);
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
            led_fb[col][word]   = 0;
            led_prev[col][word] = 0;
        }
    }
    fade_key     = 0;
    fade_side    = 0;
    key_phase    = 0;
    side_phase   = 0;
    ba_frame     = 0;
    ba_sub       = 0;
    ba_need      = 1;
    render_dirty = false;
}

static __data uint8_t blend_keep;
static __data uint8_t blend_fade;

static uint8_t blend_byte(uint8_t a, uint8_t b)
{
    mul_a       = a;
    mul_b       = blend_keep;
    uint16_t sum = mul8();
    mul_a        = b;
    mul_b        = blend_fade;
    sum += mul8();

    return (uint8_t)((sum + (FADE_STEPS / 2)) >> FADE_SHIFT);
}

static void blend_key(uint8_t keep)
{
    blend_keep = keep;
    blend_fade = fade_key;

    for (uint8_t col = 0; col < LED_COLS; col++) {
        __xdata uint8_t *dst = led_fb[col];
        __xdata uint8_t *old = led_prev[col];

        for (uint8_t word = 0; word < 18; word++) {
            *dst = blend_byte(*dst, *old);
            dst++;
            old++;
        }
    }
}

static void blend_side(uint8_t keep)
{
    blend_keep = keep;
    blend_fade = fade_side;

    for (uint8_t col = 0; col < LED_COLS; col++) {
        __xdata uint8_t *dst = led_fb[col] + 18;
        __xdata uint8_t *old = led_prev[col] + 18;

        for (uint8_t word = 18; word < LED_WORDS; word++) {
            *dst = blend_byte(*dst, *old);
            dst++;
            old++;
        }
    }
}

static void render_badapple(void)
{
    const __code uint8_t *bits = &badapple_frames[(uint16_t)ba_frame * 8u];
    const uint8_t level        = KEY_BRIGHTNESS;

    for (uint8_t col = 0; col < LED_COLS; col++) {
        for (uint8_t word = 0; word < 18; word++) {
            led_fb[col][word] = 0;
        }
    }

    for (uint8_t i = 0; i < BADAPPLE_KEYS; i++) {
        if (bits[i >> 3] & (uint8_t)(1u << (i & 7))) {
            uint8_t col  = badapple_key_col[i];
            uint8_t word = badapple_key_word[i];

            led_fb[col][word]     = level;
            led_fb[col][word + 1] = level;
            led_fb[col][word + 2] = level;
        }
    }
}

void indicators_render(void)
{
    if (!render_dirty) {
        return;
    }
    render_dirty = false;

    if (KEY_MODE == LED_MODE_BAD_APPLE) {
        // Redraw during a crossfade so the blend always sees the new frame.
        if (ba_need || fade_key) {
            render_badapple();
            ba_need = 0;
        }

        // The main loop renders one full 20-column frame per pass, so hold
        // each video frame for five passes to play at 20 fps.
        if (++ba_sub >= 5) {
            ba_sub = 0;
            if (++ba_frame >= BADAPPLE_FRAME_COUNT) {
                ba_frame = 0;
            }
            ba_need = 1;
        }
    } else {
        key_phase = (uint8_t)(key_phase + KEY_SPEED);

        for (uint8_t col = 0; col < LED_COLS; col++) {
            paint(KEY_MODE, KEY_COLOR, col, key_phase, KEY_BRIGHTNESS, led_fb[col], 18);
        }
    }

    side_phase = (uint8_t)(side_phase + SIDE_SPEED);

    for (uint8_t col = 0; col < LED_COLS; col++) {
        paint(SIDE_MODE, SIDE_COLOR, col, side_phase, SIDE_BRIGHTNESS, led_fb[col] + 18, 3);
    }

    if (fade_key) {
        blend_key((uint8_t)(FADE_STEPS - fade_key));
        fade_key--;
#if DEBUG == 1
        if (!fade_key) {
            dprintf("kfade %u\r\n", (uint8_t)(anim - fade_key_start));
        }
#endif
    }

    if (fade_side) {
        blend_side((uint8_t)(FADE_STEPS - fade_side));
        fade_side--;
#if DEBUG == 1
        if (!fade_side) {
            dprintf("sfade %u\r\n", (uint8_t)(anim - fade_side_start));
        }
#endif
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

// A settings erase runs with interrupts off; park the scan and columns across
// it so the multiplexed frame cannot leave one column stuck on.
void settings_save_pre(void)
{
    tick_pause();
    indicators_pwm_disable();
}

void settings_save_post(void)
{
    indicators_pwm_enable();
    tick_resume();
}
