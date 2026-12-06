#include "kbdef.h"
#include "layout.h"
#include "user_layout.h"
#include "report.h"
#include <stdint.h>

// clang-format off

/*
 * Recovered from the stock firmware's 0xD800 positional action table.
 *
 * The stock PCB scans six electrical row lines, but the 60% model only has
 * five physical rows:
 *
 *   matrix row 1 = top row     (Esc 1 2 3 4 5 6 7 8 9 0 - = Backspace)
 *   matrix row 2 = QWERTY row  (Tab Q W E R T Y U I O P [ ] \)
 *   matrix row 3 = home row    (Caps A S D F G H J K L ; ' Enter)
 *   matrix row 4 = Z row       (Shift Z X C V B N M , . / Shift)
 *   matrix row 5 = bottom row  (Ctrl Win Alt Space Alt Fn Menu Ctrl)
 *
 * Matrix row 0 is the stock table's unused F-row line. If you number the
 * physical rows from the bottom up (bottom = 0, top = 4), those map to matrix
 * rows 5, 4, 3, 2 and 1 respectively.
 *
 * Columns 14-19 are not populated on this board, and the ISO/ABNT2 positions
 * in the stock table (columns 3, 4, 6, 7, 11 and 12 on the lower rows) have no
 * switches on the ANSI US model.
 */

#define LAYOUT_60( \
                   K00_1, K01_1, K02_1, K03_1, K04_1, K05_1, K06_1, K07_1, K08_1, K09_1, K10_1, K11_1, K12_1, K13_1, \
                   K00_2, K01_2, K02_2, K03_2, K04_2, K05_2, K06_2, K07_2, K08_2, K09_2, K10_2, K11_2, K12_2, K13_2, \
                   K00_3, K01_3, K02_3, K03_3, K04_3, K05_3, K06_3, K07_3, K08_3, K09_3, K10_3, K11_3,        K13_3, \
                   K00_4, K01_4, K02_4, K03_4, K04_4, K05_4, K06_4, K07_4, K08_4, K09_4, K10_4,               K13_4, \
                   K00_5, K01_5, K02_5,                      K05_5,               K08_5, K09_5, K10_5,        K13_5 \
                 ) { \
    { KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO }, \
    { K00_1, K01_1, K02_1, K03_1, K04_1, K05_1, K06_1, K07_1, K08_1, K09_1, K10_1, K11_1, K12_1, K13_1, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO }, \
    { K00_2, K01_2, K02_2, K03_2, K04_2, K05_2, K06_2, K07_2, K08_2, K09_2, K10_2, K11_2, K12_2, K13_2, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO }, \
    { K00_3, K01_3, K02_3, K03_3, K04_3, K05_3, K06_3, K07_3, K08_3, K09_3, K10_3, K11_3, KC_NO, K13_3, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO }, \
    { K00_4, K01_4, K02_4, K03_4, K04_4, K05_4, K06_4, K07_4, K08_4, K09_4, K10_4, KC_NO, KC_NO, K13_4, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO }, \
    { K00_5, K01_5, K02_5, KC_NO, KC_NO, K05_5, KC_NO, KC_NO, K08_5, K09_5, K10_5, KC_NO, KC_NO, K13_5, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO, KC_NO } \
}

#define _BL 0
#define _FL 1

const uint16_t keymaps[][MATRIX_ROWS][MATRIX_COLS] = {
    [_BL] = LAYOUT_60(
        KC_ESC,  KC_1,    KC_2,    KC_3,    KC_4,    KC_5,    KC_6,    KC_7,    KC_8,    KC_9,    KC_0,    KC_MINS, KC_EQL,  KC_BSPC,
        KC_TAB,  KC_Q,    KC_W,    KC_E,    KC_R,    KC_T,    KC_Y,    KC_U,    KC_I,    KC_O,    KC_P,    KC_LBRC, KC_RBRC, KC_BSLS,
        KC_CAPS, KC_A,    KC_S,    KC_D,    KC_F,    KC_G,    KC_H,    KC_J,    KC_K,    KC_L,    KC_SCLN, KC_QUOT,          KC_ENT,
        KC_LSFT, KC_Z,    KC_X,    KC_C,    KC_V,    KC_B,    KC_N,    KC_M,    KC_COMM, KC_DOT,  KC_SLSH,                   KC_RSFT,
        KC_LCTL, KC_LGUI, KC_LALT,                   KC_SPC,                             KC_RALT, MO(_FL), KC_APP,            KC_RCTL
    ),
    [_FL] = LAYOUT_60(
        KC_GRV,  KC_F1,   KC_F2,   KC_F3,   KC_F4,   KC_F5,   KC_F6,   KC_F7,   KC_F8,   KC_F9,   KC_F10,  KC_F11,  KC_F12,  KC_NO,
        KC_NO,   _______, KC_UP,   _______, _______, _______, _______, _______, _______, _______, _______, KC_INS,  KC_DEL,  _______,
        KC_NO,   KC_LEFT, KC_DOWN, KC_RGHT, _______, _______, _______, _______, _______, _______, KC_HOME, KC_END,           _______,
        _______, RGB_SIDE_COLOR, KC_NO, _______, _______, _______, _______, KC_NO, KC_NO, KC_PGUP, KC_PGDN,              _______,
        _______, WIN_LOCK, RGB_SIDE_MODE,         RGB_KC_COLOR,                       RGB_KC_MODE, _______, _______,         _______
    ),
};

// clang-format on

/*
 * The stock Fn layer also has RGB controls (Fn+Backspace toggles the
 * backlight, Fn+Alt/Space/M/comma/Z/X adjust it) and a factory reset on
 * Fn+Tab. Those are intentionally KC_NO above: this firmware does not drive
 * the RGB controller or the settings EEPROM yet.
 */
