// Wave 3: Dynamic Breach Fissure Incursions runtime implementation.
#include "abyss/base/Platform.h"

#include "abyss/world/BreachIncursion.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "abyss/base/I18n.h"
#include "abyss/base/Math.h"
#include "abyss/base/Rng.h"
#include "abyss/base/StrUtil.h"
#include "abyss/combat/Combat.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/items/GroundLoot.h"
#include "abyss/items/Inventory.h"
#include "abyss/items/LootGen.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/pets/Homestead.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/world/Zone.h"

namespace abyss {

namespace {

int32_t SmIntRange(SplitMix64& sm, int32_t lo, int32_t hi) {
  if (hi <= lo) return lo;
  const uint64_t span = static_cast<uint64_t>(hi - lo + 1);
  return lo + static_cast<int32_t>(sm.Next() % span);
}

double SmUnit(SplitMix64& sm) { return static_cast<double>(sm.Next() >> 11) * (1.0 / 9007199254740992.0); }

void AppendChampionAbilities(MonsterDef& def) {
  const auto hasId = [&](std::string_view id) {
    for (const MonsterAbilityDef& a : def.abilities) {
      if (a.id == id) return true;
    }
    return false;
  };

  if (!hasId("breach_herald_slam")) {
    MonsterAbilityDef slam;
    slam.id = "breach_herald_slam";
    slam.kind = AbilityKind::Circle;
    slam.clip = "Attack02";
    slam.hasWindupMs = true;
    slam.windupMs = 950.0;
    slam.cooldownMs = 5500.0;
    slam.initialCooldownMs = 1800.0;
    slam.rangeMin = 0.0;
    slam.hasRangeMax = true;
    slam.rangeMax = 7.0;
    slam.priority = 10;
    slam.aim = AbilityAim::HeroAtWindup;
    slam.hasShape = true;
    slam.shape.kind = AbilityShapeKind::Circle;
    slam.shape.radius = 3.2;
    slam.dmgMul = 1.6;
    slam.hasDamageType = true;
    slam.damageType = DamageType::Fire;
    slam.hazard.present = true;
    slam.hazard.durationMs = 3500.0;
    slam.hazard.tickMs = 700.0;
    slam.hazard.tickDmgMul = 0.25;
    def.abilities.push_back(std::move(slam));
  }

  if (!hasId("breach_herald_storm")) {
    MonsterAbilityDef storm;
    storm.id = "breach_herald_storm";
    storm.kind = AbilityKind::Ring;
    storm.clip = "Cast01";
    storm.hasWindupMs = true;
    storm.windupMs = 1050.0;
    storm.cooldownMs = 7000.0;
    storm.initialCooldownMs = 3800.0;
    storm.rangeMin = 0.0;
    storm.hasRangeMax = true;
    storm.rangeMax = 8.0;
    storm.priority = 8;
    storm.aim = AbilityAim::Self;
    storm.hasShape = true;
    storm.shape.kind = AbilityShapeKind::Ring;
    storm.shape.radius = 5.2;
    storm.shape.innerRadius = 2.0;
    storm.dmgMul = 1.5;
    storm.hasDamageType = true;
    storm.damageType = DamageType::Lightning;
    storm.status.present = true;
    storm.status.type = StatusType::Slow;
    storm.status.chance = 1.0;
    storm.status.ms = 2500.0;
    storm.status.value = 30.0;
    def.abilities.push_back(std::move(storm));
  }
}

}  // namespace

BreachIncursionSystem::BreachIncursionSystem(SimContext& ctx) : ctx_(ctx) {}

void BreachIncursionSystem::ClearActiveState() {
  active_ = false;
  activeFissureId_ = 0;
  activePos_ = Vec2{};
  wave_ = 0;
  wavesCleared_ = 0;
  timeRemainingMs_ = 0.0;
  instabilityPoints_ = 0;
  instabilityTier_ = 1;
  nextHazardPulseMs_ = 0.0;
  hazardToggle_ = false;
  waveMonsters_.clear();
}

void BreachIncursionSystem::OnZoneEnter() {
  ClearActiveState();
  fissures_.clear();
  nextFissureId_ = 1;

  const ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return;
  const std::string& mapId = zone->MapId();
  // Only overworld zones configured in breach_incursions.json spawn natural dormant Breach Fissures.
  if (mapId == ctx_.data.Homestead().towerZoneId || mapId == ctx_.data.Labyrinth2().zoneId ||
      ctx_.data.World().FindSubDungeon(mapId) != nullptr) {
    return;
  }

  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  radius_ = cfg.radiusTiles;
  totalDurationMs_ = cfg.durationMs;
  maxWaves_ = cfg.maxWaves;

  const BreachZoneDef* zdef = cfg.FindZone(mapId);
  if (zdef == nullptr) return;

  for (const TilePos& anchor : zdef->fissures) {
    TilePos verified;
    if (!FindVerifiedOverworldTile(anchor, true, verified)) continue;
    BreachFissure f;
    f.fissureId = nextFissureId_++;
    f.entityId = kBreachFissureEntityBase + static_cast<uint32_t>(f.fissureId);
    f.pos = verified.Center();
    f.active = false;
    f.sealed = false;
    fissures_.push_back(f);
  }
}

void BreachIncursionSystem::OnZoneExit() {
  ClearActiveState();
  fissures_.clear();
  nextFissureId_ = 1;
}

bool BreachIncursionSystem::IsValidOverworldFissureTile(int32_t col, int32_t row, bool checkExistingSpacing) const {
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return false;
  const MapDef& map = zone->Map();
  if (col < 3 || row < 3 || col >= map.cols - 3 || row >= map.rows - 3) return false;
  if (!zone->Walkable(col, row)) return false;

  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  const Vec2 p = TilePos{col, row}.Center();

  // Strictly outside all camps (+ exclusion margin).
  if (zone->NearSafeZone(p, cfg.campExclusionMarginTiles)) return false;

  // Strictly outside boss arenas (story boss, zone mini-boss, breach_rim mood region).
  const double bossR = cfg.bossExclusionRadiusTiles;
  const double bossRSq = bossR * bossR;
  if (const MiniBossEntry* mb = ctx_.data.Monsters().MiniBossFor(map.id)) {
    if (DistSq(p, mb->spawn.Center()) < bossRSq) return false;
  }
  if (const ChapterDef* ch = ctx_.data.FindChapter(map.id)) {
    for (const MapSpawnDef& sp : map.spawns) {
      if (sp.monsterId == ch->storyBossId && DistSq(p, sp.pos.Center()) < bossRSq) return false;
    }
  }
  for (const MapRegionDef& rg : map.regions) {
    if (rg.mood == MapTheme::BreachRim || rg.id == "breach_rim") {
      const double rr = rg.radius + 2.0;
      if (DistSq(p, rg.center.Center()) < rr * rr) return false;
    }
  }

  // Keep distinct fissures well separated so two storms never overlap.
  if (checkExistingSpacing) {
    const double minSepSq = 12.0 * 12.0;
    for (const BreachFissure& ex : fissures_) {
      if (DistSq(p, ex.pos) < minSepSq) return false;
    }
  }
  return true;
}

bool BreachIncursionSystem::FindVerifiedOverworldTile(TilePos preferred, bool checkExistingSpacing,
                                                      TilePos& out) const {
  if (IsValidOverworldFissureTile(preferred.col, preferred.row, checkExistingSpacing)) {
    out = preferred;
    return true;
  }
  for (int32_t r = 1; r <= 20; ++r) {
    for (int32_t dr = -r; dr <= r; ++dr) {
      for (int32_t dc = -r; dc <= r; ++dc) {
        if (std::abs(dc) != r && std::abs(dr) != r) continue;
        const int32_t c = preferred.col + dc;
        const int32_t rw = preferred.row + dr;
        if (IsValidOverworldFissureTile(c, rw, checkExistingSpacing)) {
          out = TilePos{c, rw};
          return true;
        }
      }
    }
  }
  return false;
}

bool BreachIncursionSystem::FindWalkableTileNear(Vec2 center, double minRadius, double maxRadius, uint64_t seed,
                                                 TilePos& out) const {
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return false;
  const MapDef& map = zone->Map();
  SplitMix64 sm(seed);
  for (int32_t tries = 0; tries < 24; ++tries) {
    const double angle = SmUnit(sm) * 2.0 * kPi;
    const double dist = minRadius + SmUnit(sm) * (std::max)(0.0, maxRadius - minRadius);
    const int32_t c = std::clamp(JsRoundInt(center.x + DetCos(angle) * dist), 2, map.cols - 3);
    const int32_t r = std::clamp(JsRoundInt(center.y + DetSin(angle) * dist), 2, map.rows - 3);
    if (zone->Walkable(c, r) && !zone->InSafeZone(TilePos{c, r}.Center())) {
      out = TilePos{c, r};
      return true;
    }
  }
  // Deterministic spiral fallback around center.
  const TilePos base = RoundToTile(center);
  for (int32_t rad = 1; rad <= 8; ++rad) {
    for (int32_t dr = -rad; dr <= rad; ++dr) {
      for (int32_t dc = -rad; dc <= rad; ++dc) {
        const int32_t c = std::clamp(base.col + dc, 2, map.cols - 3);
        const int32_t r = std::clamp(base.row + dr, 2, map.rows - 3);
        if (zone->Walkable(c, r)) {
          out = TilePos{c, r};
          return true;
        }
      }
    }
  }
  out = base;
  return zone->Walkable(base.col, base.row);
}

const BreachFissure* BreachIncursionSystem::FindFissure(int32_t fissureId) const {
  for (const BreachFissure& f : fissures_) {
    if (f.fissureId == fissureId) return &f;
  }
  return nullptr;
}

BreachFissure* BreachIncursionSystem::FindFissureMutable(int32_t fissureId) {
  for (BreachFissure& f : fissures_) {
    if (f.fissureId == fissureId) return &f;
  }
  return nullptr;
}

const BreachFissure* BreachIncursionSystem::FindByEntity(EntityId entityId) const {
  if (entityId == kNoEntity) return nullptr;
  for (const BreachFissure& f : fissures_) {
    if (f.entityId == entityId) return &f;
  }
  return nullptr;
}

int32_t BreachIncursionSystem::SpawnDebugFissure(bool hasPos, Vec2 requestedPos) {
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone() || ctx_.sys.hero == nullptr) return 0;

