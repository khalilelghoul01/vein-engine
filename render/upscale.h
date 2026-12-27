/* Apple's way to make one sharp picture of many that follow each other and have fewer pixels (MetalFX), see upscale.m. Where there is none, fs_settle does it. */
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct Upscale Upscale;
typedef struct { uint32_t room_w, room_h, w, h; } UpscaleSize;       /* of the textures, and of the picture that is to be made */
typedef struct {
    SDL_GPUTexture *light, *near, *move, *out;               /* all four as large as the size says, and only a part of them is used */
    uint32_t iw, ih;                                         /* the pixels that were drawn */
    float x, y;                                              /* so many of them the picture is moved to the right and up, as in `moved` of gpu.c */
    bool anew;                                               /* nothing of the pictures before counts */
} UpscaleGiven;
enum { UPSCALE_NONE, UPSCALE_COMING, UPSCALE_THERE, UPSCALE_LOST };               /* LOST: it is there, but Metal's objects were not found behind those of SDL */

/* Is there one for this size? With `make` it is made beside the picture when there is none, which takes a tenth of a second, and two the very first time. */
int upscale_ready(Upscale **u, UpscaleSize size, bool make);
/* Between two passes. False: nothing was done. */
bool upscale(Upscale *u, SDL_GPUCommandBuffer *c, const UpscaleGiven *a);
/* Until it is made, or cannot be. */
void upscale_wait(Upscale *u);
int upscale_state(Upscale *u);
void upscale_free(Upscale *u);
