// Wave 2: Abyss Labyrinth 2.0 (deterministic 36x36 arena generator, 15 run Boons, 6 Cursed modifiers,
// Abyssal Warden bosses every 3rd floor, Boon Draft, Descent / Extract / Death flow).
// Owner area: world.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "abyss/base/Platform.h"
#include "abyss/base/Types.h"
#include "abyss/data/MapData.h"
#include "abyss/data/UiData.h"
#include "abyss/sim/Events.h"
#include "abyss/sim/GameplayBus.h"
#include "abyss/sim/SimTypes.h"

namespace abyss {

class DataStore;
struct SimContext;
struct Snapshot;

struct LabyrinthPropSpawn {
  DestructiblePropKind kind = DestructiblePropKind::Crate;
  Vec2 pos;
};

struct LabyrinthMonsterSpawn {
  std::string monsterId;
  TilePos tile;
  int32_t level = 10;
  bool elite = false;
  bool warden = false;
};

struct LabyrinthFloorLayout {
  uint64_t seed = 0;
  int32_t floor = 1;
  bool cursed = false;
  bool wardenFloor = false;
  std::string curseId;
  MapDef mapDef;
  std::vector<LabyrinthPropSpawn> props;
  std::vector<LabyrinthMonsterSpawn> monsters;
};

// Pure deterministic 36x36 arena floor generator (uses SplitMix64 from `seed`, never touches SimContext::rng).
ABYSS_API LabyrinthFloorLayout GenerateLabyrinthFloor(uint64_t seed, int32_t floor, bool cursed,
                                                      std::string_view curseId, const DataStore& data,
                                                      int32_t heroLevel = 10);

class ABYSS_API LabyrinthSystem {
 public:
  explicit LabyrinthSystem(SimContext& ctx);

  // ---- unlock & lifecycle ----
  bool IsUnlocked() const;
  void DebugUnlock();
  void OnQuestTurnedIn(const QuestTurnedInMsg& m);

  // Starts a new Labyrinth run on Floor 1 (caller enters the zone when this returns true).
  bool BeginRun(bool cursed, uint64_t seedOverride = 0);
  // Advances from a cleared floor to floor + 1 (caller enters the zone when this returns true).
  bool PrepareDescent(bool cursed);
  // Extracts from a cleared floor, banking 100% embers + streak bonus, and ends the run.
  bool Extract(int32_t* outTotalEmbers = nullptr);
  // Called when hero dies inside the Labyrinth: keeps 50% run embers & all loot/gold, ends the run.
  void OnHeroDiedInLabyrinth();
  // Aborts an active run cleanly (e.g. if leaving zone unexpectedly without descent/extract).
  void AbortRun();

  // ---- zone hooks ----
  void OnZoneEnter();
  void OnZoneExit();
  void OnMonsterKilled(const MonsterKilledMsg& m);
  void Tick(double dtMs);

  // ---- boon draft ----
  bool PickBoon(int32_t choiceIndex);
  bool DebugGrantBoon(std::string_view boonId, int32_t rank = 1);
  void SetForcedCurseForTesting(std::string_view curseId);

  // ---- queries ----
  bool IsActive() const { return active_; }
  bool InLabyrinthZone() const;
  int32_t CurrentFloor() const { return floor_; }
  int32_t FloorsCleared() const { return floorsCleared_; }
  bool IsCursed() const { return cursed_; }
  bool IsWardenFloor() const { return layout_.wardenFloor; }
  bool FloorCleared() const { return floorCleared_; }
  bool BoonDraftOpen() const { return boonDraftOpen_; }
  int32_t EnemiesRemaining() const { return enemiesRemaining_; }
  int32_t EnemiesTotal() const { return enemiesTotal_; }
  int32_t BankedRunEmbers() const { return bankedRunEmbers_; }
  const std::string& ActiveCurseId() const { return curseId_; }
  const Labyrinth2CurseDef* ActiveCurse() const;
  const MapDef& CurrentMapDef() const { return layout_.mapDef; }
  const LabyrinthFloorLayout& CurrentLayout() const { return layout_; }

  // ---- combat / loot / inventory hooks ----
  int32_t BoonRank(std::string_view boonId) const;
  double BoonValue(std::string_view boonId) const;
  double BoonSecondary(std::string_view boonId) const;
  double PotionHealMultiplier() const;
  double MagicFindBonus() const;
  double EmberMultiplier() const;
  double OutgoingDamageMul() const;
  double IncomingDamageMul() const;
  double UniqueDropChanceBonus() const;

  void FillSnapshot(Snapshot& out) const;

 private:
  std::string PickCurseForFloor(uint64_t floorSeed) const;
  void RollBoonOffers();
  void ClearRunState();

  SimContext& ctx_;
  bool active_ = false;
  uint64_t runSeed_ = 0;
  int32_t floor_ = 0;
  int32_t floorsCleared_ = 0;
  bool cursed_ = false;
  std::string curseId_;
  std::string forcedCurseId_;
  bool floorCleared_ = false;
  bool boonDraftOpen_ = false;
  int32_t enemiesRemaining_ = 0;
  int32_t enemiesTotal_ = 0;
  int32_t bankedRunEmbers_ = 0;
  double nextMistHazardMs_ = 0.0;
  LabyrinthFloorLayout layout_;
  std::vector<std::pair<std::string, int32_t>> activeBoons_;
  std::vector<LabyrinthBoonOfferEntry> boonOffers_;
};

}  // namespace abyss