  Vec2 desired = requestedPos;
  if (!hasPos) {
    const Vec2 facing = ctx_.sys.hero->Facing().LengthSq() > 1e-6 ? ctx_.sys.hero->Facing().Normalized() : Vec2(1, 0);
    desired = ctx_.sys.hero->Position() + facing * 2.0;
  }
  TilePos chosen = RoundToTile(desired);
  if (!zone->Walkable(chosen.col, chosen.row)) {
    bool found = false;
    const MapDef& map = zone->Map();
    for (int32_t rad = 1; rad <= 12 && !found; ++rad) {
      for (int32_t dr = -rad; dr <= rad && !found; ++dr) {
        for (int32_t dc = -rad; dc <= rad && !found; ++dc) {
          const int32_t c = std::clamp(chosen.col + dc, 2, map.cols - 3);
          const int32_t r = std::clamp(chosen.row + dr, 2, map.rows - 3);
          if (zone->Walkable(c, r)) {
            chosen = TilePos{c, r};
            found = true;
          }
        }
      }
    }
    if (!found) return 0;
  }

  BreachFissure f;
  f.fissureId = nextFissureId_++;
  f.entityId = kBreachFissureEntityBase + static_cast<uint32_t>(f.fissureId);
  f.pos = chosen.Center();
  f.active = false;
  f.sealed = false;
  fissures_.push_back(f);
  return f.fissureId;
}

