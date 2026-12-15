// Quests, quest tuning constants, achievements.
// Sources: quests.json (all chapters, array order), quest_tuning.json, achievements.json.
// Spec: quests-story-ch1.md 1.1-1.5, 1.10, 2-4, 9, 14.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Platform.h"
#include "abyss/base/Stats.h"
#include "abyss/base/Types.h"

namespace abyss {

enum class QuestType : uint8_t { Kill, Collect, Explore, Talk, Escort, Defend, Investigate, Craft };
ABYSS_ENUM_STRINGS(QuestType, "kill", "collect", "explore", "talk", "escort", "defend", "investigate", "craft")

enum class QuestCategory : uint8_t { Main, Side };
ABYSS_ENUM_STRINGS(QuestCategory, "main", "side")

enum class ObjectiveType : uint8_t {
  Kill,
  Collect,
  Explore,
  Talk,
  Escort,
  DefendWave,
  InvestigateClue,
  CraftCollect,
  CraftCraft,
  CraftDeliver,
  // Dark remake K7 (remake schema quest.clearArea; implementation-plan.md 3 K7, chapter1.md 9.2 "Cleanse"): cleanse the
  // sub-dungeon `zone`. Appended: the web's ten keep their values.
  ClearArea,
};
ABYSS_ENUM_STRINGS(ObjectiveType, "kill", "collect", "explore", "talk", "escort", "defend_wave", "investigate_clue",
                   "craft_collect", "craft_craft", "craft_deliver", "clear_area")

enum class ItemSourceKind : uint8_t { None, Drop, Gather };

// Reward choice slots (quests 1.4).
enum class RewardSlot : uint8_t { Weapon, Armor, Helmet, Gloves, Boots, Belt, Jewelry, Offhand };
ABYSS_ENUM_STRINGS(RewardSlot, "weapon", "armor", "helmet", "gloves", "boots", "belt", "jewelry", "offhand")

struct QuestObjectiveDef {
  ObjectiveType type = ObjectiveType::Kill;
  std::string targetId;
  std::string targetName;  // zh-CN fallback (i18n data.questTarget.<targetId>)
  int32_t required = 1;
  bool hasLocation = false;
  TileCircle location;
  ItemSourceKind sourceKind = ItemSourceKind::None;
  std::vector<std::string> dropMonsters;  // drop source
  double dropChance = 0;                  // drop source
  TileCircle gatherArea;                  // gather source
  int32_t gatherCount = 0;                // gather source
  std::string itemKind;                   // icon / node look (derived default by target, else "relic")
  std::string labelKey;                   // overrides the label when set
  // Dark remake K7 (remake schema quest.objectiveZone): the zone the objective is done in when it is not the quest's
  // own: a sub-dungeon of the quest's zone (DataStore::Finalize). "" = the quest's zone. The guide points at the way
  // there (the entrance from the parent, the exit from inside: QuestGuide.h); gather nodes, clue marks and explore
  // spots of such an objective live in that zone.
  std::string zone;
  // K7 clear_area (type ClearArea; remake schema quest.clearArea): cleanse the sub-dungeon `targetId` (a hand-authored
  // one with a cleansedFlag; the loader makes it the objective's `zone`). Done when the hero stands in it, objective
  // `after` of the same quest is complete (an earlier index; -1 = none: the guardian's kill objective), the zone's
  // guardian (its sub-dungeon mini-boss) is not alive and at most `maxRemaining` monsters are
  // (0..kClearAreaMaxRemaining). QuestWorld checks it every step and on completion sets the zone's cleansedFlag
  // (EvWorldFlag) and emits EvAreaCleansed. `required` is 1.
  int32_t maxRemaining = 0;
  int32_t after = -1;
  // derived (DataStore::Finalize): the cleansedFlag of a clear_area objective's zone ("" otherwise); the K6 validator
  // and its flag checks read it from the quest tables alone.
  std::string cleansedFlag;
};

inline constexpr int32_t kClearAreaMaxRemaining = 1000;

// Dark remake K6 (remake schema quest.permanentRewards; chapter1.md S1 / S6 / S7): granted once per (quest, difficulty)
// at the turn-in (SessionState::permanentRewards, saved as `permanentRewards`). maxLife joins the merged equip stats as
// a flat MaxHp; the points go to the hero's free points; respec tokens wait for the respec UI. Each 0..its bound (the
// loader's kPermanent*Max), at least one > 0 when present.
inline constexpr int32_t kPermanentMaxLifeMax = 1000;
inline constexpr int32_t kPermanentPointsMax = 100;
struct QuestPermanentRewardDef {
  bool present = false;
  int32_t maxLife = 0;
  int32_t statPoints = 0;
  int32_t skillPoints = 0;
  int32_t respecTokens = 0;
};

struct QuestRewardDef {
  int64_t exp = 0;
  int64_t gold = 0;
  std::vector<std::string> items;  // item base ids (duplicates = 2 items)
  std::string petReward;           // pet id or empty
  bool hasEmbers = false;
  int32_t embers = 0;
  std::vector<RewardSlot> choices;
  // K1 labelled reward choices (remake schema quest.choiceLabels): one i18n key per `choices` slot, same length (the
  // loader rejects any other length; Finalize requires zh-CN + en). Empty = unlabelled (the slot names).
  std::vector<std::string> choiceLabels;
  // M4 moral choice world flags (remake schema quest.choiceFlags): optional flag id set per `choices` slot on turn-in.
  std::vector<std::string> choiceFlags;
  bool hasChoiceQuality = false;
  ItemQuality choiceQuality = ItemQuality::Rare;
  QuestPermanentRewardDef permanent;  // K6
};

struct EscortNpcDef {
  std::string name;  // zh-CN fallback (i18n data.escortNpc.<questId>)
  std::string spriteKey;
  TilePos start;
  TilePos dest;
};

// One entry of a defend wave's composition (K1): exactly `count` monsters of `monsterId`.
struct DefendWaveEntry {
  std::string monsterId;
  int32_t count = 0;
};

struct DefendTargetDef {
  std::string name;
  std::string spriteKey;
  TilePos pos;
  int32_t totalWaves = 0;
  // K1 defend wave composition (remake schema quest.defendWaves): per wave the exact list MonsterSystem::SpawnDefendWave
  // spawns, in list order (waves.size() == totalWaves, every count >= 1, checked by the loader; unknown monsters fail
  // Finalize). Empty = the web rule (defendWaveBaseCount + w random picks from the zone list).
  std::vector<std::vector<DefendWaveEntry>> waves;
  // K1 approach arc (remake schema quest.defendApproach): waves spawn on the 180 deg half of the ring centred on
  // approachDeg (degrees in tile space, the ring's own angle: 0 = +col, 90 = +row). Absent = the full ring.
  bool hasApproach = false;
  double approachDeg = 0;
};

struct QuestClueDef {
  std::string id;
  std::string name;
  TilePos pos;
};

struct CraftMaterialReq {
  std::string itemId;
  std::string name;
  int32_t required = 0;
};

struct CraftPhasesDef {
  bool present = false;
  std::vector<CraftMaterialReq> materials;  // unused at runtime
  std::string craftNpc;
  std::string deliverNpc;
};

struct QuestHuntRef {
  std::string huntId;  // full data in MonsterTables::hunts (quest_hunts.json)
};

struct QuestDef {
  std::string id;
  std::string name, description;  // zh-CN fallbacks
  std::string zone;
  QuestType type = QuestType::Kill;
  QuestCategory category = QuestCategory::Side;
  std::vector<QuestObjectiveDef> objectives;
  QuestRewardDef rewards;
  std::vector<std::string> prereqQuests;
  int32_t level = 1;
  bool hasQuestArea = false;
  TileCircle questArea;
  bool hasEscortNpc = false;
  EscortNpcDef escortNpc;
  bool hasDefendTarget = false;
  DefendTargetDef defendTarget;
  std::vector<QuestClueDef> clues;  // map-generation landmarks only
  CraftPhasesDef craftPhases;
  bool reacceptable = false;
  std::vector<QuestHuntRef> hunts;
  // K1 quest progress line (remake schema quest.progressKey): i18n key of the giver's line while the quest is active
  // (QuestCardState::progress); "" = none.
  std::string progressKey;
  // K6 world flags (remake schema quest.setsFlags): set on the turn-in, before the turn-in's listeners run (SimWiring);
  // data order, duplicates refused.
  std::vector<std::string> setsFlags;
  // derived
  std::string giverNpcId;
  int32_t embersOnTurnIn = 0;
  std::string nameKey, descKey, offerKey, completeKey;
  int32_t orderIndex = 0;  // AllQuests order
};

struct QuestTuningDef {
  int32_t levelGateAbove = 5;
  double gatherRange = 1.3;
  double clueRange = 2;
  double guideNear = 2.5;
  double fallbackCollectChance = 0.25;
  std::vector<std::pair<std::string, std::string>> itemKindByTarget;
  std::string defaultItemKind = "relic";
  // escort
  double escortHpBase = 100, escortHpPerLevel = 20, escortSpeedDivisor = 38, escortSpeedFactor = 0.9;
  double escortCatchUpTiles = 14, escortArriveEscortSq = 25, escortArriveHeroSq = 36, escortThreatRangeSq = 16;
  double escortHitIntervalMs = 2000, escortDmgMul = 0.3;
  // defend
  double defendHpBase = 200, defendHpPerLevel = 30, defendStartRangeSq = 225, defendWaveDelayMs = 5000;
  double defendHitRangeSq = 9, defendHitIntervalMs = 2000, defendDmgMul = 0.2;
  // embers
  int32_t embersQuestMain = 2, embersQuestSide = 1;
  // DECISIONS Q8 (quest_tuning.json port.escortLabelFix): the escort objective's label is the quest's own name (the
  // exported data.questTarget text claims the southern camp, which the destination is not); applied as labelKey.
  bool escortLabelFix = false;
};

enum class AchievementType : uint8_t { Kill, Collect, Explore, Level, Quest };
ABYSS_ENUM_STRINGS(AchievementType, "kill", "collect", "explore", "level", "quest")

struct AchievementDef {
  std::string id;
  std::string name, description, title;  // zh-CN fallbacks (i18n data.achievement.<id>.*)
  AchievementType type = AchievementType::Kill;
  std::string targetId;  // empty = any
  int32_t required = 1;
  bool hasReward = false;
  Stat rewardStat = Stat::Damage;
  double rewardValue = 0;
};

struct ABYSS_API QuestTables {
  std::vector<QuestDef> quests;  // AllQuests order
  QuestTuningDef tuning;
  std::vector<AchievementDef> achievements;
  bool achievementsCountKillOnce = true;    // Q2
  bool achievementsExploreDistinct = true;  // Q2
  IdIndex questIndex;

  const QuestDef* Find(std::string_view id) const;
  int32_t Index(std::string_view id) const { return questIndex.Find(id); }
  const AchievementDef* FindAchievement(std::string_view id) const;
  std::string_view ItemKindFor(std::string_view targetId) const;
};

}  // namespace abyss
