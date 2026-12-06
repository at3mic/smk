#include "nvm.h"
#include "flash.h"
#include <stdbool.h>
#include <stdint.h>

#define CFG_MAGIC0 0x5Au
#define CFG_MAGIC1 0xA5u
#define CFG_HDR    3u
#define CFG_TAIL   1u

#define RECORD_AT(offset) (uint16_t)(NVM_BASE + (offset))

_Static_assert(NVM_CAPACITY >= CFG_HDR + CFG_TAIL + 1u, "the sector is too small to hold a record");

#define NVM_LEN_CAN_OVERRUN (NVM_CAPACITY < 255u)

static uint8_t checksum(const __xdata uint8_t *src, uint8_t len)
{
    uint8_t sum = 0;
    for (uint8_t i = 0; i < len; i++) {
        sum += src[i];
    }
    return sum;
}

static __xdata uint8_t frame[CFG_HDR];
static __xdata uint8_t scratch[8];

static uint8_t flash_checksum(uint16_t offset, uint8_t len)
{
    uint8_t sum = 0;

    while (len) {
        uint8_t chunk = len > sizeof(scratch) ? (uint8_t)sizeof(scratch) : len;
        flash_read_into(NVM_WINDOW, RECORD_AT(offset), scratch, chunk);
        for (uint8_t i = 0; i < chunk; i++) {
            sum += scratch[i];
        }
        offset = (uint16_t)(offset + chunk);
        len   = (uint8_t)(len - chunk);
    }

    return sum;
}

// Returns the payload length stored at the offset, or 0 when the header is
// not a committed record.  The sector is appended to record by record, so a
// scan can stop at the first invalid header.
static uint8_t header_len(uint16_t offset)
{
    flash_read_into(NVM_WINDOW, RECORD_AT(offset), frame, CFG_HDR);
    if (frame[0] != CFG_MAGIC0 || frame[1] != CFG_MAGIC1) {
        return 0;
    }
    return frame[2];
}

static bool record_fits(uint16_t offset, uint8_t len)
{
    return len != 0 && (uint16_t)(offset + CFG_HDR + len + CFG_TAIL) <= NVM_CAPACITY;
}

static uint16_t next_record(uint16_t offset, uint8_t len)
{
    return (uint16_t)(offset + CFG_HDR + len + CFG_TAIL);
}

bool nvm_load(__xdata uint8_t *dst, uint8_t len)
{
#if NVM_LEN_CAN_OVERRUN
    if (len > NVM_CAPACITY) {
        return false;
    }
#endif
    bool     found  = false;
    uint16_t offset = 0;

    while ((uint16_t)(offset + CFG_HDR + CFG_TAIL) <= NVM_CAPACITY) {
        uint8_t stored_len = header_len(offset);
        if (!record_fits(offset, stored_len)) {
            break;
        }

        if (stored_len == len) {
            uint8_t stored_sum = flash_checksum((uint16_t)(offset + CFG_HDR), len);
            flash_read_into(NVM_WINDOW, RECORD_AT(offset + CFG_HDR + len), frame, 1);
            if (frame[0] == stored_sum) {
                flash_read_into(NVM_WINDOW, RECORD_AT(offset + CFG_HDR), dst, len);
                found = true;
            }
        }

        offset = next_record(offset, stored_len);
    }

    return found;
}

void nvm_save(const __xdata uint8_t *src, uint8_t len)
{
#if NVM_LEN_CAN_OVERRUN
    if (len > NVM_CAPACITY) {
        return;
    }
#endif
    if (!record_fits(0, len)) {
        return;
    }

    // Append after the last committed record.  A partly written header also
    // ends the log; the sector then needs an erase before it can be reused.
    uint16_t offset = 0;
    bool     erase  = false;

    while ((uint16_t)(offset + CFG_HDR + len + CFG_TAIL) <= NVM_CAPACITY) {
        flash_read_into(NVM_WINDOW, RECORD_AT(offset), frame, CFG_HDR);
        if (frame[0] == 0xFF && frame[1] == 0xFF && frame[2] == 0xFF) {
            break;
        }

        uint8_t stored_len = header_len(offset);
        if (!record_fits(offset, stored_len)) {
            erase = true;
            break;
        }
        offset = next_record(offset, stored_len);
    }

    if ((uint16_t)(offset + CFG_HDR + len + CFG_TAIL) > NVM_CAPACITY) {
        erase = true;
    }

    if (erase) {
        flash_erase(NVM_WINDOW, RECORD_AT(0));
        offset = 0;
    }

    frame[0] = CFG_MAGIC0;
    frame[1] = CFG_MAGIC1;
    frame[2] = len;
    flash_program_from(NVM_WINDOW, RECORD_AT(offset), frame, CFG_HDR);
    flash_program_from(NVM_WINDOW, RECORD_AT(offset + CFG_HDR), src, len);

    frame[0] = checksum(src, len);
    flash_program_from(NVM_WINDOW, RECORD_AT(offset + CFG_HDR + len), frame, 1);
}