bool BreachIncursionSystem::InteractFissure(int32_t fissureId) {
  if (ctx_.sys.hero == nullptr || ctx_.sys.hero->IsDead()) return false;
  if (active_) {
    ctx_.events.Log(MakeLoc("breach.log.alreadyActive"), LogType::System);
    return false;
  }
  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  const double range = cfg.interactRangeTiles;
  const double rangeSq = range * range;
  const Vec2 heroPos = ctx_.sys.hero->Position();

  const BreachFissure* target = nullptr;
  if (fissureId > 0) {
    target = FindFissure(fissureId);
    if (target == nullptr || target->sealed || target->active) return false;
  } else {
    double bestSq = rangeSq + 1.0;
    for (const BreachFissure& f : fissures_) {
      if (f.sealed || f.active) continue;
      const double dSq = DistSq(heroPos, f.pos);
      if (dSq <= rangeSq && (target == nullptr || dSq < bestSq)) {
        target = &f;
        bestSq = dSq;
      }
    }
    if (target == nullptr) return false;
  }

  if (DistSq(heroPos, target->pos) <= rangeSq) {
    return TriggerFissure(target->fissureId);
  }
  // Out of range: walk-then-act through ZoneRuntime.
  if (ctx_.sys.zone != nullptr) {
    ctx_.events.Log(MakeLoc("breach.log.tooFar"), LogType::System);
    return ctx_.sys.zone->InteractWith(target->entityId);
  }
  return false;
}

bool BreachIncursionSystem::TriggerByEntity(EntityId entityId) {
  const BreachFissure* f = FindByEntity(entityId);
  return f != nullptr ? TriggerFissure(f->fissureId) : false;
}

