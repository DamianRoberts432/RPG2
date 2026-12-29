// Ground foliage sprites after the user's ink sheet: fallen leaves, wildflowers and
// grass sprigs. Saturn VDP1 4bpp, with a 16-colour CLUT picked per kind and season.
#pragma once
#include <stdint.h>
typedef struct { uint8_t stride, h, w, kind; const uint8_t *px; } FoliageSprite;
enum { FOL_LEAF, FOL_FLOWER, FOL_GRASS, FOL_KINDS };
#define FOL_LEAF_FIRST 0
#define FOL_LEAF_N 6
#define FOL_FLOWER_FIRST 6
#define FOL_FLOWER_N 6
#define FOL_GRASS_FIRST 12
#define FOL_GRASS_N 6
#define FOLIAGE_SPRITE_N 18
extern const FoliageSprite foliage_sprites[FOLIAGE_SPRITE_N];
