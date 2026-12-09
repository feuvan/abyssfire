// Wave 2: Abyss Labyrinth 2.0 implementation (deterministic arena generator + run runtime).
#include "abyss/base/Platform.h"

#include "abyss/world/Labyrinth.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "abyss/base/I18n.h"
#include "abyss/base/Math.h"
#include "abyss/base/Rng.h"
#include "abyss/base/StrUtil.h"
#include "abyss/combat/Combat.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/pets/Homestead.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/world/Zone.h"

namespace abyss {

namespace {

int32_t NextIntRange(SplitMix64& sm, int32_t lo, int32_t hi) {
  if (hi <= lo) return lo;
  const uint64_t span = static_cast<uint64_t>(hi - lo + 1);
  return lo + static_cast<int32_t>(sm.Next() % span);
}

double NextUnit(SplitMix64& sm) {
  return static_cast<double>(sm.Next() >> 11) * (1.0 / 9007199254740992.0);
}

MonsterOnDeathDef MakeVolatileAshOnDeath() {
  MonsterOnDeathDef d;
  d.present = true;
  d.kind = OnDeathKind::Burst;
  d.delayMs = 900.0;
  d.shape.kind = AbilityShapeKind::Circle;
  d.shape.radius = 2.8;
  d.hasHpPct = true;
  d.hpPct = 20.0;
  d.hasDamageType = true;
  d.damageType = DamageType::Fire;
  d.capHeroMaxHpPct = 28.0;
  d.hitsMonsters = true;
  d.monsterDmgMul = 0.5;
  return d;
}

}  // namespace

LabyrinthFloorLayout GenerateLabyrinthFloor(uint64_t seed, int32_t floor, bool cursed, std::string_view curseId,
                                            const DataStore& data, int32_t heroLevel) {
  const Labyrinth2Tables& cfg = data.Labyrinth2();
  LabyrinthFloorLayout out;
  out.seed = seed;
  out.floor = (std::max)(1, floor);
  out.cursed = cursed;
  out.wardenFloor = (cfg.wardenEveryFloors > 0) && (out.floor % cfg.wardenEveryFloors == 0);
  out.curseId = std::string(curseId);

  const int32_t cols = (std::max)(24, cfg.cols);
  const int32_t rows = (std::max)(24, cfg.rows);
  SplitMix64 sm(seed ^ (static_cast<uint64_t>(out.floor) * 0x9E3779B97F4A7C15ull) ^ (cursed ? 0xC0FFEE55ull : 0ull));

  MapDef& m = out.mapDef;
  m.id = cfg.zoneId;
  m.name = "Abyss Labyrinth";
  m.nameKey = cfg.nameKey;
  m.cols = cols;
  m.rows = rows;
  m.generated = false;
  m.hasTheme = true;
  m.theme = MapTheme::Abyss;
  m.hasPresentationTheme = true;
  m.presentationTheme = MapTheme::Abyss;
  const int32_t floorLv = (std::max)((std::max)(1, heroLevel), 8 + out.floor * 2);
  m.levelMin = floorLv;
  m.levelMax = floorLv + 2;
  m.playerStart = TilePos{cols / 2, rows - 6};
  m.safeZoneRadiusEffective = 0.0;

  // Build deterministic 36x36 stone arena with border walls + carved chambers + strategic wall-slam pillars.
  m.tiles.assign(static_cast<size_t>(rows), std::string(static_cast<size_t>(cols), '2'));
  m.collisions.assign(static_cast<size_t>(rows), std::string(static_cast<size_t>(cols), '1'));

  auto setWall = [&](int32_t c, int32_t r) {
    if (c < 0 || r < 0 || c >= cols || r >= rows) return;
    m.tiles[static_cast<size_t>(r)][static_cast<size_t>(c)] = '4';
    m.collisions[static_cast<size_t>(r)][static_cast<size_t>(c)] = '0';
  };
  auto isWalk = [&](int32_t c, int32_t r) {
    if (c < 2 || r < 2 || c >= cols - 2 || r >= rows - 2) return false;
    return m.collisions[static_cast<size_t>(r)][static_cast<size_t>(c)] == '1';
  };

  // Outer perimeter walls (2-tile thick).
  for (int32_t r = 0; r < rows; ++r) {
    for (int32_t c = 0; c < cols; ++c) {
      if (c < 2 || c >= cols - 2 || r < 2 || r >= rows - 2) setWall(c, r);
    }
  }

  // Corner chamber cutouts (seeded 4..6 tiles deep) to create distinct room silhouettes.
  const int32_t cornerA = NextIntRange(sm, 4, 6);
  const int32_t cornerB = NextIntRange(sm, 4, 6);
  for (int32_t r = 2; r < 2 + cornerA; ++r) {
    for (int32_t c = 2; c < 2 + cornerA; ++c) setWall(c, r);
    for (int32_t c = cols - 2 - cornerB; c < cols - 2; ++c) setWall(c, r);
  }
  for (int32_t r = rows - 2 - cornerB; r < rows - 2; ++r) {
    for (int32_t c = 2; c < 2 + cornerB; ++c) setWall(c, r);
    for (int32_t c = cols - 2 - cornerA; c < cols - 2; ++c) setWall(c, r);
  }

  // 4 symmetric-jittered 2x2 arena pillars (ideal for breach_wallslam_reaper and tactical LoS) keeping wide corridors.
  const int32_t cx = cols / 2;
  const int32_t cy = rows / 2;
  const int32_t pDx = NextIntRange(sm, 6, 8);
  const int32_t pDy = NextIntRange(sm, 5, 7);
  const std::array<TilePos, 4> pillarBases = {
      TilePos{cx - pDx, cy - pDy},
      TilePos{cx + pDx - 1, cy - pDy},
      TilePos{cx - pDx, cy + pDy - 1},
      TilePos{cx + pDx - 1, cy + pDy - 1},
  };
  for (const TilePos& pb : pillarBases) {
    for (int32_t dr = 0; dr < 2; ++dr) {
      for (int32_t dc = 0; dc < 2; ++dc) {
        const int32_t pc = pb.col + dc;
        const int32_t pr = pb.row + dr;
        // Never block hero start or northern Warden dais.
        if (std::abs(pc - m.playerStart.col) <= 2 && std::abs(pr - m.playerStart.row) <= 2) continue;
        if (std::abs(pc - cx) <= 2 && std::abs(pr - 8) <= 2) continue;
        setWall(pc, pr);
      }
    }
  }

  // Optional mid-arena cover wall on non-warden floors.
  if (!out.wardenFloor) {
    const int32_t side = (sm.Next() & 1u) ? 1 : -1;
    const int32_t wc = cx + side * NextIntRange(sm, 3, 5);
    const int32_t wr = cy + NextIntRange(sm, -1, 1);
    setWall(wc, wr);
    setWall(wc, wr + 1);
  }

  // Subtle dirt/stone floor accents for visual variety (all walkable).
  for (int32_t r = 3; r < rows - 3; ++r) {
    for (int32_t c = 3; c < cols - 3; ++c) {
      if (isWalk(c, r) && (sm.Next() % 9u) == 0u) {
        m.tiles[static_cast<size_t>(r)][static_cast<size_t>(c)] = '1';
      }
    }
  }

  // Helper to pick a walkable tile away from start and existing points.
  auto pickTile = [&](int32_t cMin, int32_t cMax, int32_t rMin, int32_t rMax, double minStartDistSq) -> TilePos {
    for (int32_t tries = 0; tries < 40; ++tries) {
      const int32_t c = NextIntRange(sm, cMin, cMax);
      const int32_t r = NextIntRange(sm, rMin, rMax);
      if (!isWalk(c, r)) continue;
      const double dc = static_cast<double>(c - m.playerStart.col);
      const double dr = static_cast<double>(r - m.playerStart.row);
      if (dc * dc + dr * dr < minStartDistSq) continue;
      return TilePos{c, r};
    }
    return TilePos{cx, cy};
  };

  // Seeded explosive tar barrels & destructible crates.
  const int32_t barrelCount = NextIntRange(sm, 4, 6);
  for (int32_t i = 0; i < barrelCount; ++i) {
    const TilePos t = pickTile(5, cols - 6, 5, rows - 9, 20.0);
    out.props.push_back(LabyrinthPropSpawn{DestructiblePropKind::TarBarrel, t.Center()});
  }
  const int32_t crateCount = NextIntRange(sm, 4, 6);
  for (int32_t i = 0; i < crateCount; ++i) {
    const TilePos t = pickTile(4, cols - 5, 5, rows - 8, 16.0);
    out.props.push_back(LabyrinthPropSpawn{DestructiblePropKind::Crate, t.Center()});
  }

  // Scaled monster packs.
  const std::vector<std::string>* pool = &cfg.earlyPackPool;
  if (out.floor >= 6 && !cfg.deepPackPool.empty()) {
    pool = &cfg.deepPackPool;
  } else if (out.floor >= 3 && !cfg.midPackPool.empty()) {
    pool = &cfg.midPackPool;
  }
  if (pool->empty()) pool = &cfg.earlyPackPool;

  const Labyrinth2CurseDef* curseDef = curseId.empty() ? nullptr : cfg.FindCurse(curseId);
  const double countMul = (cursed && curseDef != nullptr) ? curseDef->countMul : 1.0;

  const int32_t basePacks = (std::min)(5, 3 + (out.floor - 1) / 2);
  const std::array<TilePos, 5> packRegions = {
      TilePos{cx - 8, cy - 2},
      TilePos{cx + 8, cy - 2},
      TilePos{cx, cy - 5},
      TilePos{cx - 7, cy + 5},
      TilePos{cx + 7, cy + 5},
  };
  for (int32_t p = 0; p < basePacks && !pool->empty(); ++p) {
    const TilePos anchor = packRegions[static_cast<size_t>(p) % packRegions.size()];
    const int32_t rawSize = NextIntRange(sm, 2, 3);
    const int32_t packSize = (std::max)(1, static_cast<int32_t>(std::ceil(static_cast<double>(rawSize) * countMul)));
    for (int32_t k = 0; k < packSize; ++k) {
      const std::string& mid = (*pool)[static_cast<size_t>(NextIntRange(sm, 0, static_cast<int32_t>(pool->size()) - 1))];
      TilePos tile = anchor;
      for (int32_t tries = 0; tries < 24; ++tries) {
        const int32_t c = std::clamp(anchor.col + NextIntRange(sm, -3, 3), 3, cols - 4);
        const int32_t r = std::clamp(anchor.row + NextIntRange(sm, -3, 3), 3, rows - 10);
        if (isWalk(c, r)) {
          tile = TilePos{c, r};
          break;
        }
      }
      const bool isElite = (k == 0) && (out.floor >= 2 || cursed);
      out.monsters.push_back(LabyrinthMonsterSpawn{mid, tile, floorLv, isElite, false});
    }
  }

  // Abyssal Warden Boss every 3rd floor (Floor 3, 6, 9...).
  if (out.wardenFloor && !cfg.wardenBosses.empty()) {
    const size_t wIdx = static_cast<size_t>((out.floor / cfg.wardenEveryFloors - 1) %
                                            static_cast<int32_t>(cfg.wardenBosses.size()));
    const TilePos dais{cx, 8};
    out.monsters.push_back(LabyrinthMonsterSpawn{cfg.wardenBosses[wIdx], dais, floorLv + 2, true, true});
  }

  return out;
}

// =====================================================================================================================
// LabyrinthSystem
// =====================================================================================================================

LabyrinthSystem::LabyrinthSystem(SimContext& ctx) : ctx_(ctx) {}

bool LabyrinthSystem::IsUnlocked() const {
  if (ctx_.session.labyrinth.unlocked) return true;
  const std::string& q = ctx_.data.Labyrinth2().unlockQuest;
  return !q.empty() && ctx_.sys.quests != nullptr && ctx_.sys.quests->IsTurnedIn(q);
}

void LabyrinthSystem::DebugUnlock() { ctx_.session.labyrinth.unlocked = true; }

void LabyrinthSystem::OnQuestTurnedIn(const QuestTurnedInMsg& m) {
  if (m.questId == ctx_.data.Labyrinth2().unlockQuest && !ctx_.session.labyrinth.unlocked) {
    ctx_.session.labyrinth.unlocked = true;
    ctx_.events.Log(MakeLoc("labyrinth2.log.unlocked"), LogType::System);
  }
}

bool LabyrinthSystem::InLabyrinthZone() const {
  return ctx_.session.currentMap == ctx_.data.Labyrinth2().zoneId;
}

const Labyrinth2CurseDef* LabyrinthSystem::ActiveCurse() const {
  if (!active_ || !cursed_ || curseId_.empty()) return nullptr;
  return ctx_.data.Labyrinth2().FindCurse(curseId_);
}

std::string LabyrinthSystem::PickCurseForFloor(uint64_t floorSeed) const {
  const Labyrinth2Tables& cfg = ctx_.data.Labyrinth2();
  if (cfg.curses.empty()) return {};
  if (!forcedCurseId_.empty() && cfg.FindCurse(forcedCurseId_) != nullptr) return forcedCurseId_;
  SplitMix64 sm(floorSeed ^ 0x517CC1B727220A95ull);
  const size_t idx = static_cast<size_t>(sm.Next() % cfg.curses.size());
  return cfg.curses[idx].id;
}

void LabyrinthSystem::SetForcedCurseForTesting(std::string_view curseId) { forcedCurseId_ = std::string(curseId); }

bool LabyrinthSystem::BeginRun(bool cursed, uint64_t seedOverride) {
  if (!IsUnlocked()) return false;
  ctx_.session.labyrinth.unlocked = true;
  ctx_.session.labyrinth.totalRuns += 1;
  ClearRunState();
  active_ = true;
  floor_ = 1;
  floorsCleared_ = 0;
  cursed_ = cursed;
  runSeed_ = seedOverride != 0
                 ? seedOverride
                 : (static_cast<uint64_t>(ctx_.Rand(RngStream::World).NextU32()) |
                    (static_cast<uint64_t>(ctx_.session.labyrinth.totalRuns) << 32));
  curseId_ = cursed_ ? PickCurseForFloor(runSeed_ ^ static_cast<uint64_t>(floor_)) : std::string();
  const int32_t heroLv = ctx_.sys.hero != nullptr ? ctx_.sys.hero->Level() : 10;
  layout_ = GenerateLabyrinthFloor(runSeed_, floor_, cursed_, curseId_, ctx_.data, heroLv);
  return true;
}

bool LabyrinthSystem::PrepareDescent(bool cursed) {
  if (!active_ || !floorCleared_ || boonDraftOpen_) return false;
  floor_ += 1;
  cursed_ = cursed;
  floorCleared_ = false;
  boonDraftOpen_ = false;
  boonOffers_.clear();
  curseId_ = cursed_ ? PickCurseForFloor(runSeed_ ^ (static_cast<uint64_t>(floor_) * 0xBF58476D1CE4E5B9ull))
                     : std::string();
  const int32_t heroLv = ctx_.sys.hero != nullptr ? ctx_.sys.hero->Level() : 10;
  layout_ = GenerateLabyrinthFloor(runSeed_, floor_, cursed_, curseId_, ctx_.data, heroLv);
  return true;
}

bool LabyrinthSystem::Extract(int32_t* outTotalEmbers) {
  if (!active_ || !floorCleared_) return false;
  const Labyrinth2Tables& cfg = ctx_.data.Labyrinth2();
  const int32_t streakBonus = static_cast<int32_t>(
      std::floor(static_cast<double>(bankedRunEmbers_) * static_cast<double>(floorsCleared_) *
                 cfg.extractStreakBonusPerFloor));
  const int32_t total = bankedRunEmbers_ + streakBonus;
  const int32_t floorReached = floor_;
  const int32_t cleared = floorsCleared_;
  if (total > 0 && ctx_.sys.homestead != nullptr) {
    ctx_.sys.homestead->MutableTower().AddEmbers(total);
    const Vec2 at = ctx_.sys.hero != nullptr ? ctx_.sys.hero->Position() : Vec2();
    ctx_.events.Emit(EvEmbersGained{total, at, false});
    ctx_.events.Emit(EvEmberTowerUpdated{"labyrinthExtract", "", floorReached,
                                         ctx_.sys.homestead->Tower().Embers()});
  }
  ctx_.events.Emit(EvLabyrinthRunEnded{true, floorReached, cleared, bankedRunEmbers_, streakBonus});
  ctx_.events.Log(MakeLoc("labyrinth2.log.extracted",
                          {{"floor", ToStr(floorReached)}, {"embers", ToStr(total)}}),
                  LogType::Loot);
  ClearRunState();
  ctx_.bus.Publish(EquipStatsDirtyMsg{});
  if (outTotalEmbers != nullptr) *outTotalEmbers = total;
  return true;
}

void LabyrinthSystem::OnHeroDiedInLabyrinth() {
  if (!active_) return;
  const Labyrinth2Tables& cfg = ctx_.data.Labyrinth2();
  const int32_t kept = static_cast<int32_t>(
      std::floor(static_cast<double>(bankedRunEmbers_) * cfg.deathEmberKeepFraction));
  const int32_t floorReached = floor_;
  const int32_t cleared = floorsCleared_;
  if (kept > 0 && ctx_.sys.homestead != nullptr) {
    ctx_.sys.homestead->MutableTower().AddEmbers(kept);
    const Vec2 at = ctx_.sys.hero != nullptr ? ctx_.sys.hero->Position() : Vec2();
    ctx_.events.Emit(EvEmbersGained{kept, at, false});
    ctx_.events.Emit(EvEmberTowerUpdated{"labyrinthDeathBank", "", floorReached,
                                         ctx_.sys.homestead->Tower().Embers()});
  }
  ctx_.events.Emit(EvLabyrinthRunEnded{false, floorReached, cleared, kept, 0});
  ctx_.events.Log(MakeLoc("labyrinth2.log.runFailed",
                          {{"floor", ToStr(floorReached)}, {"embers", ToStr(kept)}}),
                  LogType::System);
  ClearRunState();
  ctx_.bus.Publish(EquipStatsDirtyMsg{});
}

void LabyrinthSystem::AbortRun() {
  if (!active_) return;
  ClearRunState();
  ctx_.bus.Publish(EquipStatsDirtyMsg{});
}

void LabyrinthSystem::ClearRunState() {
  active_ = false;
  floor_ = 0;
  floorsCleared_ = 0;
  cursed_ = false;
  curseId_.clear();
  floorCleared_ = false;
  boonDraftOpen_ = false;
  enemiesRemaining_ = 0;
  enemiesTotal_ = 0;
  bankedRunEmbers_ = 0;
  nextMistHazardMs_ = 0.0;
  activeBoons_.clear();
  boonOffers_.clear();
}

void LabyrinthSystem::OnZoneEnter() {
  if (!active_ || !InLabyrinthZone()) return;
  // Spawn deterministic arena props (TarBarrels & Crates).
  if (ctx_.sys.zone != nullptr) {
    for (const LabyrinthPropSpawn& p : layout_.props) {
      ctx_.sys.zone->SpawnDestructibleProp(p.kind, p.pos);
    }
  }
  // Apply cursed_volatile_ash on-death hook if active.
  const Labyrinth2CurseDef* curse = ActiveCurse();
  if (curse != nullptr && curse->volatileOnDeath && ctx_.sys.combat != nullptr) {
    ctx_.sys.combat->SetZoneOnDeath(MakeVolatileAshOnDeath(), "curse." + curse->id);
  }
  if (curse != nullptr && curse->periodicHazardIntervalMs > 0.0) {
    nextMistHazardMs_ = ctx_.Now() + curse->periodicHazardIntervalMs;
  } else {
    nextMistHazardMs_ = 0.0;
  }
  // Spawn scaled monster packs + Warden Boss.
  enemiesTotal_ = 0;
  enemiesRemaining_ = 0;
  floorCleared_ = false;
  if (ctx_.sys.monsters != nullptr) {
    const double floorScale = 1.0 + static_cast<double>(floor_ - 1) * 0.14;
    const double dmgCurseMul = curse != nullptr ? curse->damageMul : 1.0;
    const double spdCurseMul = curse != nullptr ? curse->speedMul : 1.0;
    const double aspdCurseMul = curse != nullptr ? curse->attackSpeedMul : 1.0;
    const double poiseCurseMul = curse != nullptr ? curse->poiseMul : 1.0;
    for (const LabyrinthMonsterSpawn& sp : layout_.monsters) {
      const MonsterDef* base = ctx_.data.FindMonster(sp.monsterId);
      if (base == nullptr) continue;
      MonsterDef scaled = *base;
      scaled.level = sp.level;
      const double hpMul = floorScale * (sp.warden ? 1.65 : (sp.elite ? 1.25 : 1.0)) * (cursed_ ? 1.15 : 1.0);
      const double dmMul = floorScale * (sp.warden ? 1.25 : 1.0) * dmgCurseMul;
      scaled.hp = (std::max)(20.0, std::floor(scaled.hp * hpMul));
      scaled.damage = (std::max)(4.0, std::floor(scaled.damage * dmMul));
      scaled.speed = scaled.speed * spdCurseMul;
      if (aspdCurseMul > 0.0) scaled.attackSpeedMs = (std::max)(350.0, scaled.attackSpeedMs / aspdCurseMul);
      scaled.elite = sp.elite || sp.warden;
      scaled.isMiniBoss = sp.warden || scaled.isMiniBoss;
      scaled.expReward = std::floor(scaled.expReward * floorScale * (sp.warden ? 2.5 : 1.0));
      MonsterSpawnParams p;
      p.baseDef = &scaled;
      p.alreadyScaled = true;
      p.tile = sp.tile;
      p.role = MonsterRole::LabyrinthFloor;
      p.rollAffixes = sp.elite || sp.warden;
      p.startChasing = false;
      p.visualScale = sp.warden ? 1.35 : (sp.elite ? 1.12 : 1.0);
      p.affixZone = ctx_.data.World().defaultMap;
      const EntityId id = ctx_.sys.monsters->Spawn(p);
      if (id != kNoEntity) {
        if (MonsterInstance* m = ctx_.sys.monsters->Find(id)) {
          m->noRespawn = true;
          m->isLabyrinthWarden = sp.warden;
          if (poiseCurseMul > 1.0 && m->maxPoise > 0.0) {
            m->maxPoise = std::floor(m->maxPoise * poiseCurseMul);
            m->poise = m->maxPoise;
          }
        }
        ++enemiesTotal_;
        ++enemiesRemaining_;
      }
    }
  }
  ctx_.events.Log(MakeLoc(cursed_ ? "labyrinth2.log.floorEnteredCursed" : "labyrinth2.log.floorEntered",
                          {{"floor", ToStr(floor_)}}),
                  LogType::System);
}

void LabyrinthSystem::OnZoneExit() { nextMistHazardMs_ = 0.0; }

void LabyrinthSystem::OnMonsterKilled(const MonsterKilledMsg& m) {
  if (!active_ || !InLabyrinthZone() || floorCleared_) return;
  if (m.role == MonsterRole::Raised) return;
  if (enemiesRemaining_ > 0) --enemiesRemaining_;
  // Also double-check alive non-raised monsters so nothing can get stuck out of sync.
  if (enemiesRemaining_ > 0 && ctx_.sys.monsters != nullptr) {
    int32_t alive = 0;
    for (const MonsterInstance& inst : ctx_.sys.monsters->All()) {
      if (inst.IsAlive() && inst.role == MonsterRole::LabyrinthFloor) ++alive;
    }
    enemiesRemaining_ = alive;
  }
  if (enemiesRemaining_ > 0) return;

  floorCleared_ = true;
  ++floorsCleared_;
  const Labyrinth2Tables& cfg = ctx_.data.Labyrinth2();
  const int32_t rawEmbers = cfg.baseFloorEmbers + (floor_ - 1) * cfg.embersPerFloor +
                            (layout_.wardenFloor ? cfg.wardenBonusEmbers : 0);
  const int32_t earned = (std::max)(1, static_cast<int32_t>(std::round(static_cast<double>(rawEmbers) * EmberMultiplier())));
  bankedRunEmbers_ += earned;
  if (floor_ > ctx_.session.labyrinth.deepestFloor) ctx_.session.labyrinth.deepestFloor = floor_;
  if (floorsCleared_ > ctx_.session.labyrinth.bestStreak) ctx_.session.labyrinth.bestStreak = floorsCleared_;

  if (ctx_.sys.homestead != nullptr) ctx_.sys.homestead->OnLabyrinthProgress();

  ctx_.events.Emit(EvLabyrinthFloorCleared{floor_, cursed_, layout_.wardenFloor, earned, bankedRunEmbers_,
                                           ctx_.session.labyrinth.deepestFloor});
  ctx_.events.Log(MakeLoc("labyrinth2.log.floorCleared",
                          {{"floor", ToStr(floor_)}, {"embers", ToStr(earned)}}),
                  LogType::Loot);
  RollBoonOffers();
}

void LabyrinthSystem::RollBoonOffers() {
  boonOffers_.clear();
  boonDraftOpen_ = false;
  const Labyrinth2Tables& cfg = ctx_.data.Labyrinth2();
  std::vector<const Labyrinth2BoonDef*> eligible;
  std::vector<const Labyrinth2BoonDef*> heroics;
  for (const Labyrinth2BoonDef& b : cfg.boons) {
    if (BoonRank(b.id) >= b.maxRank) continue;
    eligible.push_back(&b);
    if (b.rarity == LabyrinthBoonRarity::Heroic) heroics.push_back(&b);
  }
  if (eligible.empty()) return;

  SplitMix64 sm(runSeed_ ^ (static_cast<uint64_t>(floor_) * 0x94D049BB133111EBull) ^
                static_cast<uint64_t>(activeBoons_.size() * 31u + 7u));
  const int32_t want = (std::min)(cfg.boonOfferCount, static_cast<int32_t>(eligible.size()));
  std::vector<const Labyrinth2BoonDef*> picked;

  auto alreadyPicked = [&](const Labyrinth2BoonDef* b) {
    return std::find(picked.begin(), picked.end(), b) != picked.end();
  };

  // Cursed floor guarantees at least one Heroic boon slot when available.
  if (cursed_ && cfg.cursedBonuses.guaranteedHeroicSlot && !heroics.empty()) {
    const size_t hi = static_cast<size_t>(sm.Next() % heroics.size());
    picked.push_back(heroics[hi]);
  }

  while (static_cast<int32_t>(picked.size()) < want) {
    double totalWeight = 0.0;
    for (const Labyrinth2BoonDef* b : eligible) {
      if (alreadyPicked(b)) continue;
      totalWeight += (std::max)(1.0, cfg.rarityWeights[EnumIndex(b->rarity)]);
    }
    if (totalWeight <= 0.0) break;
    double r = NextUnit(sm) * totalWeight;
    const Labyrinth2BoonDef* chosen = nullptr;
    for (const Labyrinth2BoonDef* b : eligible) {
      if (alreadyPicked(b)) continue;
      r -= (std::max)(1.0, cfg.rarityWeights[EnumIndex(b->rarity)]);
      if (r <= 0.0) {
        chosen = b;
        break;
      }
      chosen = b;
    }
    if (chosen == nullptr) break;
    picked.push_back(chosen);
  }

  for (const Labyrinth2BoonDef* b : picked) {
    LabyrinthBoonOfferEntry e;
    e.boonId = b->id;
    e.patron = b->patron;
    e.rarity = b->rarity;
    e.nextRank = BoonRank(b->id) + 1;
    e.icon = b->icon;
    e.nameKey = b->nameKey;
    e.descKey = b->descKey;
    boonOffers_.push_back(std::move(e));
  }
  boonDraftOpen_ = !boonOffers_.empty();
  if (boonDraftOpen_) {
    ctx_.events.Emit(EvLabyrinthBoonOffered{floor_, cursed_, boonOffers_});
  }
}

bool LabyrinthSystem::PickBoon(int32_t choiceIndex) {
  if (!active_ || !boonDraftOpen_) return false;
  if (choiceIndex < 0 || static_cast<size_t>(choiceIndex) >= boonOffers_.size()) return false;
  const LabyrinthBoonOfferEntry chosen = boonOffers_[static_cast<size_t>(choiceIndex)];
  const Labyrinth2BoonDef* def = ctx_.data.Labyrinth2().FindBoon(chosen.boonId);
  if (def == nullptr) return false;
  int32_t newRank = 1;
  bool updated = false;
  for (auto& [id, rank] : activeBoons_) {
    if (id == def->id) {
      rank = (std::min)(def->maxRank, rank + 1);
      newRank = rank;
      updated = true;
      break;
    }
  }
  if (!updated) activeBoons_.emplace_back(def->id, 1);
  boonDraftOpen_ = false;
  boonOffers_.clear();
  ctx_.events.Emit(EvLabyrinthBoonPicked{def->id, def->patron, def->rarity, newRank});
  ctx_.events.Log(MakeLoc("labyrinth2.log.boonPicked",
                          {KeyArg("name", def->nameKey), {"rank", ToStr(newRank)}}),
                  LogType::System);
  ctx_.bus.Publish(EquipStatsDirtyMsg{});
  return true;
}

bool LabyrinthSystem::DebugGrantBoon(std::string_view boonId, int32_t rank) {
  const Labyrinth2BoonDef* def = ctx_.data.Labyrinth2().FindBoon(boonId);
  if (def == nullptr) return false;
  const int32_t clamped = std::clamp(rank, 1, def->maxRank);
  for (auto& [id, r] : activeBoons_) {
    if (id == def->id) {
      r = clamped;
      ctx_.bus.Publish(EquipStatsDirtyMsg{});
      return true;
    }
  }
  activeBoons_.emplace_back(def->id, clamped);
  ctx_.bus.Publish(EquipStatsDirtyMsg{});
  return true;
}

void LabyrinthSystem::Tick(double /*dtMs*/) {
  if (!active_ || !InLabyrinthZone() || floorCleared_) return;
  const Labyrinth2CurseDef* curse = ActiveCurse();
  if (curse == nullptr || !(curse->periodicHazardIntervalMs > 0.0)) return;
  if (ctx_.Now() < nextMistHazardMs_) return;
  nextMistHazardMs_ = ctx_.Now() + curse->periodicHazardIntervalMs;
  if (ctx_.sys.combat != nullptr && ctx_.sys.hero != nullptr) {
    const Vec2 origin = ctx_.sys.hero->Position();
    const double dps = 6.0 + static_cast<double>(floor_) * 2.0;
    ctx_.sys.combat->PlaceElementalSurface(SurfaceKind::Ice, origin, 2.4, 4500.0, dps, kNoEntity,
                                           "curse." + curse->id);
  }
}

int32_t LabyrinthSystem::BoonRank(std::string_view boonId) const {
  for (const auto& [id, rank] : activeBoons_) {
    if (id == boonId) return rank;
  }
  return 0;
}

double LabyrinthSystem::BoonValue(std::string_view boonId) const {
  const int32_t r = BoonRank(boonId);
  if (r <= 0) return 0.0;
  const Labyrinth2BoonDef* d = ctx_.data.Labyrinth2().FindBoon(boonId);
  return d != nullptr ? d->ValueAt(r) : 0.0;
}

double LabyrinthSystem::BoonSecondary(std::string_view boonId) const {
  const int32_t r = BoonRank(boonId);
  if (r <= 0) return 0.0;
  const Labyrinth2BoonDef* d = ctx_.data.Labyrinth2().FindBoon(boonId);
  return d != nullptr ? d->SecondaryAt(r) : 0.0;
}

double LabyrinthSystem::PotionHealMultiplier() const {
  const Labyrinth2CurseDef* curse = ActiveCurse();
  return curse != nullptr ? curse->potionHealMul : 1.0;
}

double LabyrinthSystem::MagicFindBonus() const {
  double bonus = 0.0;
  if (active_ && cursed_) bonus += ctx_.data.Labyrinth2().cursedBonuses.magicFindBonus;
  const int32_t greed = BoonRank("breach_cursed_greed");
  if (greed > 0) bonus += 50.0 + static_cast<double>(greed - 1) * 25.0;  // +50% / +75% / +100%
  return bonus;
}

double LabyrinthSystem::EmberMultiplier() const {
  double mul = 1.0;
  if (active_ && cursed_) mul *= ctx_.data.Labyrinth2().cursedBonuses.emberMul;
  if (const Labyrinth2CurseDef* curse = ActiveCurse()) mul *= curse->emberMul;
  const int32_t greed = BoonRank("breach_cursed_greed");
  if (greed > 0) mul *= (1.0 + 0.50 + static_cast<double>(greed - 1) * 0.25);
  return mul;
}

double LabyrinthSystem::OutgoingDamageMul() const {
  const double greed = BoonValue("breach_cursed_greed");  // 0.35 / 0.55 / 0.75
  return 1.0 + greed;
}

double LabyrinthSystem::IncomingDamageMul() const {
  const double greedPenalty = BoonSecondary("breach_cursed_greed");  // 0.15 / 0.20 / 0.25
  return 1.0 + greedPenalty;
}

double LabyrinthSystem::UniqueDropChanceBonus() const {
  if (!active_ || !cursed_) return 0.0;
  return ctx_.data.Labyrinth2().cursedBonuses.uniqueDropBonus;
}

void LabyrinthSystem::FillSnapshot(Snapshot& out) const {
  LabyrinthSnapshot& ls = out.labyrinth;
  ls = LabyrinthSnapshot{};
  ls.unlocked = IsUnlocked();
  ls.active = active_;
  ls.floor = floor_;
  ls.floorsCleared = floorsCleared_;
  ls.cursed = cursed_;
  ls.wardenFloor = active_ && layout_.wardenFloor;
  ls.curseId = curseId_;
  if (const Labyrinth2CurseDef* c = ActiveCurse()) {
    ls.curseNameKey = c->nameKey;
    ls.curseDescKey = c->descKey;
  }
  ls.enemiesRemaining = enemiesRemaining_;
  ls.enemiesTotal = enemiesTotal_;
  ls.floorCleared = floorCleared_;
  ls.boonDraftOpen = boonDraftOpen_;
  ls.canDescend = active_ && floorCleared_ && !boonDraftOpen_;
  ls.canExtract = active_ && floorCleared_;
  ls.bankedRunEmbers = bankedRunEmbers_;
  ls.deepestFloor = ctx_.session.labyrinth.deepestFloor;
  ls.totalRuns = ctx_.session.labyrinth.totalRuns;
  ls.bestStreak = ctx_.session.labyrinth.bestStreak;
  const Labyrinth2Tables& cfg = ctx_.data.Labyrinth2();
  for (const auto& [id, rank] : activeBoons_) {
    if (const Labyrinth2BoonDef* d = cfg.FindBoon(id)) {
      ls.activeBoons.push_back(LabyrinthActiveBoonView{d->id, d->patron, d->rarity, rank, d->maxRank, d->icon,
                                                       d->nameKey, d->descKey});
    }
  }
  for (const LabyrinthBoonOfferEntry& o : boonOffers_) {
    const Labyrinth2BoonDef* d = cfg.FindBoon(o.boonId);
    ls.boonOffers.push_back(LabyrinthBoonOfferView{o.boonId, o.patron, o.rarity, o.nextRank,
                                                   d != nullptr ? d->maxRank : 3, o.icon, o.nameKey, o.descKey});
  }
}

}  // namespace abyss
