#include "matrix.h"
#include "report.h"
#include "debug.h"
#include "layout.h"
#include "user_layout.h"
#include "kb.h"
#include "user_matrix.h"
#include "kbdef.h"
#include "host.h"
#include "delay.h"
#include "indicators.h"
#include "sleep.h"
#include <stdlib.h>
#include <stdbool.h>

typedef uint8_t matrix_col_t;

matrix_col_t matrix[MATRIX_COLS];
matrix_col_t matrix_previous[MATRIX_COLS];

// A key must hold the same electrical state for this many scans before it is
// accepted. The stocks' scan loop does the same thing with a small per-column
// counter; without it, contact bounce can emit a release/press pair that the
// report queue then coalesces into a stuck key.
#define MATRIX_DEBOUNCE_SCANS 2

static uint8_t matrix_candidate_count[MATRIX_COLS];

// Remember the keycode resolved when a key went down, so the release always
// releases that same keycode even if the Fn layer changed while the key was
// held. Resolving again on release can release a different keycode and leave
// the original key stuck down in the host's report.
static uint16_t keycode_cache[MATRIX_ROWS][MATRIX_COLS];

volatile bool matrix_updated;

uint8_t action_layer;

uint8_t default_layer;

void matrix_init()
{
    action_layer   = 0;
    default_layer  = 0;
    matrix_updated = false;

    for (uint8_t col = 0; col < MATRIX_COLS; col++) {
        matrix[col]                 = 0;
        matrix_previous[col]        = 0;
        matrix_candidate_count[col] = 0;

        for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
            keycode_cache[row][col] = KC_NO;
        }
    }
}

void set_default_layer(uint8_t layer)
{
    default_layer = layer;
}

static uint16_t resolve_keycode(uint16_t base, uint8_t row, uint8_t col)
{
    if (!action_layer) {
        return base;
    }

    const uint16_t overlay = keymaps[action_layer][row][col];
    return (overlay == KC_TRANSPARENT) ? base : overlay;
}

static void send_keycode(uint16_t qcode, uint8_t pressed)
{
    if (IS_MODIFIER_KEYCODE(qcode)) {
        if (pressed) {
            add_mods(MOD_BIT((uint8_t)(qcode & 0xFF)));
        } else {
            del_mods(MOD_BIT((uint8_t)(qcode & 0xFF)));
        }
        send_keyboard_report();
        return;
    }

    if (IS_BASIC_KEYCODE(qcode)) {
        if (pressed) {
            add_key((uint8_t)(qcode & 0xFF));
        } else {
            del_key((uint8_t)(qcode & 0xFF));
        }
        send_keyboard_report();
        return;
    }

    if (IS_SYSTEM_KEYCODE(qcode)) {
        host_system_send(pressed ? keycode_to_system(qcode) : 0);
        return;
    }

    if (IS_CONSUMER_KEYCODE(qcode)) {
        host_consumer_send(pressed ? keycode_to_consumer(qcode) : 0);
        return;
    }
}

static void process_key_state(uint8_t row, uint8_t col, uint8_t pressed)
{
    const uint16_t base = keymaps[default_layer][row][col];

    if (IS_QK_MOMENTARY(base)) {
        if (pressed) {
            action_layer = QK_MOMENTARY_GET_LAYER(base);
        } else {
            action_layer = 0;
        }
        return;
    }

    uint16_t qcode;

    if (pressed) {
        if (keycode_cache[row][col] != KC_NO) {
            return; // already down; ignore a bounce-triggered second press
        }
        qcode                   = resolve_keycode(base, row, col);
        keycode_cache[row][col] = qcode;
    } else {
        qcode                   = keycode_cache[row][col];
        keycode_cache[row][col] = KC_NO;
        if (qcode == KC_NO) {
            return; // release without a matching press
        }
    }

    if (!kb_process_record(qcode, pressed)) {
        return;
    }

    if (!layout_process_record(qcode, pressed)) {
        return;
    }

    send_keycode(qcode, pressed);
}

