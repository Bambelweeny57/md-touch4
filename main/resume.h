// Unplugging USB takes the board's power away for a moment, and it starts afresh. So while it is on USB, the game is kept on the card
// every 10 seconds, and when the board next starts on its battery, that game goes on
#pragma once
#include <stdbool.h>
#include <stdint.h>

// At the start, when the card is there: the game that is to go on, or NULL; its state in *state. It is only given once
const char *resume_look(const uint8_t **state);
void resume_start(void);                // the keeping, from now on
void resume_test(void);                 // keep the game now and start afresh, as if unplugged
