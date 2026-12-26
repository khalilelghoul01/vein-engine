/* Words that were put into lines by CoreText. They need no window and no graphics card, so that layout works anywhere. */
#ifndef FACE_LETTERS_H
#define FACE_LETTERS_H
#include <CoreText/CoreText.h>
#include <stdbool.h>
#include <stdint.h>

/* One letter as it is drawn: from the left end of the first line, y downwards. */
typedef struct { uint16_t font; CGGlyph glyph; float x, y; float order; } Letter;

typedef struct {
    Letter *all;
    uint32_t n;
    float w, h;                     /* from the top of the first line's capitals to the last line's foot */
    float cap, size;                /* of a capital letter, and of the font, in pixels */
    uint32_t lines, count;          /* count: letters as people count them, with spaces */
} Words;

/* Words by the number that `face_words` gave, or NULL when they were forgotten. */
const Words *words_of(uint32_t id);
/* A font by the number in a Letter. `colors`: its letters have colours of their own. */
CTFontRef font_at(uint16_t font, bool *colors);
#endif
