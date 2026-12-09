// Wave 3: Dynamic Breach Fissure Incursions (overworld dormant Breach Fissure markers, timed 60-second 3-wave
// escalation with Wave 2 hazard pulses and Wave 3 Breach Herald Champion, Breach Instability 1..3, Embers & Breach
// Shards rewards, guaranteed enhanced Seal loot, clean timer collapse & ExitZone cleanup).
// Owner area: world.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "abyss/base/Platform.h"
#include "abyss/base/Types.h"
#include "abyss/sim/GameplayBus.h"
#include "abyss/sim/SimTypes.h"

namespace abyss {

struct SimContext;
struct Snapshot;

// Dedicated EntityId range for Breach Fissure world markers so zone-entry EntityIdAllocator sequence stays bit-exact.
inline constexpr EntityId kBreachFissureEntityBase = 0x50000000u;

struct BreachFissure {
  int32_t fissureId = 0;
  EntityId entityId = kNoEntity;
  Vec2 pos;
  bool active = false;
  bool sealed = false;
};

class ABYSS_API BreachIncursionSystem {
 public:
  explicit BreachIncursionSystem(SimContext& ctx);

  // ---- zone lifecycle ----
  // Spawns dormant Breach Fissure markers at verified walkable tiles outside camps & boss arenas for overworld zones.
  void OnZoneEnter();
  // Cleanly clears active Breach Incursion state & fissures (zero leaked monsters or timers).
  void OnZoneExit();

  // ---- per step & gameplay hooks ----
  void Tick(double dtMs);
  void OnMonsterKilled(const MonsterKilledMsg& m);
  void OnExecution(EntityId target, Vec2 pos, bool killed);

  // ---- interaction & commands ----
  // Interacts with fissureId (or nearest dormant fissure when fissureId == 0): triggers immediately if in range,
  // else walks the hero to it via ZoneRuntime::InteractWith (walk-then-act).
  bool InteractFissure(int32_t fissureId = 0);
  // Direct trigger by fissureId or marker entityId (called once hero is within interact range).
  bool TriggerFissure(int32_t fissureId);
  bool TriggerByEntity(EntityId entityId);
  // QA / autotest hook: spawns a fresh dormant Breach Fissure near the hero (or at requestedPos if hasPos).
  // Returns the spawned fissureId (0 on failure).
  int32_t SpawnDebugFissure(bool hasPos = false, Vec2 requestedPos = {});

  // ---- queries ----
  bool IsActive() const { return active_; }
  int32_t ActiveFissureId() const { return active_ ? activeFissureId_ : 0; }
  Vec2 ActivePos() const { return active_ ? activePos_ : Vec2{}; }
  double ActiveRadius() const { return active_ ? radius_ : 0.0; }
  int32_t CurrentWave() const { return active_ ? wave_ : 0; }
  int32_t MaxWaves() const { return maxWaves_; }
  int32_t MonstersRemaining() const { return active_ ? static_cast<int32_t>(waveMonsters_.size()) : 0; }
  double TimeRemainingMs() const { return active_ ? timeRemainingMs_ : 0.0; }
  double TotalDurationMs() const { return totalDurationMs_; }
  int32_t InstabilityTier() const { return active_ ? instabilityTier_ : 1; }
  std::span<const BreachFissure> Fissures() const { return fissures_; }
  std::span<const EntityId> ActiveWaveMonsters() const { return waveMonsters_; }
  const BreachFissure* FindFissure(int32_t fissureId) const;
  const BreachFissure* FindByEntity(EntityId entityId) const;

  void FillSnapshot(Snapshot& out) const;

 private:
  BreachFissure* FindFissureMutable(int32_t fissureId);
  bool IsValidOverworldFissureTile(int32_t col, int32_t row, bool checkExistingSpacing) const;
  bool FindVerifiedOverworldTile(TilePos preferred, bool checkExistingSpacing, TilePos& out) const;
  bool FindWalkableTileNear(Vec2 center, double minRadius, double maxRadius, uint64_t seed, TilePos& out) const;
  void StartNextWave();
  void SpawnHazardPulse();
  void UpdateInstability(int32_t addPoints);
  void CompleteSeal();
  void CollapseActive();
  void ClearActiveState();

  SimContext& ctx_;
  std::vector<BreachFissure> fissures_;
  int32_t nextFissureId_ = 1;

  bool active_ = false;
  int32_t activeFissureId_ = 0;
  Vec2 activePos_;
  double radius_ = 9.0;
  int32_t wave_ = 0;
  int32_t maxWaves_ = 3;
  int32_t wavesCleared_ = 0;
  double timeRemainingMs_ = 0.0;
  double totalDurationMs_ = 60000.0;
  int32_t instabilityPoints_ = 0;
  int32_t instabilityTier_ = 1;
  double nextHazardPulseMs_ = 0.0;
  bool hazardToggle_ = false;
  std::vector<EntityId> waveMonsters_;
};

}  // namespace abyss
