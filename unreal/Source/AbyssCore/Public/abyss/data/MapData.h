// Zones (authored map anchors + generator inputs), map-generation themes, world constants, random events, zone moods.
// Sources: maps.json, map_gen.json, world_constants.json, random_events.json, zone_moods.json.
// Spec: world-map-nav.md 2-4, 9-14, 19. The generated tile grids are produced at runtime by world/MapGen (W10);
// only the hand-built ember_tower and the hand-authored sub-dungeons (dark remake K7: SubDungeonDef::map) ship their
// tiles/collisions/decorations in the data.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Platform.h"
#include "abyss/base/Types.h"
#include "abyss/data/WorldStateData.h"

namespace abyss {

// Largest zone / sub-dungeon side accepted by DataStore::Finalize (the web's maps are <= 120; ZoneGrid, the exploration
// grid and the minimap texture are allocated from cols x rows).
inline constexpr int32_t kMaxMapDim = 512;

// Dark remake K5 (remake schema map.spawnMix; implementation-plan.md 3 K5): a spawn entry is a pack (monsters-ai.md 6.1).
// `mix` replaces the entry's one monsterId with these, in list order (their counts sum to the entry's `count`;
// DataStore checks); `leader` names the member that leads the pack (the first of its id in mix order) and may make it
// elite (it rolls the zone's affixes like an elite definition). Not generator inputs: the golden maps stay.
struct MapSpawnMixDef {
  std::string monsterId;
  int32_t count = 1;
};
struct MapSpawnLeaderDef {
  bool present = false;
  std::string monsterId;
  bool elite = false;
};

// Dark remake K6 (remake schema map.spawnVariants; chapter1.md 8 `rf_chapter_dawn`): once the world flag `whenFlag` is set,
// the entry spawns `count` x monsterId instead of its mix / monsterId (still one pack, no leader). The first variant (list
// order) whose flag is set wins; MonsterSystem reads it at the zone's spawn and at each respawn (MonsterSystem.h "K6").
// count 0..kSpawnVariantMaxCount (0 = the entry spawns nothing once the flag is set); one variant per flag. Map spawns
// and the spawns of a hand-authored sub-dungeon (K7); a generated sub-dungeon's spawns refuse it (nothing enters one).
// Not generator inputs (DECISIONS DR4: Wave 2 is golden-neutral).
inline constexpr int32_t kSpawnVariantMaxCount = 100;
struct MapSpawnVariantDef {
  std::string whenFlag;
  std::string monsterId;
  int32_t count = 1;
};

// Dark remake K7 (remake schema map.spawnDormant; chapter1.md 9.2 the Helm Wall, monsters.md 2.2 "dormant, aggro 3"):
// the entry's members spawn dormant. A dormant monster stands where it spawned: it does not patrol (no draw on the Ai
// stream) and notices the hero only within `wakeRange` tiles (in place of its aggroRange). It wakes for good the first
// time it leaves Idle (the hero inside wakeRange, a hit, its pack's alarm): with `rise` it then plays its Rise clip and
// is rooted while it plays (MonsterSystem::RiseMsFor), like a raised body. 0 < wakeRange <= kDormantWakeRangeMax.
// The entry wakes as one: the first member to wake alarms its pack (the entry), and that alarm provokes every member
// still dormant whatever its MonsterDef::packAggro and its distance (MonsterSystem::PackAlarm) - so the wall comes at
// the hero together, also when one of them is shot from outside every wake range.
// Standing at attention is a formation: with `line` {dCol, dRow} member k of the entry (mix order) stands on the anchor
// tile + k x the step (DormantLineTile), with no placement draw, else the members are placed like any spawn (M10
// jitter); `faceDeg` (tile-space degrees: 0 = +col, 90 = +row) is the heading they hold until they wake. Map spawns and
// the spawns of a hand-authored sub-dungeon. Not a generator input. Every line tile is one of the zone's anchors (a
// blocking decoration never stands on it: MapGen CollectAnchors). In a hand-authored grid every member's tile has to
// be walkable (DataStore::Finalize, the exporter); in a generated zone, whose grid the data does not know, a member
// whose tile turns out not walkable stands on the anchor instead.
inline constexpr double kDormantWakeRangeMax = 30;
inline constexpr int32_t kDormantLineStepMax = 8;
struct MapSpawnDormantDef {
  bool present = false;
  double wakeRange = 0;
  bool rise = true;
  bool hasLine = false;
  TilePos lineStep;  // {dCol, dRow}, each within +-kDormantLineStepMax
  bool hasFace = false;
  double faceDeg = 0;
};

struct MapSpawnDef {
  TilePos pos;
  std::string monsterId;
  int32_t count = 1;
  // K5 (default member initializers: aggregate initialisations that predate them stay complete).
  std::vector<MapSpawnMixDef> mix{};  // empty = `count` x monsterId
  MapSpawnLeaderDef leader{};
  std::vector<MapSpawnVariantDef> variants{};  // K6
  MapSpawnDormantDef dormant{};                // K7
  // K7 (3B review; remake schema subDungeon.spawnGuard): the entry is the guard of its sub-dungeon's guardian
  // (SubDungeonDef::miniBossId) - the guardian joins the entry's pack, so a member that is provoked alarms him when he
  // has a packAggro, and his alarm reaches the members that have one or still stand dormant (MonsterSystem::PackAlarm).
  // Only on a spawn of a hand-authored sub-dungeon, at most one entry (DataStore::Finalize).
  bool guard = false;
  // Dark remake (remake schema map.spawnAt; maps.json spawns[].at): the pack stands at `pos` while the map generator
  // keeps the entry's authored col / row (generatorAnchor) for its clearing, its path and its keep-clear circle, so
  // moving a pack does not move the generated map (DECISIONS DR4). Unset: the generator reads `pos` (every web entry).
  // Only on a spawn of a generated map (DataStore::Finalize).
  bool hasGeneratorAnchor = false;
  TilePos generatorAnchor{};
};

// The tile the map generator reads for the entry (MapGen: clearing, path, keep-clear, no tall props).
inline TilePos SpawnGeneratorAnchor(const MapSpawnDef& s) { return s.hasGeneratorAnchor ? s.generatorAnchor : s.pos; }

// The most members the entry ever spawns: its `count` (a mix sums to it) or the count of a K6 variant.
inline int32_t SpawnMaxMembers(const MapSpawnDef& s) {
  int32_t n = s.count;
  for (const MapSpawnVariantDef& v : s.variants) n = v.count > n ? v.count : n;
  return n;
}
// K7: the tile member k (0-based, mix order) of a dormant entry with a `line` stands on.
inline TilePos DormantLineTile(const MapSpawnDef& s, int32_t k) {
  return TilePos{s.pos.col + s.dormant.lineStep.col * k, s.pos.row + s.dormant.lineStep.row * k};
}

struct MapCampDef {
  TilePos pos;
  std::vector<std::string> npcs;  // slot order
};

struct MapExitDef {
  TilePos pos;
  std::string targetMap;
  TilePos target;
};

struct FieldNpcDef {
  TilePos pos;
  std::string npcId;
};

struct PetSpawnDef {
  TilePos pos;
  std::string petId;
  double chance = 0;
};

enum class HiddenRewardType : uint8_t { Chest, GoldPile, RareSpawn, Lore };
ABYSS_ENUM_STRINGS(HiddenRewardType, "chest", "gold_pile", "rare_spawn", "lore")

struct HiddenRewardDef {
  HiddenRewardType type = HiddenRewardType::Chest;
  std::string value;  // chest: quality ("rare"/"legendary"/else magic); gold_pile: amount text
  TilePos pos;
};

struct HiddenAreaDef {
  std::string id;
  std::string name;
  TilePos center;
  double radius = 0;
  bool hasBounds = false;  // explicit startCol/startRow/endCol/endRow
  TilePos boundsStart, boundsEnd;
  std::string discoveryText;  // zh-CN fallback (i18n data.hiddenArea.<id>.discovery)
  std::vector<HiddenRewardDef> rewards;
};

struct SubDungeonEntranceDef {
  std::string id;
  std::string name;
  TilePos pos;
  std::string targetSubDungeon;
  // K1 sealed entrance (remake schema map.sealedEntrances): inert until its sub-dungeon exists (the Pit before Wave 3).
  // The interact action / a press on it logs sealedTextKey as a toast and does nothing else (ZoneRuntime); its
  // targetSubDungeon may name a sub-dungeon that is not in the data yet. A sealed entrance needs a sealedTextKey.
  // K7: an unsealed entrance whose sub-dungeon is hand-authored (SubDungeonDef::hasMap) is the way in (ZoneRuntime
  // "sub-dungeon travel"); one whose sub-dungeon is generated (the web's two) stays inert.
  bool sealed = false;
  std::string sealedTextKey;
};

struct StoryDecorationDef {
  std::string id;
  std::string name, description;
  TilePos pos;
  std::string spriteType;
};

struct DecorationDef {
  TilePos pos;
  std::string type;
};

// A mood region of a map (dark remake, remake schema map.regions; chapter1.md 9.1 / 15: the Breach Rim). Render-only:
// UE blends the region's mood in within `radius` tiles of `center`. Not a generator input.
struct MapRegionDef {
  std::string id;
  TilePos center;
  double radius = 0;
  MapTheme mood = MapTheme::Plains;  // a zone_moods.json mood theme
};

// A body lying on the map at zone entry (dark remake K3, remake schema map.corpseSeeds; the Sheepfold's six seated
// crusaders, chapter1.md 10): a corpse entry of `monsterId` (whose corpse.leaves gives its kind) at the tile, re-seeded
// on every zone entry; it never expires and does not count toward the per-zone cap (Corpses.h).
struct MapCorpseSeedDef {
  TilePos pos;
  std::string monsterId;
};

struct AvoidPointDef {
  TilePos pos;
  bool hasMargin = false;
  int32_t margin = 4;
};

// One zone's MapData (world 2.2) + exporter fields.
struct MapDef {
  std::string id;
  std::string name;  // zh-CN fallback (nameKey data.zone.<id>)
  std::string nameKey;
  int32_t cols = 0, rows = 0;
  bool hasTheme = false;
  MapTheme theme = MapTheme::Plains;
  int32_t seed = 42;
  std::string bgColor;
  std::vector<MapSpawnDef> spawns;
  std::vector<MapCampDef> camps;
  TilePos playerStart;
  std::vector<MapExitDef> exits;
  int32_t levelMin = 1, levelMax = 1;
  bool hasSafeZoneRadius = false;
  double safeZoneRadius = 9;
  double safeZoneRadiusEffective = 9;
  std::vector<PetSpawnDef> petSpawns;
  std::vector<FieldNpcDef> fieldNpcs;
  std::vector<HiddenAreaDef> hiddenAreas;
  std::vector<SubDungeonEntranceDef> subDungeonEntrances;
  std::vector<StoryDecorationDef> storyDecorations;
  // Dark remake presentation (remake schema map.presentationTheme / map.regions; render-only, not generator inputs):
  // the theme whose art (`<gameId>@<theme>` first), terrain style, camp kit and mood the zone shows, and its mood
  // regions. Absent = the generator theme's look (every web zone, ember_tower).
  bool hasPresentationTheme = false;
  MapTheme presentationTheme = MapTheme::Plains;
  std::vector<MapRegionDef> regions;
  // Dark remake K3 (remake schema map.corpseSeeds): bodies seeded into the zone's corpse registry at entry.
  std::vector<MapCorpseSeedDef> corpseSeeds;
  // generator input (W10); generated == true means tiles are produced by world/MapGen at load
  bool generated = false;
  MapTheme generatorTheme = MapTheme::Plains;
  int32_t generatorSeed = 42;
  std::vector<AvoidPointDef> generatorAvoid;
  int32_t avoidMarginDefault = 4;
  // hand-built maps only (ember_tower): rows of digit strings
  std::vector<std::string> tiles;
  std::vector<std::string> collisions;  // '1' = walkable
  std::vector<DecorationDef> decorations;
  int32_t orderIndex = -1;  // index in MapOrder (world map), -1 when not listed
};

// A sub-dungeon (world 16; maps.json subDungeons). The web's two are generated from theme + seed by a generator the
// core does not port: nothing enters them (their entrances stay inert). Dark remake K7 (implementation-plan.md 3 K7;
// remake schema subDungeon.map): a hand-authored one ships its tiles, so `map` is the zone ZoneRuntime enters -
//   * WorldTables::FindMap(id) finds it (zone entry, quest zones, the zone_entered trigger, set pieces);
//   * `map` = the sub-dungeon as a MapDef: id / name / size / theme / seed / level range / spawns (with K5 packs, K6
//     variants, K7 dormant), playerStart, one exit (exitPos -> parentZone at returnPos), no camps, not generated, its
//     tiles / collisions / decorations, and the optional presentation fields (presentationTheme, regions, corpseSeeds,
//     storyDecorations); nameKey = data.subDungeon.<id>.name;
//   * `cleansedFlag` (remake schema subDungeon.cleansedFlag; chapter1.md 8 `rf_pit_cleansed`): the world flag a
//     clear_area objective of this zone sets when it completes (QuestWorld, EvAreaCleansed). Once set, the zone spawns
//     nothing on entry (neither its spawns nor its boss): it stays cleansed. "" = it cannot be cleansed.
// Rules for every sub-dungeon zone (MonsterSystem / RandomEventSystem / CombatSystem): nothing respawns inside, no
// random event rolls, a death restarts the parent zone at its camps[0] and leaves no echo (combat 15), a save made
// inside is written at the parent's return tile (SimSave).
struct SubDungeonDef {
  std::string id;
  std::string name;
  std::string nameKey;  // data.subDungeon.<id>.name (derived)
  std::string parentZone;
  int32_t cols = 0, rows = 0;
  MapTheme theme = MapTheme::Plains;
  int32_t seed = 0;
  std::vector<MapSpawnDef> spawns;
  TilePos miniBossPos;
  std::string miniBossId;
  TilePos playerStart;
  TilePos exitPos;
  TilePos returnPos;
  int32_t levelMin = 1, levelMax = 1;
  std::string bgColor;
  // K7
  bool hasMap = false;
  MapDef map;
  std::string cleansedFlag;
};

struct EmberTowerPlotDef {
  std::string id;
  TilePos pos;
  TilePos npcPos;
};

struct EmberTowerLayoutDef {
  int32_t size = 48;
  TilePos center, portal, meadow;
  double meadowRadius = 0;
  std::vector<EmberTowerPlotDef> plots;
};

// map_gen.json (world 4.2).
struct WeightedDecor {
  std::string type;
  double weight = 0;
};

struct MapThemeDef {
  int32_t primaryTile = 0;
  int32_t secondaryTile = 1;
  double wallDensity = 0;
  int32_t lakeCountMin = 0, lakeCountMax = 0;
  int32_t lakeSizeMin = 0, lakeSizeMax = 0;
  std::vector<std::string> decorTypes;
  double decorDensity = 0;
  std::vector<WeightedDecor> grove;
  std::vector<WeightedDecor> open;
  std::vector<std::string> tall;
};

struct MapGenDef {
  // tile ids: grass 0, dirt 1, stone 2, water 3, wall 4, camp 5, campWall 6
  std::vector<int32_t> blockingTiles;
  std::array<MapThemeDef, EnumCount<MapTheme>()> themes{};
  MapTheme defaultTheme = MapTheme::Plains;
  int32_t defaultSeed = 42;
  int32_t defaultAvoidMargin = 4;
  int32_t landmarkLoreMargin = 2;
  int32_t landmarkMiniBossMargin = 5;
  int32_t landmarkQuestObjectiveLocation = 3, landmarkQuestGatherArea = 3, landmarkQuestArea = 4,
          landmarkQuestDefendTarget = 6, landmarkQuestEscortStart = 3, landmarkQuestEscortDest = 3,
          landmarkQuestClue = 2;
  int64_t rngModulus = 2147483647;
  int64_t rngMultiplier = 16807;

