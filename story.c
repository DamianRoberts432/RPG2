// The Elysium story. A child greets the hero, who was found half frozen by the
// road, and the townsfolk ask for help one after another: the carpenter wants
// wood, the blacksmith stone and iron, the fishwife fish and apples, the farmer
// turnips and carrots. Then the King sends the hero to Elysium's sister town,
// whose reeve needs food, wood, stone, water and a relic before it stands alone.
// Fixed-size state: 16 int32 values, saved as one block at the end of the save.
#include "game.h"

enum { ST_WAKE, ST_WOOD, ST_STONE, ST_FOOD, ST_FARM, ST_KING, ST_SISTER, ST_DONE };
enum { V_FOOD, V_WOOD, V_STONE, V_WATER, V_RELIC, V_COUNT };
#define STORY_WORDS 16
static int32_t st[STORY_WORDS]; // 0 step, 1-2 goods given this step, 3-7 sister vitals, 8 last day, 9-10 sister cell
#define S_STEP st[0]
#define S_GOT_A st[1]
#define S_GOT_B st[2]
#define S_SISTER (st + 3)
#define S_DAY st[8]
#define S_PIN_X st[9] // sister town cell + 1, 0 = not picked yet
#define S_PIN_Y st[10]
static const char *vital_names[V_COUNT] = { "Food", "Wood", "Stone", "Water", "Relic" };

typedef struct { const char *giver, *a, *b; int na, nb; const char *ask, *who, *where, *how, *thanks; } StoryStep;
static const StoryStep steps[ST_SISTER] = {
    { "Little Pip", 0, 0, 0, 0,
      "Pip: You're awake! We thought you were a goner! The hunters found you frozen by the road, and Oona nursed you back.",
      "Pip: I'm Pip! Everyone in Elysium was worried about you. Even the King asked!",
      "Pip: You're in Elysium, silly. The best town in the whole world.",
      "Pip: Bram the carpenter needs help, he's right over there. Go on!", 0 },
    { "Carpenter Bram", "Wood", 0, 100, 0,
      "Bram: Up and about! Good. Our roofs leak and the homes are falling apart. Bring me 100 Wood and I'll set them right.",
      "Bram: I'm the carpenter. Every roof in Elysium is my work, and every leak is my shame.",
      "Bram: Trees stand all around Elysium. The forests past the fields have the best timber.",
      "Bram: Pick the Axe in your pack, stand still by a tree and press X. Three swings fell it. Hand over what you carry, a bit at a time.",
      "Bram: That's all 100! The homes will stand another winter. Here's 200 gold. The blacksmith will send you into the mountains, so buy a Rope and a Grappling Hook first: the cliffs are sheer." },
    { "Blacksmith", "Stone", "Iron Ore", 100, 100,
      "Blacksmith: Bram says you work hard. I need 100 Stone and 100 Iron Ore for tools, nails and hinges.",
      "Blacksmith: I forge every tool in Elysium. No iron, no hoes, no swords.",
      "Blacksmith: Stone lies in the mountains and in the fields near them. Iron veins are rocks with rusty specks, in mountain rock and deep in caves. Mountain cliffs are sheer: buy a Rope and a Grappling Hook from the merchant to climb them.",
      "Blacksmith: Pick the Pickaxe in your pack and press X facing a rock. A rust-specked rock gives Iron Ore.",
      "Blacksmith: Good iron! Now Elysium can make its own tools. Old Oona the fishwife was asking after you." },
    { "Fishwife Oona", "Fish", "Apple", 50, 50,
      "Oona: There you are, love. The larder is near empty. 50 Fish and 50 Apples would feed us to the harvest.",
      "Oona: I keep the larder and feed the town. I fed you broth when you lay cold, remember?",
      "Oona: Fish in any river, lake or sea. Apples grow on the trees in the fields, or the market sells them.",
      "Oona: Face water with a Fishing Pole and press X. Bring them all at once or a few at a time.",
      "Oona: Bless you! The larder is full. Farmer Tobin wants to start the fields now." },
    { "Farmer Tobin", "Turnip", "Carrot", 50, 50,
      "Tobin: Elysium has grown enough for a farm. Bring me 50 Turnips and 50 Carrots to seed the first fields.",
      "Tobin: I'm Tobin. My family farmed here before the walls went up.",
      "Tobin: Grow them on tilled soil. The market sells turnips, but carrots you must grow yourself.",
      "Tobin: Buy Seeds and a Hoe, till the ground with X and plant. Every other plot grows carrots, the rest turnips.",
      "Tobin: The fields are planted! The King has heard of you and asks you to the castle." },
    { "King", 0, 0, 0, 0,
      "King: Elysium stands on its feet thanks to you. Our sister town %s struggles. Go and help them as you helped us.",
      "King: %s was settled by our own cousins. When it thrives, so do we.",
      "King: It lies %s of here, %d screens away. I have marked it on your map.",
      "King: Ask their reeve what they lack: food, wood, stone, water, and a relic for their altar.", 0 },
};

