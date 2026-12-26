#ifndef FARMING_H
#define FARMING_H

// Farming: a Hoe tills bare ground with X, Seeds planted with X grow into
// Turnips over four stages (one per game day), and X harvests the ripe crop.
#define MAX_FARM_PLOTS 48
typedef struct { int32_t active, screen_id, planted, planted_day; int8_t x, y, pad[2]; } FarmPlot;
extern FarmPlot farm_plots[MAX_FARM_PLOTS];

int GameDayOfYear(void);
int TryFarmPlot(int x, int y);
extern int farm_seed_pick;
const char *FarmCarriedSeed(int k, int *crop);
int CropHeal(const char *name); // HP a crop or fruit restores, 0 if it isn't one
int TryTillGround(int x, int y);
void DrawFarmPlots(HDC hdc);

// Worn footpaths (see paths.c).
#define MAX_WORN_TILES 384
typedef struct { int32_t screen_id; uint8_t x, y, wear, active; } WornTile;
extern WornTile worn_tiles[MAX_WORN_TILES];
void UpdateFootpaths(void);
void DrawFootpaths(HDC hdc);
int FootpathAt(int x, int y); // a worn dirt path shows on this tile
void PathMarks(uint8_t m[MAP_SIZE][MAP_SIZE]); // all path and highway tiles of this screen, in one pass
void SetFootpath(int x, int y, int on); // the shovel digs or fills one

#endif
