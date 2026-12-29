// Masters and their trials. Six traditions each keep one home in the
// wilderness, on the nearest empty screen of the right biome to Elysium: the
// necromancer's swamp keep, a mountain dojo, a hermit's forest cabin, a
// wizard's tower on the grasslands, a bog witch's hut and an old warrior's
// prairie camp. One village in two also has an elder who shares wisdom and
// points the way. A master teaches through a trial, gives a permanent gift,
// then sends the hero off: the next trial waits two seasons. Gifts are full
// for the master's own classes and smaller for others. Necromancers learn
// skeletons (Bones dug from the keep's graves) and zombies (the Tome from its
// crypt) here, not by level. Fixed-size state only, no heap.
#include "game.h"

enum { TR_NECRO, TR_DOJO, TR_HERMIT, TR_WIZARD, TR_WITCH, TR_WARRIOR, TR_N, TR_ELDER = TR_N };
#define TRIAL_WAIT_DAYS (2 * DAYS_PER_SEASON)
typedef struct { uint8_t gifts, active, pad[2]; int32_t ready_day, progress; } TutorState;
static TutorState ts[TR_N];
static int32_t tutor_days, summons_known; // summons_known: bit 0 skeletons, bit 1 zombies
static int32_t skills_learned, learned_skill = -1; // class skills taught by masters (bit per ClassType); the one in the second slot
static int8_t bonus[8];                   // permanent stat gifts, STR DEX STA MAG LCK INT CHR order
#define TUTOR_BONUS_MAX 100
static int site_gx[TR_N], site_gy[TR_N], sites_seed = -1, here_screen = -1, here_kind = -1;
static int graves_dug, crypt_state; // this visit only: 0 sealed, 1 guardians up, 2 open, 3 tome taken

static const char *const title[TR_N + 1] = { "NECROMANCER", "DOJO MASTER", "HERMIT", "WIZARD", "BOG WITCH", "OLD WARRIOR", "ELDER" };
static const char *const who[TR_N] = { "necromancer", "dojo master", "hermit", "wizard", "bog witch", "old warrior" };
static const char *const home[TR_N] = { "a keep in the swamp", "a dojo in the mountains", "a cabin in the forest", "a tower on the grasslands", "a hut in the bog", "a camp on the prairie" };
static const uint8_t home_biome[TR_N] = { BIOME_SWAMP, BIOME_MOUNTAIN, BIOME_FOREST, BIOME_GRASSLANDS, BIOME_SWAMP, BIOME_PRAIRIE };
static const char *const greeting[TR_N + 1] = {
    "Necromancer: Few walk past my guards. Fewer walk past them with respect.",
    "Dojo master: Sit. Breathe. Then we will see what you came for.",
    "Hermit: Visitors are rare. Come in from the wind.",
    "Wizard: Mind the wards. They mind you.",
    "Bog witch: The frogs said you'd come. They're rarely wrong.",
    "Old warrior: Stranger! Help me with this brute and we'll talk after!",
    "Elder: Sit a while. The young rush; the old have learned where the road goes." };