void matrix_scan_full(void)
{
    indicators_pwm_disable();

    user_matrix_sinks_off();

    user_matrix_scan_pre();
    user_matrix_cols_deselect_all();

    for (uint8_t col = 0; col < MATRIX_COLS; col++) {
        user_matrix_col_select(col);

        delay_us(10); // let the row lines settle before sampling
        const uint8_t sample1 = user_matrix_read_rows();
        delay_us(10);
        const uint8_t sample2 = user_matrix_read_rows();

        if (sample1 == sample2) {
            const matrix_col_t candidate = (matrix_col_t)~sample1;

            if (candidate == matrix[col]) {
                matrix_candidate_count[col] = 0;
            } else if (++matrix_candidate_count[col] >= MATRIX_DEBOUNCE_SCANS) {
                matrix[col]                 = candidate;
                matrix_candidate_count[col] = 0;
            }
        } else {
            // The column is still settling (or bouncing): restart the count.
            matrix_candidate_count[col] = 0;
        }

        user_matrix_col_deselect(col);
    }

    user_matrix_scan_post();

    indicators_pwm_enable();

    matrix_updated = true;
}

// One-shot boot check used by the recovery path: is any key physically down?
// Unlike matrix_scan_full(), this does not touch indicators or the scan buffer,
// so it is safe to call before their init.
bool matrix_any_key_down(void)
{
    const uint8_t row_mask = (uint8_t)((1u << MATRIX_ROWS) - 1u);

    user_matrix_sinks_off();
    user_matrix_scan_pre();
    user_matrix_cols_deselect_all();

    bool any = false;
    for (uint8_t col = 0; col < MATRIX_COLS; col++) {
        user_matrix_col_select(col);

        delay_us(10);
        const uint8_t sample1 = user_matrix_read_rows();
        delay_us(10);
        const uint8_t sample2 = user_matrix_read_rows();

        user_matrix_col_deselect(col);

        if (sample1 == sample2 && (~sample1 & row_mask)) {
            any = true;
            break;
        }
    }

    user_matrix_scan_post();
    return any;
}

uint8_t matrix_task()
{
    if (!matrix_updated) {
        return false;
    }

    // Snapshot the scan-written matrix[], then diff it against
    // matrix_previous[]. No lock needed: each column byte reads atomically, so a
    // concurrent scan lands cleanly on one side of the read - at worst a
    // transition is split across two main-loop iterations, never lost.
    matrix_col_t snapshot[MATRIX_COLS];
    matrix_updated = false;
    for (uint8_t i = 0; i < MATRIX_COLS; i++) {
        snapshot[i] = matrix[i];
    }

    bool matrix_changed = false;

    for (uint8_t col = 0; col < MATRIX_COLS; col++) {
        const matrix_col_t current_col = snapshot[col];
        const matrix_col_t col_changes = current_col ^ matrix_previous[col];
        if (!col_changes) {
            continue;
        }
        matrix_changed = true;
        sleep_note_activity(); // a key changed state; reset the inactivity timer

        matrix_col_t row_mask = 1;
        for (uint8_t row = 0; row < MATRIX_ROWS; row++, row_mask <<= 1) {
            if (col_changes & row_mask) {
                // Keep this an explicit byte. SDCC's bool argument conversion
                // for a bit-derived value can push the bit mask (0x80) instead
                // of 0/1; process_key_state() then sees every release as a
                // press and drops the key-up, leaving the key stuck on the host.
                const uint8_t key_pressed = (current_col & row_mask) ? 1 : 0;
#ifdef KB_MATRIX_DEBUG
                dprintf("key r=%u c=%u %s\r\n", row, col, key_pressed ? "down" : "up");
#endif
                process_key_state(row, col, key_pressed);
            }
        }

        matrix_previous[col] = current_col;
    }

    return matrix_changed;
}
