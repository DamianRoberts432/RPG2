#ifndef GAME_H
#define GAME_H

#ifndef WINVER
#define WINVER 0x0500
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0500
#endif
#include <windows.h>
#include <xinput.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "fixed.h"
#include <time.h>
#include <stdio.h>

#define TILE_WIDTH 64
#define TILE_HEIGHT 32
#define WINDOW_WIDTH 1824
#define WINDOW_HEIGHT 986
#define MAP_SIZE 64
#define MAP_MID ((MAP_SIZE - 32) / 2) // villages, towns and caves are laid out for 32 tiles and sit centred on the bigger screen
#define META_GRID_SIZE 64
#define WORLD_GRID_SIZE (META_GRID_SIZE * META_GRID_SIZE)
#define MAX_BUTTERFLIES 8
#define DEBRIS_MAX 16
#define MAX_CRITTERS 6
#define MERCH_BASE_ITEMS 85
#define MERCH_CAPACITY 92 // room for NewItem lines from the Update folder
#define MERCH_ITEMS merch_item_count
extern int merch_item_count;
#define MAX_BLOOD_MIST 48
#define MAX_CAMPFIRES 8
#define MAX_INVENTORY_ITEMS 100
#define MAX_GROUND_LOOT 32
#define MAX_DROPPED_ITEMS 32
#define MAX_NPCS 18 // the AFK view keeps NPC slots 30 and 31 for the hero and the folk at home
#define MAX_APPLE_TREES 8

// Class-special "Y" ability tuning (cooldowns, pursuit-suppression windows,
// and GDI flash durations). Defined up front so they can be referenced by
// both FireClassAbility() and the rendering helpers (e.g. DrawClassAbilityFX)
// that run earlier in the file. Suppress windows are intentionally shorter
// than their matching cooldowns so pursuit suppression always lapses before
// the ability can be used again.
#define FACING_CONE_DOT_THRESHOLD FX(0.25)
#define MELEE_SWING_STAMINA FxI(5) // every swing tires the hero; heavy weapons cost more
#define TOOL_CHOP_STAMINA FxI(8)   // a tree's three axe swings
#define TOOL_MINE_STAMINA FxI(6)
#define TOOL_TILL_STAMINA FxI(4)
#define TOOL_CAST_STAMINA FxI(2)
#define TOOL_BUILD_STAMINA FxI(5) // a hammer or shovel load fed into a repair
#define TOOL_DIG_STAMINA FxI(4)
#define MELEE_DELAY_MS        210 // least time between sword swings
#define SPELL_COOLDOWN_MS     4000 // the bolt: a lifeline in a pinch, not a spam
#define SUMMON_COOLDOWN_MS    12000
#define BACKSTEP_COOLDOWN_MS  3000
#define SNEAK_COOLDOWN_MS     7000
#define BACKSTEP_SUPPRESS_MS  1200
#define SNEAK_SUPPRESS_MS     4000
#define SPELL_FLASH_FRAMES    10
#define ABILITY_FLASH_FRAMES  14

typedef enum { FACE_DOWN, FACE_UP, FACE_LEFT, FACE_RIGHT } FacingDirection;
typedef enum { WEAPON_SWORD, WEAPON_BOW, WEAPON_AXE, WEAPON_SPEAR } WeaponType;
typedef enum { MONSTER_SKELLY, MONSTER_ZOMBIE, MONSTER_DRACULA, MONSTER_GOBLIN, MONSTER_SATYR,
               MONSTER_YETI, MONSTER_SPHINX, MONSTER_BIGFOOT, MONSTER_BUNYIP } MonsterType;
