#include "game.h"

// Blank/whitespace-only names are not allowed to start the game; used both
// to gate finalizing character creation and to drive the error message.
int IsNameValid(void) {
    for (int i = 0; player_name[i] != '\0'; i++) {
        if (player_name[i] != ' ') return 1;
    }
    return 0;
}

int ClassFamily(ClassType c) {
    if (c == CLASS_KNIGHT || c == CLASS_WARRIOR || c == CLASS_SAMURAI) return CF_FIGHTER;
    if (c == CLASS_ROGUE || c == CLASS_NINJA) return CF_SKULK;
    return CF_CASTER;
}

// The colour of the hero's bolt and its splash.
COLORREF ClassSpellColour(int cls) {
    switch (cls) {
    case CLASS_NINJA: return RGB(190, 195, 205);
    case CLASS_WIZARD: return RGB(80, 150, 255);
    case CLASS_MAGE: return RGB(255, 130, 40);
    case CLASS_ENCHANTER: return RGB(225, 120, 215);
    case CLASS_HEALER: return RGB(245, 225, 130);
    case CLASS_WITCH: return RGB(130, 210, 80);
    default: return RGB(170, 80, 230);
    }
}

int *StatByIndex(int i) {
    int *stats[STAT_COUNT] = { &stat_strength, &stat_dexterity, &stat_stamina, &stat_magick, &stat_luck, &stat_intelligence, &stat_charisma };
    return stats[i];
}

int hero_sex = 0, hero_beard = 0, hero_eyes = 0, hero_hair = 1, hero_cloth = 0, hero_trim = 1;
const char *cloth_names[] = { "Class colour", "Charcoal", "Crimson", "Forest green", "Royal blue", "Plum", "Earth brown", "Bone white" };
const char *trim_names[] = { "None", "Gold", "Silver", "Crimson", "Emerald", "Sky blue", "Violet", "Copper" };

COLORREF HeroClothColor(COLORREF class_colour) {
    static const COLORREF c[CLOTH_COLORS] = { 0, RGB(58, 56, 64), RGB(150, 35, 40), RGB(45, 105, 55), RGB(40, 75, 170), RGB(105, 50, 120), RGB(120, 85, 55), RGB(225, 215, 195) };
    return hero_cloth > 0 && hero_cloth < CLOTH_COLORS ? c[hero_cloth] : class_colour;
}

COLORREF HeroTrimColor(void) {
    static const COLORREF c[TRIM_COLORS] = { 0, RGB(235, 195, 70), RGB(200, 205, 215), RGB(200, 45, 50), RGB(60, 185, 110), RGB(110, 180, 240), RGB(165, 100, 220), RGB(200, 120, 60) };
    return hero_trim > 0 && hero_trim < TRIM_COLORS ? c[hero_trim] : CLOTH_UNKNOWN;
}
const char *sex_names[] = { "Male", "Female" };
const char *beard_names[] = { "None", "Short", "Long" };
const char *eye_names[] = { "Brown", "Blue", "Green", "Grey", "Amber" };
const char *hair_names[] = { "Black (young)", "Brown (young)", "Blond (young)", "Red (young)", "Grey (older)", "White (elder)" };

COLORREF HeroEyeColor(void) {
    static const COLORREF c[EYE_COLORS] = { RGB(90, 55, 25), RGB(60, 120, 230), RGB(60, 170, 70), RGB(150, 160, 170), RGB(210, 150, 40) };
    return c[hero_eyes % EYE_COLORS];
}

COLORREF HeroHairColor(void) {
    static const COLORREF c[HAIR_COLORS] = { RGB(30, 26, 24), RGB(110, 70, 35), RGB(225, 195, 110), RGB(180, 70, 30), RGB(150, 150, 155), RGB(240, 240, 245) };
    return c[hero_hair % HAIR_COLORS];
}

// Start-screen fields 1..8: class, race, body, beard, eyes, hair, clothes colour, trim colour.
void CycleCreationField(int field, int dir) {
    if (field == 1) selected_class = (ClassType)((selected_class + dir + CLASS_COUNT) % CLASS_COUNT);
    else if (field == 2) {
        selected_race = (RaceType)((selected_race + dir + 5) % 5);
        if (selected_race == RACE_DWARF && hero_beard == 0) hero_beard = 2;
    }
    else if (field == 3) hero_sex ^= 1;
    else if (field == 4) hero_beard = (hero_beard + dir + 3) % 3;
    else if (field == 5) hero_eyes = (hero_eyes + dir + EYE_COLORS) % EYE_COLORS;
    else if (field == 6) hero_hair = (hero_hair + dir + HAIR_COLORS) % HAIR_COLORS;
    else if (field == 7) hero_cloth = (hero_cloth + dir + CLOTH_COLORS) % CLOTH_COLORS;
    else if (field == 8) hero_trim = (hero_trim + dir + TRIM_COLORS) % TRIM_COLORS;
}

