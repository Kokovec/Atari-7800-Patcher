#ifndef PLUS7800_H
#define PLUS7800_H
#include <stddef.h>
enum { PLUS_A = 1, PLUS_B = 2, PLUS_LEFT = 4, PLUS_RIGHT = 8, PLUS_UP = 16, PLUS_DOWN = 32,
       PLUS_OPT1 = 64, PLUS_OPT2 = 128, PLUS_PAUSE = 256 };
void plus_start(void);
void plus_stop(void);
void plus_video(const void *data, unsigned w, unsigned h, size_t pitch);
unsigned plus_input(void);
#endif