static unsigned Hash3(int a, int b, int c) {
    unsigned v = (unsigned)(a * 73856093) ^ (unsigned)(b * 19349663) ^ (unsigned)(c * 83492791) ^ world_seed;
    v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15; v *= 0x846ca68bU; v ^= v >> 16; return v;
}
// The nearest suitable empty screen to Elysium (at least 3 screens out) for each master.
static void FindSites(void) {
    if (sites_seed == (int)world_seed) return;
    sites_seed = (int)world_seed;
    for (int t = 0; t < TR_N; t++) {
        int best = 1 << 30; site_gx[t] = site_gy[t] = -1;
        for (int y = 0; y < META_GRID_SIZE; y++) for (int x = 0; x < META_GRID_SIZE; x++) {
            if (WorldBiomeAt(x, y) != home_biome[t] || WorldSiteAt(x, y) != SITE_NONE) continue;
            int dx = x - elysium_gx, dy = y - elysium_gy, d = dx * dx + dy * dy, taken = 0;
            for (int u = 0; u < t; u++) taken |= site_gx[u] == x && site_gy[u] == y;
            if (taken || d < 9) continue;
            d = d * 16 + (int)(Hash3(x, y, t) % 16);
            if (d < best) { best = d; site_gx[t] = x; site_gy[t] = y; }
        }
    }
}
// Which master lives on this screen: a tradition, TR_ELDER in a village, or -1.
static int KindHere(void) {
    if (here_screen == current_screen_index) return here_kind;
    here_screen = current_screen_index; here_kind = -1;
    if (in_cave || current_screen_index >= 20000) return -1;
    FindSites();
    for (int t = 0; t < TR_N; t++) if (site_gx[t] == screen_grid_x && site_gy[t] == screen_grid_y) here_kind = t;
    if (here_kind < 0 && WorldSiteAt(screen_grid_x, screen_grid_y) == SITE_VILLAGE && (Hash3(screen_grid_x, screen_grid_y, 99) & 1)) here_kind = TR_ELDER;
    return here_kind;
}
int TutorKindHere(void) { return KindHere(); }
int TutorLearnedSkill(void) { return learned_skill >= 0 && learned_skill < CLASS_COUNT && learned_skill != (int)selected_class ? learned_skill : -1; }
int TutorSummonKnown(int type) { return type == SUMMON_GHOST || (type == SUMMON_SKELETON && (summons_known & 1)) || (type == SUMMON_ZOMBIE && (summons_known & 2)); }
int TutorStatBonus(int i) { return i >= 0 && i < 8 ? bonus[i] : 0; }

// The dwelling's footprint on the 32-tile layout, and the necromancer's crypt.
static void Footprint(int k, int *x0, int *y0, int *x1, int *y1) {
    *x0 = 17; *y0 = 10; *x1 = 20; *y1 = 13;
    if (k == TR_WIZARD) { *x0 = 18; *x1 = 20; *y1 = 12; }
    if (k == TR_WITCH || k == TR_WARRIOR) { *x1 = 19; *y1 = 12; }
}
#define CRYPT_X0 10
#define CRYPT_Y0 10
#define CRYPT_X1 13
#define CRYPT_Y1 12
static const int8_t grave_x[4] = { 10, 12, 10, 12 }, grave_y[4] = { 15, 15, 17, 17 };
int TutorBlocksAt(int x, int y) {
    int k = KindHere(), x0, y0, x1, y1;
    if (k < 0 || k == TR_ELDER) return 0;
    x -= MAP_MID; y -= MAP_MID;
    Footprint(k, &x0, &y0, &x1, &y1);
    if (x >= x0 && x < x1 && y >= y0 && y < y1) return 1;
    return k == TR_NECRO && x >= CRYPT_X0 && x < CRYPT_X1 && y >= CRYPT_Y0 && y < CRYPT_Y1;
}