bool BreachIncursionSystem::TriggerFissure(int32_t fissureId) {
  if (active_ || ctx_.sys.hero == nullptr || ctx_.sys.hero->IsDead() || ctx_.sys.zone == nullptr ||
      !ctx_.sys.zone->HasZone()) {
    return false;
  }
  BreachFissure* f = FindFissureMutable(fissureId);
  if (f == nullptr || f->sealed || f->active) return false;

  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  f->active = true;
  active_ = true;
  activeFissureId_ = f->fissureId;
  activePos_ = f->pos;
  radius_ = cfg.radiusTiles;
  totalDurationMs_ = cfg.durationMs;
  timeRemainingMs_ = cfg.durationMs;
  maxWaves_ = cfg.maxWaves;
  wave_ = 0;
  wavesCleared_ = 0;
  instabilityPoints_ = 0;
  instabilityTier_ = 1;
  nextHazardPulseMs_ = 0.0;
  hazardToggle_ = false;
  waveMonsters_.clear();

  ctx_.events.Emit(EvBreachOpened{activeFissureId_, activePos_, radius_, totalDurationMs_, maxWaves_});
  ctx_.events.Emit(EvBanner{BannerKind::Toast, MakeLoc("breach.banner.opened"), MakeLoc("breach.banner.openedSub")});
  ctx_.events.Log(MakeLoc("breach.log.opened",
                          {{"sec", ToStr(static_cast<int32_t>(std::round(totalDurationMs_ / 1000.0)))},
                           {"waves", ToStr(maxWaves_)}}),
                  LogType::System);

  StartNextWave();
  return true;
}