// Mythic beasts (Yeti..Bunyip) and Dracula are the bosses: the only source of Legendary loot.
#define IS_MYTHIC_MONSTER(m) ((m) >= MONSTER_YETI)
#define IS_BOSS_MONSTER(m) (IS_MYTHIC_MONSTER(m) || (m) == MONSTER_DRACULA)
const char *MonsterName(MonsterType m);
// 13 "world" biomes (Prairie through River) that the procedural generator
// picks between for ordinary overworld screens, plus two special-purpose
// locations (Cave interiors, the Castle endpoint) that are never chosen by
// the regular adjacency picker and are instead entered/forced explicitly.
typedef enum {
    BIOME_PRAIRIE, BIOME_SWAMP, BIOME_BEACH, BIOME_MOUNTAIN,
    BIOME_DESERT, BIOME_TUNDRA, BIOME_GRASSLANDS, BIOME_OASIS, BIOME_FOREST,
    BIOME_ISLAND, BIOME_OCEAN, BIOME_LAKE, BIOME_RIVER,
    BIOME_CAVE, BIOME_CASTLE
} BiomeType;
extern const char *biome_names[];
typedef enum { WEATHER_CLEAR, WEATHER_RAIN, WEATHER_SNOW, WEATHER_CLOUDY } WeatherType;

typedef enum { RACE_ELF, RACE_HUMAN, RACE_DWARF, RACE_HALFLING, RACE_GNOME } RaceType;
// New classes are appended so old saves keep theirs.
typedef enum { CLASS_NECROMANCER, CLASS_WIZARD, CLASS_KNIGHT, CLASS_WARRIOR, CLASS_ROGUE,
               CLASS_MAGE, CLASS_ENCHANTER, CLASS_HEALER, CLASS_NINJA, CLASS_SAMURAI, CLASS_WITCH, CLASS_COUNT } ClassType;
// Which family a class's Y skill and cooldown stat come from: casters (MAG),
// fighters (STR) or skulkers (DEX).
enum { CF_CASTER, CF_FIGHTER, CF_SKULK };
int ClassFamily(ClassType c);
COLORREF ClassSpellColour(int cls);
void FireLearnedSkill(void);
int HeroBlocks(void);
void SpellImpact(void);
int TutorLearnedSkill(void); // the class whose skill sits in the second slot, or -1
extern int spell_class, ability_fx_class;
extern DWORD skill2_cooldown_until;

typedef struct { fx x, y, z; fx vx, vy, vz; int active; fx damage; int origin_tx, origin_ty; int life; } ArrowProjectile;
typedef struct { fx x, y, z; fx timer; int active; int color_profile; } ButterflyParticle;
typedef struct { fx x, y; fx vx, vy; int life; int screen_id; int active; } DebrisParticle;
typedef struct { fx x, y; fx vx, vy; int life; int max_life; int active; uint32_t color; } BloodParticle;
typedef struct { fx x, y; int32_t timer; int active; int screen_id; } CampfireEntity;
typedef struct { fx x, y; int type; int state; fx base_x, base_y; int active; int hidden; int timer; } CritterEntity;
// Rarity tiers drive the merchant's price multiplier directly: the enum
// value itself *is* the multiplier applied to base_price (Common=1x,
// Uncommon=2x, Rare=5x, Legendary=10x+), per the catalog rarity scheme.
typedef enum { RARITY_COMMON = 1, RARITY_UNCOMMON = 2, RARITY_RARE = 5, RARITY_LEGENDARY = 10 } ItemRarity;
typedef struct {
    const char* name;
    const char* slot;   // "Weapon", "Armor", "Shield", "Tool", "Food", "Material"
    int loot_id;         // matching LOOT_* id for items that need full stats (weapons), or 0 for generic items
    int base_price;      // 1x (Common) price; actual price = base_price * rarity
    int stock;           // current stock; -1 == unlimited ("many")
    int max_stock;        // stock restored toward on partial restock (0 for unlimited-stock items)
    ItemRarity rarity;
    int requires_treasure_hunt; // 1 = only sellable after a cave treasure has ever been found
} MerchantItem;
typedef struct { int id; const char *name; int damage, durability_max; fx weight; fx stamina_cost; int price; fx attack_speed_mult; } WeaponStats;
typedef struct { fx x, y; int item_id, quantity, screen_id, active; } GroundLoot;
typedef struct { fx x, y, home_x, home_y; int type, idle_timer, direction; const char *dialogue; int dialogue_cooldown; } NPCEntity;
typedef enum { SUMMON_ZOMBIE, SUMMON_SKELETON, SUMMON_GHOST } SummonType;
typedef struct { fx x, y, hp; int active, timer, raise_frame, attack_cooldown, type; } ZombieEntity;
typedef struct { int x, y, screen_id, left_frame, active, has_left; } AppleTreeState;

