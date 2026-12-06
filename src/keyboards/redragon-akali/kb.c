#include <stdint.h>
#include <stdbool.h>
#include "report.h"
#include "usb.h"
#include "kbdef.h"

static __bit gui_locked;

void indicators_cycle_key_color(void);
void indicators_cycle_side_color(void);

bool kb_process_record(uint16_t keycode, bool key_pressed)
{
    if (keycode == RGB_KC_COLOR || keycode == RGB_SIDE_COLOR) {
        if (key_pressed) {
            if (keycode == RGB_KC_COLOR) {
                indicators_cycle_key_color();
            } else {
                indicators_cycle_side_color();
            }
        }
        return false;
    }

    if (keycode == WIN_LOCK) {
        if (key_pressed) {
            gui_locked = !gui_locked;
        }
        return false;
    }

    // The stock firmware masks the Gui bits (and App) while its Win lock is
    // on. Releases still pass so a key held across the toggle cannot stick.
    if (gui_locked && key_pressed && (keycode == KC_LGUI || keycode == KC_RGUI || keycode == KC_APP)) {
        return false;
    }

    return true;
}

void kb_send_report(__xdata report_keyboard_t *report)
{
    usb_send_report(report);
}

void kb_send_nkro(__xdata report_nkro_t *report)
{
    usb_send_nkro(report);
}

void kb_send_extra(__xdata report_extra_t *report)
{
    usb_send_extra(report);
}
