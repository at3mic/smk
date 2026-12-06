#include "kbdef.h"
#include "gpio.h"
#include "user_matrix.h"

const __code uint8_t kb_col_masks[MATRIX_COLS] = {
    KB_C0_P6_0, KB_C1_P6_1, KB_C2_P6_2, KB_C3_P6_3, KB_C4_P6_4, KB_C5_P6_5, KB_C6_P6_6, KB_C7_P6_7, KB_C8_P5_0, KB_C9_P5_1, KB_C10_P5_2, KB_C11_P5_7, KB_C12_P4_0, KB_C13_P4_2, KB_C14_P4_3, KB_C15_P4_5, KB_C16_P4_6, KB_C17_P7_4, KB_C18_P0_5, KB_C19_P0_6,
};

void user_matrix_cols_deselect_all(void)
{
    P0 |= KB_C_P0_MASK;
    P4 |= KB_C_P4_MASK;
    P5 |= KB_C_P5_MASK;
    P6 |= KB_C_P6_MASK;
    P7 |= KB_C_P7_MASK;
}

void user_matrix_col_select(uint8_t col)
{
    const uint8_t mask = kb_col_masks[col];

    if (col < KB_C_P5_FIRST) {
        P6 &= (uint8_t)~mask;
    } else if (col < KB_C_P4_FIRST) {
        P5 &= (uint8_t)~mask;
    } else if (col < KB_C_P7_FIRST) {
        P4 &= (uint8_t)~mask;
    } else if (col < KB_C_P0_FIRST) {
        P7 &= (uint8_t)~mask;
    } else {
        P0 &= (uint8_t)~mask;
    }
}

void user_matrix_col_deselect(uint8_t col)
{
    const uint8_t mask = kb_col_masks[col];

    if (col < KB_C_P5_FIRST) {
        P6 |= mask;
    } else if (col < KB_C_P4_FIRST) {
        P5 |= mask;
    } else if (col < KB_C_P7_FIRST) {
        P4 |= mask;
    } else if (col < KB_C_P0_FIRST) {
        P7 |= mask;
    } else {
        P0 |= mask;
    }
}

// Rows are active low. P5.3/P5.4 are shifted up into bits 4/5 so the result
// is a dense six-bit mask; the two high bits stay set so they never look
// pressed after matrix.c inverts the sample.
uint8_t user_matrix_read_rows(void)
{
    return (uint8_t)((P7 & KB_R_P7_MASK) | ((P5 & KB_R_P5_MASK) << 1) | 0xC0);
}

void user_matrix_scan_pre(void)
{
    GPIO_OUTPUT(0, KB_C_P0_MASK);
    GPIO_OUTPUT(4, KB_C_P4_MASK);
    GPIO_OUTPUT(5, KB_C_P5_MASK);
    GPIO_OUTPUT(6, KB_C_P6_MASK);
    GPIO_OUTPUT(7, KB_C_P7_MASK);
}

void user_matrix_scan_post(void)
{
    GPIO_PULLUP_OFF(0, KB_C_P0_MASK);
    GPIO_INPUT(0, KB_C_P0_MASK);

    GPIO_PULLUP_OFF(4, KB_C_P4_MASK);
    GPIO_INPUT(4, KB_C_P4_MASK);

    GPIO_PULLUP_OFF(5, KB_C_P5_MASK);
    GPIO_INPUT(5, KB_C_P5_MASK);

    GPIO_PULLUP_OFF(6, KB_C_P6_MASK);
    GPIO_INPUT(6, KB_C_P6_MASK);

    GPIO_PULLUP_OFF(7, KB_C_P7_MASK);
    GPIO_INPUT(7, KB_C_P7_MASK);
}