// --- Seek wisdom ------------------------------------------------------------------------
static const char *const wisdom[TR_N + 1][4] = {
    { "Memento mori: remember you will die. Let it make you gentle, not afraid.",
      "The dead ask only to be remembered well. Live so that you will be.",
      "Marcus Aurelius: Do not act as if you had ten thousand years to live.",
      "Grey hair is a crown earned slowly. Wear it kindly, and teach what it cost you." },
    { "Hakuin: Two hands clap and there is a sound. What is the sound of one hand?",
      "Before enlightenment, chop wood, carry water. After enlightenment, chop wood, carry water.",
      "A monk asked Joshu: has a dog Buddha-nature? Joshu answered: Mu.",
      "Show me your original face, the one you had before your parents were born." },
    { "Camus: In the midst of winter, I found there was, within me, an invincible summer.",
      "M. Scott Peck: Life is difficult. Once we truly accept that, it is no longer so hard.",
      "Camus: The struggle itself toward the heights is enough to fill a heart. One must imagine Sisyphus happy.",
      "Peck: Love is the will to extend yourself for your own or another's spiritual growth." },
    { "Socrates: The unexamined life is not worth living.",
      "Knowledge hoarded rots. Shared, it spreads like fire from torch to torch.",
      "A spell is only a question asked of the world. Ask humbly.",
      "The wise know how much they do not know. Fools are certain." },
    { "As above, so below; as within, so without.",
      "Know thyself, and you will know the gods and the universe.",
      "The herb that heals and the herb that harms grow in the same bog. Learn which is which in yourself first.",
      "Every root drinks from the same dark water. Hurt one tree and the forest feels it." },
    { "Fred Hampton: We're going to fight racism not with racism, but with solidarity.",
      "Thomas Sankara: He who feeds you, controls you. Grow your own grain.",
      "Thomas Sankara: We must dare to invent the future.",
      "A sword that guards no one is only a heavy stick." },
    { "Fred Hampton: You can jail a revolutionary, but you can't jail the revolution.",
      "A village is not its walls. It is the people who mend them together.",
      "M. Scott Peck: Life is difficult. Once we truly accept that, it is no longer so hard.",
      "Thomas Sankara: We must dare to invent the future." } };
static int wisdom_n;
const char *TutorWisdom(void) {
    int k = KindHere();
    if (k < 0) return "";
    static char line[220];
    snprintf(line, sizeof(line), "%s", wisdom[k][wisdom_n++ & 3]);
    return line;
}

