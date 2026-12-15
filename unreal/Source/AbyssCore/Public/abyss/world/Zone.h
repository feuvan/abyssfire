// ZoneRuntime: the live zone (map, grid, pathfinder, camps, exits, NPC placements, hidden areas, story decorations),
// zone entry / exit / transition, the pointer press priority chain, the interact action, the town portal.
// Spec: world-map-nav.md 3.4 (camps), 6.2-6.3 (NPC placement / safe zones via quests 6.2), 7.1 (press chain), 7.4
// (pointer-free actions: FindInteractTarget, InteractPrompt, town portal), 9.1 (zone entry order), 9.2 (exits), 9.3
// (state carried), 9.4 (town portal), 9.5 (death respawn position), 9.6 (save position / new game), 10.3 (hidden
// areas), 12 (interactables), 17 (tick order), 18 (API proposal); save-ui-input.md 1.4 (zone lifecycle);
// DECISIONS W3 (1.5 s channel cancelled by movement input, damage >= 10 % max HP or death; nearest camp), W7 (sealed
// gate to twilight_forest), W8 (walk-then-act; exits armed after > sqrt(6) tiles away), Q6 (tap NPC -> walk -> talk;
// touch Talk/Use button within 2.5 tiles), C7, I10 (Q22), D13 T13.
//
// Owner area: world. Runtime system (SimContext). Timers: TimerOwner::World (town portal T13, zone fade).
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "abyss/base/Platform.h"
#include "abyss/base/Timers.h"
#include "abyss/base/Types.h"
#include "abyss/data/MapData.h"
#include "abyss/sim/SimTypes.h"
#include "abyss/world/Grid.h"
#include "abyss/world/Pathfinding.h"

namespace abyss {

struct SimContext;
struct Snapshot;
struct SaveData;

enum class WorldTimerKind : uint16_t { TownPortal = 1, ZoneTransition = 2 };

struct NpcPlacement {
  EntityId id = kNoEntity;
  std::string npcId;
  Vec2 pos;
  Vec2 facing{0, 1};
  bool field = false;  // field NPC (fieldNpcs) vs camp NPC
  // Dark remake K6: false while the NPC's visibleWhen does not hold (world/WorldState.h NpcVisibleNow). A hidden NPC
  // keeps its placement and entity id (ids stay as they were) but is absent from every query, the interact target, the
  // pointer chain and the snapshot; it appears / leaves with EvEntitySpawned / EvEntityDespawned{Removed}.
  bool visible = true;
};

struct ExitState {
  MapExitDef def;
  bool armed = false;   // W8: hero has been > sqrt(6) tiles away since entering
  bool sealed = false;  // W7 / DR18: a sealed gate (its openWhen does not hold): shows its line, never transitions
  int32_t gate = -1;    // DR18 [R1]: the WorldConstants::sealedGates row of its target (-1 = none)
};

// 3A Action-RPG destructible battlefield prop (barrels, explosive tar barrels, crates, urns, bone cairns, barricades).
// 3A Action-RPG destructible battlefield prop (barrels, tar barrels, crates, urns, bone cairns, barricades).
// Zone-placed props are non-blocking dynamic combat props (`blocksWalk = false`, rendered from Snapshot::props with
// dedicated IDs >= 0x40000000u) so existing patrol routes and map pathing stay bit-exact; explicitly placed blocking
// barricades (`blocksWalk = true`) block ZoneRuntime::Walkable on their tile until destroyed (emitting EvPropDestroyed).
struct DestructibleProp {
  EntityId id = kNoEntity;
  DestructiblePropKind kind = DestructiblePropKind::Crate;
  Vec2 pos;
  double hp = 30.0;
  double maxHp = 30.0;
  double radius = 0.5;
  bool destroyed = false;
  bool blocksWalk = false;
};

// M4.2: Interactive wild World Shrines (deterministic per-zone placement, dedicated EntityId base 0x60000000u).
enum class WorldShrineKind : uint8_t { Fury, Haste, Fortune, Sanctuary };
struct WorldShrine {
  EntityId id = kNoEntity;
  WorldShrineKind kind = WorldShrineKind::Fury;
  Vec2 pos;
  bool activated = false;
};

struct InteractTarget {
  InteractKind kind = InteractKind::None;
  EntityId id = kNoEntity;
  Vec2 pos;
  std::string key;  // npc id / area id / sub-dungeon entrance id / ... (for handlers that are not entity based)
};

// A pending walk-then-act interaction (W8 / Q6 / Q22): fired when the hero arrives within range. Abandoned when any
// other movement order replaces the walk (HeroLocomotion::MoveGeneration), the target disappears, or the walk ends
// out of range.
struct PendingInteraction {
  bool active = false;
  InteractTarget target;
  double range = 0;
  uint32_t moveGeneration = 0;
};

class ABYSS_API ZoneRuntime {
 public:
  explicit ZoneRuntime(SimContext& ctx);
  ~ZoneRuntime();
  ZoneRuntime(const ZoneRuntime&) = delete;
  ZoneRuntime& operator=(const ZoneRuntime&) = delete;

