#ifndef WORLDLIFE_H
#define WORLDLIFE_H
// Life between the villages: wooden bridges over rivers, ruins (old wells and
// broken-down shacks), carts wrecked by bandits, and herds of cattle, wild
// horses and wolf packs, and stone arch bridges you can walk under. Fixed-size arrays, rebuilt from the screen's own hash.
void SpawnWorldLife(void);
void UpdateWildlife(void);
int LandmarkBlocksAt(int x, int y);
int BridgeAt(int x, int y);
void DrawBridgeTile(HDC hdc, int c, int r);
void DrawLandmarkAtTile(HDC hdc, int c, int r, int sx, int sy);
void DrawWildlife(HDC hdc);
void DrawOverpasses(HDC hdc);
fx OverheadDistance(fx x, fx y);
// AFK view: i-th prop / beast. kind: PROP_* or BEAST_*; face: +1 / -1 along x.
int WorldPropInfo(int i, fx *x, fx *y, int *kind);
int WorldPropTile(int i, int *x, int *y, int *kind);
int WorldPropStage(int i); // repair stage 0..3 of a ruin
int WorldBeastInfo(int i, fx *x, fx *y, int *kind, int *face);
int WorldBridgeInfo(int i, int *row, int *c0, int *c1);
enum { PROP_WELL, PROP_SHACK, PROP_CART };
enum { BEAST_COW, BEAST_HORSE, BEAST_WOLF, BEAST_FOX, BEAST_COYOTE }; // fox and coyote are palette swaps of the wolf
#endif
