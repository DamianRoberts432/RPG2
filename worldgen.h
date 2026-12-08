#ifndef WORLDGEN_H
#define WORLDGEN_H
#include "fixed.h"
// Whole-world generation: every biome, town, village and highway is laid out
// from world_seed when the game starts, so the map is fixed for that world.
enum { SITE_NONE, SITE_VILLAGE, SITE_TOWN, SITE_ELYSIUM, SITE_DWARF, SITE_ELF, SITE_DWARF_TOWN };
extern uint32_t world_seed;
extern int elysium_gx, elysium_gy, elysium_theme, village_dwarves, village_elves;
void GenerateWholeWorld(uint32_t seed);
int WorldBiomeAt(int gx, int gy);
int WorldUnsmoothedBiomeAt(int gx, int gy); // biome before SmoothBiomes, after seas are carved
#define VISIT_SMOOTHED 0x80 // visited_biomes flag: smoothing changed this screen from its rolled biome
int WorldSiteAt(int gx, int gy);
int WorldIsTown(int gx, int gy);
int WorldSisterTown(int *gx, int *gy);
extern int sister_pin_x, sister_pin_y;
int WorldRoadBits(int gx, int gy); // 1 north, 2 east, 4 south, 8 west
int WorldTownCell(int i, int *gx, int *gy);
int TreasureIsleIndex(int gx, int gy);
int SeaNeedsBoat(int gx, int gy);
const char *ElysiumThemeName(void);
void ClearHighwayTiles(void);
int HighwayAt(int x, int y);
void DrawHighway(HDC hdc);
fx EconomyBuyMult(const char *name);
fx EconomySellMult(const char *name);
void EconomyNoteSold(const char *name, int qty);
int ItemShopPrice(const MerchantItem *o);
#endif