  // ---- lifecycle (9.1) ----
  // Builds the zone runtime (grid via world/MapGen, pathfinder, camp + field NPC placements, exits) and places the hero
  // (`hasTarget` false -> playerStart). Unknown map -> the default map (world 9.1 step 1). GameSim's zone-entry sequence
  // (Private/sim/SimZone.cpp) calls this first, then every other system's OnZoneEnter in the world 9.1 order, then
  // publishes ZoneEnteredMsg / EvZone{Entered} / the zone log / SaveRequestMsg{ZoneEntered}.
  bool EnterZone(std::string_view mapId, bool hasTarget, Vec2 target);
  // changeZone (9.2): guard (session.transitioning), SaveRequestMsg{ZoneChange}, EvZone{TransitionBegan}; after the
  // ZoneTransition timer (zoneFadeInMs on the sim clock) GameSim runs the exit + entry sequences.
  void RequestZoneChange(std::string_view mapId, Vec2 target);
  // Drops the zone runtime (GameSim calls every system's OnZoneExit first, W12: EvZone{Exited} is emitted).
  void ExitZone();
  // The transition requested by RequestZoneChange once its timer fired (GameSim polls it).
  bool TakePendingTransition(std::string& mapId, Vec2& target);
  // The zone change under way (from RequestZoneChange until GameSim takes it): where it leads. False when none is.
  // BuildSave reads it for a hero leaving a sub-dungeon (K7: the exit's return tile, or the parent's camp after a death).
  bool PendingZoneChange(std::string& mapId, Vec2& target) const;
  bool HasZone() const { return map_ != nullptr; }

  // ---- per step ----
  // K6 NPC visibility first (an NPC whose visibleWhen changed appears or leaves), then exits (armed/sealed), pending
  // interaction arrival, interact prompt (EvInteractPrompt on change).
  void Tick();
  // Dark remake K6: re-evaluates the visibleWhen of the zone's NPCs against the session's world flags and quest states
  // (EnterZone sets the first state silently; GameSim's zone entry announces only the visible NPCs). Returns how many
  // changed; with `emit` each change emits EvEntitySpawned / EvEntityDespawned{Removed}.
  int32_t RefreshNpcVisibility(bool emit);
  // DECISIONS DR18 [R1]: re-evaluates every exit's sealed gate (WorldConstants::sealedGates: sealed while its openWhen
  // does not hold, against the session's world flags and quest states); EnterZone and every Tick (before the exits).
  // Returns how many exits changed.
  int32_t RefreshExitSeals();
  void OnTimer(const Timer& t);

  // ---- input ----
  // Pointer press on a world tile (7.1 chain with the port fixes): Secondary = town portal; then (alive hero only)
  // loot, NPC, sub-dungeon entrance (K1 sealed / K7 enterable), hidden reward, event prop, monster, exit, ground (path +
  // hold-to-move start with `pointerId`). Out-of-range loot / NPCs / entrances / hidden rewards / event props are walked to
  // and used on arrival (W5 / W8 / Q6 / Q22); an exit is walked to and fires by proximity (W6 / W8).
  void OnPointerPress(Vec2 tile, PointerButton button, int32_t pointerId = 0);
  // Interact action (7.4): nearest in-range target, then its handler.
  bool Interact();
  // Interaction with a specific world entity (CmdInteract with a target): NPC, ground item, hidden reward, event prop;
  // walk-then-act when out of range (W8 / Q6 / Q22).
  bool InteractWith(EntityId target);
  // FindInteractTarget (7.4): the in-range candidate with the smallest distSq from the hero; ties go to the lower order
  // (loot, NPC, sub-dungeon entrance, hidden reward, event puzzle prop), then list order. Kind None when nothing is in
  // range. An entrance is in reach within distSq <= 9 (no entity: `key` = its id). K1: a sealed one logs its
  // sealedTextKey as a toast and does nothing else. K7: an unsealed one whose sub-dungeon is hand-authored
  // (SubDungeonDef::hasMap) is the way in (EnterSubDungeon); one of a generated sub-dungeon is no target.
  InteractTarget FindInteractTarget() const;
  // Dark remake K7 sub-dungeon travel (implementation-plan.md 3 K7). Notes the visit in the session (parent zone,
  // entrance, return tile: SessionState::subDungeon), logs zone.subDungeon.enter and requests the zone change to the
  // sub-dungeon's player start. False when the entrance is sealed or its sub-dungeon cannot be entered, or a zone change
  // is under way. Inside: the map's one exit (SubDungeonDef::exitPos, armed like any exit: W8) returns to the parent at
  // returnPos (zone.subDungeon.exit); the town portal ends on that exit tile (world 9.4) and so leaves too; a death
  // restarts the parent zone at its camps[0] (CombatSystem::Respawn).
  bool EnterSubDungeon(const SubDungeonEntranceDef& e);
  // Town portal (9.4 + W3).
  PortalRefusal CanUseTownPortal() const;
  bool UseTownPortal();
  void CancelTownPortal();         // movement input, damage >= 10 % max HP, death (W3)
  // HeroMoveInputMsg (keyboard / stick / click-move, W3 / U10): cancels the channel when the data switch
  // world_constants townPortal.cancelOnMove is on (GameSim wiring).
  void OnHeroMoveInput();
  bool IsPortaling() const { return portalTimer_ != kNoTimer; }