void BreachIncursionSystem::StartNextWave() {
  if (!active_ || ctx_.sys.monsters == nullptr || ctx_.sys.zone == nullptr || !ctx_.sys.zone->HasZone()) return;
  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  const MapDef& map = ctx_.sys.zone->Map();
  const BreachZoneDef* zdef = cfg.FindZone(map.id);
  if (zdef == nullptr && !cfg.zones.empty()) zdef = &cfg.zones[0];
  if (zdef == nullptr) return;

  ++wave_;
  waveMonsters_.clear();

  const int32_t heroLv = ctx_.sys.hero != nullptr ? ctx_.sys.hero->Level() : map.levelMin;
  const int32_t baseLv = std::clamp(heroLv, map.levelMin, map.levelMax + 2);
  const uint64_t waveSeed = (static_cast<uint64_t>(activeFissureId_) * 0x9E3779B97F4A7C15ull) ^
                            (static_cast<uint64_t>(wave_) * 0xBF58476D1CE4E5B9ull) ^
                            (static_cast<uint64_t>(ctx_.session.totalBreachesSealed + 1) * 0x94D049BB133111EBull) ^
                            ctx_.clock.Steps();
  SplitMix64 sm(waveSeed);

  auto pickNonBossFallback = [&]() -> const MonsterDef* {
    for (const std::vector<std::string>* p : {&zdef->wave2Pool, &zdef->wave1Pool, &zdef->wave3EscortPool}) {
      for (const std::string& id : *p) {
        if (!ctx_.sys.monsters->IsZoneBossMonster(id)) {
          if (const MonsterDef* d = ctx_.data.FindMonster(id)) return d;
        }
      }
    }
    if (const ZoneMonsterList* zl = ctx_.data.Monsters().ZoneList(map.id)) {
      for (const std::string& id : zl->monsterIds) {
        if (!ctx_.sys.monsters->IsZoneBossMonster(id)) {
          if (const MonsterDef* d = ctx_.data.FindMonster(id)) return d;
        }
      }
    }
    return nullptr;
  };

  auto spawnFromPool = [&](const std::vector<std::string>& pool, int32_t count, double hpMul, double dmgMul,
                           int32_t eliteCount, double minR, double maxR) {
    if (pool.empty() || count <= 0) return;
    // Never spawn a chapter/story/final/mini boss as a Breach Incursion wave mob.
    std::vector<std::string_view> safePool;
    safePool.reserve(pool.size());
    for (const std::string& id : pool) {
      if (!ctx_.sys.monsters->IsZoneBossMonster(id)) safePool.emplace_back(id);
    }
    if (safePool.empty()) {
      if (const MonsterDef* fb = pickNonBossFallback()) safePool.emplace_back(fb->id);
    }
    if (safePool.empty()) return;
    for (int32_t i = 0; i < count; ++i) {
      const std::string_view mid =
          safePool[static_cast<size_t>(SmIntRange(sm, 0, static_cast<int32_t>(safePool.size()) - 1))];
      const MonsterDef* base = ctx_.data.FindMonster(mid);
      if (base == nullptr) continue;
      MonsterDef scaled = *base;
      scaled.level = (std::max)(base->level, baseLv + (wave_ - 1));
      const bool isElite = (i < eliteCount);
      scaled.elite = isElite || base->elite;
      scaled.hp = (std::max)(18.0, std::floor(scaled.hp * hpMul * (isElite ? 1.25 : 1.0)));
      scaled.damage = (std::max)(4.0, std::floor(scaled.damage * dmgMul * (isElite ? 1.15 : 1.0)));
      TilePos tile;
      FindWalkableTileNear(activePos_, minR, maxR, sm.Next(), tile);
      MonsterSpawnParams p;
      p.baseDef = &scaled;
      p.alreadyScaled = false;
      p.tile = tile;
      p.role = MonsterRole::BreachWave;
      p.rollAffixes = isElite;
      p.startChasing = true;
      p.visualScale = isElite ? 1.12 : 1.0;
      p.affixZone = map.id;
      const EntityId id = ctx_.sys.monsters->Spawn(p);
      if (id != kNoEntity) {
        if (MonsterInstance* inst = ctx_.sys.monsters->Find(id)) inst->noRespawn = true;
        waveMonsters_.push_back(id);
      }
    }
  };

  if (wave_ == 1) {
    // Wave 1: Breach Vanguard (affixed zone pack).
    spawnFromPool(zdef->wave1Pool, zdef->wave1Count, 1.0, 1.0, 1, 3.0, 6.0);
  } else if (wave_ == 2) {
    // Wave 2: Breach Surge (stronger affixed pack + periodic Breach lightning/fire hazard pulses).
    spawnFromPool(zdef->wave2Pool, zdef->wave2Count, 1.18, 1.12, 2, 3.2, 6.8);
    nextHazardPulseMs_ = ctx_.Now() + (std::min)(1500.0, cfg.wave2HazardIntervalMs);
    if (instabilityTier_ < 2) UpdateInstability(0);  // ensure Wave 2 escalation syncs cleanly
  } else {
    // Wave 3: Breach Herald Champion (scaled elite champion with high Poise + boss-style telegraphed abilities)
    // + vanguard escorts. Never spawn a chapter/story/final/mini boss as the Breach Champion.
    const MonsterDef* champBase =
        ctx_.sys.monsters->IsZoneBossMonster(zdef->championId) ? pickNonBossFallback() : ctx_.data.FindMonster(zdef->championId);
    if (champBase != nullptr) {
      MonsterDef champ = *champBase;
      champ.level = (std::max)(champBase->level + 1, baseLv + 2);
      champ.elite = true;
      champ.hp = (std::max)(80.0, std::floor(champ.hp * 2.4));
      champ.damage = (std::max)(10.0, std::floor(champ.damage * 1.3));
      champ.expReward = std::floor(champ.expReward * 2.2);
      AppendChampionAbilities(champ);

      TilePos tile;
      FindWalkableTileNear(activePos_, 3.0, 5.2, sm.Next(), tile);
      MonsterSpawnParams p;
      p.baseDef = &champ;
      p.alreadyScaled = false;
      p.tile = tile;
      p.role = MonsterRole::BreachWave;
      p.rollAffixes = true;
      p.startChasing = true;
      p.visualScale = 1.35;
      p.affixZone = map.id;
      const EntityId champId = ctx_.sys.monsters->Spawn(p);
      if (champId != kNoEntity) {
        if (MonsterInstance* inst = ctx_.sys.monsters->Find(champId)) {
          inst->noRespawn = true;
          // High Poise champion gauge for rewarding 3A stagger/execution climax.
          inst->maxPoise = (std::max)(std::floor(inst->maxPoise * 2.0), 180.0);
          inst->poise = inst->maxPoise;
        }
        waveMonsters_.push_back(champId);
      }
    }
    const auto& escortPool = !zdef->wave3EscortPool.empty() ? zdef->wave3EscortPool : zdef->wave2Pool;
    spawnFromPool(escortPool, zdef->wave3EscortCount, 1.2, 1.15, 1, 4.0, 7.0);
    nextHazardPulseMs_ = ctx_.Now() + (std::min)(1800.0, cfg.wave3HazardIntervalMs);
    ctx_.events.Emit(EvBanner{BannerKind::Toast, MakeLoc("breach.banner.champion"), LocText{}});
  }

  const bool isChampionWave = (wave_ >= maxWaves_);
  const int32_t spawnedCount = static_cast<int32_t>(waveMonsters_.size());
  ctx_.events.Emit(EvBreachWaveStarted{activeFissureId_, wave_, maxWaves_, spawnedCount, isChampionWave, activePos_});
  if (isChampionWave) {
    ctx_.events.Log(MakeLoc("breach.log.championWave", {{"wave", ToStr(wave_)}, {"max", ToStr(maxWaves_)}}),
                    LogType::Combat);
  } else {
    ctx_.events.Log(
        MakeLoc("breach.log.waveStarted",
                {{"wave", ToStr(wave_)}, {"max", ToStr(maxWaves_)}, {"count", ToStr(spawnedCount)}}),
        LogType::Combat);
  }
}

