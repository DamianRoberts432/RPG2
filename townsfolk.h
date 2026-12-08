#ifndef TOWNSFOLK_H
#define TOWNSFOLK_H
#define NPC_GONE 12 // a townsperson who has walked off the screen
void FolkWorldChanged(void);
void FolkAddNPCs(void);
void FolkUpdate(void);
int FolkOfNpc(int i);
int VillageNpcsHere(void);
int FolkMove(int i);
int FolkActivity(int i);
int FolkTorch(int i);
int FolkWeak(int f);
void FolkHurt(int f, int dmg);
void FolkLive(int f, int what);
fx FolkNearest(fx x, fx y, fx *tx, fx *ty);
int FolkRoadSafe(void);
void DrawFolkPanel(HDC hdc, int l, int t, int r, int b);
int FolkMapClick(int x, int y);
void FolkPickNext(void);
int FolkPointer(int *gx, int *gy);
int FolkSave(FILE *f);
void FolkReset(void);
int FolkLoad(FILE *f);
#endif