// --- Trials ---------------------------------------------------------------------------------
static int Natural(int k) {
    int c = (int)selected_class;
    return k == TR_HERMIT || (k == TR_NECRO && c == CLASS_NECROMANCER) ||
           (k == TR_WIZARD && (c == CLASS_WIZARD || c == CLASS_MAGE || c == CLASS_ENCHANTER)) ||
           (k == TR_WITCH && (c == CLASS_WITCH || c == CLASS_WIZARD || c == CLASS_NECROMANCER)) ||
           (k == TR_DOJO && (c == CLASS_ROGUE || c == CLASS_NINJA || c == CLASS_SAMURAI)) ||
           (k == TR_WARRIOR && (c == CLASS_WARRIOR || c == CLASS_KNIGHT));
}
// The necromancer's trial: 0 Bones, 1 the Tome, 2 three Bones. A necromancer
// is always sent for the summon they still lack, whatever they did before.
static int NecroTrial(void) {
    if (Natural(TR_NECRO)) return !(summons_known & 1) ? 0 : !(summons_known & 2) ? 1 : 2;
    return ts[TR_NECRO].gifts < 2 ? ts[TR_NECRO].gifts : 2;
}
static void Need(int k, const char **m1, int *n1, const char **m2, int *n2, int *kills) {
    int g = ts[k].gifts;
    *m1 = *m2 = 0; *n1 = *n2 = *kills = 0;
    switch (k) {
    case TR_NECRO: *m1 = NecroTrial() == 1 ? "Tome of Animation" : "Bones"; *n1 = NecroTrial() < 2 ? 1 : 3; break;
    case TR_DOJO: *kills = 8 + 4 * g; break;
    case TR_HERMIT: *m1 = "Wood"; *n1 = 15 + 5 * g; *m2 = "Fish"; *n2 = 5 + 2 * g; break;
    case TR_WIZARD: *m1 = "Stone"; *n1 = 10 + 5 * g; *m2 = "Iron Ore"; *n2 = 3 + g; break;
    case TR_WITCH: *m1 = "Garlic"; *n1 = 3 + g; *m2 = "Apple"; *n2 = 3 + g; break;
    case TR_WARRIOR: *kills = 1; break; // the brute on his screen
    }
}
static void AskText(int k, char *out, size_t n) {
    const char *m1, *m2; int n1, n2, kills;
    Need(k, &m1, &n1, &m2, &n2, &kills);
    if (k == TR_NECRO) snprintf(out, n, NecroTrial() == 0 ? "Take a Shovel to my graveyard and bring me Bones. Dig with respect; they were someone." :
                                        NecroTrial() == 1 ? "My crypt keeps the Tome of Animation. Its guardians will test whether you deserve it." :
                                                           "Bring me three Bones from the old graves, and we will honour the ones they belonged to.");
    else if (k == TR_DOJO) snprintf(out, n, "Defeat %d foes (%d so far). Strike only what threatens you; leave the rest in peace.", kills, ts[k].progress);
    else if (k == TR_HERMIT) snprintf(out, n, "Winter comes and my woodpile is thin. Bring %d Wood and %d Fish, and we'll talk by the fire.", n1, n2);
    else if (k == TR_WIZARD) snprintf(out, n, "My tower's ward stones are cracking. Bring %d Stone and %d Iron Ore.", n1, n2);
    else if (k == TR_WITCH) snprintf(out, n, "The brew wants %d Garlic and %d Apples. Fetch them, and mind the bog.", n1, n2);
    else snprintf(out, n, ts[k].progress ? "The brute is down! Come, speak with me." : "Help me bring down this brute, friend. Then we'll talk.");
}
static int Done(int k) {
    const char *m1, *m2; int n1, n2, kills;
    Need(k, &m1, &n1, &m2, &n2, &kills);
    if (kills) return ts[k].progress >= kills;
    return (!m1 || GetMaterialCount(m1) >= n1) && (!m2 || GetMaterialCount(m2) >= n2);
}
static void Reward(int k, char *out, size_t n) {
    const char *m1, *m2; int n1, n2, kills, nat = Natural(k), g = ts[k].gifts;
    static const char *const stat_name[5] = { "STR", "DEX", "VIT", "MAG", "LCK" };
    Need(k, &m1, &n1, &m2, &n2, &kills);
    if (m1) ConsumeMaterialFromInventory(m1, n1);
    if (m2) ConsumeMaterialFromInventory(m2, n2);
    static const int8_t gift_stat[TR_N] = { 3, 1, 2, 3, 4, 0 };
    int s = gift_stat[k], amount = nat ? 2 : 1;
    const char *learned = "";
    int nt = k == TR_NECRO ? NecroTrial() : -1;
    if (k == TR_NECRO && nat && nt == 0) { summons_known |= 1; amount = 1; learned = " You can raise skeletons now."; }
    else if (k == TR_NECRO && nat && nt == 1) { summons_known |= 2; amount = 1; learned = " You can raise zombies now."; }
    if (k == TR_WITCH && nat) { if (bonus[3] < TUTOR_BONUS_MAX) bonus[3]++; amount = 1; }
    // Any hero can learn a tradition's class skills, one per trial, for the second slot.
    static const int8_t teach[TR_N][3] = { { CLASS_NECROMANCER, -1, -1 }, { CLASS_SAMURAI, CLASS_NINJA, CLASS_ROGUE }, { CLASS_HEALER, -1, -1 },
                                           { CLASS_WIZARD, CLASS_MAGE, CLASS_ENCHANTER }, { CLASS_WITCH, CLASS_HEALER, -1 }, { CLASS_WARRIOR, CLASS_KNIGHT, -1 } };
    static char taught[96];
    for (int j = 0; j < 3 && !*learned; j++) {
        int c = teach[k][j];
        if (c < 0 || c == (int)selected_class || (skills_learned >> c & 1)) continue;
        skills_learned |= 1 << c; learned_skill = c;
        snprintf(taught, sizeof taught, " You learned the %s's skill: press U (RB on a pad).", class_names[c]);
        learned = taught;
    }
    bonus[s] = (int8_t)(bonus[s] + amount > TUTOR_BONUS_MAX ? TUTOR_BONUS_MAX : bonus[s] + amount);
    ts[k].gifts++; ts[k].active = 0; ts[k].progress = 0;
    ts[k].ready_day = tutor_days + TRIAL_WAIT_DAYS;
    ApplyClassAndRaceStats();
    KarmaAdjust(1, 0, 0, 2);
    AddLegend("learned from the %s", who[k]);
    snprintf(out, n, "%s: Well done. +%d %s%s%s Now go and live it. Return in two seasons.", title[k], amount, stat_name[s],
             k == TR_WITCH && nat ? " and +1 MAG." : ".", learned);
    if (!nat && k != TR_HERMIT) { size_t l = strlen(out); snprintf(out + l, n - l, " (Not your path, so the gift is smaller.)"); }
}
const char *TutorTrialRow(void) {
    int k = KindHere();
    if (k == TR_ELDER) return "Ask about the masters";
    if (k < 0) return "";
    return ts[k].active ? "Report on the trial" : "Ask for a trial";
}
static const char *Dir(int d, const char *neg, const char *pos) { return d < 0 ? neg : pos; }
const char *TutorTrial(void) {
    static char line[240];
    int k = KindHere();
    line[0] = 0;
    if (k == TR_ELDER) { // the way to a master, a different one each time
        static int pick;
        int t = pick++ % TR_N, dx = site_gx[t] - screen_grid_x, dy = site_gy[t] - screen_grid_y;
        if (site_gx[t] < 0) snprintf(line, sizeof(line), "Elder: No one has seen a %s in these lands for years.", who[t]);
        else snprintf(line, sizeof(line), "Elder: A %s keeps %s, %d screens %s and %d %s of here. Go humbly.", who[t], home[t],
                      abs(dx), Dir(dx, "west", "east"), abs(dy), Dir(dy, "north", "south"));
        return line;
    }
    if (k < 0) return line;
    char ask[200];
    if (!ts[k].active) {
        int wait = ts[k].ready_day - tutor_days;
        if (wait > 0) { snprintf(line, sizeof(line), "%s: You have more living to do first. Come back in %d days.", title[k], wait); return line; }
        ts[k].active = 1; ts[k].progress = 0;
        AskText(k, ask, sizeof(ask));
        snprintf(line, sizeof(line), "%s: %s", title[k], ask);
        return line;
    }
    if (Done(k)) { Reward(k, line, sizeof(line)); return line; }
    AskText(k, ask, sizeof(ask));
    snprintf(line, sizeof(line), "%s: Not yet. %s", title[k], ask);
    return line;
}
const char *TutorTitle(void) { int k = KindHere(); return k >= 0 ? title[k] : "MASTER"; }