typedef struct {
    int id;
    char name[32];
    char slot[32];
    int is_equipped;
    int quantity;
    fx weight;
    int durability_current;
    int durability_max;
    int damage;
} InventoryItem;

// Items dropped on the ground from the inventory menu, as opposed to the
// enum-based GroundLoot spawned by chopping/mining/fishing. Stores a full
// copy of the InventoryItem so arbitrary owned items (weapons, armor, tools)
// can be dropped and later picked back up with their original stats intact.
// Ordinary drops vanish DROPPED_ITEM_LIFETIME_MS after landing; Legendary
// drops never time out but are cleared when the game is saved on exit.
#define DROPPED_ITEM_LIFETIME_MS (5 * 60 * 1000)
typedef struct { fx x, y; InventoryItem item; int screen_id, active; DWORD dropped_at; int legendary; } DroppedInventoryItem;
extern char player_name[32];
extern RaceType selected_race;
// Looks picked on the start screen only: race sets the height.
#define CREATION_FIELDS 9
#define EYE_COLORS 5
#define HAIR_COLORS 6
extern int hero_sex, hero_beard, hero_eyes, hero_hair, hero_cloth, hero_trim;
#define CLOTH_COLORS 8
#define TRIM_COLORS 8
extern const char *cloth_names[], *trim_names[];
COLORREF HeroClothColor(COLORREF class_colour);
COLORREF HeroTrimColor(void); // CLOTH_UNKNOWN when no trim
int BarrelInfo(int i, fx *x, fx *y, int *intact);
enum { NPC_IDLE, NPC_SWEEP, NPC_FARM, NPC_WATER, NPC_NATURE, NPC_HAMMER, NPC_INSPECT, NPC_CHOP, NPC_MINE, NPC_BUILD };
int NpcActivity(int i);
void NpcResetRoutine(int i);
int NpcAtWork(int i);
void NoteBarrelBroken(fx x, fx y);
int IsBigTree(int tile_seed);
int IsWillowTree(int tile_seed);
void DrawBigCrown(HDC hdc, int sx, int sy, int tile_seed);
extern const char *sex_names[], *beard_names[], *eye_names[], *hair_names[];
void CycleCreationField(int field, int dir);
#define MENU_TAB_CARDS 4
#define MENU_TAB_QUESTS 3
extern int card_guide_unlocked;
extern int familiar_size, familiar_color;
int CardGuideUnlocked(void);
void CardInspectorMove(int d);
void DrawCardInspector(HDC hdc, int x, int y, int w, int h);
int MenuTabStep(int cur, int dir);
extern fx facing_x, facing_y;
void SetHeroFacing8(fx dx, fx dy);
void DrawSlash(HDC hdc, int sx, int sy);
int HeroBracing(void);
void AdvMapDot(HDC hdc, int town_key, int cx, int cy, int cs);
void AskForWork(int npc_type);
int AdvAskForWork(int npc_type);
int AdvOfferPending(void);
void OpenVillagerTalk(int i);
int VillagerOfferPending(void);
extern int villager_job_ask;
int HeroExhausted(void);
void DrawPanel(HDC hdc, int l, int t, int r, int b);
void MsgLogUpdate(void);
void DrawMsgLog(HDC hdc, int x, int y);
void DrawMsgHistory(HDC hdc, int x, int y, int w, int lines);
void DrawConvoBox(HDC hdc, int l, int t, int r, int b, const char *hint);
extern int werewolf_active;
extern int bounty_hunter_active, cave_room_claimed;
int IsOutlaw(void);
int OutlawGuardTalk(int npc_type);
void DrawBountyHunter(HDC hdc, int sx, int sy, int face);
void WriteLegacy(void);
void ApplyLegacy(void);
int CaveRoom(int cell);
int CaveRoomClaimed(int cell);
void ClaimCaveRoom(int cell);
fx AdvTownPriceMult(void);
int AdvTalk(int npc_type);
void AdvNote(char kind, int monster);
void AdvTick(void);
int AdvSave(FILE *f);
int AdvLoad(FILE *f);
void DrawQuestJournal(HDC hdc, int x, int y, int w, int h);
void DrawTrackedQuest(HDC hdc, int x, int y);
int AdvTrackedActive(void);
void AdvJournalInput(int up, int down, int left, int right, int track, int abandon);
// Clothes: "Head", "Cloak" and "Clothes" slots, wearable by every class.
const char *WornItem(const char *slot);
int IsClothingSlot(const char *slot);
COLORREF ClothingColor(const char *name);
#define CLOTH_UNKNOWN RGB(1, 2, 3)
// World memory per screen (worldstate.c).
#define MAX_SCREEN_EDITS 768
#define MAX_SCREEN_MEMORY 128
#define MAX_MELT_PATCHES 32
typedef struct { int32_t screen_id, minute; uint8_t x, y, tile, active; } ScreenEdit;
typedef struct { int32_t screen_id, left_minute, alive, active; } ScreenMemory;
typedef struct { int32_t screen_id, active; fx x, y, fill; } MeltPatch;
extern ScreenEdit screen_edits[MAX_SCREEN_EDITS];
extern ScreenMemory screen_memory[MAX_SCREEN_MEMORY];
extern MeltPatch melt_patches[MAX_MELT_PATCHES];
void RememberTileCleared(int x, int y, int tile);
void RememberLeavingScreen(int new_index);
void ApplyScreenMemory(int index);
int ScreenStillQuiet(void);
void TickMeltPatches(fx dt);
int GetMeltPatch(int i, fx *x, fx *y, fx *size);
// Walk-in homes and polygon shop rooms (afkview.c).
extern int inside_home;
int HomeInteract(void);
void LeaveHome(void);
int InteriorBlocks(fx x, fx y);
void DrawHomeInterior(HDC hdc);
void DrawShopRoom(HDC hdc, int stone, int shrine, int floor_y);
// The player's own house (home.c).
#define HOME_ROOFS 4
#define HOME_WALLS 3
#define HOME_FRONTS (HOME_ROOFS * HOME_WALLS)
#define FURNITURE_KINDS 6
extern int32_t player_home[8];
extern const char *furniture_names[FURNITURE_KINDS];
int PlayerHomeCentre(fx *x, fx *y);
COLORREF HomeRoofColor(int front);
COLORREF HomeWallColor(int front);
int HomeBuildInteract(void);
void UpdatePlayerHome(void);
int StoryNpcUrgent(int i);
int StoryNpc(int i);
int QuestUrgentFor(int i);
int PlaceFurniture(void);
#define DECOR_MAX 22 // home decorations use bits FURNITURE_KINDS.. of player_home[5]
int DecorCount(void);
const char *DecorName(int k);
int DecorLight(int k);
int HomeHasDecor(int k);
int AddRuntimeDecor(const char *name, int light, int comfort);
int HomeComfort(void);
int MerchSeasonLocked(const MerchantItem *o);
#define DECK_MAX 60
int InDeck(int id);
int DeckCount(void);
void GainCard(int id);
void FillEmptyDeck(void);
int MountainIsPeak(int cell);
int IsCliffTile(int c, int r);
int TryClimbCliff(void);
extern int swing_frame;
int TryGearSwing(void);
void UpdateGearSwing(void);
int GearSwingLift(void);
void GearSwingAnchor(fx *x, fx *y);
int ToolTire(fx cost);
// Build mode (build.c)
extern int build_mode;
void ToggleBuildMode(void);
int BuildModeInteract(void);
int BuildRepairPct(int x, int y, int kind);
void DrawBuildGhost(HDC hdc);
void DrawBuildBanner(HDC hdc);
int BuildSave(FILE *f);
int BuildLoad(FILE *f);
void BuildReset(void);
int QuickWheelOpen(void);
// Towns keep what they need for their own upkeep or next stage off the market.
int StoryTownShortOf(const char *item, const char *slot, char *why, size_t n);
int VillageShortOf(const char *item, char *why, size_t n);
int TownShortOf(const MerchantItem *o, char *why, size_t n);
COLORREF HeroEyeColor(void);
COLORREF HeroHairColor(void);
extern ClassType selected_class;
extern fx player_height_m;
extern const char* race_names[];
extern const char* class_names[];
extern InventoryItem player_inventory[MAX_INVENTORY_ITEMS];
extern int player_item_count;
extern int selected_inv_index;
extern InventoryItem pickaxe_item;
extern int player_level;
extern int player_xp;
extern int player_next_level_xp;
extern int is_poisoned;
extern char quest_log_text[128];
extern fx opt_xp_mult;
extern fx opt_loot_mult;
extern fx opt_day_night_speed;
extern uint8_t visited_biomes[META_GRID_SIZE][META_GRID_SIZE];
extern uint8_t map_poi[META_GRID_SIZE][META_GRID_SIZE];
extern fx player_x;
extern fx player_y;
extern FacingDirection player_facing;
extern WeaponType active_weapon;
extern int bow_equipped; // a Bow equipped as secondary weapon (RT / F fires it)
extern int is_running;
extern fx run_bob;
extern fx world_tick;
extern int world_frame;
extern int sword_swipe_frame;
extern uint8_t VISUAL_MAP[MAP_SIZE][MAP_SIZE];
extern ArrowProjectile player_arrow;
extern fx bow_charge_time;
extern int is_charging_bow;
extern DWORD bow_charge_started_at;
extern ArrowProjectile player_spell;
extern ArrowProjectile thrown_spear;
extern InventoryItem thrown_spear_item;
extern int y_button_was_down;
extern int y_key_was_down;
extern DWORD y_ability_cooldown_until;
extern int ability_visual_frame;
extern DWORD monster_pursuit_suppressed_until;
extern int is_sneaking;
extern ButterflyParticle butterflies[MAX_BUTTERFLIES];
extern DebrisParticle twigs[DEBRIS_MAX];
extern BloodParticle blood_mist[MAX_BLOOD_MIST];
extern uint32_t hit_splash_color; // tint for the next hit's splash (class abilities); 0 = plain blood
extern CampfireEntity campfires[MAX_CAMPFIRES];
extern CritterEntity critters[MAX_CRITTERS];
extern GroundLoot ground_loot[MAX_GROUND_LOOT];
extern DroppedInventoryItem dropped_items[MAX_DROPPED_ITEMS];
extern NPCEntity village_npcs[MAX_NPCS];
extern int village_npc_count;
extern ZombieEntity summoned_zombie;
extern int next_summon_type;
extern AppleTreeState apple_tree_states[MAX_APPLE_TREES];
extern int vendor_menu_open;
extern int fishing_active, fishing_power;
extern int bedroll_screen_id;
extern fx bedroll_x, bedroll_y;
extern int night_bonus_active;
extern int wind_dir;
extern int sleep_fade_frame;
extern int jailed_tonight;
#define GUIDE_FLASH_MS 2000
extern DWORD guide_flash_until;
extern int enemy_direction;
extern fx weather_next_change;
extern int is_menu_open;
extern int current_menu_tab;
extern int world_map_zoom; // 1 = whole world; 2/4/8 = closer view around the hero
extern int selected_creation_field;
extern int creation_name_letter_cursor;
extern int gold_count, silver_count;
extern fx player_stamina;
extern fx max_stamina;
extern fx player_mp, max_player_mp;
#define CLASS_ABILITY_MP_COST (FxI(20) - FxI(stat_spent[5])) // each INT point spent saves 1 MP
#define STAT_COUNT 7            // STR DEX STA MAG LCK INT CHR (Hero tab order)
#define STAT_CAP 10             // one jewel row
#define STAT_POINTS_PER_LEVEL 1
extern int stat_points, stat_spent[STAT_COUNT], stat_cursor, stat_assign_mode;
int *StatByIndex(int i);
void SpendStatPoint(void);
int ShopPrice(int base);
int PricedInSilver(const char *name, const char *slot); // food and seeds cost silver, the rest gold
int PurseSilver(void);         // whole purse counted in silver
int PaySilver(int s);          // 0 if you can't afford it
void EarnSilver(int s);
void PriceText(char *buf, int n, int silver);
// 6-byte karma block: soul alignment, a life mark per boss type slain,
// miasma (dark magic used), town heat (crimes) and grapevine (fame).
#pragma pack(push, 1)
typedef struct { int8_t soul; uint16_t life_marks; uint8_t miasma, town_heat, grapevine; } KarmaState;
#pragma pack(pop)
extern KarmaState karma;
void KarmaAdjust(int soul, int miasma, int heat, int grapevine);
// Card collection: two 21-byte bitmasks (168 bits) for 166 cards. Card ids
// below MONSTER_TYPE_COUNT are monster cards, linked to the bestiary.
#define CARD_COUNT 640 // room for the Starter Set, Angels & Goetia and the nine mythology sets
#define CARD_POOL card_pool_size // cards in released sets plus any NewCard lines from the Update folder
extern int card_pool_size;
#define CARD_BYTES 80
#define CARD_BYTES_V1 21 // older saves stored only the first 168 card bits here
#define CARD_DROP_PERMILLE 15
void InitCardSets(void);
const char *CardSetName(int s);
#define MONSTER_TYPE_COUNT 9
typedef struct { uint8_t monster, card_id; uint16_t kills; } MonsterCardLink;
extern uint8_t card_collection_bits[CARD_BYTES], deck_of_cards_bits[CARD_BYTES];
extern MonsterCardLink monster_card_links[MONSTER_TYPE_COUNT];
int HasCard(int id);
int CardCount(void);
void TryCardDrop(int monster); // monster < 0 for chests and fishing
// Upper-left HUD: date/season/region lines start here; the action and
// NPC dialogue log sits below them at HUD_LOG_Y.
#define HUD_DATE_Y 16
#define HUD_LOG_Y 100
extern int stamina_rest_timer;
#define STAMINA_REST_FRAMES_REQUIRED 30
extern fx player_hp, max_player_hp;
extern DWORD hero_held_until;
extern int hero_hop_frame;
extern int hero_hop_len, hero_hop_double, melee_combo_step;
fx HeroHopHeight(void);
void StartHeroHop(int second);
int HeroAfloat(void);
// Felling a tree: three axe strikes while standing still; stepping away stops it.
#define CHOP_SWING 12
extern int chop_frame, mine_frame;
#define MINE_SWING 10
void UpdateTreeChop(void);
void HurtHero(fx dmg);
void EnemyAttackHero(int e);
void SpawnTutorFoes(int spawn, int convert, MonsterType a, MonsterType b, int angry, fx hearts);
#define ENEMY_WINDUP_MS 400
extern DWORD enemy_next_hit[], enemy_hit_at[], hero_ill_until;
extern int enemy_combo[];
void UpdateHeroIllness(void);
fx RaceVisionTiles(void);
void DrawNightDarkness(HDC hdc);
void DrawBlessingFx(HDC hdc);
extern fx current_payload_weight;
extern fx day_night_cycle_accumulator;
extern WeatherType current_weather;
extern int screens_until_town;
extern int current_screen_index;
extern int screen_grid_x, screen_grid_y;
extern int meta_grid_x, meta_grid_y;
extern BiomeType current_biome;
extern int screen_wasteland; // this screen is a small wasteland of dead trees
int LooseRockAt(int c, int r);
extern int current_settlement_type;
extern int pending_forced_biome;