void SpendStatPoint(void) {
    static const char *names[STAT_COUNT] = { "STR", "DEX", "VIT", "MAG", "LCK", "INT", "CHR" };
    int *stat = StatByIndex(stat_cursor);
    if (stat_points <= 0) { strcpy(arpg_action_log, "No attribute points left. Level up to earn more."); return; }
    if (*stat >= STAT_CAP) { sprintf(arpg_action_log, "%s is already maxed at %d.", names[stat_cursor], STAT_CAP); return; }
    (*stat)++; stat_spent[stat_cursor]++; stat_points--;
    if (stat_cursor == 2) { max_stamina += FxI(10); player_stamina += FxI(10); }
    if (stat_cursor == 3) { max_player_mp += FxI(10); player_mp += FxI(10); }
    sprintf(arpg_action_log, "%s raised to %d. Points left: %d", names[stat_cursor], *stat, stat_points);
}

// Natural pairings: Elf Wizard (MAG), Human Knight (STA), Dwarf Warrior (STR),
// Halfling Rogue (DEX), Gnome Necromancer (INT). Returns the stat index or -1.
int RaceClassSynergyStat(void) {
    static const int fit[5] = { CLASS_WIZARD, CLASS_KNIGHT, CLASS_WARRIOR, CLASS_ROGUE, CLASS_NECROMANCER };
    static const int stat[5] = { 3, 2, 0, 1, 5 };
    return fit[selected_race] == (int)selected_class ? stat[selected_race] : -1;
}

void ApplyClassAndRaceStats(void) {
    static const int class_stats[CLASS_COUNT][7] = {
        { 1, 1, 1, 3, 2, 1, 2 }, /* Necromancer */
        { 1, 1, 2, 3, 2, 1, 2 }, /* Wizard */
        { 3, 2, 2, 0, 2, 2, 1 }, /* Knight */
        { 3, 2, 2, 0, 1, 1, 1 }, /* Warrior */
        { 2, 3, 2, 0, 2, 2, 1 }, /* Rogue */
        { 1, 1, 2, 3, 2, 1, 1 }, /* Mage */
        { 1, 1, 1, 2, 2, 3, 1 }, /* Enchanter */
        { 1, 1, 2, 2, 3, 2, 1 }, /* Healer */
        { 2, 3, 1, 0, 2, 1, 2 }, /* Ninja */
        { 3, 2, 2, 0, 2, 1, 1 }, /* Samurai */
        { 1, 1, 1, 3, 2, 1, 2 }  /* Witch */
    };
    const int *stats = class_stats[selected_class];
    stat_strength = stats[0]; stat_dexterity = stats[1]; stat_stamina = stats[2];
    stat_magick = stats[3]; stat_intelligence = stats[4]; stat_charisma = stats[5]; stat_luck = stats[6];
    // Race x class matrix: each race adds small bonuses (STR DEX STA MAG LCK
    // INT CHR order) and a natural race/class pairing adds +1 to its key stat.
    static const int race_mods[5][STAT_COUNT] = {
        { 0, 1, 0, 1, 0, 0, 0 }, /* Elf */
        { 0, 0, 0, 0, 1, 0, 1 }, /* Human */
        { 1, 0, 1, 0, 0, 0, 0 }, /* Dwarf */
        { 0, 1, 0, 0, 1, 0, 0 }, /* Halfling */
        { 0, 0, 0, 1, 0, 1, 0 }  /* Gnome */
    };
    for (int i = 0; i < STAT_COUNT; i++) *StatByIndex(i) += race_mods[selected_race][i];
    int synergy = RaceClassSynergyStat();
    if (synergy >= 0) (*StatByIndex(synergy))++;
    for (int i = 0; i < STAT_COUNT; i++) {
        int *stat = StatByIndex(i);
        *stat += stat_spent[i] + TutorStatBonus(i); // gifts from masters' trials
        if (*stat > STAT_CAP) *stat = STAT_CAP;
    }
    max_stamina = FxI(100) + FxI(10) * stat_spent[2];
    { // Vitality (the old STA stat) also sets the HP bar: 100 + 10 per point
        fx old_max = max_player_hp;
        max_player_hp = FxI(100) + FxI(10) * stat_stamina;
        if (old_max > FxI(0)) player_hp = (fx)((int64_t)FxBits(player_hp) * FxBits(max_player_hp) / FxBits(old_max));
        if (player_hp > max_player_hp) player_hp = max_player_hp;
    }
    max_player_mp = FxI(100) + FxI(10) * stat_spent[3];

    if (selected_race == RACE_ELF) player_height_m = FX(1.95);
    else if (selected_race == RACE_DWARF) player_height_m = FX(1.42);
    else if (selected_race == RACE_HALFLING) player_height_m = FX(1.15);
    else if (selected_race == RACE_GNOME) player_height_m = FX(0.98);
    else player_height_m = FX(1.82);
}

