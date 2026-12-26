/* Reads a picture file as amounts of light, for skies. Files with more than eight bits keep what is brighter than white. */
#ifndef BLOOD_PICTURES_H
#define BLOOD_PICTURES_H
#include <stddef.h>
#include <stdint.h>

/* Four half numbers per pixel, linear, the first row on top. At most `most` pixels wide, smaller when it was wider. NULL when it cannot be read. For `free`. */
uint16_t *picture_light(const uint8_t *file, size_t n, uint32_t most, uint32_t *w, uint32_t *h);
float picture_half(uint16_t half);
#endif