// --- The keep's graves and crypt, kills and days --------------------------------------------
static int AliveFoes(void) { int n = 0; StoreEnemy(); for (int i = 0; i < MAX_ENEMIES; i++) n += enemies[i].hearts > FxI(0); return n; }
static int Near(int x, int y) { return IsNearPoint(FxI(x + MAP_MID) + FX(0.5), FxI(y + MAP_MID) + FX(0.5), FX(1.3)); }
int TutorInteract(void) {
    if (KindHere() != TR_NECRO) return 0;
    for (int g = 0; g < 4; g++) {
        if (!Near(grave_x[g], grave_y[g])) continue;
        if (graves_dug & (1 << g)) { strcpy(arpg_action_log, "GRAVE: Already opened. Let this one rest."); return 1; }
        if (!ToolEquipped("Shovel")) { strcpy(arpg_action_log, "GRAVE: An old grave. You'd need a Shovel equipped to dig."); return 1; }
        if (!ToolTire(TOOL_DIG_STAMINA)) return 1;
        graves_dug |= 1 << g;
        AddMaterialToInventory("Bones", 1);
        strcpy(arpg_action_log, "GRAVE: You dig gently and lift out Bones. You say a word for whoever they were.");
        return 1;
    }
    if (!Near(11, 12)) return 0;
    if (!(ts[TR_NECRO].active && NecroTrial() == 1)) { strcpy(arpg_action_log, "CRYPT: The door is sealed. The necromancer holds its key."); return 1; }
    if (crypt_state == 0) {
        SpawnTutorFoes(3, MAX_ENEMIES, MONSTER_SKELLY, MONSTER_SKELLY, 1, FxI(0));
        crypt_state = 1;
        strcpy(arpg_action_log, "CRYPT: The door grinds open and its guardians rise! Lay them to rest.");
    } else if (crypt_state == 1) strcpy(arpg_action_log, "CRYPT: Its guardians still stand.");
    else if (crypt_state == 2) {
        crypt_state = 3;
        AddMaterialToInventory("Tome of Animation", 1);
        strcpy(arpg_action_log, "CRYPT: On a stone shelf lies the Tome of Animation. Take it to the necromancer.");
    } else strcpy(arpg_action_log, "CRYPT: Empty now, and quiet.");
    return 1;
}
void TutorNoteKill(int monster) {
    if (ts[TR_DOJO].active) ts[TR_DOJO].progress++;
    if (ts[TR_WARRIOR].active && KindHere() == TR_WARRIOR && monster == MONSTER_BIGFOOT && !ts[TR_WARRIOR].progress) {
        ts[TR_WARRIOR].progress = 1;
        strcpy(arpg_action_log, "OLD WARRIOR: The brute falls! Fine work, friend. Come, speak with me.");
    }
}
void TutorUpdate(void) {
    static int last_day = -1;
    int d = GameDayOfYear();
    if (last_day >= 0 && d != last_day) tutor_days++;
    last_day = d;
    if (crypt_state == 1 && KindHere() == TR_NECRO && AliveFoes() == 0) { crypt_state = 2; strcpy(arpg_action_log, "CRYPT: The last guardian falls. Something waits inside the crypt."); }
}