// Cave System: entering a Mountain crevice enters a cave interior keyed to
// the overworld cell it was entered from. Each cave instance remembers
// whether its treasure has already been claimed so re-entering an explored
// cave never respawns it, and the hero can only leave once the treasure in
// a fresh cave has been found.
#define MAX_CAVE_RECORDS 32
typedef struct { int origin_cell; int valid; int treasure_claimed; } CaveRecord;
extern CaveRecord cave_records[MAX_CAVE_RECORDS];
extern int in_cave;
extern int cave_return_grid_x, cave_return_grid_y;
extern fx cave_return_player_x, cave_return_player_y;
extern int current_cave_origin_cell;
extern fx cave_treasure_x, cave_treasure_y;
extern int cave_treasure_hunts_found;
extern int saturn_save_screen_index;
extern int saturn_save_steps_remaining;
extern int saturn_save_lumber;
extern int saturn_save_gold;
extern int saturn_save_stone;
extern int torch_gate_x;
extern int torch_gate_y;
extern fx enemy_x;
extern fx enemy_y;
extern fx enemy_hearts;
extern MonsterType active_monster;
#define MAX_ENEMIES 6           // night cap
#define MAX_ENEMIES_DAY 4
#define ENEMY_SPAWN_INTERVAL_MS 20000
// slow / charm: frames left of a witch's hex or an enchanter's charm; ally: the charmed foe fights its kin.
typedef struct { fx x, y, hearts; MonsterType type; int direction; int angry; int poison; int16_t slow, charm; uint8_t ally; } EnemySlot;
extern EnemySlot enemies[MAX_ENEMIES];
extern int current_enemy;
void SelectEnemy(int i);
void StoreEnemy(void);
int EnemyAtPoint(fx x, fx y, fx radius);
int SelectNearestEnemyTo(fx x, fx y);
int SelectTargetEnemy(void);
void SpawnScreenEnemies(void);
void UpdateEnemySpawns(void);
extern fx gator_x;
extern fx gator_y;
extern int gator_active;
extern fx gator_swim_timer;
extern fx merchant_x;
extern fx merchant_y;
extern int merchant_selection;
extern int vendor_tab;