void BreachIncursionSystem::SpawnHazardPulse() {
  if (!active_ || ctx_.sys.combat == nullptr || ctx_.sys.hero == nullptr) return;
  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  const Vec2 heroPos = ctx_.sys.hero->Position();
  // Anchor pulse near the hero if inside the breach, else at the fissure center.
  Vec2 origin = heroPos;
  const Vec2 offset = origin - activePos_;
  const double dist = offset.Length();
  if (dist > radius_ - 1.0 && dist > 1e-6) {
    origin = activePos_ + offset * ((radius_ - 1.0) / dist);
  }
  const SurfaceKind surf = hazardToggle_ ? SurfaceKind::Fire : SurfaceKind::Electrified;
  hazardToggle_ = !hazardToggle_;
  const int32_t lv = ctx_.sys.hero->Level();
  const double dps = (std::max)(8.0, 6.0 + static_cast<double>(lv) * 2.2 + static_cast<double>(instabilityTier_) * 3.0);
  ctx_.sys.combat->PlaceElementalSurface(surf, origin, cfg.hazardRadiusTiles, cfg.hazardDurationMs, dps, kNoEntity,
                                         surf == SurfaceKind::Fire ? "breach.firePulse" : "breach.lightningPulse");
}

void BreachIncursionSystem::UpdateInstability(int32_t addPoints) {
  if (!active_) return;
  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  instabilityPoints_ += (std::max)(0, addPoints);
  int32_t nextTier = instabilityTier_;
  if (instabilityPoints_ >= cfg.instabilityTier3Points) {
    nextTier = 3;
  } else if (instabilityPoints_ >= cfg.instabilityTier2Points) {
    nextTier = (std::max)(nextTier, 2);
  }
  nextTier = std::clamp(nextTier, 1, 3);
  if (nextTier > instabilityTier_) {
    instabilityTier_ = nextTier;
    ctx_.events.Log(MakeLoc("breach.log.instabilityUp", {{"tier", ToStr(instabilityTier_)}}), LogType::Combat);
  }
}

void BreachIncursionSystem::OnExecution(EntityId /*target*/, Vec2 pos, bool /*killed*/) {
  if (!active_) return;
  if (DistSq(pos, activePos_) > radius_ * radius_) return;
  UpdateInstability(2);
  ctx_.session.breachShards += 1;
  if (ctx_.sys.homestead != nullptr) {
    ctx_.sys.homestead->MutableTower().AddEmbers(1);
    ctx_.events.Emit(EvEmbersGained{1, pos, true});
  }
  ctx_.events.Log(MakeLoc("breach.log.shardBonus", {{"shards", "1"}}), LogType::Loot);
}

void BreachIncursionSystem::OnMonsterKilled(const MonsterKilledMsg& m) {
  if (!active_) return;

  // Killing monsters inside the Breach radius raises Breach Instability & awards bonus Embers / Shards.
  if (m.role != MonsterRole::Raised && !m.spent && DistSq(m.pos, activePos_) <= radius_ * radius_) {
    const int32_t pts = (m.elite || m.isMiniBoss) ? 2 : 1;
    UpdateInstability(pts);
    const int32_t bonusEmbers = (m.elite || m.isMiniBoss) ? instabilityTier_ : 1;
    if (ctx_.sys.homestead != nullptr && bonusEmbers > 0) {
      ctx_.sys.homestead->MutableTower().AddEmbers(bonusEmbers);
      ctx_.events.Emit(EvEmbersGained{bonusEmbers, m.pos, true});
    }
    if (m.elite || m.isMiniBoss) {
      ctx_.session.breachShards += 1;
      ctx_.events.Log(MakeLoc("breach.log.shardBonus", {{"shards", "1"}}), LogType::Loot);
    }
  }

  // Advance wave when all active wave monsters are defeated.
  const auto it = std::find(waveMonsters_.begin(), waveMonsters_.end(), m.monster);
  if (it != waveMonsters_.end()) waveMonsters_.erase(it);

  // Prune any dead or despawned IDs defensively so no wave can ever softlock.
  if (ctx_.sys.monsters != nullptr) {
    waveMonsters_.erase(std::remove_if(waveMonsters_.begin(), waveMonsters_.end(),
                                       [&](EntityId id) {
                                         const MonsterInstance* inst = ctx_.sys.monsters->Find(id);
                                         return inst == nullptr || !inst->IsAlive();
                                       }),
                        waveMonsters_.end());
  }

  if (waveMonsters_.empty()) {
    wavesCleared_ = wave_;
    if (wave_ < maxWaves_) {
      StartNextWave();
    } else {
      CompleteSeal();
    }
  }
}