// Called once a screen's enemies are spawned: clear the master's ground, add
// the master (or a village elder) and their guards or foe.
void TutorOnEnter(void) {
    here_screen = -1; graves_dug = 0; crypt_state = 0;
    int k = KindHere();
    if (k < 0 || village_npc_count >= MAX_NPCS) return;
    fx x = FxI(15 + MAP_MID) + FX(0.5), y = FxI(14 + MAP_MID) + FX(0.5);
    if (k == TR_ELDER) {
        for (int t = 0; t < 12 && !PlayerCanStandAt(x, y); t++) x += FxI(1);
    } else {
        for (int r = 8; r <= 20; r++) for (int c = 8; c <= 22; c++) VISUAL_MAP[r + MAP_MID][c + MAP_MID] = 0;
        if (k == TR_NECRO) SpawnTutorFoes(3, MAX_ENEMIES, MONSTER_SKELLY, MONSTER_ZOMBIE, 0, FxI(0)); // the keep's restless guards
        if (k == TR_WARRIOR && (ts[k].active || ts[k].ready_day <= tutor_days) && !(ts[k].active && ts[k].progress)) {
            ts[k].active = 1; ts[k].progress = 0;
            SpawnTutorFoes(1, 1, MONSTER_BIGFOOT, MONSTER_BIGFOOT, 1, FxI(16));
            strcpy(arpg_action_log, "OLD WARRIOR: Stranger! Help me bring down this brute!");
        }
    }
    village_npcs[village_npc_count++] = (NPCEntity){ x, y, x, y, TUTOR_NPC, 0, FACE_DOWN, greeting[k], 120 };
}

