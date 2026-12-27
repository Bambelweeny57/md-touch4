// The two sound chips. Both make samples at the FM chip's rate: one every 144 clocks of the 68000 (53.3 kHz)
#pragma once
#include <stdint.h>

void fm_init(void);
void fm_reset(void);
void fm_write(int part, int reg, uint8_t v);        // part 0: channels 1-3, 1: 4-6
void fm_run(int32_t *out, int n);                   // adds n pairs, left and right

void psg_reset(void);
void psg_write(uint8_t v);
void psg_run(int32_t *out, int n);                  // the same