void BreachIncursionSystem::CompleteSeal() {
  if (!active_) return;
  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  const int32_t fId = activeFissureId_;
  const Vec2 pos = activePos_;
  const int32_t cleared = wavesCleared_;

  int32_t zoneBonus = 0;
  int32_t dropLevel = ctx_.sys.hero != nullptr ? ctx_.sys.hero->Level() : 5;
  if (ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) {
    const MapDef& map = ctx_.sys.zone->Map();
    dropLevel = (std::max)(dropLevel, map.levelMax);
    if (const BreachZoneDef* zdef = cfg.FindZone(map.id)) zoneBonus = zdef->zoneLevelBonus;
  }

  const int32_t embers =
      std::clamp(cfg.sealBaseEmbers + instabilityTier_ * cfg.sealEmbersPerInstability + zoneBonus, cfg.sealEmbersMin,
                 cfg.sealEmbersMax);
  const int32_t shards =
      std::clamp(cfg.sealBaseShards + instabilityTier_ * cfg.sealShardsPerInstability, cfg.sealShardsMin,
                 cfg.sealShardsMax);

  if (ctx_.sys.homestead != nullptr && embers > 0) {
    ctx_.sys.homestead->MutableTower().AddEmbers(embers);
    ctx_.events.Emit(EvEmbersGained{embers, pos, false});
  }
  ctx_.session.breachShards += shards;
  ctx_.session.totalBreachesSealed += 1;

  // Guaranteed enhanced loot burst (Rare / Legendary / Set roll with bonus Magic Find).
  if (ctx_.sys.groundLoot != nullptr && ctx_.sys.inventory != nullptr) {
    const double bonusMf = cfg.sealMagicFindBase + static_cast<double>(instabilityTier_) * cfg.sealMagicFindPerInstability;
    const double luck = ctx_.sys.groundLoot->LootLuck() + bonusMf;
    const LootContext lc{&ctx_.data, &ctx_.Rand(RngStream::Loot), &ctx_.sys.inventory->Uids(), false};
    const double affixBonus = 12.0 + static_cast<double>(instabilityTier_) * 6.0;

    auto dropEnhanced = [&](ItemQuality floorQuality, Vec2 at, int32_t extraAffixes) {
      ItemQuality q = RollQuality(ctx_.data, dropLevel, luck, true, affixBonus, ctx_.Rand(RngStream::Loot));
      if (!QualityMeetsFloor(q, floorQuality)) q = floorQuality;
      std::optional<ItemInstance> item;
      if (q == ItemQuality::Set) {
        item = GenerateSetPiece(lc, dropLevel);
        if (!item.has_value()) q = ItemQuality::Rare;
      }
      if (!item.has_value()) {
        item = GenerateEquipment(lc, dropLevel, q, extraAffixes);
      }
      if (!item.has_value()) {
        item = GenerateEquipmentWide(lc, dropLevel, floorQuality);
      }
      if (item.has_value()) {
        ctx_.sys.groundLoot->Drop(std::move(*item), at, true);
      }
    };

    dropEnhanced(ItemQuality::Rare, pos, 1);
    if (instabilityTier_ >= 2) {
      const ItemQuality secondFloor = instabilityTier_ >= 3 ? ItemQuality::Rare : ItemQuality::Magic;
      dropEnhanced(secondFloor, pos + Vec2(0.8, 0.4), instabilityTier_ >= 3 ? 1 : 0);
    }
  }

  if (BreachFissure* f = FindFissureMutable(fId)) {
    f->active = false;
    f->sealed = true;
  }

  ctx_.events.Emit(EvBreachSealed{fId, pos, embers, shards, cleared});
  ctx_.events.Emit(EvBanner{BannerKind::Discovery, MakeLoc("breach.banner.sealed"),
                            MakeLoc("breach.banner.sealedSub", {{"embers", ToStr(embers)}, {"shards", ToStr(shards)}})});
  ctx_.events.Log(MakeLoc("breach.log.sealed", {{"embers", ToStr(embers)}, {"shards", ToStr(shards)}}), LogType::Loot);

  ClearActiveState();
}