// LOOT_* ids map 1:1 onto weapon_catalog[id - 1] for every entry up through
// LOOT_SPEAR (kept contiguous on purpose - see LootWeight/AddLootToInventory).
enum { LOOT_SHORT_SWORD = 1, LOOT_LONG_SWORD, LOOT_AXE, LOOT_SHORT_BOW, LOOT_RUSTY_SWORD, LOOT_MUSASHI_BLADE, LOOT_SPEAR, LOOT_LONG_BOW, LOOT_MACE, LOOT_DAGGER, LOOT_KATANA, LOOT_WAR_HAMMER, LOOT_GREAT_AXE, LOOT_FISH, LOOT_APPLE, LOOT_GOLD };
#define LOOT_LAST_WEAPON LOOT_GREAT_AXE
extern WeaponStats weapon_catalog[13];
#define WEAPON_CATALOG_COUNT ((int)(sizeof(weapon_catalog) / sizeof(weapon_catalog[0])))
extern MerchantItem merchant_catalog[MERCH_CAPACITY];
extern const char *villager_greetings[];
extern const char *villager_questions[];
extern const char *traveler_barks[];
extern const char *rumor_mill[];
extern const char *fort_barks[];
#define WORLD_HINT_COUNT 10
extern const char *world_hints[WORLD_HINT_COUNT];
extern int is_character_creation;
extern int stat_strength, stat_dexterity, stat_stamina;
extern int stat_magick, stat_luck, stat_intelligence, stat_charisma;
extern char creation_error_msg[64];
extern char arpg_action_log[256];
extern int cam_x;
extern int cam_y;