static int sister_gx = -1, sister_gy = -1, story_giver = -1, story_kid = -1, story_reeve = -1;
static DWORD entered_at = 0;
static int entered_screen = -1;
static char sister_name[48], line_buf[320];

static int OnSite(int site) { return !in_cave && current_biome == BIOME_CASTLE && current_screen_index >= 30000 && WorldSiteAt(screen_grid_x, screen_grid_y) == site; }
static int AtElysium(void) { return OnSite(SITE_ELYSIUM); }
static int AtSister(void) { return OnSite(SITE_TOWN) && WorldSisterTown(&sister_gx, &sister_gy) && screen_grid_x == sister_gx && screen_grid_y == sister_gy; }
static const char *SisterName(void) {
    if (!WorldSisterTown(&sister_gx, &sister_gy)) return "the sister town";
    TownNameAt(30000 + sister_gy * META_GRID_SIZE + sister_gx, sister_name, sizeof(sister_name));
    return sister_name;
}
static void SisterStart(void) { static const int32_t v[V_COUNT] = { 30, 25, 20, 40, 0 }; for (int k = 0; k < V_COUNT; k++) S_SISTER[k] = v[k]; }

// Elysium's stock follows the story: each step fills the store it was about.
static void ElysiumVitals(int *v) {
    int s = S_STEP, a = S_GOT_A, b = S_GOT_B;
    v[V_WOOD] = s > ST_WOOD ? 100 : s == ST_WOOD ? 20 + a * 80 / 100 : 20;
    v[V_STONE] = s > ST_STONE ? 100 : s == ST_STONE ? 20 + (a + b) * 80 / 200 : 20;
    v[V_FOOD] = s > ST_FARM ? 100 : s == ST_FARM ? 65 + (a + b) * 35 / 100 : s == ST_FOOD ? 30 + (a + b) * 35 / 100 : 30;
    v[V_WATER] = 100; v[V_RELIC] = 100;
}
static int Stability(const int *v) { int t = 0; for (int k = 0; k < V_COUNT; k++) t += v[k] > 100 ? 100 : v[k]; return t / V_COUNT; }
static void SisterVitals(int *v) { for (int k = 0; k < V_COUNT; k++) v[k] = S_STEP >= ST_DONE ? 100 : S_SISTER[k]; }

// --- Who is who on the screen ---------------------------------------------------
static int npc_screen = -1;
static int Valid(int idx) { return npc_screen == current_screen_index && idx >= 0 && idx < village_npc_count; }
static int AddStoryNpc(int c, int r, const char *line) {
    if (village_npc_count >= MAX_NPCS) return -1;
    c += MAP_MID; r += MAP_MID;
    for (int oy = -1; oy <= 1; oy++) for (int ox = -1; ox <= 1; ox++) VISUAL_MAP[r + oy][c + ox] = 0;
    fx x = FxI(c), y = FxI(r);
    village_npcs[village_npc_count] = (NPCEntity){ x, y, x, y, 0, village_npc_count * 13, FACE_DOWN, line, 120 };
    return village_npc_count++;
}
static const char *GiverName(void) { return S_STEP <= ST_STONE ? "Carpenter Bram" : S_STEP == ST_FOOD ? "Fishwife Oona" : "Farmer Tobin"; }
void StoryAddNPCs(void) {
    npc_screen = current_screen_index; story_giver = story_kid = story_reeve = -1;
    if (AtElysium()) {
        story_giver = AddStoryNpc(19, 19, "Townsfolk: Elysium is glad you're on your feet.");
        story_kid = AddStoryNpc(13, 21, "Pip: We thought you were a goner!");
    } else if (AtSister()) story_reeve = AddStoryNpc(19, 19, S_STEP >= ST_DONE ? "Reeve: Full stores and a safe road. We owe you, friend." : "Reeve: Times are hard here, traveler.");
}

