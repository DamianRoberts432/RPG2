#ifndef STORY_H
#define STORY_H
// The Elysium story: the town that nursed the hero asks for help, step by step,
// then the King sends the hero to stabilise Elysium's sister town.
void StoryAddNPCs(void);
int StoryTalk(int npc);
void StoryUpdate(void);
int StoryRowCount(void);
const char *StoryRowText(int k);
const char *StoryRowInfo(int k);
void StoryRowPick(int k);
const char *StoryTitle(void);
int StoryCloseUp(int *npc, int *king);
const char *StoryHeroLine(DWORD *at);
int StoryKidNpc(void);
int StoryGoalText(char *out, size_t n);
void DrawSettlementPanel(HDC hdc, int l, int t, int r, int b);
int StoryBothStable(void);
int StorySave(FILE *f);
int StoryLoad(FILE *f);
// Iron ore: rust-specked veins in mountain and cave rock.
int IronVeinAt(int c, int r);
void DrawIronVein(HDC hdc, int sx, int sy, int spread);
#endif