  const MapThemeDef& Theme(MapTheme t) const { return themes[static_cast<size_t>(t)]; }
};

// DECISIONS W7 / DR18 [R1]: one sealed gate (world_constants.json sealedGates[]): the exits to `exitTo` stay sealed until
// `openWhen` holds (a K6 condition on the world flags and quest states; none = sealed for good) and show `messageKey`
// (i18n, checked by Finalize) when the hero walks onto them.
struct SealedGateDef {
  std::string exitTo;
  std::string messageKey;
  bool hasOpenWhen = false;
  WorldCondition openWhen;
};

// world_constants.json (world 19 + decisions S4/S5/W1/W3/W5/W7/W8).
struct WorldConstants {
  double tileWidthPx = 64, tileHeightPx = 32, portUnitsPerTile = 100;
  double cameraYawDeg = 45, cameraPitchDeg = -50, cameraFovDeg = 35;
  double cameraFramingTilesW = 16, cameraFramingTilesH = 12;
  double cameraZoomMin = 0.75, cameraZoomMax = 1.25;
  double cameraFollowLagSec = 0.12;
  double heroMoveSpeed = 120, heroPxPerTile = 36, heroRampMs = 90, heroStopMs = 60;
  bool heroClickStartsInstantly = true;
  double holdMoveRepathMs = 120;
  double exitRadiusSq = 2.25;
  double exitArmDistance = 2.449489742783178;  // sqrt(6) (W8)
  double exitArmDistanceSq = 6;                // W8 / W7: armed once distSq > 6 (strict)
  double campfireRadiusTiles = 5, campfireHpMul = 50, campfireMpMul = 50;
  double safeZoneRadiusDefault = 9;
  double hiddenAreaExploreRadius = 10;
  double escortCatchUpTiles = 14;
  double townPortalChannelMs = 1500;
  bool townPortalCancelOnMove = true;
  double townPortalCancelOnDamageFraction = 0.1;
  double deathRespawnMs = 1100;
  double zoneFadeInMs = 400;
  double lootRadiusSq = 4, hiddenChestRadiusSq = 4, puzzleRadiusSq = 4;
  double npcRange = 3, npcPickRadiusSq = 3.24, entranceRadiusSq = 9, touchTalkRange = 2.5;
  bool walkThenAct = true;
  // W7 as amended by DECISIONS DR18 [R1]: the sealed gates (world_constants.json sealedGates, GameData/config.ts). An exit
  // whose targetMap is a gate's exitTo is sealed while the gate's openWhen does not hold (no openWhen: always); walking
  // onto it shows messageKey. The gates no longer read SimConfig::milestone1 (which only hides the Ember Tower).
  std::vector<SealedGateDef> sealedGates;
  const SealedGateDef* SealedGateTo(std::string_view exitTo) const {
    for (const SealedGateDef& g : sealedGates) {
      if (g.exitTo == exitTo) return &g;
    }
    return nullptr;
  }
};

// random_events.json (world 13).
enum class RandomEventType : uint8_t { Ambush, TreasureCache, WanderingMerchant, Rescue, EnvironmentalPuzzle };
ABYSS_ENUM_STRINGS(RandomEventType, "ambush", "treasure_cache", "wandering_merchant", "rescue",
                   "environmental_puzzle")

struct RandomEventTypeDef {
  RandomEventType type = RandomEventType::Ambush;
  double weight = 0;
  std::string name, message;  // zh-CN fallbacks (i18n sys.event.msg.<type>)
};

struct PuzzleDef {
  std::string prompt, solution, reward;  // zh-CN fallbacks (i18n sys.event.puzzle.<zone>.*)
  int64_t rewardGold = 0;
  int64_t rewardExp = 0;
};

struct ZoneEventDataDef {
  std::string zoneId;
  std::vector<std::string> ambushMonsters;
  int32_t ambushCountMin = 0, ambushCountMax = 0;
  std::vector<std::string> merchantItems;
  std::vector<PuzzleDef> puzzles;
  std::string puzzleSpriteKey;
  std::string rescueNpcName;
  std::string rescueNpcSpriteKey;
  // Dark remake (random_events.json zones.<zone>.rescueMonsters, optional): the rescue's guards; empty = ambushMonsters.
  std::vector<std::string> rescueMonsters;
  int64_t rescueRewardGold = 0;
  int64_t rescueRewardExp = 0;
  // Dark remake K6 (random_events.json zones.<zone>.ambushChampion, remake schema events.ambushChampion; the 2D review's
  // event champion packs, chapter1.md 13 Muster): only when present, an ambush draws once more on the Events stream
  // (right after its count) and, when that draw is below `chance` (0 < chance <= 1), spawns this pack in place of the
  // ambush (MonsterSystem::SpawnChampionPack): `mix` in list order (counts >= 1, kChampionMaxMembers in all) as one K5
  // pack, `leader` (a member's id; the first member of that id leads it), and with `sharedAffix` the zone's affixes
  // rolled once (the Ai stream, as every affix roll; the pool of the leader's family, else the first member's) and given
  // to every member, each keeping the ones its family may roll (a member that keeps one is elite). `leaderLoot`
  // (monsters.md 2.8 "a champion Muster drops one guaranteed magic item"; needs `leader`): the leader's kill drops one
  // more equipment item of exactly that quality (magic or rare) at its level, after its regular loot
  // (GroundLootSystem::OnMonsterKilled, the Loot stream; MonsterInstance::guaranteedLoot).
  static constexpr int32_t kChampionMaxMembers = 20;
  struct AmbushChampionDef {
    bool present = false;
    double chance = 0;
    std::vector<MapSpawnMixDef> mix;
    std::string leader;  // a member's monster id ("" = no leader)
    bool sharedAffix = false;
    ItemQuality leaderLoot = ItemQuality::Normal;  // Normal = none
    // 2F review (remake schema events.ambushVariants; chapter1.md 8 "the dead who still stood lie down"): once this world
    // flag is set the champion block is off (no extra draw). "" = always on.
    std::string notFlag;
  } ambushChampion;
  // 2F review (random_events.json zones.<zone>.ambushVariants, remake schema events.ambushVariants): the first variant
  // whose world flag is set replaces `ambushMonsters` for the zone's ambushes (and the rescue guards that fall back to
  // them); none set = ambushMonsters. The draws are the same (one pick per ambusher from the list in use).
  struct AmbushVariantDef {
    std::string whenFlag;
    std::vector<std::string> monsters;
  };
  std::vector<AmbushVariantDef> ambushVariants;
};

struct ABYSS_API RandomEventsDef {
  double cooldownMs = 30000;
  double safeZoneRadius = 9;
  int32_t minEventsPerWindow = 3, maxEventsPerWindow = 8;
  double frequencyWindowMs = 300000;
  double triggerMoveThresholdTiles = 3;
  std::vector<RandomEventTypeDef> types;  // weighted pick order
  std::vector<ZoneEventDataDef> zones;
  bool resetMoveCounterAfterEveryRoll = true;  // W6

