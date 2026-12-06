#pragma once

#include "sh68f90.h"
#include "keycodes.h"
#include <stdint.h>
#include <stdbool.h>

#define MATRIX_ROWS 6
#define MATRIX_COLS 20

// The RGB scan lights one of the 20 matrix columns at a time. Let it run five
// subframes between matrix sweeps: a full 20-column frame then lands near
// 100 Hz while key scanning stays at ~400 Hz.
#define LED_SUBFRAMES_PER_SCAN 5

// Stock Fn+Win toggles the keyboard's Win-key lock. Keep the keycode local so
// the stock Fn layer can use it without sending anything to the host.
enum custom_keycodes {
    WIN_LOCK = SAFE_RANGE,
    RGB_KC_COLOR,
    RGB_SIDE_COLOR,
    RGB_KC_MODE,
    RGB_SIDE_MODE,
    RGB_KC_SPEED,
    RGB_SIDE_SPEED,
    RGB_BRIGHTNESS,
    KB_SAFE_RANGE,
};

// Print (row, col) for every key transition in debug builds. dprintf is a
// no-op in release builds, so this costs nothing there.
#define KB_MATRIX_DEBUG 1

// First-flash safety: if USB does not enumerate, return to the stock ISP
// bootloader instead of running the keyboard. That keeps the board
// reflashable over USB even if the new USB bring-up is wrong.
#define RECOVERY_ISP_FALLBACK 1

// Row pin bits: P7.0-P7.3, P5.3-P5.4, read active low.
#define KB_R0_P7_0 _P7_0
#define KB_R1_P7_1 _P7_1
#define KB_R2_P7_2 _P7_2
#define KB_R3_P7_3 _P7_3
#define KB_R4_P5_3 _P5_3
#define KB_R5_P5_4 _P5_4

#define KB_R_P7_MASK (uint8_t)(KB_R0_P7_0 | KB_R1_P7_1 | KB_R2_P7_2 | KB_R3_P7_3)
#define KB_R_P5_MASK (uint8_t)(KB_R4_P5_3 | KB_R5_P5_4)

// Column pin bits, driven low one at a time.
#define KB_C0_P6_0  _P6_0
#define KB_C1_P6_1  _P6_1
#define KB_C2_P6_2  _P6_2
#define KB_C3_P6_3  _P6_3
#define KB_C4_P6_4  _P6_4
#define KB_C5_P6_5  _P6_5
#define KB_C6_P6_6  _P6_6
#define KB_C7_P6_7  _P6_7
#define KB_C8_P5_0  _P5_0
#define KB_C9_P5_1  _P5_1
#define KB_C10_P5_2 _P5_2
#define KB_C11_P5_7 _P5_7
#define KB_C12_P4_0 _P4_0
#define KB_C13_P4_2 _P4_2
#define KB_C14_P4_3 _P4_3
#define KB_C15_P4_5 _P4_5
#define KB_C16_P4_6 _P4_6
#define KB_C17_P7_4 _P7_4
#define KB_C18_P0_5 _P0_5
#define KB_C19_P0_6 _P0_6

#define KB_C_P0_MASK (uint8_t)(KB_C18_P0_5 | KB_C19_P0_6)
#define KB_C_P4_MASK (uint8_t)(KB_C12_P4_0 | KB_C13_P4_2 | KB_C14_P4_3 | KB_C15_P4_5 | KB_C16_P4_6)
#define KB_C_P5_MASK (uint8_t)(KB_C8_P5_0 | KB_C9_P5_1 | KB_C10_P5_2 | KB_C11_P5_7)
#define KB_C_P6_MASK (uint8_t)(KB_C0_P6_0 | KB_C1_P6_1 | KB_C2_P6_2 | KB_C3_P6_3 | KB_C4_P6_4 | KB_C5_P6_5 | KB_C6_P6_6 | KB_C7_P6_7)
#define KB_C_P7_MASK (uint8_t)(KB_C17_P7_4)

// Column index ranges, grouped by the port that drives them.
#define KB_C_P5_FIRST 8
#define KB_C_P4_FIRST 12
#define KB_C_P7_FIRST 17
#define KB_C_P0_FIRST 18

extern const __code uint8_t kb_col_masks[MATRIX_COLS];