static int ClampKarma(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
void KarmaAdjust(int soul, int miasma, int heat, int grapevine) {
    karma.soul = (int8_t)ClampKarma(karma.soul + soul, -100, 100);
    karma.miasma = (uint8_t)ClampKarma(karma.miasma + miasma, 0, 100);
    karma.town_heat = (uint8_t)ClampKarma(karma.town_heat + heat, 0, 100);
    karma.grapevine = (uint8_t)ClampKarma(karma.grapevine + grapevine, 0, 100);
}

int HasCard(int id) { return id >= 0 && id < CARD_COUNT && ((card_collection_bits[id / 8] >> (id % 8)) & 1); }

// The 60-card deck; every other card you own waits in the binder at home.
int InDeck(int id) { return HasCard(id) && ((deck_of_cards_bits[id / 8] >> (id % 8)) & 1); }
int DeckCount(void) { int n = 0; for (int id = 0; id < CARD_COUNT; id++) n += InDeck(id); return n; }
void GainCard(int id) {
    if (id < 0 || id >= CARD_COUNT) return;
    int is_new = !HasCard(id);
    card_collection_bits[id / 8] |= (uint8_t)(1u << (id % 8));
    if (is_new && DeckCount() < DECK_MAX) deck_of_cards_bits[id / 8] |= (uint8_t)(1u << (id % 8));
}
void FillEmptyDeck(void) { // older saves never sorted cards: the first 60 go in the deck
    if (DeckCount()) return;
    for (int id = 0, n = 0; id < CARD_COUNT && n < DECK_MAX; id++)
        if (HasCard(id)) { deck_of_cards_bits[id / 8] |= (uint8_t)(1u << (id % 8)); n++; }
}

int CardCount(void) {
    int n = 0;
    for (int i = 0; i < CARD_POOL; i++) n += HasCard(i);
    return n;
}

// 2% chance per kill, chest or catch; a monster usually drops its own card.
void TryCardDrop(int monster) {
    if (rand() % 1000 >= CARD_DROP_PERMILLE) return;
    int id = (monster >= 0 && rand() % 2 == 0) ? monster_card_links[monster].card_id
             : RandomPoolCard(MONSTER_TYPE_COUNT);
    int is_new = !HasCard(id);
    GainCard(id);
    size_t n = strlen(arpg_action_log);
    if (id < MONSTER_TYPE_COUNT) snprintf(arpg_action_log + n, sizeof(arpg_action_log) - n, "  |  CARD: %s card%s", MonsterName((MonsterType)id), is_new ? " (new!)" : "");
    else { char nm[48]; CardName(id, nm, sizeof(nm)); snprintf(arpg_action_log + n, sizeof(arpg_action_log) - n, "  |  CARD: %s%s", nm, is_new ? " (new!)" : ""); }
}

fx GetRaceSpeedMultiplier(void) {
    switch (selected_race) {
        case RACE_GNOME:    return FX(1.40); 
        case RACE_ELF:      return FX(1.20); 
        case RACE_HUMAN:    return FX(1.05); 
        case RACE_DWARF:    return FX(0.95); 
        case RACE_HALFLING: return FX(0.85); 
        default:            return FxI(1);
    }
}

void SaveSaveFileToDisk(void) {
    saturn_save_screen_index = current_screen_index;
    saturn_save_steps_remaining = screens_until_town;
    saturn_save_lumber = GetMaterialCount("Wood");
    saturn_save_gold = gold_count;
    saturn_save_stone = GetMaterialCount("Stone");
    SaveWorldMapState();
}
