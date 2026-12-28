#ifndef PINE_SPRITES_H
#define PINE_SPRITES_H
#include <stdint.h>
// Hand-drawn pines as Saturn-style 4bpp CLUT sprites (see tools/pine_sprites.py):
// w is a multiple of 8, ox is the trunk's x, the trunk's foot is the bottom row;
// the trunk itself is left out (the game draws a polygon stump trunk_w wide), index 15 is the outline.
#define PINE_SPRITE_N 15
typedef struct { uint8_t w, h, ox, trunk_w; const uint16_t *pal; const uint8_t *px; } PineSprite;
extern const PineSprite pine_sprites[PINE_SPRITE_N];
#endif
