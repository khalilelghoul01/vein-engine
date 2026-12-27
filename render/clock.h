/* See clock.m. `clock_on` is looked at before each of the others, so that a picture that nobody measures costs nothing more. */
#ifndef VEIN_CLOCK_H
#define VEIN_CLOCK_H
#include <stdbool.h>
#include <stdint.h>
extern bool clock_on, clock_draws;
void clock_begin(void);
void clock_part(const char *name);
void clock_ends(void);
/* What is drawn next, for RENDER_DRAWS. */
void clock_draw(uint32_t kind, uint32_t mesh);
#endif