// --- Save, load, reset ----------------------------------------------------------------------
#define TUTOR_MAGIC 0x32545554    // "TUT2": TUT1 plus the learned class skills
#define TUTOR_MAGIC_V1 0x31545554 // "TUT1"
int TutorSave(FILE *f) {
    int32_t magic = TUTOR_MAGIC;
    return fwrite(&magic, 4, 1, f) == 1 && fwrite(ts, sizeof(ts), 1, f) == 1 && fwrite(&tutor_days, 4, 1, f) == 1 &&
           fwrite(&summons_known, 4, 1, f) == 1 && fwrite(bonus, sizeof(bonus), 1, f) == 1 &&
           fwrite(&skills_learned, 4, 1, f) == 1 && fwrite(&learned_skill, 4, 1, f) == 1;
}
void TutorReset(void) { memset(ts, 0, sizeof(ts)); memset(bonus, 0, sizeof(bonus)); tutor_days = 0; summons_known = 0; skills_learned = 0; learned_skill = -1; }
int TutorLoad(FILE *f) {
    int32_t magic, days, known; static TutorState t[TR_N]; int8_t b[8];
    if (fread(&magic, 4, 1, f) != 1 || (magic != TUTOR_MAGIC && magic != TUTOR_MAGIC_V1) || fread(t, sizeof(t), 1, f) != 1 || fread(&days, 4, 1, f) != 1 ||
        fread(&known, 4, 1, f) != 1 || fread(b, sizeof(b), 1, f) != 1) return 0;
    for (int k = 0; k < 8; k++) if (b[k] < 0 || b[k] > TUTOR_BONUS_MAX) return 0;
    int32_t sk = 0, ls = -1;
    if (magic == TUTOR_MAGIC && (fread(&sk, 4, 1, f) != 1 || fread(&ls, 4, 1, f) != 1)) return 0;
    skills_learned = sk & ((1 << CLASS_COUNT) - 1); learned_skill = ls >= 0 && ls < CLASS_COUNT && (skills_learned >> ls & 1) ? ls : -1;
    memcpy(ts, t, sizeof(ts)); memcpy(bonus, b, sizeof(bonus));
    tutor_days = days; summons_known = known & 3;
    return 1;
}