  // ---- queries ----
  const MapDef& Map() const { return *map_; }
  const std::string& MapId() const;
  const ZoneGrid& Grid() const { return grid_; }
  const Pathfinder& Paths() const { return *pathfinder_; }
  bool Walkable(int32_t col, int32_t row) const;
  // Every placement, hidden ones included (NpcPlacement::visible); FindNpc / FindNpcEntity see the visible ones only.
  std::span<const NpcPlacement> Npcs() const { return npcs_; }
  const NpcPlacement* FindNpc(std::string_view npcId) const;
  const NpcPlacement* FindNpcEntity(EntityId id) const;
  // K6: the NPC is placed in this zone but hidden by its visibleWhen.
  bool IsNpcHidden(std::string_view npcId) const;
  std::span<const ExitState> Exits() const { return exits_; }
  double SafeZoneRadius() const;
  bool InSafeZone(Vec2 p) const;           // any camp: distSq < safeR^2 (strict)
  bool NearSafeZone(Vec2 p, double margin) const;  // any camp: distSq < (safeR + margin)^2 (strict; margin < 0 as 0)
  bool NearCampfire(Vec2 p) const;         // within campfireRadiusTiles of a camp (regen x50)
  Vec2 CampPosition(int32_t index) const;  // camps[i] (fallback playerStart, then (3,3))
  Vec2 NearestCamp(Vec2 p) const;
  // findNearestWalkablePosition (save 3.7) on the live grid.
  bool NearestWalkableCamp(Vec2 p, Vec2& out) const;
  const PendingInteraction& Pending() const { return pending_; }
  const InteractTarget& Prompt() const { return prompt_; }
  Vec2 PortalDestination() const { return portalDestination_; }
  // ---- 3A destructible battlefield props (Wave 1) ----
  std::span<const DestructibleProp> Props() const { return props_; }
  const DestructibleProp* FindProp(EntityId id) const;
  EntityId SpawnDestructibleProp(DestructiblePropKind kind, Vec2 pos, double maxHp = 0.0, bool blocksWalk = false);
  // Applies damage to a destructible prop; emits EvPropDestroyed on break. Returns true if the hit landed.
  bool DamageProp(EntityId id, double damage, Vec2 impulseDir, bool& outDestroyed, bool& outExploded,
                  Vec2& outPos);

  // ---- M4.2 interactive wild shrines ----
  std::span<const WorldShrine> Shrines() const { return shrines_; }
  const WorldShrine* FindShrine(EntityId id) const;
  bool ActivateShrine(EntityId id);

  void FillSnapshot(Snapshot& out) const;

 private:
  // The live position and interact range of a target; false when it no longer exists.
  bool ResolveTarget(const InteractTarget& t, Vec2& pos, double& range) const;
  // Runs the handler of an in-range target (the 7.1 row's action). False when nothing happened.
  bool ActOn(const InteractTarget& t);
  // In range -> ActOn now; else walk there and act on arrival (W8). False when neither is possible.
  bool ActOrWalk(const InteractTarget& t);
  void TickExits();
  void TickPending();
  void TickPrompt();
  // K7: the zone is a sub-dungeon (no camp): the town portal leads to its exit tile.
  bool PortalToExit() const;
  SimContext& ctx_;
  const MapDef* map_ = nullptr;
  ZoneGrid grid_;
  std::unique_ptr<Pathfinder> pathfinder_;
  std::vector<NpcPlacement> npcs_;
  std::vector<ExitState> exits_;
  std::vector<DestructibleProp> props_;
  uint32_t nextPropId_ = 0x40000000u;
  std::vector<WorldShrine> shrines_;
  uint32_t nextShrineId_ = 0x60000000u;
  PendingInteraction pending_;
  InteractTarget prompt_;
  TimerId portalTimer_ = kNoTimer;
  double portalStartMs_ = 0;
  Vec2 portalDestination_;
  TimerId transitionTimer_ = kNoTimer;
  std::string pendingZone_;
  Vec2 pendingTarget_;
  bool transitionReady_ = false;
};

}  // namespace abyss
