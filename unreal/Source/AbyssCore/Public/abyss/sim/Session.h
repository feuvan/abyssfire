// Session-level flow state that no single gameplay area owns (save-ui-input.md section 2 "port: move into the core
// session"), plus the difficulty-ladder helpers of save-ui-input.md 1.2 / combat-feel.md section 14.
//
// Owner area: world (flow). Everything area-specific lives in that area's system (inventory in InventorySystem, quest
// progress in QuestSystem, ...); this struct only holds the cross-cutting bits GameSim and several areas read.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Platform.h"
#include "abyss/base/Types.h"
#include "abyss/sim/SimTypes.h"

namespace abyss {

// GameSession.abyss (save-ui-input section 2; labyrinth is a later milestone, the record is saved now).
struct AbyssRecord {
  int32_t unlockedTier = 1;
  int32_t bestTier = 0;
  bool hasBestTime = false;
  double bestTimeMs = 0;
};

// Wave 2: Abyss Labyrinth 2.0 persistent meta-progression (Save v6).
struct LabyrinthMeta {
  int32_t deepestFloor = 0;
  int32_t totalRuns = 0;
  int32_t bestStreak = 0;
  bool unlocked = false;
  std::vector<std::string> bossesFirstKilled;  // sorted set of "<bossId>:<legendaryId>" keys
  bool operator==(const LabyrinthMeta& o) const = default;
};

// Dark remake K6 (implementation-plan.md 3 K6): the quests' permanent rewards granted so far (save `permanentRewards`,
// QuestDef rewards.permanent). One claim per (quest, difficulty), in grant order; the running totals: maxLife joins the
// merged equip stats (a flat MaxHp, SimImpl::RebuildEquipStats), the points went to the hero's free points when granted
// (kept here for a later respec), the respec tokens wait for the respec UI.
struct PermanentRewardClaim {
  std::string questId;
  Difficulty difficulty = Difficulty::Normal;
  bool operator==(const PermanentRewardClaim& o) const = default;
};
struct ABYSS_API PermanentRewardsState {
  std::vector<PermanentRewardClaim> claimed;
  int32_t maxLife = 0;
  int32_t statPoints = 0;
  int32_t skillPoints = 0;
  int32_t respecTokens = 0;
  bool Claimed(std::string_view questId, Difficulty d) const;
  // Drops the claims without a quest id or of an unknown difficulty and the repeated pairs (the first kept) and floors
  // the totals at 0 (ApplySave: a SaveData built in code is not normalised like a parsed one).
  void Normalize();
  bool Empty() const { return claimed.empty() && maxLife == 0 && statPoints == 0 && skillPoints == 0 && respecTokens == 0; }
  bool operator==(const PermanentRewardsState& o) const = default;
};

enum class DifficultyState : uint8_t { Completed, Available, Locked };
ABYSS_ENUM_STRINGS(DifficultyState, "completed", "available", "locked")

struct DifficultyStates {
  std::array<DifficultyState, EnumCount<Difficulty>()> states{};
  bool hasNextUnlocked = false;
  Difficulty nextUnlocked = Difficulty::Normal;
  DifficultyState Of(Difficulty d) const { return states[static_cast<size_t>(d)]; }
};

// getDifficultyStates (combat-feel 14): normal always available; completed list -> completed / available / locked.
ABYSS_API DifficultyStates GetDifficultyStates(std::span<const Difficulty> completed);
// Migration (14): empty completed list + saved nightmare -> [normal]; hell -> [normal, nightmare]; else unchanged.
ABYSS_API std::vector<Difficulty> DeriveCompletedDifficulties(Difficulty current, std::span<const Difficulty> completed);
// Selector shown if difficulty != normal or any completed.
ABYSS_API bool ShouldShowDifficultySelector(Difficulty current, std::span<const Difficulty> completed);

// Open UI panels as reported by UE through OpenPanel/ClosePanel commands (U7 / S2 freeze rules).
struct ABYSS_API PanelState {
  std::vector<PanelId> open;  // open order (top = back)
  bool IsOpen(PanelId p) const;
  bool AnyModalOpen() const;
  bool AnyHudPanelOpen() const;  // non-modal (pause on touch, U7)
};

// Dark remake K7 (implementation-plan.md 3 K7): the sub-dungeon visit under way. Set when the hero goes in through an
// entrance (ZoneRuntime, before the zone change) and completed by the zone entry (SimZone); cleared by the entry of
// any zone that is not a sub-dungeon. Not saved: a save made inside is written at the parent's return tile (SimSave),
// so a load never lands inside.
struct SubDungeonVisit {
  bool active = false;          // the live zone is this sub-dungeon
  std::string subDungeonId;
  std::string parentZone;       // SubDungeonDef::parentZone
  std::string entranceId;       // the parent's entrance the hero came through ("" = entered some other way)
  TilePos entrancePos;          // that entrance's tile in the parent zone (the return tile when entranceId is "")
  TilePos returnPos;            // where the exit puts the hero in the parent zone (SubDungeonDef::returnPos)
};

struct ABYSS_API SessionState {
  int32_t slot = 0;                       // U1 character slot (0..2), informational for the save id
  Difficulty difficulty = Difficulty::Normal;
  std::vector<Difficulty> completedDifficulties;
  std::string currentMap;                 // zone id of the live zone ("" before the first zone entry)
  std::vector<std::string> visitedZones;  // first-visit detection (chapter cards, achievements Q2)
  bool transitioning = false;             // zone change in progress (CanSave false)
  bool savePending = false;               // save-ui-input 3.4 rule 2 (deferred while Dying)
  double playTimeMs = 0;                  // v4 playTimeMs (sim time while not frozen)
  double nextAutosaveAtMs = 0;            // U1 / FIX Q4: 60 s timer (not while in combat or cinematic)
  int64_t totalKills = 0;
  AbyssRecord abyss;
  LabyrinthMeta labyrinth;
  // Wave 3: Breach Fissure meta-currency & lifetime seal count (Save v6 optional).
  int32_t breachShards = 0;
  int32_t totalBreachesSealed = 0;
  PanelState panels;
  bool touchMode = false;                 // U7: HUD panels pause on touch
  bool appBackground = false;
  bool newGame = false;                   // set by NewGame until the first zone entry finished (prologue)
  // Dark remake K6 (saved): the world flags (a sorted set of ids: set by a quest's setsFlags on its turn-in, never
  // cleared; chapter1.md 8) and the permanent rewards granted.
  std::vector<std::string> worldFlags;
  PermanentRewardsState permanentRewards;
  // Dark remake K7 (3B review; saved): the sub-dungeons whose guardian this hero has killed (a sorted set of
  // sub-dungeon ids, never cleared). An uncleansed sub-dungeon is rebuilt on every entry, guardian included; he pays
  // his exp, gold, loot and embers once - the guardian of a sub-dungeon listed here stands again `spent`
  // (MonsterInstance::spent): a kill that counts for a quest and pays nothing.
  std::vector<std::string> slainGuardians;
  // Dark remake K7 (not saved).
  SubDungeonVisit subDungeon;
  // K7: the zone just left was a sub-dungeon and the hero is arriving at its return tile in the parent (set by the
  // zone exit, read and cleared by the next zone entry: an unwalkable return tile moves to the nearest walkable one).
  bool arrivingFromSubDungeon = false;

  bool HasVisited(std::string_view mapId) const;
  bool HasFlag(std::string_view flag) const;
  // Inserts the flag in order; false when it was already set (or is empty).
  bool SetFlag(std::string_view flag);
  // K7 (3B review): slainGuardians, the same sorted-set handling.
  bool GuardianSlain(std::string_view subDungeonId) const;
  bool SetGuardianSlain(std::string_view subDungeonId);
  // Wave 2: boss unique guaranteed-first-kill tracking (sorted set).
  bool HasBossFirstKilled(std::string_view key) const;
  bool MarkBossFirstKilled(std::string_view key);
};

// Makes `flags` the sorted set HasFlag / SetFlag / the conditions binary-search: sorted, no empty id, no repeat
// (SaveIO's parse and ApplySave).
ABYSS_API void NormalizeWorldFlags(std::vector<std::string>& flags);

}  // namespace abyss
