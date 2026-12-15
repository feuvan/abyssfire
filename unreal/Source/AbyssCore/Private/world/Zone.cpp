// ZoneRuntime (world-map-nav.md 3.4, 7.1, 7.4, 9, 10.3, 12; W3, W5-W8, Q6, Q22): zone construction, the pointer press
// chain, the interact action and prompt, walk-then-act, exits (armed / sealed), zone transitions and the town portal.
// Owner area: world.
#include "abyss/base/Platform.h"

#include "abyss/world/Zone.h"

#include <array>
#include <cmath>

#include "abyss/base/I18n.h"
#include "abyss/base/Math.h"
#include "abyss/combat/Combat.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/hero/Rewards.h"
#include "abyss/items/GroundLoot.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/quests/Lore.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/quests/QuestWorld.h"
#include "abyss/save/SaveIO.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/story/StoryDirector.h"
#include "abyss/world/BreachIncursion.h"
#include "abyss/world/CampLayout.h"
#include "abyss/world/Labyrinth.h"
#include "abyss/world/Locomotion.h"
#include "abyss/world/MapGen.h"
#include "abyss/world/RandomEvents.h"
#include "abyss/world/WorldState.h"

namespace abyss {

namespace zone_impl {
constexpr double kZoneClickBox = 1.5;          // 7.1: |dcol| < 1.5 && |drow| < 1.5 hit boxes
constexpr uint32_t kZonePortalFlashColor = 0x4488ff;
constexpr double kZonePortalFlashMs = 200, kZonePortalFlashAlpha = 0.5;

bool ZoneHeroAlive(const SimContext& ctx) {
  const Hero* h = ctx.sys.hero;
  return h != nullptr && h->Life() == HeroLife::Alive && h->Hp() > 0;
}

// 7.1 row 7 / 7.4 order 4: a sub-dungeon entrance is in reach when distSq(hero, entrance) <= 9.
constexpr double kZoneSubDungeonRangeSq = 9;
// 9.4: in a sub-dungeon the portal is refused when the hero is within 3 tiles of the exit (distSq < 9).
constexpr double kZonePortalExitNearSq = 9;

// K7: the sub-dungeon an entrance leads into now: an unsealed entrance of a hand-authored sub-dungeon (nullptr for a
// sealed entrance, K1, and for a generated sub-dungeon, which nothing enters).
const SubDungeonDef* ZoneEnterable(const DataStore& data, const SubDungeonEntranceDef& e) {
  return e.sealed ? nullptr : data.World().FindEnterableSubDungeon(e.targetSubDungeon);
}

// The entrance `id` of the map the interact action uses: a sealed one (K1: its toast) or an enterable one (K7: the way
// in); nullptr when absent or inert.
const SubDungeonEntranceDef* ZoneUsableEntrance(const DataStore& data, const MapDef* map, std::string_view id) {
  if (map == nullptr) return nullptr;
  for (const SubDungeonEntranceDef& e : map->subDungeonEntrances) {
    if (e.id == id && (e.sealed || ZoneEnterable(data, e) != nullptr)) return &e;
  }
  return nullptr;
}

// K7: how far from its return tile a hero leaving a sub-dungeon may be put down when that tile is not walkable.
constexpr int32_t kZoneReturnSearchRadius = 8;

// The inner tile of a border exit (4.3 g): the walkable pad the hero stands on.
TilePos ZoneExitInner(const MapExitDef& e, int32_t cols, int32_t rows) {
  const int32_t ic = e.pos.col == 0 ? 1 : e.pos.col == cols - 1 ? cols - 2 : e.pos.col;
  const int32_t ir = e.pos.row == 0 ? 1 : e.pos.row == rows - 1 ? rows - 2 : e.pos.row;
  return TilePos{ic, ir};
}
}  // namespace zone_impl

ZoneRuntime::ZoneRuntime(SimContext& ctx) : ctx_(ctx) {}
ZoneRuntime::~ZoneRuntime() = default;

bool ZoneRuntime::EnterZone(std::string_view mapId, bool hasTarget, Vec2 target) {
  using namespace zone_impl;
  const MapDef* map = nullptr;
  if (mapId == ctx_.data.Labyrinth2().zoneId && ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->IsActive()) {
    map = &ctx_.sys.labyrinth->CurrentMapDef();
  } else {
    map = ctx_.data.FindMap(mapId);
  }
  if (map == nullptr) map = ctx_.data.FindMap(ctx_.data.World().defaultMap);
  if (map == nullptr) return false;
  map_ = map;
  grid_ = BuildZoneGrid(ctx_.data, *map);
  pathfinder_ = std::make_unique<Pathfinder>(grid_);

  npcs_.clear();
  for (const MapCampDef& camp : map->camps) {
    for (size_t i = 0; i < camp.npcs.size(); ++i) {
      NpcPlacement p;
      p.id = ctx_.ids.Next();
      p.npcId = camp.npcs[i];
      // Camp layout v2 slots (DECISIONS W11, CampLayout.h; replaces quests-story-ch1.md 6.2): eighth-tile positions;
      // every camp NPC idles facing the fire (no tents).
      const size_t slot = i % abyss::camp::kCampNpcSlots.size();
      p.pos = camp.pos.Center() + abyss::camp::kCampNpcSlots[slot];
      p.facing = abyss::camp::CampNpcFacing(slot);
      npcs_.push_back(std::move(p));
    }
  }
  for (const FieldNpcDef& f : map->fieldNpcs) {
    NpcPlacement p;
    p.id = ctx_.ids.Next();
    p.npcId = f.npcId;
    p.pos = Vec2(f.pos.col, f.pos.row);
    p.field = true;
    npcs_.push_back(std::move(p));
  }
  RefreshNpcVisibility(/*emit=*/false);  // K6: the zone entry announces the visible ones (SimZone)

  exits_.clear();
  const WorldConstants& wc = ctx_.data.World().constants;
  for (const MapExitDef& e : map->exits) {
    ExitState s;
    s.def = e;
    // DR18 [R1]: the gate table, not SimConfig::milestone1 (which only hides the Ember Tower now).
    for (size_t g = 0; g < wc.sealedGates.size(); ++g) {
      if (wc.sealedGates[g].exitTo == e.targetMap) s.gate = static_cast<int32_t>(g);
    }
    s.armed = false;  // W8: armed once the hero has been > sqrt(6) tiles away since entering (first Tick)
    exits_.push_back(std::move(s));
  }
  RefreshExitSeals();

  pending_ = PendingInteraction{};
  prompt_ = InteractTarget{};
  portalTimer_ = kNoTimer;
  transitionTimer_ = kNoTimer;
  transitionReady_ = false;
  pendingZone_.clear();

  Vec2 start = hasTarget ? target : Vec2(map->playerStart.col, map->playerStart.row);
  if (hasTarget && ctx_.session.arrivingFromSubDungeon) {
    // K7: a sub-dungeon's return tile is authored against its parent's generated grid; when a prop or a wall stands on
    // it the hero is put down on the nearest walkable tile (the tile itself when none is near).
    const TilePos want = RoundToTile(target);
    TilePos near;
    if (!grid_.Walkable(want.col, want.row) && pathfinder_->FindWalkableTile(want, kZoneReturnSearchRadius, near)) {
      start = near.Center();
    }
  }
  ctx_.session.arrivingFromSubDungeon = false;
  ctx_.sys.hero->SetPosition(start);

  // 3A Action-RPG: spawn deterministic destructible battlefield props near spawn pockets (outside safe zones / exits,
  // zero RNG draws and dedicated EntityId range so no existing entity IDs or RNG streams shift).
  props_.clear();
  nextPropId_ = 0x40000000u;
  shrines_.clear();
  nextShrineId_ = 0x60000000u;
  static constexpr std::array<DestructiblePropKind, 6> kPropKinds = {
      DestructiblePropKind::TarBarrel, DestructiblePropKind::Crate,    DestructiblePropKind::Barrel,
      DestructiblePropKind::Urn,       DestructiblePropKind::BoneCairn, DestructiblePropKind::Barricade,
  };
  static constexpr std::array<TilePos, 4> kPropOffsets = {
      TilePos{2, 0}, TilePos{-2, 0}, TilePos{0, 2}, TilePos{0, -2},
  };
  const int32_t maxProps = 12;
  for (size_t si = 0; si < map->spawns.size() && static_cast<int32_t>(props_.size()) < maxProps; ++si) {
    const TilePos anchor = map->spawns[si].pos;
    const DestructiblePropKind kind = kPropKinds[si % kPropKinds.size()];
    for (const TilePos off : kPropOffsets) {
      const TilePos cand{anchor.col + off.col, anchor.row + off.row};
      if (!grid_.Walkable(cand.col, cand.row)) continue;
      const Vec2 pos = cand.Center();
      if (InSafeZone(pos) || DistSq(pos, start) < 9.0) continue;
      bool nearExit = false;
      for (const ExitState& ex : exits_) {
        if (DistSq(pos, ex.def.pos.Center()) < 9.0) {
          nearExit = true;
          break;
        }
      }
      if (nearExit) continue;
      bool overlap = false;
      for (const DestructibleProp& existing : props_) {
        if (DistSq(pos, existing.pos) < 4.0) {
          overlap = true;
          break;
        }
      }
      if (overlap) continue;
      SpawnDestructibleProp(kind, pos);
      break;
    }
  }

  // M4.2: Deterministic Interactive World Shrines (Fury / Haste / Fortune / Sanctuary) in overworld zones.
  // Dedicated EntityId range (0x60000000u+), zero RNG draws, never shifts replay digests or existing entity IDs.
  shrines_.clear();
  nextShrineId_ = 0x60000000u;
  const bool isSubOrLabyrinth = ctx_.data.World().FindSubDungeon(map->id) != nullptr ||
                                map->id == ctx_.data.Labyrinth2().zoneId;
  if (!isSubOrLabyrinth && map->spawns.size() >= 4) {
    static constexpr std::array<WorldShrineKind, 4> kShrineKinds = {
        WorldShrineKind::Fury, WorldShrineKind::Haste, WorldShrineKind::Fortune, WorldShrineKind::Sanctuary,
    };
    static constexpr std::array<TilePos, 4> kShrineOffsets = {
        TilePos{3, -3}, TilePos{-3, 3}, TilePos{3, 3}, TilePos{-3, -3},
    };
    const size_t stride = (std::max<size_t>)(1, map->spawns.size() / 4);
    for (size_t idx = 0; idx < kShrineKinds.size(); ++idx) {
      const size_t si = (idx * stride + 1) % map->spawns.size();
      const TilePos anchor = map->spawns[si].pos;
      for (const TilePos off : kShrineOffsets) {
        const TilePos cand{anchor.col + off.col, anchor.row + off.row};
        if (!grid_.Walkable(cand.col, cand.row)) continue;
        const Vec2 pos = cand.Center();
        if (InSafeZone(pos) || DistSq(pos, start) < 25.0) continue;
        bool blocked = false;
        for (const ExitState& ex : exits_) {
          if (DistSq(pos, ex.def.pos.Center()) < 16.0) { blocked = true; break; }
        }
        if (blocked) continue;
        for (const DestructibleProp& p : props_) {
          if (DistSq(pos, p.pos) < 4.0) { blocked = true; break; }
        }
        if (blocked) continue;
        for (const WorldShrine& existing : shrines_) {
          if (DistSq(pos, existing.pos) < 64.0) { blocked = true; break; }
        }
        if (blocked) continue;
        WorldShrine s;
        s.id = nextShrineId_++;
        s.kind = kShrineKinds[idx];
        s.pos = pos;
        s.activated = false;
        shrines_.push_back(s);
        break;
      }
    }
  }
  return true;
}

void ZoneRuntime::RequestZoneChange(std::string_view mapId, Vec2 target) {
  if (map_ == nullptr || ctx_.session.transitioning) return;  // changeZone guard (isTransitioning)
  ctx_.bus.Publish(SaveRequestMsg{SaveReason::ZoneChange});
  ctx_.session.transitioning = true;
  CancelTownPortal();
  pending_ = PendingInteraction{};
  pendingZone_ = std::string(mapId);
  pendingTarget_ = target;
  transitionReady_ = false;
  ctx_.events.Emit(EvZone{EvZone::Phase::TransitionBegan, pendingZone_, RoundToTile(target)});
  transitionTimer_ = ctx_.timers.Schedule(ctx_.Now() + ctx_.data.World().constants.zoneFadeInMs, TimerOwner::World,
                                          static_cast<uint16_t>(WorldTimerKind::ZoneTransition));
}

void ZoneRuntime::ExitZone() {
  if (portalTimer_ != kNoTimer) ctx_.timers.Cancel(portalTimer_);
  if (transitionTimer_ != kNoTimer) ctx_.timers.Cancel(transitionTimer_);
  portalTimer_ = kNoTimer;
  transitionTimer_ = kNoTimer;
  npcs_.clear();
  exits_.clear();
  props_.clear();
  nextPropId_ = 0x40000000u;
  shrines_.clear();
  nextShrineId_ = 0x60000000u;
  pending_ = PendingInteraction{};
  prompt_ = InteractTarget{};
  pathfinder_.reset();
  grid_ = ZoneGrid();
  map_ = nullptr;
}

bool ZoneRuntime::PendingZoneChange(std::string& mapId, Vec2& target) const {
  if (map_ == nullptr || !ctx_.session.transitioning || pendingZone_.empty()) return false;
  mapId = pendingZone_;
  target = pendingTarget_;
  return true;
}

bool ZoneRuntime::TakePendingTransition(std::string& mapId, Vec2& target) {
  if (!transitionReady_) return false;
  transitionReady_ = false;
  mapId = pendingZone_;
  target = pendingTarget_;
  pendingZone_.clear();
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Per step
// ---------------------------------------------------------------------------------------------------------------------
void ZoneRuntime::Tick() {
  if (map_ == nullptr) return;
  RefreshNpcVisibility(/*emit=*/true);
  RefreshExitSeals();
  TickExits();
  TickPending();
  TickPrompt();
}

int32_t ZoneRuntime::RefreshNpcVisibility(bool emit) {
  int32_t changed = 0;
  const WorldStateView w{ctx_.session.worldFlags, ctx_.sys.quests};
  for (NpcPlacement& n : npcs_) {
    const NpcDef* def = ctx_.data.FindNpc(n.npcId);
    if (def == nullptr || !def->hasVisibleWhen) continue;
    const bool now = NpcVisibleNow(*def, w);
    if (now == n.visible) continue;
    n.visible = now;
    ++changed;
    if (!emit) continue;
    if (now) {
      ctx_.events.Emit(EvEntitySpawned{n.id, EntityKind::Npc, n.npcId, n.npcId, n.pos, n.facing, 1.0});
    } else {
      ctx_.events.Emit(EvEntityDespawned{n.id, EntityKind::Npc, DespawnReason::Removed});
    }
  }
  return changed;
}

int32_t ZoneRuntime::RefreshExitSeals() {
  int32_t changed = 0;
  const std::vector<SealedGateDef>& gates = ctx_.data.World().constants.sealedGates;
  const WorldStateView w{ctx_.session.worldFlags, ctx_.sys.quests};
  for (ExitState& e : exits_) {
    const bool sealed = e.gate >= 0 && static_cast<size_t>(e.gate) < gates.size() &&
                        SealedGateClosed(gates[static_cast<size_t>(e.gate)], w);
    changed += sealed != e.sealed ? 1 : 0;
    e.sealed = sealed;
  }
  return changed;
}

void ZoneRuntime::TickExits() {
  // checkExitProximity (9.2) with W7 (sealed gate) and W8 (armed after > sqrt(6) tiles away since entering).
  if (!zone_impl::ZoneHeroAlive(ctx_) || ctx_.session.transitioning) return;
  const WorldConstants& wc = ctx_.data.World().constants;
  const Vec2 hero = ctx_.sys.hero->Position();
  // W8 / W7: armed once distSq > 6 (strict). The squared constant comes from the data: exitArmDistance^2 would be
  // 5.999999999999999 and arm at exactly 6.
  const double armSq = wc.exitArmDistanceSq;
  for (ExitState& e : exits_) {
    if (!e.armed && DistSq(hero, e.def.pos.Center()) > armSq) e.armed = true;
  }
  for (ExitState& e : exits_) {
    if (!e.armed || !(DistSq(hero, e.def.pos.Center()) < wc.exitRadiusSq)) continue;
    if (e.sealed) {
      // W7 / DR18: a sealed gate shows its coming-soon line; it re-arms once the hero walks away.
      e.armed = false;
      const std::string& key = wc.sealedGates[static_cast<size_t>(e.gate)].messageKey;
      ctx_.events.Emit(EvBanner{BannerKind::ComingSoon, MakeLoc(key), LocText{}});
      ctx_.events.Log(MakeLoc(key), LogType::System);
    } else {
      // K7: the exit of a sub-dungeon returns to its parent (world 9.2 "sub-dungeon: exit"; the web's exit line).
      if (ctx_.data.World().FindSubDungeon(map_->id) != nullptr) {
        ctx_.events.Log(MakeLoc("zone.subDungeon.exit"), LogType::System);
      }
      RequestZoneChange(e.def.targetMap, e.def.target.Center());
    }
    break;  // stop after the first
  }
}

bool ZoneRuntime::ResolveTarget(const InteractTarget& t, Vec2& pos, double& range) const {
  const WorldConstants& wc = ctx_.data.World().constants;
  switch (t.kind) {
    case InteractKind::Loot: {
      const GroundItem* g = ctx_.sys.groundLoot != nullptr ? ctx_.sys.groundLoot->Find(t.id) : nullptr;
      if (g == nullptr) return false;
      pos = g->pos;
      range = std::sqrt(wc.lootRadiusSq);
      return true;
    }
    case InteractKind::Npc: {
      const NpcPlacement* n = FindNpcEntity(t.id);
      if (n == nullptr) return false;
      pos = n->pos;
      range = wc.npcRange;
      return true;
    }
    case InteractKind::HiddenReward: {
      const HiddenRewardProp* p = ctx_.sys.lore != nullptr ? ctx_.sys.lore->FindHiddenReward(t.id) : nullptr;
      if (p == nullptr) return false;
      pos = p->pos;
      range = std::sqrt(wc.hiddenChestRadiusSq);
      return true;
    }
    case InteractKind::EventPuzzle: {
      const ActiveRandomEvent* e = ctx_.sys.randomEvents != nullptr ? ctx_.sys.randomEvents->FindByProp(t.id) : nullptr;
      if (e == nullptr || e->prop == kNoEntity) return false;
      if (e->type == RandomEventType::EnvironmentalPuzzle && e->resolved) return false;
      pos = e->propPos;
      range = std::sqrt(wc.puzzleRadiusSq);
      return true;
    }
    case InteractKind::SubDungeon: {
      const SubDungeonEntranceDef* e = zone_impl::ZoneUsableEntrance(ctx_.data, map_, t.key);
      if (e == nullptr) return false;
      pos = e->pos.Center();
      range = std::sqrt(zone_impl::kZoneSubDungeonRangeSq);
      return true;
    }
    case InteractKind::BreachFissure: {
      const BreachFissure* f = ctx_.sys.breach != nullptr ? ctx_.sys.breach->FindByEntity(t.id) : nullptr;
      if (f == nullptr || f->sealed || f->active || ctx_.sys.breach->IsActive()) return false;
      pos = f->pos;
      range = ctx_.data.BreachIncursions().interactRangeTiles;
      return true;
    }
    case InteractKind::WorldShrine: {
      const WorldShrine* s = FindShrine(t.id);
      if (s == nullptr || s->activated) return false;
      pos = s->pos;
      range = 2.6;
      return true;
    }
    default:
      return false;
  }
}

void ZoneRuntime::TickPending() {
  if (!pending_.active) return;
  HeroLocomotion* loco = ctx_.sys.locomotion;
  Vec2 pos;
  double range = 0;
  if (!zone_impl::ZoneHeroAlive(ctx_) || (loco != nullptr && loco->MoveGeneration() != pending_.moveGeneration) ||
      !ResolveTarget(pending_.target, pos, range)) {
    pending_ = PendingInteraction{};  // replaced by another order / target gone / dead
    return;
  }
  const Vec2 hero = ctx_.sys.hero->Position();
  if (DistSq(hero, pos) <= range * range) {
    const InteractTarget t = pending_.target;
    pending_ = PendingInteraction{};
    ActOn(t);
    return;
  }
  if (loco == nullptr || loco->Path().empty()) pending_ = PendingInteraction{};  // the walk ended out of range
}

void ZoneRuntime::TickPrompt() {
  const InteractTarget t = zone_impl::ZoneHeroAlive(ctx_) ? FindInteractTarget() : InteractTarget{};
  if (t.kind == prompt_.kind && t.id == prompt_.id && t.key == prompt_.key) {  // key: entity-less targets (entrances)
    prompt_.pos = t.pos;
    return;
  }
  prompt_ = t;
  ctx_.events.Emit(EvInteractPrompt{t.kind, t.id, t.pos});
}

void ZoneRuntime::OnTimer(const Timer& t) {
  switch (static_cast<WorldTimerKind>(t.kind)) {
    case WorldTimerKind::TownPortal: {
      if (t.id != portalTimer_) return;
      portalTimer_ = kNoTimer;
      // 9.4: camera flash, zone_transition SFX, moveTo(dest), arrival log.
      ctx_.events.Emit(EvCameraFlash{zone_impl::kZonePortalFlashColor, zone_impl::kZonePortalFlashMs,
                                     zone_impl::kZonePortalFlashAlpha});
      ctx_.events.Sfx(ctx_.data.Audio().rules.townPortalComplete);
      if (ctx_.sys.locomotion != nullptr) {
        ctx_.sys.locomotion->Teleport(portalDestination_, TeleportReason::TownPortal);
      } else {
        ctx_.sys.hero->SetPosition(portalDestination_);
      }
      // K7: in a sub-dungeon the portal ends on the exit tile (world 9.4), whose trigger then leaves the zone.
      ctx_.events.Log(MakeLoc(PortalToExit() ? "zone.teleport.toSubDungeonEntrance" : "zone.teleport.toCamp"),
                      LogType::System);
      ctx_.events.Emit(EvTownPortal{EvTownPortal::Phase::Completed, ctx_.data.World().constants.townPortalChannelMs,
                                    portalDestination_});
      break;
    }
    case WorldTimerKind::ZoneTransition:
      if (t.id != transitionTimer_) return;
      transitionTimer_ = kNoTimer;
      transitionReady_ = true;
      break;
  }
}

// ---------------------------------------------------------------------------------------------------------------------
// Interaction
// ---------------------------------------------------------------------------------------------------------------------
InteractTarget ZoneRuntime::FindInteractTarget() const {
  InteractTarget best;
  if (map_ == nullptr || ctx_.sys.hero == nullptr) return best;
  const WorldConstants& wc = ctx_.data.World().constants;
  const Vec2 hero = ctx_.sys.hero->Position();
  double bestSq = 0;
  auto consider = [&](InteractKind kind, EntityId id, Vec2 pos, double rangeSq, const std::string& key) {
    const double d = DistSq(hero, pos);
    if (d > rangeSq) return;
    if (best.kind != InteractKind::None && !(d < bestSq)) return;  // ties: lower order, then list order
    best.kind = kind;
    best.id = id;
    best.pos = pos;
    best.key = key;
    bestSq = d;
  };
  if (ctx_.sys.groundLoot != nullptr) {
    for (const GroundItem& g : ctx_.sys.groundLoot->Items()) {
      consider(InteractKind::Loot, g.id, g.pos, wc.lootRadiusSq, g.item.uid);
    }
  }
  for (const NpcPlacement& n : npcs_) {
    if (n.visible) consider(InteractKind::Npc, n.id, n.pos, wc.npcRange * wc.npcRange, n.npcId);
  }
  // 7.4 order 4: sub-dungeon entrances (no entity: the key is the entrance id) - a sealed one (K1) or one that leads
  // into a hand-authored sub-dungeon (K7).
  for (const SubDungeonEntranceDef& e : map_->subDungeonEntrances) {
    if (!e.sealed && zone_impl::ZoneEnterable(ctx_.data, e) == nullptr) continue;
    consider(InteractKind::SubDungeon, kNoEntity, e.pos.Center(), zone_impl::kZoneSubDungeonRangeSq, e.id);
  }
  if (ctx_.sys.lore != nullptr) {
    for (const HiddenRewardProp& p : ctx_.sys.lore->HiddenRewards()) {
      consider(InteractKind::HiddenReward, p.id, p.pos, wc.hiddenChestRadiusSq, p.areaId);
    }
  }
  if (ctx_.sys.randomEvents != nullptr) {
    for (const ActiveRandomEvent& e : ctx_.sys.randomEvents->Active()) {
      if (e.type != RandomEventType::EnvironmentalPuzzle || e.resolved || e.prop == kNoEntity) continue;
      consider(InteractKind::EventPuzzle, e.prop, e.propPos, wc.puzzleRadiusSq, std::string(EnumName(e.type)));
    }
  }
  if (ctx_.sys.breach != nullptr && !ctx_.sys.breach->IsActive()) {
    const double breachR = ctx_.data.BreachIncursions().interactRangeTiles;
    const double breachRSq = breachR * breachR;
    for (const BreachFissure& f : ctx_.sys.breach->Fissures()) {
      if (f.sealed || f.active) continue;
      consider(InteractKind::BreachFissure, f.entityId, f.pos, breachRSq, std::to_string(f.fissureId));
    }
  }
  // M4.2: Active wild shrines within 2.6 tiles.
  for (const WorldShrine& s : shrines_) {
    if (s.activated) continue;
    const char* key = s.kind == WorldShrineKind::Fury      ? "shrine_fury"
                    : s.kind == WorldShrineKind::Haste     ? "shrine_haste"
                    : s.kind == WorldShrineKind::Fortune   ? "shrine_fortune"
                                                           : "shrine_sanctuary";
    consider(InteractKind::WorldShrine, s.id, s.pos, 2.6 * 2.6, key);
  }
  return best;
}

bool ZoneRuntime::ActOn(const InteractTarget& t) {
  switch (t.kind) {
    case InteractKind::Loot:
      return ctx_.sys.groundLoot != nullptr && ctx_.sys.groundLoot->TryPickUp(t.id);
    case InteractKind::Npc: {
      const NpcPlacement* n = FindNpcEntity(t.id);
      if (n == nullptr || ctx_.sys.questWorld == nullptr) return false;
      const std::string npcId = n->npcId;
      ctx_.sys.questWorld->InteractNpc(npcId);
      return true;
    }
    case InteractKind::HiddenReward:
      return ctx_.sys.lore != nullptr && ctx_.sys.lore->ClaimHiddenReward(t.id);
    case InteractKind::EventPuzzle:
      return ctx_.sys.randomEvents != nullptr && ctx_.sys.randomEvents->InteractProp(t.id);
    case InteractKind::SubDungeon: {
      const SubDungeonEntranceDef* e = zone_impl::ZoneUsableEntrance(ctx_.data, map_, t.key);
      if (e == nullptr) return false;
      if (e->sealed) {
        // K1: a sealed entrance only says why it is closed (toast + log); no zone change, no other side effect.
        ctx_.events.Emit(EvBanner{BannerKind::Toast, MakeLoc(e->sealedTextKey), LocText{}});
        ctx_.events.Log(MakeLoc(e->sealedTextKey), LogType::System);
        return true;
      }
      // M1 FTUE guard (data-driven, no chapter ids): prevent a brand-new Lv1-3 hero with 0 turned-in quests from
      // stumbling into a Lv5+ sub-dungeon right outside spawn.
      if (const SubDungeonDef* sd = zone_impl::ZoneEnterable(ctx_.data, *e);
          sd != nullptr && sd->levelMin >= 5 && ctx_.sys.hero != nullptr &&
          ctx_.sys.hero->Level() < sd->levelMin - 1 &&
          (ctx_.sys.quests == nullptr || ctx_.sys.quests->TurnedInIds().empty())) {
        ctx_.events.Emit(EvBanner{BannerKind::Toast, MakeLoc("zone.subDungeon.pitTooEarly"), LocText{}});
        ctx_.events.Log(MakeLoc("zone.subDungeon.pitTooEarly"), LogType::System);
        return true;
      }
      return EnterSubDungeon(*e);
    }
    case InteractKind::BreachFissure:
      return ctx_.sys.breach != nullptr && ctx_.sys.breach->TriggerByEntity(t.id);
    case InteractKind::WorldShrine:
      return ActivateShrine(t.id);
    default:
      return false;
  }
}

// K7 (world 16 "Sub-dungeons: entered from subDungeonEntrances"; implementation-plan.md 3 K7): the visit is noted in
// the session (the entrance to come back to), the web's enter line is logged and the zone changes like any other
// (RequestZoneChange: autosave in the parent, fade, exit + entry sequences). The entry sequence (SimZone) completes
// the visit and fires zone_entered.
bool ZoneRuntime::EnterSubDungeon(const SubDungeonEntranceDef& e) {
  const SubDungeonDef* sd = zone_impl::ZoneEnterable(ctx_.data, e);
  if (sd == nullptr || map_ == nullptr || ctx_.session.transitioning) return false;
  SubDungeonVisit visit;
  visit.subDungeonId = sd->id;
  visit.parentZone = map_->id;
  visit.entranceId = e.id;
  visit.entrancePos = e.pos;
  visit.returnPos = sd->returnPos;
  ctx_.session.subDungeon = std::move(visit);
  if (ctx_.sys.locomotion != nullptr) ctx_.sys.locomotion->Stop();
  if (ctx_.sys.combat != nullptr) ctx_.sys.combat->ClearAttackTarget();
  ctx_.events.Log(MakeLoc("zone.subDungeon.enter", {KeyArg("name", sd->nameKey)}), LogType::System);
  RequestZoneChange(sd->id, sd->playerStart.Center());
  return true;
}

bool ZoneRuntime::ActOrWalk(const InteractTarget& t) {
  Vec2 pos;
  double range = 0;
  if (!ResolveTarget(t, pos, range)) return false;
  const Vec2 hero = ctx_.sys.hero->Position();
  if (DistSq(hero, pos) <= range * range) return ActOn(t);
  HeroLocomotion* loco = ctx_.sys.locomotion;
  if (loco == nullptr || !ctx_.data.World().constants.walkThenAct) return false;
  if (!loco->MoveTo(pos, range)) return false;
  pending_.active = true;
  pending_.target = t;
  pending_.target.pos = pos;
  pending_.range = range;
  pending_.moveGeneration = loco->MoveGeneration();
  return true;
}

bool ZoneRuntime::Interact() {
  if (map_ == nullptr || !zone_impl::ZoneHeroAlive(ctx_)) return false;
  const InteractTarget t = FindInteractTarget();
  if (t.kind == InteractKind::None) return false;  // nothing in range: no-op, no log
  return ActOn(t);
}

bool ZoneRuntime::InteractWith(EntityId target) {
  if (map_ == nullptr || target == kNoEntity || !zone_impl::ZoneHeroAlive(ctx_)) return false;
  InteractTarget t;
  t.id = target;
  if (ctx_.sys.groundLoot != nullptr && ctx_.sys.groundLoot->Find(target) != nullptr) {
    t.kind = InteractKind::Loot;
  } else if (FindNpcEntity(target) != nullptr) {
    t.kind = InteractKind::Npc;
  } else if (ctx_.sys.lore != nullptr && ctx_.sys.lore->FindHiddenReward(target) != nullptr) {
    t.kind = InteractKind::HiddenReward;
  } else if (ctx_.sys.randomEvents != nullptr && ctx_.sys.randomEvents->FindByProp(target) != nullptr) {
    t.kind = InteractKind::EventPuzzle;  // event props (puzzle, merchant) share the 2-tile prop range
  } else if (ctx_.sys.breach != nullptr && ctx_.sys.breach->FindByEntity(target) != nullptr) {
    t.kind = InteractKind::BreachFissure;
  } else if (FindShrine(target) != nullptr) {
    t.kind = InteractKind::WorldShrine;
  } else {
    return false;
  }
  return ActOrWalk(t);
}

void ZoneRuntime::OnPointerPress(Vec2 tile, PointerButton button, int32_t pointerId) {
  using namespace zone_impl;
  if (map_ == nullptr) return;
  if (ctx_.sys.story != nullptr && ctx_.sys.story->IsCinematic()) return;  // row 0
  if (button == PointerButton::Secondary) {                                // row 2 (before the dead check)
    UseTownPortal();
    return;
  }
  if (!ZoneHeroAlive(ctx_)) return;  // row 3
  pending_ = PendingInteraction{};
  auto inBox = [&tile](Vec2 p) {
    return std::fabs(p.x - tile.x) < kZoneClickBox && std::fabs(p.y - tile.y) < kZoneClickBox;
  };
  // row 4: loot (first in drop order); Q22: an out-of-range drop is walked to and picked up on arrival.
  if (ctx_.sys.groundLoot != nullptr) {
    const EntityId drop = ctx_.sys.groundLoot->LootAt(tile);
    if (drop != kNoEntity) {
      InteractTarget t;
      t.kind = InteractKind::Loot;
      t.id = drop;
      ActOrWalk(t);
      return;
    }
  }
  // row 5: nearest NPC with distSq(npc, tile) < 3.24; W5 / Q6: far NPCs are walked to and talked to on arrival.
  {
    const double pickSq = ctx_.data.World().constants.npcPickRadiusSq;
    const NpcPlacement* nearest = nullptr;
    double nearestSq = 0;
    for (const NpcPlacement& n : npcs_) {
      if (!n.visible) continue;  // K6
      const double d = DistSq(n.pos, tile);
      if (d < pickSq && (nearest == nullptr || d < nearestSq)) {
        nearest = &n;
        nearestSq = d;
      }
    }
    if (nearest != nullptr) {
      InteractTarget t;
      t.kind = InteractKind::Npc;
      t.id = nearest->id;
      if (ActOrWalk(t)) return;
    }
  }
  // rows 6 and 8 (Ember Tower, labyrinth portal) are later milestones.
  // row 7: a sub-dungeon entrance within the 1.5 box (W8: walk within 3 tiles, then K1 a sealed one's toast, K7 the
  // way in). An unsealed entrance of a generated sub-dungeon is inert.
  for (const SubDungeonEntranceDef& e : map_->subDungeonEntrances) {
    if (!inBox(e.pos.Center()) || (!e.sealed && ZoneEnterable(ctx_.data, e) == nullptr)) continue;
    InteractTarget t;
    t.kind = InteractKind::SubDungeon;
    t.pos = e.pos.Center();
    t.key = e.id;
    if (ActOrWalk(t)) return;
    break;
  }
  // row 9: hidden-area reward within the 1.5 box (W8: walk then collect).
  if (ctx_.sys.lore != nullptr) {
    for (const HiddenRewardProp& p : ctx_.sys.lore->HiddenRewards()) {
      if (!inBox(p.pos)) continue;
      InteractTarget t;
      t.kind = InteractKind::HiddenReward;
      t.id = p.id;
      if (ActOrWalk(t)) return;
      break;
    }
  }
  // Random-event props (puzzle device, wandering merchant): a web click on the prop sprite (13.3).
  if (ctx_.sys.randomEvents != nullptr) {
    for (const ActiveRandomEvent& e : ctx_.sys.randomEvents->Active()) {
      if (e.prop == kNoEntity || !inBox(e.propPos)) continue;
      if (e.type != RandomEventType::EnvironmentalPuzzle && e.type != RandomEventType::WanderingMerchant) continue;
      if (e.resolved && e.type == RandomEventType::EnvironmentalPuzzle) continue;
      InteractTarget t;
      t.kind = InteractKind::EventPuzzle;
      t.id = e.prop;
      if (ActOrWalk(t)) return;
      break;
    }
  }
  // Wave 3: dormant Breach Fissure click -> walk-then-open.
  if (ctx_.sys.breach != nullptr && !ctx_.sys.breach->IsActive()) {
    for (const BreachFissure& f : ctx_.sys.breach->Fissures()) {
      if (f.sealed || f.active || !inBox(f.pos)) continue;
      InteractTarget t;
      t.kind = InteractKind::BreachFissure;
      t.id = f.entityId;
      t.pos = f.pos;
      t.key = std::to_string(f.fissureId);
      if (ActOrWalk(t)) return;
      break;
    }
  }
  // M4.2: Wild World Shrine click -> walk-then-activate.
  for (const WorldShrine& s : shrines_) {
    if (s.activated || !inBox(s.pos)) continue;
    InteractTarget t;
    t.kind = InteractKind::WorldShrine;
    t.id = s.id;
    t.pos = s.pos;
    if (ActOrWalk(t)) return;
    break;
  }
  // row 10: living monster in the box -> attack lock + approach to attack range (C7).
  if (ctx_.sys.monsters != nullptr) {
    const EntityId m = ctx_.sys.monsters->MonsterAtTile(tile);
    if (m != kNoEntity) {
      if (ctx_.sys.combat != nullptr) ctx_.sys.combat->SetAttackTarget(m, true);
      return;
    }
  }
  // row 11: exit in the box -> W6 / W8: walk to its inner tile; the proximity trigger fires on arrival.
  for (const ExitState& e : exits_) {
    if (!inBox(e.def.pos.Center())) continue;
    if (ctx_.sys.locomotion != nullptr) {
      const TilePos inner = ZoneExitInner(e.def, grid_.Cols(), grid_.Rows());
      if (ctx_.sys.locomotion->MoveTo(inner.Center()) && ctx_.sys.combat != nullptr) {
        ctx_.sys.combat->ClearAttackTarget();
      }
    }
    return;
  }
  // row 12: ground -> path; always start hold-to-move with continuous world goal for silky ARPG steering.
  const TilePos t = RoundToTile(tile);
  if (!grid_.InBounds(t.col, t.row)) return;
  HeroLocomotion* loco = ctx_.sys.locomotion;
  if (loco == nullptr) return;
  if (loco->MoveTo(tile) && ctx_.sys.combat != nullptr) ctx_.sys.combat->ClearAttackTarget();
  loco->BeginHold(pointerId, t, tile);
}

// ---------------------------------------------------------------------------------------------------------------------
// Town portal (9.4 + W3)
// ---------------------------------------------------------------------------------------------------------------------
// K7 (world 9.4 "in sub-dungeon: dest = exits[0]"): a sub-dungeon has no camp; its portal leads to its exit tile.
bool ZoneRuntime::PortalToExit() const {
  return map_ != nullptr && map_->camps.empty() && !exits_.empty() &&
         ctx_.data.World().FindSubDungeon(map_->id) != nullptr;
}

PortalRefusal ZoneRuntime::CanUseTownPortal() const {
  if (!zone_impl::ZoneHeroAlive(ctx_)) return PortalRefusal::Dead;
  if (IsPortaling() || ctx_.session.transitioning) return PortalRefusal::Busy;
  if (PortalToExit()) {
    // 9.4: refused within 3 tiles of the exit (AlreadyAtCamp is the refusal's "already there"; the line differs).
    const Vec2 exit = exits_[0].def.pos.Center();
    return DistSq(ctx_.sys.hero->Position(), exit) < zone_impl::kZonePortalExitNearSq ? PortalRefusal::AlreadyAtCamp
                                                                                       : PortalRefusal::None;
  }
  if (map_ == nullptr || map_->camps.empty()) return PortalRefusal::NoDestination;
  const Vec2 hero = ctx_.sys.hero->Position();
  const Vec2 dest = NearestCamp(hero);
  const double r = SafeZoneRadius();
  if (DistSq(hero, dest) < r * r) return PortalRefusal::AlreadyAtCamp;
  return PortalRefusal::None;
}

bool ZoneRuntime::UseTownPortal() {
  const PortalRefusal refusal = CanUseTownPortal();
  const bool toExit = PortalToExit();
  if (refusal == PortalRefusal::AlreadyAtCamp) {
    ctx_.events.Log(MakeLoc(toExit ? "zone.teleport.alreadyAtExit" : "zone.teleport.alreadyAtCamp"), LogType::System);
    return false;
  }
  if (refusal != PortalRefusal::None) return false;
  // W3: the nearest camp of the zone; K7: a sub-dungeon's exit tile.
  portalDestination_ = toExit ? exits_[0].def.pos.Center() : NearestCamp(ctx_.sys.hero->Position());
  if (ctx_.sys.locomotion != nullptr) ctx_.sys.locomotion->Stop();
  if (ctx_.sys.combat != nullptr) ctx_.sys.combat->ClearAttackTarget();
  pending_ = PendingInteraction{};
  ctx_.events.Log(MakeLoc("zone.teleport.opening"), LogType::System);
  const double channel = ctx_.data.World().constants.townPortalChannelMs;
  portalStartMs_ = ctx_.Now();
  portalTimer_ = ctx_.timers.Schedule(ctx_.Now() + channel, TimerOwner::World,
                                      static_cast<uint16_t>(WorldTimerKind::TownPortal));
  ctx_.events.Emit(EvTownPortal{EvTownPortal::Phase::Started, channel, portalDestination_});
  return true;
}

void ZoneRuntime::OnHeroMoveInput() {
  if (ctx_.data.World().constants.townPortalCancelOnMove) CancelTownPortal();
}

void ZoneRuntime::CancelTownPortal() {
  if (portalTimer_ == kNoTimer) return;
  ctx_.timers.Cancel(portalTimer_);
  portalTimer_ = kNoTimer;
  ctx_.events.Emit(EvTownPortal{EvTownPortal::Phase::Cancelled, ctx_.data.World().constants.townPortalChannelMs,
                                portalDestination_});
}

// ---------------------------------------------------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------------------------------------------------
const std::string& ZoneRuntime::MapId() const {
  static const std::string kEmpty;
  return map_ != nullptr ? map_->id : kEmpty;
}

const NpcPlacement* ZoneRuntime::FindNpc(std::string_view npcId) const {
  for (const NpcPlacement& n : npcs_) {
    if (n.visible && n.npcId == npcId) return &n;
  }
  return nullptr;
}

const NpcPlacement* ZoneRuntime::FindNpcEntity(EntityId id) const {
  for (const NpcPlacement& n : npcs_) {
    if (n.visible && n.id == id) return &n;
  }
  return nullptr;
}

bool ZoneRuntime::IsNpcHidden(std::string_view npcId) const {
  bool placed = false;
  for (const NpcPlacement& n : npcs_) {
    if (n.npcId != npcId) continue;
    if (n.visible) return false;
    placed = true;
  }
  return placed;
}

double ZoneRuntime::SafeZoneRadius() const {
  return map_ != nullptr ? map_->safeZoneRadiusEffective : ctx_.data.World().constants.safeZoneRadiusDefault;
}

bool ZoneRuntime::InSafeZone(Vec2 p) const { return NearSafeZone(p, 0.0); }

bool ZoneRuntime::NearSafeZone(Vec2 p, double margin) const {
  if (map_ == nullptr) return false;
  const double r = SafeZoneRadius() + (margin > 0 ? margin : 0.0);
  for (const MapCampDef& c : map_->camps) {
    if (DistSq(p, Vec2(c.pos.col, c.pos.row)) < r * r) return true;
  }
  return false;
}

bool ZoneRuntime::NearCampfire(Vec2 p) const {
  if (map_ == nullptr) return false;
  const double r = ctx_.data.World().constants.campfireRadiusTiles;
  for (const MapCampDef& c : map_->camps) {
    if (DistSq(p, Vec2(c.pos.col, c.pos.row)) <= r * r) return true;
  }
  return false;
}

Vec2 ZoneRuntime::CampPosition(int32_t index) const {
  if (map_ == nullptr) return Vec2(3, 3);
  if (index >= 0 && static_cast<size_t>(index) < map_->camps.size()) {
    const TilePos c = map_->camps[static_cast<size_t>(index)].pos;
    return Vec2(c.col, c.row);
  }
  return Vec2(map_->playerStart.col, map_->playerStart.row);
}

Vec2 ZoneRuntime::NearestCamp(Vec2 p) const {
  if (map_ == nullptr || map_->camps.empty()) return CampPosition(0);
  size_t best = 0;
  double bestSq = 0;
  for (size_t i = 0; i < map_->camps.size(); ++i) {
    const double d = DistSq(p, map_->camps[i].pos.Center());
    if (i == 0 || d < bestSq) {  // first wins ties
      best = i;
      bestSq = d;
    }
  }
  return map_->camps[best].pos.Center();
}

bool ZoneRuntime::NearestWalkableCamp(Vec2 p, Vec2& out) const {
  if (map_ == nullptr) return false;
  std::vector<TilePos> camps;
  for (const MapCampDef& c : map_->camps) camps.push_back(c.pos);
  TilePos tile;
  const ZoneGrid& g = grid_;
  if (!FindNearestWalkablePosition(p.x, p.y, [&g](int32_t c, int32_t r) { return g.Walkable(c, r); }, g.Cols(),
                                   g.Rows(), camps, tile)) {
    return false;
  }
  out = tile.Center();
  return true;
}

void ZoneRuntime::FillSnapshot(Snapshot& out) const {
  if (map_ == nullptr) {
    out.npcs.clear();
    return;
  }
  out.zone.mapId = map_->id;
  out.zone.nameKey = map_->nameKey;
  out.zone.cols = map_->cols;
  out.zone.rows = map_->rows;
  out.zone.theme = map_->theme;
  out.zone.levelMin = map_->levelMin;
  out.zone.levelMax = map_->levelMax;
  out.zone.safeZoneRadius = SafeZoneRadius();
  out.zone.camps.clear();
  for (const MapCampDef& c : map_->camps) out.zone.camps.emplace_back(c.pos.col, c.pos.row);
  out.zone.grid = &grid_;
  // Views reused in place (ClearDynamic keeps them): no per-frame string allocations. K6: hidden NPCs have none.
  size_t shown = 0;
  for (const NpcPlacement& n : npcs_) shown += n.visible ? 1 : 0;
  out.npcs.resize(shown);
  size_t i = 0;
  for (const NpcPlacement& n : npcs_) {
    if (!n.visible) continue;
    NpcView& v = out.npcs[i++];
    v.id = n.id;
    v.npcId = n.npcId;
    const NpcDef* def = ctx_.data.FindNpc(n.npcId);
    v.artId = def != nullptr && !def->spriteId.empty() ? def->spriteId : n.npcId;
    v.pos = n.pos;
    v.facing = n.facing;
    v.marker = NpcMarker::None;
    v.heroNear = false;
    v.talking = false;
  }
  for (const ExitState& e : exits_) {
    WorldMarkerView v;
    v.kind = MarkerKind::Exit;
    v.pos = Vec2(e.def.pos.col, e.def.pos.row);
    v.key = e.def.targetMap;
    v.sealed = e.sealed;
    v.armed = e.armed;
    out.markers.push_back(std::move(v));
  }
  // K7: the zone's sub-dungeon entrances (static markers) and the sub-dungeon the hero is in.
  const WorldTables& world = ctx_.data.World();
  for (const SubDungeonEntranceDef& e : map_->subDungeonEntrances) {
    WorldMarkerView v;
    v.kind = MarkerKind::SubDungeonEntrance;
    v.pos = e.pos.Center();
    v.key = e.id;
    v.sealed = e.sealed;
    v.target = e.targetSubDungeon;
    const SubDungeonDef* target = world.FindSubDungeon(e.targetSubDungeon);
    v.enterable = zone_impl::ZoneEnterable(ctx_.data, e) != nullptr;
    v.cleansed = target != nullptr && !target->cleansedFlag.empty() && ctx_.session.HasFlag(target->cleansedFlag);
    out.markers.push_back(std::move(v));
  }
  SubDungeonView& sub = out.zone.subDungeon;
  sub = SubDungeonView{};
  if (const SubDungeonDef* sd = world.FindSubDungeon(map_->id)) {
    const SubDungeonVisit& visit = ctx_.session.subDungeon;
    const bool noted = visit.subDungeonId == sd->id;
    sub.inside = true;
    sub.id = sd->id;
    sub.parentZone = sd->parentZone;
    if (const MapDef* parent = world.FindMapProper(sd->parentZone)) sub.parentNameKey = parent->nameKey;
    sub.entranceId = noted ? visit.entranceId : std::string();
    sub.entrancePos = noted ? visit.entrancePos.Center() : sd->returnPos.Center();
    sub.returnPos = sd->returnPos.Center();
    sub.exitPos = sd->exitPos.Center();
    sub.miniBossId = sd->miniBossId;
    sub.cleansedFlag = sd->cleansedFlag;
    sub.cleansed = !sd->cleansedFlag.empty() && ctx_.session.HasFlag(sd->cleansedFlag);
    if (const MonsterSystem* monsters = ctx_.sys.monsters) {
      sub.guardianAlive = monsters->GuardianAlive();
      sub.hostiles = monsters->AliveCount();
    }
  }
  out.prompt.kind = prompt_.kind;
  out.prompt.id = prompt_.id;
  out.prompt.pos = prompt_.pos;
  out.hero.portaling = IsPortaling();
  const double channel = ctx_.data.World().constants.townPortalChannelMs;
  out.hero.portalProgress =
      IsPortaling() && channel > 0 ? Clamp((ctx_.Now() - portalStartMs_) / channel, 0.0, 1.0) : 0.0;
  out.hero.portalRefusal = CanUseTownPortal();
  out.props.reserve(props_.size());
  for (const DestructibleProp& p : props_) {
    DestructiblePropView v;
    v.id = p.id;
    v.kind = p.kind;
    v.pos = p.pos;
    v.hp = p.hp;
    v.maxHp = p.maxHp;
    v.radius = p.radius;
    v.destroyed = p.destroyed;
    v.blocksWalk = p.blocksWalk;
    out.props.push_back(v);
  }
  // M4.2: Active wild shrines exported as WorldMarkerView::WorldShrine.
  for (const WorldShrine& s : shrines_) {
    if (s.activated) continue;
    WorldMarkerView m;
    m.id = s.id;
    m.kind = MarkerKind::WorldShrine;
    m.pos = s.pos;
    m.key = s.kind == WorldShrineKind::Fury      ? "shrine_fury"
          : s.kind == WorldShrineKind::Haste     ? "shrine_haste"
          : s.kind == WorldShrineKind::Fortune   ? "shrine_fortune"
                                                 : "shrine_sanctuary";
    m.armed = true;
    out.markers.push_back(std::move(m));
  }
}

const WorldShrine* ZoneRuntime::FindShrine(EntityId id) const {
  for (const WorldShrine& s : shrines_) {
    if (s.id == id) return &s;
  }
  return nullptr;
}

bool ZoneRuntime::ActivateShrine(EntityId id) {
  Hero* hero = ctx_.sys.hero;
  if (hero == nullptr || hero->Life() != HeroLife::Alive) return false;
  for (WorldShrine& s : shrines_) {
    if (s.id != id || s.activated) continue;
    s.activated = true;
    const double now = ctx_.Now();
    const char* keyPrefix = "world.shrine.sanctuary";
    uint32_t flashColor = 0x60d8ff;
    switch (s.kind) {
      case WorldShrineKind::Fury: {
        keyPrefix = "world.shrine.fury";
        flashColor = 0xff5a28;
        ActiveBuff b;
        b.stat = BuffStat::DamageBonus;
        b.value = 0.35;
        b.durationMs = 30000.0;
        b.startMs = now;
        hero->Buffs().Add(b);
        break;
      }
      case WorldShrineKind::Haste: {
        keyPrefix = "world.shrine.haste";
        flashColor = 0xffe066;
        ActiveBuff a;
        a.stat = BuffStat::AttackSpeed;
        a.value = 0.30;
        a.durationMs = 30000.0;
        a.startMs = now;
        hero->Buffs().Add(a);
        ActiveBuff mv;
        mv.stat = BuffStat::MoveSpeed;
        mv.value = 0.25;
        mv.durationMs = 30000.0;
        mv.startMs = now;
        hero->Buffs().Add(mv);
        break;
      }
      case WorldShrineKind::Fortune: {
        keyPrefix = "world.shrine.fortune";
        flashColor = 0xf5c542;
        ActiveBuff cr;
        cr.stat = BuffStat::CritBonus;
        cr.value = 0.25;
        cr.durationMs = 45000.0;
        cr.startMs = now;
        hero->Buffs().Add(cr);
        if (ctx_.sys.rewards != nullptr) {
          ctx_.sys.rewards->ChangeGold(150, GoldReason::RandomEvent);
        }
        break;
      }
      case WorldShrineKind::Sanctuary: {
        keyPrefix = "world.shrine.sanctuary";
        flashColor = 0x60d8ff;
        hero->Heal(hero->MaxHp());
        hero->RestoreMana(hero->MaxMana());
        ActiveBuff dr;
        dr.stat = BuffStat::DamageReduction;
        dr.value = 0.40;
        dr.durationMs = 20000.0;
        dr.startMs = now;
        hero->Buffs().Add(dr);
        break;
      }
    }
    const std::string titleKey = std::string(keyPrefix) + ".name";
    const std::string descKey = std::string(keyPrefix) + ".desc";
    ctx_.events.Emit(EvCameraFlash{flashColor, 260.0, 0.35});
    ctx_.events.Sfx(SfxId::LevelUp, true, s.pos, s.id);
    ctx_.events.Emit(EvBanner{BannerKind::Toast, MakeLoc(titleKey), MakeLoc(descKey)});
    ctx_.events.Log(MakeLoc(descKey), LogType::System);
    return true;
  }
  return false;
}

bool ZoneRuntime::Walkable(int32_t col, int32_t row) const {
  if (!grid_.Walkable(col, row)) return false;
  for (const DestructibleProp& p : props_) {
    if (!p.destroyed && p.blocksWalk) {
      const TilePos pt = RoundToTile(p.pos);
      if (pt.col == col && pt.row == row) return false;
    }
  }
  return true;
}

const DestructibleProp* ZoneRuntime::FindProp(EntityId id) const {
  for (const DestructibleProp& p : props_) {
    if (p.id == id) return &p;
  }
  return nullptr;
}

EntityId ZoneRuntime::SpawnDestructibleProp(DestructiblePropKind kind, Vec2 pos, double maxHp, bool blocksWalk) {
  DestructibleProp p;
  p.id = nextPropId_++;
  p.kind = kind;
  p.pos = pos;
  if (maxHp > 0.0) {
    p.maxHp = maxHp;
  } else {
    switch (kind) {
      case DestructiblePropKind::TarBarrel: p.maxHp = 20.0; break;
      case DestructiblePropKind::Urn: p.maxHp = 15.0; break;
      case DestructiblePropKind::Crate: p.maxHp = 25.0; break;
      case DestructiblePropKind::Barrel: p.maxHp = 25.0; break;
      case DestructiblePropKind::BoneCairn: p.maxHp = 35.0; break;
      case DestructiblePropKind::Barricade: p.maxHp = 50.0; break;
    }
  }
  p.hp = p.maxHp;
  p.radius = kind == DestructiblePropKind::Barricade ? 0.65 : 0.5;
  p.destroyed = false;
  p.blocksWalk = blocksWalk;
  props_.push_back(p);
  return p.id;
}

bool ZoneRuntime::DamageProp(EntityId id, double damage, Vec2 impulseDir, bool& outDestroyed, bool& outExploded,
                             Vec2& outPos) {
  outDestroyed = false;
  outExploded = false;
  if (!(damage > 0.0)) return false;
  for (DestructibleProp& p : props_) {
    if (p.id != id || p.destroyed) continue;
    p.hp = (std::max)(0.0, p.hp - damage);
    outPos = p.pos;
    if (p.hp <= 0.0) {
      p.destroyed = true;
      outDestroyed = true;
      outExploded = p.kind == DestructiblePropKind::TarBarrel;
      const Vec2 dir = impulseDir.LengthSq() > 1e-12 ? impulseDir.Normalized() : Vec2(1.0, 0.0);
      ctx_.events.Emit(EvPropDestroyed{p.id, p.kind, p.pos, dir, outExploded});
      ctx_.events.Sfx(SfxId::HitHeavy, true, p.pos, p.id);
    }
    return true;
  }
  return false;
}

}  // namespace abyss