// What to do next, for the HUD, the map and anyone asked.
static void NextHint(char *out, size_t n) {
    switch (S_STEP) {
    case ST_WAKE: snprintf(out, n, "Talk to Pip, the child in the square of Elysium"); break;
    case ST_WOOD: snprintf(out, n, "Bring Carpenter Bram 100 Wood (%d/100)", S_GOT_A); break;
    case ST_STONE: snprintf(out, n, "Bring the Blacksmith 100 Stone (%d/100) and 100 Iron Ore (%d/100)", S_GOT_A, S_GOT_B); break;
    case ST_FOOD: snprintf(out, n, "Bring Fishwife Oona 50 Fish (%d/50) and 50 Apples (%d/50)", S_GOT_A, S_GOT_B); break;
    case ST_FARM: snprintf(out, n, "Bring Farmer Tobin 50 Turnips (%d/50) and 50 Carrots (%d/50)", S_GOT_A, S_GOT_B); break;
    case ST_KING: snprintf(out, n, "The King of Elysium asks to see you in the castle hall"); break;
    case ST_SISTER: { int v[V_COUNT]; SisterVitals(v); snprintf(out, n, "Help %s: talk to its reeve (%d%% stable)", SisterName(), Stability(v)); break; }
    default: out[0] = 0;
    }
}
int StoryGoalText(char *out, size_t n) {
    char h[200]; NextHint(h, sizeof(h));
    if (!h[0]) { out[0] = 0; return 0; }
    snprintf(out, n, "Story: %s", h);
    return 1;
}

// --- Conversations ---------------------------------------------------------------
enum { R_GIVE, R_WHO, R_WHERE, R_HOW, R_ACCEPT, R_FORGE, R_THRONE, R_FOOD, R_WOOD, R_STONE, R_WELL, R_RELIC, R_CHAT, R_NEXT };
enum { MODE_IDLE = -1 };
static int talk_mode = MODE_IDLE, talk_idx = -1, row_n = 0, row_kind[12];
static char row_text[12][96], title_buf[48], hero_said[96];
static int talk_major = 0; // story talks get the close-up camera; small talk doesn't
static DWORD hero_said_at;

