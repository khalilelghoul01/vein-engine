/* The sheet with all letters that were asked for so far, see letters.m. */
#ifndef RENDER_LETTERS_H
#define RENDER_LETTERS_H
#include <stdbool.h>
#include <stdint.h>
enum { LETTERS_SIDE = 2048 };
/* One byte per pixel, LETTERS_SIDE to a side, NULL as long as nobody asked. `version` is another one after every change. `reach`: over how many pixels the distances go from 0 to 1. */
const uint8_t *letters_sheet(uint32_t *version, uint32_t *reach);
#endif