  const ZoneEventDataDef* ForZone(std::string_view zoneId) const;
};

struct ZoneWeatherDef {
  std::string zoneId;
  std::string type;      // none | snow | sand | ember_storm
  std::string ambience;  // pollen | wisps | dust_motes | sparks | ashfall (dark remake) | ""
  bool hasTint = false;
  uint32_t tint = 0;
};

// zone_moods.json (render-only atmosphere; the core passes the ids through to UE).
struct ZoneMoodDef {
  MapTheme theme = MapTheme::Plains;
  uint32_t ambient = 0;
  double ambientAlpha = 0;
  uint32_t vignette = 0;
  double vignetteAlpha = 0;
  uint32_t haze = 0;
  double hazeAlpha = 0;
  double saturation = 1, contrast = 1;
  std::array<double, 3> lift{}, gain{};
  // DECISIONS P14 (art pass): the UE height fog of the mood (zone_moods.json port.fog.<theme>). Render-only. Absent
  // fields: colour = the per-channel sRGB mix of haze and ambient (.5), max opacity .25, density .9.
  uint32_t fogColor = 0;        // 0xRRGGBB sRGB
  double fogMaxOpacity = 0.25;  // UE FogMaxOpacity
  double fogDensity = 0.9;      // look-dev extinction 2^(-d x m / 10); UE FogDensity = d / ln 2 (x abyss.FogScale)
  // True when zone_moods.json `moods` has this theme (a mood region or a presentation theme must name one).
  bool defined = false;
  // Dark remake (zone_moods.json port.lightScale.<theme>): the fake-light scale of the mood in place of DECISIONS R18's
  // max(0.12, ambientAlpha x (1 - luma(ambient)) x 1.4); 0 = use the formula. Render-only.
  double lightScale = 0;
  // Dark remake (zone_moods.json port.moodWeather.<theme>): the weather / ambience the mood brings where it blends in
  // over a zone (the dawn mood after the chapter, a mood region); zoneId stays empty. Render-only.
  bool hasMoodWeather = false;
  ZoneWeatherDef moodWeather;
};

struct ABYSS_API ZoneMoodTables {
  std::vector<std::pair<std::string, MapTheme>> themeByZone;
  std::array<ZoneMoodDef, EnumCount<MapTheme>()> moods{};
  std::vector<ZoneWeatherDef> weather;

  bool ThemeFor(std::string_view zoneId, MapTheme& out) const;
  const ZoneWeatherDef* WeatherFor(std::string_view zoneId) const;
};

struct ABYSS_API WorldTables {
  std::vector<std::string> mapOrder;  // world-map order (5 story zones)
  std::string defaultMap = "emerald_plains";
  std::vector<MapDef> maps;
  std::vector<SubDungeonDef> subDungeons;
  EmberTowerLayoutDef emberTower;
  MapGenDef mapGen;
  WorldConstants constants;
  RandomEventsDef randomEvents;
  ZoneMoodTables moods;

  // A zone by id: a map, else (K7) the map of a hand-authored sub-dungeon. `maps` itself stays the list of the zones
  // proper (the five story zones and the tower).
  const MapDef* FindMap(std::string_view id) const;
  // A zone proper: an entry of `maps` only (a quest's zone, a sub-dungeon's parent).
  const MapDef* FindMapProper(std::string_view id) const;
  const SubDungeonDef* FindSubDungeon(std::string_view id) const;
  // K7: the hand-authored sub-dungeon `id` (one ZoneRuntime can enter), else nullptr.
  const SubDungeonDef* FindEnterableSubDungeon(std::string_view id) const;
};

}  // namespace abyss