void BreachIncursionSystem::CollapseActive() {
  if (!active_) return;
  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  const int32_t fId = activeFissureId_;
  const Vec2 pos = activePos_;
  const int32_t cleared = wavesCleared_;

  // Cleanly despawn every remaining active Breach wave monster (zero orphaned monsters).
  if (ctx_.sys.monsters != nullptr) {
    const std::vector<EntityId> toDespawn = waveMonsters_;
    for (EntityId id : toDespawn) {
      ctx_.sys.monsters->Despawn(id, DespawnReason::Expired);
    }
  }

  // Partial rewards based on waves cleared.
  const int32_t partialEmbers = cleared * cfg.collapseEmbersPerWave;
  const int32_t partialShards = cleared * cfg.collapseShardsPerWave;
  if (partialEmbers > 0 && ctx_.sys.homestead != nullptr) {
    ctx_.sys.homestead->MutableTower().AddEmbers(partialEmbers);
    ctx_.events.Emit(EvEmbersGained{partialEmbers, pos, false});
  }
  if (partialShards > 0) {
    ctx_.session.breachShards += partialShards;
  }

  if (BreachFissure* f = FindFissureMutable(fId)) {
    f->active = false;
  }

  ctx_.events.Emit(EvBreachCollapsed{fId, pos, cleared, partialEmbers, partialShards});
  ctx_.events.Emit(EvBanner{BannerKind::Toast, MakeLoc("breach.banner.collapsed"), LocText{}});
  if (partialEmbers > 0 || partialShards > 0) {
    ctx_.events.Log(
        MakeLoc("breach.log.collapsedPartial",
                {{"waves", ToStr(cleared)}, {"embers", ToStr(partialEmbers)}, {"shards", ToStr(partialShards)}}),
        LogType::System);
  } else {
    ctx_.events.Log(MakeLoc("breach.log.collapsed", {{"waves", ToStr(cleared)}}), LogType::System);
  }

  ClearActiveState();
}

void BreachIncursionSystem::Tick(double dtMs) {
  if (!active_) return;

  timeRemainingMs_ = (std::max)(0.0, timeRemainingMs_ - dtMs);

  // Sync wave monster list defensively in case any monster vanished outside OnMonsterKilled.
  if (ctx_.sys.monsters != nullptr) {
    waveMonsters_.erase(std::remove_if(waveMonsters_.begin(), waveMonsters_.end(),
                                       [&](EntityId id) {
                                         const MonsterInstance* inst = ctx_.sys.monsters->Find(id);
                                         return inst == nullptr || !inst->IsAlive();
                                       }),
                        waveMonsters_.end());
    if (waveMonsters_.empty()) {
      wavesCleared_ = wave_;
      if (wave_ < maxWaves_) {
        StartNextWave();
      } else {
        CompleteSeal();
      }
      return;
    }
  }

  if (timeRemainingMs_ <= 0.0) {
    CollapseActive();
    return;
  }

  // Wave 2 & Wave 3 periodic Breach lightning/fire hazard pulses.
  if (wave_ >= 2 && nextHazardPulseMs_ > 0.0 && ctx_.Now() >= nextHazardPulseMs_) {
    const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
    const double interval = (wave_ >= 3) ? cfg.wave3HazardIntervalMs : cfg.wave2HazardIntervalMs;
    nextHazardPulseMs_ = ctx_.Now() + (std::max)(500.0, interval);
    SpawnHazardPulse();
  }
}

void BreachIncursionSystem::FillSnapshot(Snapshot& out) const {
  const BreachIncursionTables& cfg = ctx_.data.BreachIncursions();
  for (const BreachFissure& f : fissures_) {
    WorldMarkerView v;
    v.id = f.entityId;
    v.kind = MarkerKind::BreachFissure;
    v.pos = f.pos;
    v.key = std::to_string(f.fissureId);
    v.sealed = f.sealed;
    v.armed = !f.sealed && !f.active;
    out.markers.push_back(std::move(v));
  }

  BreachSnapshot& b = out.breach;
  b = BreachSnapshot{};
  b.active = active_;
  b.fissureId = active_ ? activeFissureId_ : 0;
  b.pos = active_ ? activePos_ : Vec2{};
  b.radius = active_ ? radius_ : 0.0;
  b.wave = active_ ? wave_ : 0;
  b.maxWaves = maxWaves_ > 0 ? maxWaves_ : cfg.maxWaves;
  b.monstersRemaining = active_ ? static_cast<int32_t>(waveMonsters_.size()) : 0;
  b.timeRemainingMs = active_ ? timeRemainingMs_ : 0.0;
  b.totalDurationMs = active_ ? totalDurationMs_ : cfg.durationMs;
  b.instabilityTier = active_ ? instabilityTier_ : 1;
  b.totalSealed = ctx_.session.totalBreachesSealed;
  b.breachShards = ctx_.session.breachShards;
}

}  // namespace abyss
