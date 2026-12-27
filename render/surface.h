/* A Metal texture laid over memory that SDL already shares with the graphics card, so that a finished picture gets to the window without a copy. */
#ifndef BLOOD_SURFACE_H
#define BLOOD_SURFACE_H
#include <stddef.h>
#include <stdint.h>

enum { SURFACE_ROW = 64 };                                    /* a row has a multiple of so many pixels */

/* `row`: pixels from one row to the next. Returns an id<MTLTexture> that the caller owns, or NULL when this memory cannot be used that way.
   `unused` is called with `user`, on any thread, when the last user of the texture has let go of it. Until then the memory must stay. */
void *surface_over(void *memory, size_t bytes, uint32_t w, uint32_t h, uint32_t row, void (*unused)(void *user), void *user);
void surface_free(void *texture);
/* How many pictures a second the screen shows on which the program's window is, or the main one. 0: there is none, or it was not asked on the main thread. */
float screen_rate(void);
#endif