static void AddStoryRow(int kind, const char *text) { if (row_n < 12) { row_kind[row_n] = kind; snprintf(row_text[row_n++], sizeof(row_text[0]), "%s", text); } }
static void BuildStoryRows(void) {
    char t[96]; row_n = 0;
    int m = talk_mode;
    if (m == ST_WAKE) { AddStoryRow(R_WHO, "Who are you?"); AddStoryRow(R_WHERE, "Where am I?"); AddStoryRow(R_HOW, "Who needs help?"); AddStoryRow(R_ACCEPT, "I'll help however I can"); }
    else if (m >= ST_WOOD && m <= ST_FARM) {
        const StoryStep *s = &steps[m];
        if (s->b) snprintf(t, sizeof(t), "Hand over what I carry (%s %d/%d, %s %d/%d)", s->a, S_GOT_A, s->na, s->b, S_GOT_B, s->nb);
        else snprintf(t, sizeof(t), "Hand over what I carry (%s %d/%d)", s->a, S_GOT_A, s->na);
        AddStoryRow(R_GIVE, t); AddStoryRow(R_WHO, "Who are you?"); AddStoryRow(R_WHERE, "Where do I find it?"); AddStoryRow(R_HOW, "How do I gather it?");
        if (m == ST_STONE) AddStoryRow(R_FORGE, "Step into the forge");
    } else if (m == ST_KING) {
        snprintf(t, sizeof(t), "I will go to %s", SisterName());
        AddStoryRow(R_ACCEPT, t); AddStoryRow(R_WHO, "Who are they?"); AddStoryRow(R_WHERE, "Where is it?"); AddStoryRow(R_HOW, "How can I help them?"); AddStoryRow(R_THRONE, "Approach the throne");
    } else if (m == ST_SISTER) {
        int v[V_COUNT]; SisterVitals(v);
        snprintf(t, sizeof(t), "Give food: Fish, Apples, Turnips, Carrots (Food %d%%)", v[V_FOOD]); if (v[V_FOOD] < 100) AddStoryRow(R_FOOD, t);
        snprintf(t, sizeof(t), "Give Wood (Wood %d%%)", v[V_WOOD]); if (v[V_WOOD] < 100) AddStoryRow(R_WOOD, t);
        snprintf(t, sizeof(t), "Give Stone (Stone %d%%)", v[V_STONE]); if (v[V_STONE] < 100) AddStoryRow(R_STONE, t);
        if (v[V_WATER] < 100) AddStoryRow(R_WELL, "Dig them a well (20 Stone, 10 Wood)");
        if (v[V_RELIC] < 100) AddStoryRow(R_RELIC, "Give a Chaos Relic for the altar");
        AddStoryRow(R_WHO, "Who are you?"); AddStoryRow(R_WHERE, "Where do I find what you need?"); AddStoryRow(R_HOW, "How do I help?");
    } else { AddStoryRow(R_CHAT, "Chat"); AddStoryRow(R_NEXT, "What should I do next?"); }
}
int StoryCloseUp(int *npc, int *king) {
    if (!talk_major || town_menu != TM_STORY || !Valid(talk_idx)) return 0;
    *npc = talk_idx; *king = village_npcs[talk_idx].type == 6;
    return 1;
}
const char *StoryHeroLine(DWORD *at) { *at = hero_said_at; return hero_said[0] ? hero_said : 0; }
int StoryKidNpc(void) { return Valid(story_kid) ? story_kid : -1; }
// Pip, the town giver and the reeve: X on them always opens the story talk.
int StoryNpc(int i) { return Valid(i) && (i == story_kid || i == story_giver || i == story_reeve); }
// Someone the story needs you to talk to now: they get a "!" over their head.
int StoryNpcUrgent(int i) {
    if (!Valid(i)) return 0;
    if (AtElysium()) {
        if (i == story_kid) return S_STEP == ST_WAKE;
        if (i == story_giver) return S_STEP == ST_WOOD || S_STEP == ST_FOOD || S_STEP == ST_FARM;
        return (S_STEP == ST_STONE && village_npcs[i].type == 3) || (S_STEP == ST_KING && village_npcs[i].type == 6);
    }
    return AtSister() && i == story_reeve && S_STEP == ST_SISTER;
}
int StoryRowCount(void) { BuildStoryRows(); return row_n; }
const char *StoryRowText(int k) { return k >= 0 && k < row_n ? row_text[k] : ""; }
const char *StoryTitle(void) { return title_buf; }
const char *StoryRowInfo(int k) {
    if (k < 0 || k >= row_n) return "";
    switch (row_kind[k]) {
    case R_GIVE: return "Hands over as much as you carry. You can bring the rest later.";
    case R_WHO: case R_WHERE: case R_HOW: return "Ask a question. The answer gives a hint for the task.";
    case R_ACCEPT: return "Agree to help. The task shows on your HUD and on the map screen.";
    case R_FOOD: return "Each Fish, Apple, Turnip or Carrot adds 2% to their food store.";
    case R_WOOD: case R_STONE: return "Each one adds 1% to their store.";
    case R_WELL: return "A well fills their water store to 100%.";
    case R_RELIC: return "A relic on the altar fills their faith to 100%. The merchant sells Chaos Relics.";
    }
    return "";
}