// ---- Module APIs ----
#define GAME_VERSION "1.0"
#include "main.h"
#include "character.h"
#include "campfire.h"
#include "inventory.h"
#include "vendor.h"
#include "interact.h"
#include "world.h"
#include "combat.h"
#include "render_world.h"
#include "render_entities.h"
#include "ui.h"
#include "physics.h"
#include "input.h"
#include "worldmap.h"
#include "weather.h"
#include "town.h"
#include "fishing.h"
#include "mouse.h"
#include "farming.h"
#include "barrels.h"
#include "peyote.h"
#include "afkview.h"
#include "quests.h"
#include "update.h"
#include "sound.h"
#include "palette.h"
#include "devhud.h"
#include "worldgen.h"
#include "story.h"
#include "townsfolk.h"

extern char town_banner[48];
extern DWORD town_banner_until;
void DrawTownBanner(HDC hdc);
void RecordHallEntry(const char *cause, int retired);
void DrawHallOfRecords(HDC hdc, int x, int y);
extern int lock_on_enemy, cave_is_hold;
void ToggleLockOn(void);
void LockOnUpdate(void);
void DrawLockOnMarker(HDC hdc);
void AddLegend(const char *fmt, ...);
void DrawLegends(HDC hdc, int x, int y, int rows);
extern char town_banner_sub[64];
extern int isle_treasure_bits;
int AtSea(void);
int ShapeSeaTile(int r, int c, int noise);
int SeaSideDistance(int r, int c, int d);
void DrawHeroBoat(HDC hdc, int sx, int sy);
int HeroMounted(void);
int TreasureIsleHere(void);
void DrawIsleTreasure(HDC hdc, int c, int r, int sx, int sy);
int TryIsleTreasure(void);
void OceanOnEnter(void);
void TownGrowthInit(void);
int TownGrowthSave(FILE *f);
int TownGrowthLoad(FILE *f);
void UpdateTownGrowth(void);
void TownGrowthOnEnter(void);
int VillageStageHere(void);
int VillageBuildSite(fx *x, fx *y, int *pct);
#define TUTOR_NPC 10 // a master or village elder: Seek wisdom and trials
int TutorKindHere(void);
int TutorSummonKnown(int type);
int TutorStatBonus(int i);
int TutorBlocksAt(int x, int y);
const char *TutorWisdom(void);
const char *TutorTrialRow(void);
const char *TutorTrial(void);
const char *TutorTitle(void);
int TutorInteract(void);
void TutorNoteKill(int monster);
void TutorUpdate(void);
void TutorOnEnter(void);
int TutorSave(FILE *f);
int TutorLoad(FILE *f);
void TutorReset(void);
void DrawTutorSiteAt(HDC hdc, int c, int r);
int VillageBlocksAt(int x, int y);
void DrawVillageGrowth(HDC hdc);
void SpawnRaidBandits(int n);
void VillageNameAt(int gx, int gy, char *out, size_t n);
int WellSpot(int *tx, int *ty);
void DrawWishingWell(HDC hdc);
int TryWishingWell(void);
enum { HOLIDAY_NONE, HOLIDAY_HALLOWEEN, HOLIDAY_WINTER_FEAST, HOLIDAY_NEW_YEAR };
int HolidayToday(void);
void SunShadowOffset(fx *ox, fx *oy);
void DrawSoftShadow(HDC hdc, int cx, int cy, int rx, int ry, int alpha);
void DrawCanopyShadows(HDC hdc);
int QuickWheelUpdate(WORD buttons);
void DrawQuickWheel(HDC hdc);
fx DoorwayCamera(void);
void DrawIronSword(HDC hdc, int x0, int y0, int x1, int y1);

#endif // GAME_H