// --- Drawing: each building is drawn with its front tile, so it sorts with the hero ----------
static void Poly(HDC hdc, COLORREF c, POINT *p, int n) {
    HBRUSH b = CreateSolidBrush(c); HGDIOBJ ob = SelectObject(hdc, b), op = SelectObject(hdc, GetStockObject(NULL_PEN));
    Polygon(hdc, p, n); SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(b);
}
static COLORREF Shade(COLORREF c, int pct) { return RGB(GetRValue(c) * pct / 100, GetGValue(c) * pct / 100, GetBValue(c) * pct / 100); }
static POINT Pt(int x, int y, int z) { int sx, sy; GetIsoCoords(FxI(x + MAP_MID), FxI(y + MAP_MID), &sx, &sy); POINT p = { sx, sy - z }; return p; }
// A block on layout tiles [x0,x1) x [y0,y1), h px tall, with a pyramid roof (peak > 0) or a flat top.
static void Block(HDC hdc, int x0, int y0, int x1, int y1, int h, int peak, COLORREF wall, COLORREF roof) {
    POINT a = Pt(x0, y0, 0), b = Pt(x1, y0, 0), c = Pt(x1, y1, 0), d = Pt(x0, y1, 0);
    POINT right[4] = { b, c, { c.x, c.y - h }, { b.x, b.y - h } }, left[4] = { d, c, { c.x, c.y - h }, { d.x, d.y - h } };
    Poly(hdc, Shade(wall, 78), right, 4); Poly(hdc, wall, left, 4);
    POINT ta = { a.x, a.y - h }, tb = { b.x, b.y - h }, tc = { c.x, c.y - h }, td = { d.x, d.y - h };
    if (peak <= 0) { POINT top[4] = { ta, tb, tc, td }; Poly(hdc, roof, top, 4); return; }
    POINT apex = { (ta.x + tc.x) / 2, (ta.y + tc.y) / 2 - peak };
    POINT r1[3] = { tb, tc, apex }, r2[3] = { td, tc, apex };
    Poly(hdc, Shade(roof, 80), r1, 3); Poly(hdc, roof, r2, 3);
}
static void Door(HDC hdc, int x, int y, int w, int h, COLORREF c) { // on the left (front) face, centred on layout point (x, y)
    POINT p = Pt(x, y, 0);
    POINT q[4] = { { p.x - w, p.y - 1 }, { p.x + w, p.y + w / 2 - 1 }, { p.x + w, p.y + w / 2 - h }, { p.x - w, p.y - h } };
    Poly(hdc, c, q, 4);
}
void DrawTutorSiteAt(HDC hdc, int c, int r) {
    int k = KindHere(), x0, y0, x1, y1;
    if (k < 0 || k == TR_ELDER) return;
    c -= MAP_MID; r -= MAP_MID;
    if (k == TR_NECRO) {
        for (int g = 0; g < 4; g++) if (c == grave_x[g] && r == grave_y[g]) { // a mound and headstone, or an open pit
            POINT m = Pt(c, r, 0); m.y += TILE_HEIGHT / 2;
            HBRUSH e = CreateSolidBrush((graves_dug >> g) & 1 ? RGB(40, 32, 26) : RGB(84, 70, 52));
            HGDIOBJ ob = SelectObject(hdc, e), op = SelectObject(hdc, GetStockObject(NULL_PEN));
            Ellipse(hdc, m.x - 12, m.y - 5, m.x + 12, m.y + 5); SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(e);
            POINT s[4] = { { m.x - 5, m.y - 3 }, { m.x + 5, m.y - 3 }, { m.x + 5, m.y - 16 }, { m.x - 5, m.y - 16 } };
            Poly(hdc, RGB(120, 118, 112), s, 4);
        }
        if (c == CRYPT_X1 - 1 && r == CRYPT_Y1 - 1) {
            Block(hdc, CRYPT_X0, CRYPT_Y0, CRYPT_X1, CRYPT_Y1, 18, 10, RGB(104, 102, 106), RGB(72, 72, 80));
            Door(hdc, 11, 12, 6, 14, crypt_state >= 2 ? RGB(14, 10, 12) : RGB(52, 44, 40));
        }
    }
    Footprint(k, &x0, &y0, &x1, &y1);
    if (c != x1 - 1 || r != y1 - 1) return;
    switch (k) {
    case TR_NECRO: // a dark keep with a tall tower and a faint violet window
        Block(hdc, x0, y0, x1, y1, 34, 0, RGB(70, 68, 76), RGB(88, 86, 94));
        Block(hdc, x1 - 1, y0, x1, y0 + 1, 76, 16, RGB(62, 60, 70), RGB(48, 46, 60));
        { POINT w = Pt(x1, y0, 58); POINT q[4] = { { w.x - 6, w.y }, { w.x - 3, w.y + 2 }, { w.x - 3, w.y - 7 }, { w.x - 6, w.y - 9 } }; Poly(hdc, RGB(150, 110, 190), q, 4); }
        Door(hdc, 18, 13, 5, 16, RGB(30, 24, 26));
        break;
    case TR_DOJO: Block(hdc, x0, y0, x1, y1, 22, 16, RGB(168, 150, 118), RGB(118, 62, 46)); Door(hdc, 18, 13, 6, 15, RGB(70, 50, 36)); break;
    case TR_HERMIT: Block(hdc, x0, y0, x1, y1, 20, 14, RGB(108, 80, 56), RGB(88, 70, 50)); Door(hdc, 18, 13, 4, 13, RGB(54, 38, 26)); break;
    case TR_WIZARD: Block(hdc, x0, y0, x1, y1, 82, 24, RGB(138, 136, 142), RGB(58, 62, 96)); Door(hdc, 19, 12, 4, 14, RGB(46, 40, 52)); break;
    case TR_WITCH: Block(hdc, x0, y0, x1, y1, 14, 16, RGB(94, 84, 60), RGB(70, 92, 52)); Door(hdc, 17, 12, 4, 11, RGB(40, 34, 24)); break;
    case TR_WARRIOR: Block(hdc, x0, y0, x1, y1, 2, 22, RGB(120, 100, 72), RGB(140, 120, 86)); break; // a canvas tent
    }
}