static void SayStep(const char *fmt) {
    int dx = sister_gx - elysium_gx, dy = sister_gy - elysium_gy;
    const char *dir = abs(dy) * 2 < abs(dx) ? (dx > 0 ? "east" : "west") : abs(dx) * 2 < abs(dy) ? (dy > 0 ? "south" : "north") :
                      dy < 0 ? (dx > 0 ? "north-east" : "north-west") : (dx > 0 ? "south-east" : "south-west");
    if (strstr(fmt, "%d")) snprintf(line_buf, sizeof(line_buf), fmt, dir, abs(dx) + abs(dy));
    else snprintf(line_buf, sizeof(line_buf), fmt, SisterName());
    TownSay(line_buf);
}
static void Open(int mode, int idx, const char *title, const char *line) {
    talk_mode = mode; talk_idx = idx; talk_major = mode != MODE_IDLE; hero_said[0] = 0;
    snprintf(title_buf, sizeof(title_buf), "%s", title);
    for (char *p = title_buf; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    OpenTownMenu(TM_STORY);
    if (mode == ST_KING) { SisterName(); SayStep(line); } else TownSay(line);
}

// X on a story character opens the conversation; 0 lets the usual talk happen.
int StoryTalk(int i) {
    if (npc_screen != current_screen_index) return 0;
    char h[200];
    if (AtElysium()) {
        if (Valid(story_kid) && i == story_kid) {
            if (S_STEP == ST_WAKE) Open(ST_WAKE, i, "Little Pip", steps[ST_WAKE].ask);
            else { NextHint(h, sizeof(h)); snprintf(line_buf, sizeof(line_buf), "Pip: You're a hero now! Mum says: %s.", h); Open(MODE_IDLE, i, "Little Pip", line_buf); }
            return 1;
        }
        if (Valid(story_giver) && i == story_giver) {
            int mine = S_STEP == ST_WOOD || S_STEP == ST_FOOD || S_STEP == ST_FARM;
            if (mine) { Open(S_STEP, i, steps[S_STEP].giver, steps[S_STEP].ask); return 1; }
            NextHint(h, sizeof(h));
            snprintf(line_buf, sizeof(line_buf), S_STEP == ST_WAKE ? "%s: Little Pip has been waiting for you to wake. Go and see the child." : h[0] ? "%s: Thank you, friend. Next: %s." : "%s: Elysium will never forget what you did.", GiverName(), h);
            Open(MODE_IDLE, i, GiverName(), line_buf);
            return 1;
        }
        if (S_STEP == ST_STONE && village_npcs[i].type == 3) { Open(ST_STONE, i, "Blacksmith", steps[ST_STONE].ask); return 1; }
        if (S_STEP == ST_KING && village_npcs[i].type == 6) { Open(ST_KING, i, "King", steps[ST_KING].ask); return 1; }
        return 0;
    }
    if (AtSister() && Valid(story_reeve) && i == story_reeve) {
        if (S_STEP == ST_SISTER) { snprintf(line_buf, sizeof(line_buf), "Reeve Hesta: Elysium sent you? Thank the gods. We lack food, wood, stone, water, and a relic for our altar."); Open(ST_SISTER, i, "Reeve Hesta", line_buf); }
        else if (S_STEP >= ST_DONE) Open(MODE_IDLE, i, "Reeve Hesta", "Reeve Hesta: We stand on our own now, thanks to you. The road to Elysium is safe.");
        else Open(MODE_IDLE, i, "Reeve Hesta", "Reeve Hesta: We get by, barely. Perhaps Elysium will help us one day.");
        return 1;
    }
    return 0;
}

static int TakeUpTo(const char *name, int want) {
    int have = GetMaterialCount(name), n = have < want ? have : want;
    if (n > 0) ConsumeMaterialFromInventory(name, n);
    return n > 0 ? n : 0;
}
static void SisterCheckDone(void) {
    int v[V_COUNT]; SisterVitals(v);
    if (Stability(v) < 100) return;
    S_STEP = ST_DONE;
    KarmaAdjust(3, 0, 0, 10);
    AddLegend("helped %s stand on its own beside Elysium", SisterName());
    snprintf(line_buf, sizeof(line_buf), "Reeve Hesta: Every store is full! %s and Elysium stand on their own now. Our folk will walk the road to Elysium in safety.", SisterName());
    TownSay(line_buf); talk_mode = MODE_IDLE;
}
static void GiveSister(int vital, const char *const *names, int count, int per) {
    int got = 0;
    for (int k = 0; k < count && S_SISTER[vital] < 100; k++) {
        int n = TakeUpTo(names[k], (100 - S_SISTER[vital] + per - 1) / per);
        S_SISTER[vital] += n * per; got += n;
    }
    if (S_SISTER[vital] > 100) S_SISTER[vital] = 100;
    RecalculateCarriedWeight();
    if (!got) snprintf(line_buf, sizeof(line_buf), "Reeve Hesta: You aren't carrying any. We need %s.", count > 1 ? "Fish, Apples, Turnips or Carrots" : names[0]);
    else snprintf(line_buf, sizeof(line_buf), "Reeve Hesta: %d handed over. Our %s store is at %d%%.", got, vital_names[vital], S_SISTER[vital]);
    TownSay(line_buf);
    SisterCheckDone();
}

void StoryRowPick(int k) {
    BuildStoryRows();
    if (k < 0 || k >= row_n) return;
    int m = talk_mode, kind = row_kind[k];
    if (kind != R_FORGE && kind != R_THRONE) { snprintf(hero_said, sizeof(hero_said), "%s", row_text[k]); hero_said_at = GetTickCount(); }
    const StoryStep *s = m >= ST_WAKE && m < ST_SISTER ? &steps[m] : 0;
    char h[200];
    switch (kind) {
    case R_WHO: case R_WHERE: case R_HOW:
        if (s) SayStep(kind == R_WHO ? s->who : kind == R_WHERE ? s->where : s->how);
        else if (m == ST_SISTER) TownSay(kind == R_WHO ? "Reeve Hesta: I keep the stores here. Elysium's King is my cousin." :
                                    kind == R_WHERE ? "Reeve Hesta: Wood from the trees, stone from the rocks, food from rivers and fields. The Elysium market sells Chaos Relics." :
                                    "Reeve Hesta: Bring what you can, a little at a time. When every store is full, we can stand on our own.");
        return;
    case R_ACCEPT:
        if (m == ST_WAKE) { S_STEP = ST_WOOD; S_GOT_A = S_GOT_B = 0; TownSay("Pip: Yay! Go and see Bram the carpenter, he's just over there. He needs wood!"); talk_mode = MODE_IDLE; }
        else if (m == ST_KING) {
            S_STEP = ST_SISTER; SisterStart();
            if (WorldSisterTown(&sister_gx, &sister_gy)) map_poi[sister_gy][sister_gx] |= POI_CASTLE;
            AddLegend("was sent by the King of Elysium to help %s", SisterName());
            snprintf(line_buf, sizeof(line_buf), "King: Go with our blessing. %s is marked on your map.", SisterName());
            TownSay(line_buf); talk_mode = MODE_IDLE;
        }
        return;
    case R_FORGE: OpenTownMenu(TM_SMITH); return;
    case R_THRONE: OpenTownMenu(TM_KING); return;
    case R_GIVE: {
        if (!s) return;
        int a = TakeUpTo(s->a, s->na - S_GOT_A), b = s->b ? TakeUpTo(s->b, s->nb - S_GOT_B) : 0;
        S_GOT_A += a; S_GOT_B += b;
        RecalculateCarriedWeight();
        const char *who = s->giver;
        if (!strncmp(who, "Carpenter ", 10) || !strncmp(who, "Fishwife ", 9) || !strncmp(who, "Farmer ", 7)) who = strchr(who, ' ') + 1;
        if (S_GOT_A >= s->na && S_GOT_B >= s->nb) {
            TownSay(s->thanks);
            if (m == ST_WOOD) gold_count += 200; // enough for the Rope and Grappling Hook before the mountain iron
            KarmaAdjust(2, 0, 0, 5);
            AddLegend("%s", m == ST_WOOD ? "rebuilt the homes of Elysium" : m == ST_STONE ? "brought iron to the forge of Elysium" : m == ST_FOOD ? "filled the larder of Elysium" : "planted the first fields of Elysium");
            S_STEP++; S_GOT_A = S_GOT_B = 0; talk_mode = MODE_IDLE;
        } else if (!a && !b) {
            snprintf(line_buf, sizeof(line_buf), "%s: You aren't carrying any %s%s%s.", who, s->a, s->b ? " or " : "", s->b ? s->b : "");
            TownSay(line_buf);
        } else {
            if (s->b) snprintf(line_buf, sizeof(line_buf), "%s: Thank you! That's %d/%d %s and %d/%d %s. Bring the rest when you can.", who, S_GOT_A, s->na, s->a, S_GOT_B, s->nb, s->b);
            else snprintf(line_buf, sizeof(line_buf), "%s: Thank you! That's %d/%d %s. Bring the rest when you can.", who, S_GOT_A, s->na, s->a);
            TownSay(line_buf);
        }
        return; }
    case R_FOOD: { static const char *const food[4] = { "Fish", "Apple", "Turnip", "Carrot" }; GiveSister(V_FOOD, food, 4, 2); return; }
    case R_WOOD: { static const char *const w[1] = { "Wood" }; GiveSister(V_WOOD, w, 1, 1); return; }
    case R_STONE: { static const char *const s1[1] = { "Stone" }; GiveSister(V_STONE, s1, 1, 1); return; }
    case R_WELL:
        if (GetMaterialCount("Stone") < 20 || GetMaterialCount("Wood") < 10) { TownSay("Reeve Hesta: A well takes 20 Stone and 10 Wood."); return; }
        ConsumeMaterialFromInventory("Stone", 20); ConsumeMaterialFromInventory("Wood", 10); RecalculateCarriedWeight();
        S_SISTER[V_WATER] = 100; TownSay("Reeve Hesta: Clean water at last! The children won't fall sick this summer.");
        SisterCheckDone(); return;
    case R_RELIC:
        if (!ConsumeMaterialFromInventory("Chaos Relic", 1)) { TownSay("Reeve Hesta: Our altar stands empty. A Chaos Relic from the Elysium market would do."); return; }
        RecalculateCarriedWeight();
        S_SISTER[V_RELIC] = 100; TownSay("Reeve Hesta: The relic hums on the altar. The folk will pray again.");
        SisterCheckDone(); return;
    case R_CHAT: if (Valid(talk_idx)) TownSay(village_npcs[talk_idx].dialogue); return;
    case R_NEXT: NextHint(h, sizeof(h)); snprintf(line_buf, sizeof(line_buf), h[0] ? "Next: %s." : "You've done all Elysium asked of you.", h); TownSay(line_buf); return;
    }
}

// Pip runs up to the hero the first time in Elysium; the sister town's stores
// run down a little each day until it stands on its own.
void StoryUpdate(void) {
    static int auto_screen = -1;
    DWORD now = GetTickCount();
    if (entered_screen != current_screen_index) { entered_screen = current_screen_index; entered_at = now; }
    if (S_STEP == ST_WAKE && auto_screen != current_screen_index && AtElysium() && Valid(story_kid) && town_menu == TM_NONE &&
        !vendor_menu_open && !is_menu_open && now - entered_at > 1500) {
        auto_screen = current_screen_index;
        NPCEntity *k = &village_npcs[story_kid];
        k->x = player_x + FX(1.2); k->y = player_y; // the child runs up to you
        if (!PlayerCanStandAt(k->x, k->y)) { k->x = player_x; k->y = player_y + FX(1.2); }
        StoryTalk(story_kid);
    }
    int day = GameDayOfYear();
    if (S_DAY != day) {
        if (S_STEP == ST_SISTER) {
            S_SISTER[V_FOOD] = S_SISTER[V_FOOD] > 13 ? S_SISTER[V_FOOD] - 3 : 10;
            S_SISTER[V_WOOD] = S_SISTER[V_WOOD] > 11 ? S_SISTER[V_WOOD] - 1 : 10;
        }
        S_DAY = day;
    }
}

// --- Map screen: both towns' stores and the story goal -----------------------------
static void Bar(HDC hdc, int x, int y, int w, int pct, COLORREF c) {
    RECT bg = { x, y, x + w, y + 10 }, fg = { x, y, x + w * (pct > 100 ? 100 : pct) / 100, y + 10 };
    HBRUSH b0 = CreateSolidBrush(RGB(40, 44, 52)), b1 = CreateSolidBrush(c);
    FillRect(hdc, &bg, b0); FillRect(hdc, &fg, b1);
    DeleteObject(b0); DeleteObject(b1);
}
static int TownBlock(HDC hdc, int l, int y, const char *name, const char *tag, const int *v) {
    char t[160]; int s = Stability(v);
    SetTextColor(hdc, RGB(255, 240, 120));
    snprintf(t, sizeof(t), "%s%s - %d%% stable", name, tag, s);
    TextOut(hdc, l, y, t, (int)strlen(t));
    Bar(hdc, l, y + 22, 220, s, s >= 100 ? RGB(90, 200, 110) : s >= 50 ? RGB(220, 190, 70) : RGB(210, 80, 60));
    SetTextColor(hdc, RGB(200, 210, 220));
    snprintf(t, sizeof(t), "Food %d  Wood %d  Stone %d  Water %d  Relic %d", v[0], v[1], v[2], v[3], v[4]);
    TextOut(hdc, l, y + 36, t, (int)strlen(t));
    return y + 60;
}
void DrawSettlementPanel(HDC hdc, int l, int t, int r, int b) {
    int v[V_COUNT]; char nm[48], g[220];
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(220, 225, 230));
    TextOut(hdc, l, t, "SETTLEMENTS", 11);
    TownNameAt(30000 + elysium_gy * META_GRID_SIZE + elysium_gx, nm, sizeof(nm));
    ElysiumVitals(v);
    int y = TownBlock(hdc, l, t + 22, nm, "", v);
    if (WorldSisterTown(&sister_gx, &sister_gy)) { SisterVitals(v); if (S_STEP < ST_SISTER) for (int k = 0; k < V_COUNT; k++) v[k] = k == V_RELIC ? 0 : 30; y = TownBlock(hdc, l, y, SisterName(), " (sister town)", v); }
    if (StoryGoalText(g, sizeof(g)) && y < b) {
        RECT wr = { l, y, r, b };
        SetTextColor(hdc, RGB(170, 220, 255));
        DrawText(hdc, g, -1, &wr, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
}

// --- Save block -------------------------------------------------------------------
int StoryBothStable(void) { return S_STEP >= ST_DONE; }

#define STORY_MAGIC 0x59525453 // "STRY"
int StorySave(FILE *f) {
    int gx, gy; if (WorldSisterTown(&gx, &gy)) { S_PIN_X = gx + 1; S_PIN_Y = gy + 1; }
    int32_t m = STORY_MAGIC; return fwrite(&m, sizeof(m), 1, f) == 1 && fwrite(st, sizeof(st), 1, f) == 1; }
int StoryLoad(FILE *f) {
    int32_t m, s[STORY_WORDS];
    if (fread(&m, sizeof(m), 1, f) != 1 || m != STORY_MAGIC || fread(s, sizeof(s), 1, f) != 1 || s[0] < 0 || s[0] > ST_DONE) return 0;
    memcpy(st, s, sizeof(st));
    if (S_PIN_X > 0 && S_PIN_Y > 0) { sister_pin_x = S_PIN_X - 1; sister_pin_y = S_PIN_Y - 1; }
    return 1;
}

// --- Iron ore -----------------------------------------------------------------------
// About one big rock in five, in the mountains and in caves, is an iron vein.
int IronVeinAt(int c, int r) {
    if (c < 0 || r < 0 || c >= MAP_SIZE || r >= MAP_SIZE || VISUAL_MAP[r][c] != 1) return 0;
    if (!in_cave && current_biome != BIOME_MOUNTAIN) return 0;
    return (unsigned)RainHash(current_screen_index * 4099 + r * MAP_SIZE + c) % 5u == 0;
}
// Rust-red flecks with a bright glint, spread over the rock's faces.
void DrawIronVein(HDC hdc, int sx, int sy, int spread) {
    static const int ox[5] = { -7, 5, -1, 7, -4 }, oy[5] = { 6, 1, -7, 10, -1 };
    HBRUSH rust = CreateSolidBrush(RGB(170, 86, 44));
    HPEN edge = CreatePen(PS_SOLID, 1, RGB(86, 40, 22));
    HGDIOBJ ob = SelectObject(hdc, rust), op = SelectObject(hdc, edge);
    for (int k = 0; k < 5; k++) {
        int x = sx + ox[k] * spread / 8, y = sy + oy[k] * (spread > 8 ? 8 : spread + 4) / 8 * (spread < 8 ? 2 : 1);
        POINT p[4] = { { x, y - 3 }, { x + 3, y }, { x, y + 2 }, { x - 3, y } };
        Polygon(hdc, p, 4);
        SetPixel(hdc, x, y - 1, RGB(240, 170, 110));
    }
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(rust); DeleteObject(edge);
}

// Elysium and the sister town keep what they are short of: their market won't sell it back.
int StoryTownShortOf(const char *item, const char *slot, char *why, size_t n) {
    int v[V_COUNT], k = -1, elysium = AtElysium();
    if (!elysium && !AtSister()) return 0;
    if (!strcmp(slot, "Food")) k = V_FOOD;
    else if (!strcmp(item, "Wood")) k = V_WOOD;
    else if (!strcmp(item, "Stone") || !strcmp(item, "Iron Ore")) k = V_STONE;
    if (k < 0) return 0;
    if (elysium) ElysiumVitals(v); else SisterVitals(v);
    if (v[k] >= 100) return 0;
    snprintf(why, n, "%s is short of %s itself (%d%%)", elysium ? "Elysium" : SisterName(), vital_names[k], v[k]);
    return 1;
}
