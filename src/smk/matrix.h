#pragma once

#include <stdbool.h>
#include <stdint.h>

void    matrix_init();
uint8_t matrix_task();

void matrix_scan_full();
bool matrix_any_key_down(void);
