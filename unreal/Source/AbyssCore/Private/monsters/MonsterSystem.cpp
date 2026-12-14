// MonsterSystem (monsters-ai.md 3.8-3.10, 5-9, 11-12, 14; combat-feel.md 17.4; DECISIONS M1-M10, W9). Owner area:
// monsters.
//
// Pointer safety: Spawn / respawn / hunt reveals push into `monsters_`, and ApplyDamage publishes MonsterKilledMsg whose
// handlers can reveal hunts (QuestProgressMsg -> SpawnDueHunts). Every loop that can reach such a path iterates ids
// and re-finds; no MonsterInstance pointer is kept across a publish.
#include "abyss/base/Platform.h"

#include "abyss/monsters/MonsterSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <utility>

#include "abyss/base/I18n.h"
#include "abyss/base/Math.h"
#include "abyss/base/StrUtil.h"
#include "abyss/combat/ActionCombat.h"
#include "abyss/combat/Combat.h"
#include "abyss/combat/HitFeedback.h"
#include "abyss/combat/StatusEffects.h"
#include "abyss/data/DataStore.h"
#include "abyss/data/MapData.h"
#include "abyss/hero/Hero.h"
#include "abyss/monsters/EliteAffixes.h"
#include "abyss/monsters/MonsterAbilities.h"
#include "abyss/monsters/MonsterDefs.h"
#include "abyss/monsters/OnDeath.h"
#include "abyss/monsters/Phases.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/save/SaveData.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/world/WorldState.h"
#include "abyss/world/Zone.h"

namespace abyss {

MonsterSystem::MonsterSystem(SimContext& ctx) : ctx_(ctx) {}

// =====================================================================================================================
// zone lifecycle
// =====================================================================================================================

std::string MonsterSystem::CurrentZoneId() const {
  if (ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) return ctx_.sys.zone->MapId();
  return ctx_.session.currentMap;
}

void MonsterSystem::BuildWorld() {
  if (worldOverride_) return;
  world_ = MonsterWorld{};
  ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return;
  world_.cols = zone->Grid().Cols();
  world_.rows = zone->Grid().Rows();
  world_.walkable = [zone](int32_t col, int32_t row) { return zone->Walkable(col, row); };
  world_.findPath = [zone](Vec2 from, Vec2 to, std::vector<TilePos>& out) {
    return zone->Paths().FindPath(from.x, from.y, to.x, to.y, out);
  };
  world_.safeZone = [zone](Vec2 p) { return zone->InSafeZone(p); };  // K5: the flee / kite steps keep out of camps
  world_.nearSafeZone = [zone](Vec2 p, double margin) { return zone->NearSafeZone(p, margin); };  // patrol keep-off
}

void MonsterSystem::SetWorldForTesting(MonsterWorld world) {
  world_ = std::move(world);
  if (!world_.safeZone) {  // K5: a test world keeps the zone's camps (read through the context at each call)
    SimContext* ctx = &ctx_;
    world_.safeZone = [ctx](Vec2 p) {
      const ZoneRuntime* zone = ctx->sys.zone;
      return zone != nullptr && zone->HasZone() && zone->InSafeZone(p);
    };
  }
  if (!world_.nearSafeZone) {  // the patrol keep-off reads the zone's camps the same way
    SimContext* ctx = &ctx_;
    world_.nearSafeZone = [ctx](Vec2 p, double margin) {
      const ZoneRuntime* zone = ctx->sys.zone;
      return zone != nullptr && zone->HasZone() && zone->NearSafeZone(p, margin);
    };
  }
  worldOverride_ = true;
  if (world_.cols > 0 && world_.rows > 0 && (world_.cols != preparedCols_ || world_.rows != preparedRows_)) {
    preparedCols_ = world_.cols;
    preparedRows_ = world_.rows;
    grid_.Reset(world_.cols, world_.rows);
    for (const MonsterInstance& m : monsters_) grid_.Insert(m.id, m.pos);
  }
}

void MonsterSystem::EnsureZoneGrid() {
  ZoneRuntime* zone = ctx_.sys.zone;
  if (worldOverride_ || zone == nullptr || !zone->HasZone()) return;
  const int32_t cols = zone->Grid().Cols(), rows = zone->Grid().Rows();
  if (preparedMapId_ == zone->MapId() && preparedCols_ == cols && preparedRows_ == rows) return;
  preparedMapId_ = zone->MapId();
  preparedCols_ = cols;
  preparedRows_ = rows;
  grid_.Reset(cols, rows);
  for (const MonsterInstance& m : monsters_) grid_.Insert(m.id, m.pos);
  BuildWorld();
}

void MonsterSystem::PrepareZone() {
  monsters_.clear();
  index_.clear();
  active_.clear();
  grid_.Clear();
  activeDue_ = true;
  miniBoss_ = kNoEntity;
  miniBossDialogueMonster_ = kNoEntity;
  miniBossSpawnedThisVisit_ = false;
  miniBossDialogueActive_ = false;
  huntLeaders_.clear();
  corpses_.Clear();  // K3: a zone's bodies stay in it
  rises_.clear();
  phaseSummons_.clear();  // K4
  feeds_.clear();
  nextPackId_ = 1;  // K5
  if (worldOverride_) return;  // a test world stays until the zone exits
  preparedMapId_.clear();
  preparedCols_ = preparedRows_ = 0;
  EnsureZoneGrid();
}

bool MonsterSystem::Walkable(int32_t col, int32_t row) const {
  if (world_.cols > 0 && world_.rows > 0 && (col < 0 || row < 0 || col >= world_.cols || row >= world_.rows)) {
    return false;
  }
  if (!world_.walkable) return true;
  return world_.walkable(col, row);
}

bool MonsterSystem::InSafeZone(Vec2 p) const {
  ZoneRuntime* zone = ctx_.sys.zone;
  return zone != nullptr && zone->HasZone() && zone->InSafeZone(p);  // any camp: distSq < safeR^2 (strict)
}

const SubDungeonDef* MonsterSystem::ZoneSubDungeon() const {
  const std::string id = CurrentZoneId();
  return id.empty() ? nullptr : ctx_.data.World().FindSubDungeon(id);
}

bool MonsterSystem::ZoneCleansed() const {
  const SubDungeonDef* sd = ZoneSubDungeon();
  return sd != nullptr && !sd->cleansedFlag.empty() && ctx_.session.HasFlag(sd->cleansedFlag);
}

int32_t MonsterSystem::AliveCount() const {
  int32_t n = 0;
  for (const MonsterInstance& m : monsters_) n += m.IsAlive() ? 1 : 0;
  return n;
}

bool MonsterSystem::GuardianAlive() const {
  for (const MonsterInstance& m : monsters_) {
    if (m.role == MonsterRole::SubDungeonMiniBoss && m.IsAlive()) return true;
  }
  return false;
}

bool MonsterSystem::RoleNeverRespawns(MonsterRole role) const {
  // Mini-bosses (zone / sub-dungeon) and seal keepers never respawn in the web; the rest is data (M4 / W9 / M7). K3: a
  // Raised body never respawns (monsters.md 1.3). K7: nothing respawns inside a sub-dungeon (implementation-plan.md 3
  // K7 "no respawn inside"; the web's regular sub-dungeon monsters did).
  if (role == MonsterRole::ZoneMiniBoss || role == MonsterRole::SubDungeonMiniBoss || role == MonsterRole::SealKeeper ||
      role == MonsterRole::Raised || role == MonsterRole::BreachWave) {
    return true;
  }
  if (ZoneSubDungeon() != nullptr) return true;
  const std::string_view name = EnumName(role);
  for (const std::string& r : ctx_.data.Monsters().ai.noRespawnRoles) {
    if (r == name) return true;
  }
  return false;
}

const ChapterDef* MonsterSystem::ZoneChapter() const {
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return nullptr;
  return ctx_.data.FindChapter(zone->MapId());
}

bool MonsterSystem::StoryBossBlocked() const {
  const ChapterDef* ch = ZoneChapter();
  const QuestSystem* quests = ctx_.sys.quests;
  if (ch == nullptr || quests == nullptr || ch->storyBossNotAfterQuestTurnIn.empty()) return false;
  // Before the chapter's main boss quest is first accepted/triggered, do not spawn the story boss.
  if (!quests->HasRecord(ch->storyBossNotAfterQuestTurnIn)) return true;
  if (!quests->IsTurnedIn(ch->storyBossNotAfterQuestTurnIn)) return false;
  // Chapter complete: farmable again (once per visit).
  return !(ch->storyBossFarmableAfterChapter && !ch->chapterCompleteQuest.empty() &&
           quests->IsTurnedIn(ch->chapterCompleteQuest));
}

bool MonsterSystem::IsBossIntroMonster(std::string_view defId) const {
  for (const BossIntroDef& intro : ctx_.data.Story().bossIntros) {
    if (intro.monsterId == defId) return true;
  }
  return false;
}

bool MonsterSystem::IsZoneBossMonster(std::string_view defId) const {
  if (defId.empty()) return false;
  if (IsBossIntroMonster(defId)) return true;
  if (defId == ctx_.data.Story().timing.finalBoss) return true;
  for (const ChapterDef& ch : ctx_.data.Monsters().ai.chapters) {
    if (!ch.storyBossId.empty() && defId == ch.storyBossId) return true;
  }
  const MonsterDef* def = ctx_.data.Monsters().Find(defId);
  return def != nullptr && (def->isMiniBoss || def->isSubDungeonMiniBoss);
}

bool MonsterSystem::MainQuestBossLocked(std::string_view defId) const {
  const QuestSystem* quests = ctx_.sys.quests;
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (quests == nullptr || zone == nullptr || !zone->HasZone() || ZoneSubDungeon() != nullptr) return false;
  const ChapterDef* ch = ZoneChapter();
  if (ch != nullptr && !ch->storyBossId.empty() && defId == ch->storyBossId) {
    return StoryBossBlocked();
  }
  if (!IsBossIntroMonster(defId)) return false;
  const std::string& zoneId = zone->MapId();
  for (const QuestDef& q : ctx_.data.Quests().quests) {
    if (q.category != QuestCategory::Main || q.zone != zoneId) continue;
    for (const QuestObjectiveDef& o : q.objectives) {
      if (o.type == ObjectiveType::Kill && o.targetId == defId) {
        return !quests->HasRecord(q.id);
      }
    }
  }
  return false;
}

void MonsterSystem::SpawnZonePopulation() {
  PrepareZone();
  ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return;
  const MapDef& map = zone->Map();
  const std::string zoneId = zone->MapId();
  const MonsterTables& tables = ctx_.data.Monsters();
  const MonsterAiDef& ai = tables.ai;
  Rng& rng = ctx_.Rand(RngStream::Ai);
  const int32_t cols = world_.cols > 0 ? world_.cols : map.cols;
  const int32_t rows = world_.rows > 0 ? world_.rows : map.rows;
  const ChapterDef* chapter = ZoneChapter();  // DR18 [R1]: the story boss of this zone's chapter row
  const std::string storyBossId = chapter != nullptr ? chapter->storyBossId : std::string();
  // K7: a cleansed sub-dungeon stays empty (no draw); in a sub-dungeon the elites roll the parent zone's affix count.
  const SubDungeonDef* subDungeon = ZoneSubDungeon();
  if (ZoneCleansed()) {
    SeedCorpses();
    return;
  }
  for (size_t entry = 0; entry < map.spawns.size(); ++entry) {  // data order
    const MapSpawnDef& spawn = map.spawns[entry];
    // K5: the entry is one pack; its members in mix order (else count x monsterId), the leader the first of its id. A
    // member whose definition is unknown (or the story boss after its quest) is skipped before its placement draws.
    // K6: a spawn variant whose world flag is set replaces the members (`count` x its monster, no leader).
    std::vector<SpawnMember> members;
    ExpandSpawnMembersNow(spawn, ctx_.session.worldFlags, members);
    // Phase 4 [R4] (b): a spawn variant drops the entry's dormant block (its monsters have no hang pose / Rise).
    const bool dormantNow = spawn.dormant.present && ActiveSpawnVariant(spawn, ctx_.session.worldFlags) == nullptr;
    const uint32_t pack = members.empty() ? 0 : NewPackId();
    const MonsterDef* base = nullptr;
    MonsterRole role = MonsterRole::Regular;
    MonsterDef def;
    for (size_t i = 0; i < members.size(); ++i) {
      if (i == 0 || members[i].monsterId != members[i - 1].monsterId) {
        base = tables.FindForZone(zoneId, members[i].monsterId);
        if (base == nullptr) continue;
        role = MonsterRole::Regular;
        if (MainQuestBossLocked(base->id)) {
          base = nullptr;
          continue;
        }
        if (!storyBossId.empty() && base->id == storyBossId) {
          if (chapter->storyBossOncePerVisit) role = MonsterRole::StoryBoss;  // never respawns within the visit
        }
        def = ScaleMonsterForDifficulty(*base, ctx_.data.Combat().difficulty, ctx_.session.difficulty);
      }
      if (base == nullptr) continue;
      // M10 (FIX Q16): up to placementTries jittered tiles (2 draws each, col first; walkable, outside safe zones),
      // then the anchor itself. K7: a dormant entry with a `line` stands in formation instead - member i on the
      // anchor + i x the step (no draw; the anchor when that tile is not walkable).
      bool placed = false;
      TilePos tile = spawn.pos;
      const bool formation = dormantNow && spawn.dormant.hasLine;
      if (formation) {
        const TilePos at = DormantLineTile(spawn, static_cast<int32_t>(i));
        if (Walkable(at.col, at.row)) {
          tile = at;
          placed = true;
        }
      }
      // Phase 4 [R6]: a tethered monster stands inside its tether from the first moment - on its tether's centre when
      // that is authored and walkable, else on the anchor (no placement draw either way).
      const bool tethered = !formation && def.tether.present;
      if (tethered && def.tether.hasCentre && Walkable(def.tether.centre.col, def.tether.centre.row)) {
        tile = def.tether.centre;
        placed = true;
      }
      for (int32_t attempt = 0; !formation && !tethered && attempt < ai.placementTries; ++attempt) {
        const int32_t c = Clamp(spawn.pos.col + rng.RandomInt(-ai.spawnJitter, ai.spawnJitter), 1, cols - 2);
        const int32_t r = Clamp(spawn.pos.row + rng.RandomInt(-ai.spawnJitter, ai.spawnJitter), 1, rows - 2);
        if (!Walkable(c, r)) continue;
        if (InSafeZone(Vec2(c, r))) continue;
        tile = TilePos{c, r};
        placed = true;
        break;
      }
      if (!placed) {
        if (!Walkable(spawn.pos.col, spawn.pos.row)) continue;
        tile = spawn.pos;
      }
      MonsterSpawnParams p;
      p.baseDef = &def;
      p.alreadyScaled = true;
      p.tile = tile;
      p.hasHome = true;  // K2 / K4: the dais is the authored tile, not the jittered one (no RNG draw)
      p.home = spawn.pos;
      p.role = role;
      p.rollAffixes = def.elite;
      p.packId = pack;  // K5
      p.packLeader = members[i].leader;
      p.spawnEntry = static_cast<int32_t>(entry);  // K6
      p.spawnMember = static_cast<int32_t>(i);
      if (subDungeon != nullptr) p.affixZone = subDungeon->parentZone;  // K7
      if (dormantNow) {  // K7 (Phase 4 [R4]: not under a spawn variant)
        p.dormant = true;
        p.dormantEntry = true;
        p.dormantWakeRange = spawn.dormant.wakeRange;
        p.dormantRise = spawn.dormant.rise;
        if (spawn.dormant.hasFace) {
          const double a = spawn.dormant.faceDeg * (kPi / 180.0);
          p.hasFacing = true;
          p.facing = Vec2(DetCos(a), DetSin(a));  // Det*: bit-identical on every platform
        }
      }
      MonsterDef leaderDef;
      if (members[i].leader && spawn.leader.elite && !def.elite) {  // K5: an elite leader rolls the zone's affixes
        leaderDef = def;
        leaderDef.elite = true;
        p.baseDef = &leaderDef;
        p.rollAffixes = true;
      }
      Spawn(p);
    }
  }
  SeedCorpses();  // K3: after the population (no RNG)
}

void MonsterSystem::SpawnMiniBoss() {
  if (miniBossSpawnedThisVisit_ && ctx_.data.Monsters().ai.miniBossOncePerVisit) return;  // M7
  miniBossSpawnedThisVisit_ = true;
  miniBoss_ = kNoEntity;
  ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return;
  EnsureZoneGrid();
  if (const SubDungeonDef* sd = ctx_.data.World().FindSubDungeon(zone->MapId())) {
    if (ZoneCleansed()) return;    // K7: a cleansed sub-dungeon has no guardian
    SpawnSubDungeonMiniBoss(*sd);  // 8.5: the sub-dungeon's boss replaces the zone mini-boss
    return;
  }
  const MonsterTables& tables = ctx_.data.Monsters();
  const MiniBossEntry* entry = tables.MiniBossFor(zone->MapId());
  if (entry == nullptr || !entry->hasSpawn) return;
  const MonsterDef* def = tables.Find(entry->monsterId);
  if (def == nullptr) return;
  const TilePos tile = entry->spawn;
  const int32_t cols = world_.cols > 0 ? world_.cols : zone->Map().cols;
  const int32_t rows = world_.rows > 0 ? world_.rows : zone->Map().rows;
  if (tile.col < 0 || tile.col >= cols || tile.row < 0 || tile.row >= rows) return;  // no walkability check (web)
  MonsterSpawnParams p;
  p.baseDef = def;
  p.tile = tile;
  p.role = MonsterRole::ZoneMiniBoss;
  p.rollAffixes = true;  // always elite
  miniBoss_ = Spawn(p);
}

bool MonsterSystem::OpenQuestNeedsKill(std::string_view defId) const {
  const QuestSystem* quests = ctx_.sys.quests;
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (quests == nullptr || zone == nullptr || !zone->HasZone() || defId.empty()) return false;
  for (const auto& [q, p] : quests->OpenQuests()) {
    if (p->status != QuestStatus::Active || q->zone != zone->MapId()) continue;
    for (size_t i = 0; i < q->objectives.size() && i < p->objectives.size(); ++i) {
      const QuestObjectiveDef& o = q->objectives[i];
      if (o.type == ObjectiveType::Kill && o.targetId == defId && p->objectives[i] < o.required) return true;
    }
  }
  return false;
}

void MonsterSystem::SpawnMiniBossForQuests() {
  ZoneRuntime* zone = ctx_.sys.zone;
  if (ctx_.sys.quests == nullptr || zone == nullptr || !zone->HasZone()) return;
  if (ctx_.data.World().FindSubDungeon(zone->MapId()) != nullptr) return;
  const MiniBossEntry* entry = ctx_.data.Monsters().MiniBossFor(zone->MapId());
  if (entry == nullptr || !entry->hasSpawn) return;
  if (const MonsterInstance* m = Find(miniBoss_); m != nullptr && m->IsAlive()) return;
  if (!OpenQuestNeedsKill(entry->monsterId)) return;
  miniBossSpawnedThisVisit_ = false;
  SpawnMiniBoss();
}

std::vector<EntityId> MonsterSystem::SpawnStoryBossForQuests() {
  std::vector<EntityId> out;
  ZoneRuntime* zone = ctx_.sys.zone;
  const MonsterTables& tables = ctx_.data.Monsters();
  const ChapterDef* chapter = ZoneChapter();  // DR18 [R1]: this zone's chapter row
  if (ctx_.sys.quests == nullptr || zone == nullptr || !zone->HasZone()) {
    return out;
  }
  if (ctx_.data.World().FindSubDungeon(zone->MapId()) != nullptr) return out;
  const std::string storyBossId = chapter != nullptr ? chapter->storyBossId : std::string();
  const MapDef& map = zone->Map();
  const std::string zoneId = zone->MapId();

  // Collect every zone boss (chapter story boss or overworld BossIntro boss) eligible to spawn on quest acceptance.
  std::vector<std::string> bossIds;
  if (!storyBossId.empty()) bossIds.push_back(storyBossId);
  for (const MapSpawnDef& spawn : map.spawns) {
    if (IsBossIntroMonster(spawn.monsterId) &&
        std::find(bossIds.begin(), bossIds.end(), spawn.monsterId) == bossIds.end()) {
      bossIds.push_back(spawn.monsterId);
    }
  }
  if (bossIds.empty()) return out;

  EnsureZoneGrid();
  for (const std::string& bossId : bossIds) {
    if (MainQuestBossLocked(bossId)) continue;
    bool present = false;
    for (const MonsterInstance& m : monsters_) {
      if (m.def.id != bossId) continue;
      if (m.IsAlive() || RespawnPending(m.id)) {
        present = true;
        break;
      }
    }
    if (present || !OpenQuestNeedsKill(bossId)) continue;
    for (const MapSpawnDef& spawn : map.spawns) {  // its spawn entries, at their anchors (no placement draw)
      const MonsterDef* base = tables.FindForZone(zoneId, spawn.monsterId);
      if (base == nullptr || base->id != bossId) continue;
      const MonsterDef def = ScaleMonsterForDifficulty(*base, ctx_.data.Combat().difficulty, ctx_.session.difficulty);
      TilePos tile = spawn.pos;
      if (def.tether.present && def.tether.hasCentre && Walkable(def.tether.centre.col, def.tether.centre.row)) {
        tile = def.tether.centre;
      }
      if (!Walkable(tile.col, tile.row)) continue;
      for (int32_t i = 0; i < spawn.count; ++i) {
        MonsterSpawnParams p;
        p.baseDef = &def;
        p.alreadyScaled = true;
        p.tile = tile;
        p.role = (chapter != nullptr && bossId == storyBossId && chapter->storyBossOncePerVisit)
                     ? MonsterRole::StoryBoss
                     : MonsterRole::Regular;
        p.rollAffixes = def.elite;
        const EntityId id = Spawn(p);
        if (id != kNoEntity) out.push_back(id);
      }
    }
  }
  return out;
}

EntityId MonsterSystem::SpawnSubDungeonMiniBoss(const SubDungeonDef& sd) {
  EnsureZoneGrid();
  const MonsterDef* def = ctx_.data.Monsters().Find(sd.miniBossId);
  if (def == nullptr) return kNoEntity;
  const TilePos tile = sd.miniBossPos;
  if (tile.col < 0 || tile.col >= sd.cols || tile.row < 0 || tile.row >= sd.rows) return kNoEntity;
  MonsterSpawnParams p;
  p.baseDef = def;
  p.tile = tile;
  p.role = MonsterRole::SubDungeonMiniBoss;
  p.rollAffixes = true;
  p.affixZone = sd.parentZone;  // rolled with the parent zone's affix count
  // 3B review: he pays once per save. A guardian this hero has killed before stands again (an uncleansed sub-dungeon
  // is rebuilt on every entry) spent: his kill counts and gives nothing (MonsterKilledMsg::spent).
  p.spent = ctx_.session.GuardianSlain(sd.id);
  // 3B review: the guard entry's pack is his (MapSpawnDef::guard; the population spawned before him, no draw here).
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (zone != nullptr && zone->HasZone()) {
    const std::vector<MapSpawnDef>& spawns = zone->Map().spawns;
    for (const MonsterInstance& g : monsters_) {
      if (g.spawnEntry < 0 || static_cast<size_t>(g.spawnEntry) >= spawns.size() || g.packId == 0) continue;
      if (!spawns[static_cast<size_t>(g.spawnEntry)].guard) continue;
      p.packId = g.packId;
      break;
    }
  }
  miniBoss_ = Spawn(p);
  return miniBoss_;
}

void MonsterSystem::OnZoneExit() {
  for (const MonsterInstance& m : monsters_) {
    ctx_.events.Emit(EvEntityDespawned{m.id, EntityKind::Monster, DespawnReason::ZoneUnload});
  }
  monsters_.clear();
  index_.clear();
  grid_.Clear();
  active_.clear();
  activeDue_ = true;
  miniBoss_ = kNoEntity;
  miniBossDialogueMonster_ = kNoEntity;
  miniBossSpawnedThisVisit_ = false;
  miniBossDialogueActive_ = false;
  huntLeaders_.clear();
  corpses_.Clear();  // K3: dropped silently with the zone (UE drops its husks with the zone)
  rises_.clear();
  phaseSummons_.clear();  // K4: queued phase summons and Feeds go with the zone (arenas with their monsters)
  feeds_.clear();
  worldOverride_ = false;
  world_ = MonsterWorld{};
  preparedMapId_.clear();
  preparedCols_ = preparedRows_ = 0;
  ctx_.timers.CancelIf([](const Timer& t) { return t.owner == TimerOwner::Monsters; });
}

// =====================================================================================================================
// spawning
// =====================================================================================================================

MonsterInstance MonsterSystem::MakeInstance(const MonsterDef& def, TilePos tile, MonsterRole role) {
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  MonsterInstance m;
  m.id = ctx_.ids.Next();
  m.def = def;
  m.originalDef = def;
  m.role = role;
  m.noRespawn = RoleNeverRespawns(role);
  m.hp = m.maxHp = def.hp;
  m.maxPoise = ComputeMonsterMaxPoise(ctx_.data.Combat().action3a, m);
  m.poise = m.maxPoise;
  m.stats = MonsterBaseStats(def, ai);
  m.pos = tile.Center();
  m.prevPos = m.pos;
  m.spawnAnchor = tile;
  m.homeTile = tile;
  m.state = MonsterState::Idle;
  m.active = false;  // joins the activity set at its next refresh (3.8)
  PhaseAbilitiesOff(def, 0, m.abilityOff);  // K4: abilities its phase table switches on later start off
  ApplyPhaseRow(m);  // Phase 4 [R6]: phase 0's base tether (re-applied wherever the home tile moves)
  return m;
}

void MonsterSystem::RollAffixesInto(MonsterInstance& m, std::string_view zoneId) {
  const std::vector<EliteAffixType> affixes = RollEliteAffixes(ctx_.data.Combat().eliteAffixes, zoneId,
                                                               ctx_.Rand(RngStream::Ai), m.def.family,
                                                               MonsterMayRise(m.role, m.def));
  if (!affixes.empty()) ApplyEliteAffixes(m, affixes, ctx_.data.Combat().eliteAffixes, ctx_.data.Monsters().ai);
}

namespace {
// 2F review (SAVE-R5): the roles whose affix roll is pinned until they die.
bool MonsterSysPinsAffixes(MonsterRole r) { return r == MonsterRole::StoryBoss || r == MonsterRole::ZoneMiniBoss; }
}  // namespace

void MonsterSystem::PinnedAffixesInto(MonsterInstance& m, std::string_view zoneId) {
  const std::string zone = CurrentZoneId();
  const EliteAffixTable& table = ctx_.data.Combat().eliteAffixes;
  for (const BossAffixPin& pin : bossAffixes_) {
    if (pin.zone != zone || pin.monsterId != m.def.id) continue;
    // A pin from older data keeps only what the monster may still roll.
    const bool canRise = MonsterMayRise(m.role, m.def);
    std::vector<EliteAffixType> kept;
    for (EliteAffixType t : pin.affixes) {
      if (table.RollableFor(t, m.def.family) && (canRise || !table.Def(t).riseAgain.present)) kept.push_back(t);
    }
    if (!kept.empty()) ApplyEliteAffixes(m, kept, table, ctx_.data.Monsters().ai);
    m.affixesPinned = true;
    return;
  }
  RollAffixesInto(m, zoneId);  // pinned at its first fight (PinAffixesInFight)
}

void MonsterSystem::PinAffixesInFight(MonsterInstance& m) {
  if (m.affixesPinned || !MonsterSysPinsAffixes(m.role)) return;
  m.affixesPinned = true;
  BossAffixPin pin;
  pin.zone = CurrentZoneId();
  pin.monsterId = m.def.id;
  for (const MonsterAffix& a : m.affixes) pin.affixes.push_back(a.type);
  std::erase_if(bossAffixes_, [&](const BossAffixPin& p) { return p.zone == pin.zone && p.monsterId == pin.monsterId; });
  bossAffixes_.push_back(std::move(pin));
  NormalizeBossAffixPins(bossAffixes_);
}

void MonsterSystem::EmitSpawned(const MonsterInstance& m) {
  ctx_.events.Emit(EvEntitySpawned{m.id, EntityKind::Monster, m.def.id, m.def.spriteKey, m.pos, m.heading,
                                   m.visualScale});
}

void MonsterSystem::PublishAggro(const MonsterInstance& m, MonsterState previous) {
  ctx_.bus.Publish(MonsterAggroMsg{m.id, m.def.id, m.pos, previous});
}

EntityId MonsterSystem::AddInstance(MonsterInstance&& m, bool startChasing) {
  EnsureZoneGrid();
  if (startChasing) m.state = MonsterState::Chase;
  const EntityId id = m.id;
  const Vec2 pos = m.pos;
  monsters_.push_back(std::move(m));
  IndexAdd(id, static_cast<uint32_t>(monsters_.size() - 1));
  grid_.Insert(id, pos);
  const MonsterInstance& added = monsters_.back();
  EmitSpawned(added);
  if (startChasing) PublishAggro(added, MonsterState::Idle);  // ambush / rescue / defend: created chasing (A7)
  return id;
}

EntityId MonsterSystem::Spawn(const MonsterSpawnParams& p) {
  if (p.baseDef == nullptr) return kNoEntity;
  const MonsterDef def = p.alreadyScaled
                             ? *p.baseDef
                             : ScaleMonsterForDifficulty(*p.baseDef, ctx_.data.Combat().difficulty, ctx_.session.difficulty);
  MonsterInstance m = MakeInstance(def, p.tile, p.role);
  if (p.hasHome) {
    m.homeTile = p.home;
    ApplyPhaseRow(m);  // [R6]: the base tether's default centre is the authored home
  }
  m.packId = p.packId;  // K5
  m.packLeader = p.packLeader;
  m.spawnEntry = p.spawnEntry;  // K6
  m.spawnMember = p.spawnMember;
  m.dormant = p.dormant;  // K7
  m.dormantWakeRange = p.dormantWakeRange;
  m.dormantRise = p.dormantRise;
  m.dormantEntry = p.dormantEntry;  // Phase 4 [R4]
  if (p.hasFacing) m.heading = p.facing;
  m.guaranteedLoot = p.guaranteedLoot;
  m.spent = p.spent;  // K7 (3B review)
  m.huntId = p.huntId;
  m.visualScale = p.visualScale;
  if (p.rollAffixes) {
    const std::string zone = p.affixZone.empty() ? CurrentZoneId() : p.affixZone;
    if (MonsterSysPinsAffixes(m.role)) {
      PinnedAffixesInto(m, zone);  // 2F review: the story boss / zone mini-boss keep their roll until they die
    } else {
      RollAffixesInto(m, zone);
    }
  } else if (p.givenAffixes != nullptr) {
    // K6: a shared roll; the member keeps the affixes its family may roll, and is elite when it keeps one.
    const EliteAffixTable& table = ctx_.data.Combat().eliteAffixes;
    std::vector<EliteAffixType> kept;
    const bool canRise = MonsterMayRise(m.role, m.def);
    for (EliteAffixType t : *p.givenAffixes) {
      if (table.RollableFor(t, m.def.family) && (canRise || !table.Def(t).riseAgain.present)) kept.push_back(t);
    }
    if (!kept.empty()) {
      m.def.elite = true;
      m.originalDef.elite = true;
      ApplyEliteAffixes(m, kept, table, ctx_.data.Monsters().ai);
    }
  }
  return AddInstance(std::move(m), p.startChasing);
}

void MonsterSystem::SpawnDueHunts(bool announce) {
  const QuestSystem* quests = ctx_.sys.quests;
  ZoneRuntime* zone = ctx_.sys.zone;
  if (quests == nullptr || zone == nullptr || !zone->HasZone()) return;
  // Drop dead leaders: a re-trigger while the quest is still due spawns a fresh leader and pack.
  std::vector<std::pair<std::string, EntityId>> alive;
  for (auto& [huntId, leader] : huntLeaders_) {
    const MonsterInstance* m = Find(leader);
    if (m != nullptr && m->IsAlive()) alive.emplace_back(huntId, leader);
  }
  huntLeaders_.swap(alive);
  std::vector<std::string> present;
  for (const auto& [huntId, leader] : huntLeaders_) present.push_back(huntId);
  const std::vector<std::pair<const QuestDef*, const QuestProgress*>> open = quests->OpenQuests();
  const std::vector<DueHunt> due = HuntsToSpawn(open, zone->MapId(), present, ctx_.data.Monsters().hunts);
  SpawnHunts(due, announce);
}

void MonsterSystem::SpawnHunts(std::span<const DueHunt> due, bool announce) {
  if (due.empty()) return;
  EnsureZoneGrid();
  const MonsterTables& tables = ctx_.data.Monsters();
  const MonsterAiDef& ai = tables.ai;
  const DifficultyTable& diff = ctx_.data.Combat().difficulty;
  const std::string zoneId = CurrentZoneId();
  Rng& rng = ctx_.Rand(RngStream::Ai);
  const std::function<bool(int32_t, int32_t)> walkable = [this](int32_t c, int32_t r) { return Walkable(c, r); };
  for (const DueHunt& d : due) {
    if (d.hunt == nullptr) continue;
    const HuntDef& hunt = *d.hunt;
    const MonsterDef* base = tables.FindForZone(zoneId, hunt.monsterId);
    if (base == nullptr) continue;
    TilePos spot = hunt.spawn;
    if (!Walkable(spot.col, spot.row) && !FindWalkableNear(hunt.spawn, ai.huntSpotSearchRadius, walkable, spot)) {
      continue;  // retried on the next trigger
    }
    const MonsterDef def =
        ScaleMonsterForDifficulty(MakeHuntDefinition(*base, hunt, ai, hunt.name), diff, ctx_.session.difficulty);
    const uint32_t pack = NewPackId();  // K5: the hunt's leader leads its minions
    MonsterSpawnParams lp;
    lp.packId = pack;
    lp.packLeader = true;
    lp.baseDef = &def;
    lp.alreadyScaled = true;
    lp.tile = spot;
    lp.role = MonsterRole::HuntLeader;
    lp.rollAffixes = true;  // always
    lp.huntId = hunt.huntId;
    lp.visualScale = ai.huntVisualScale;
    const EntityId leader = Spawn(lp);
    huntLeaders_.emplace_back(hunt.huntId, leader);

    const MonsterDef* minionBase = hunt.hasMinions ? tables.FindForZone(zoneId, hunt.minionMonsterId) : nullptr;
    if (minionBase != nullptr) {
      const MonsterDef mdef = ScaleMonsterForDifficulty(*minionBase, diff, ctx_.session.difficulty);
      for (int32_t i = 0; i < hunt.minionCount; ++i) {
        const int32_t c = spot.col + rng.RandomInt(-ai.huntMinionJitter, ai.huntMinionJitter);  // no clamp (web)
        const int32_t r = spot.row + rng.RandomInt(-ai.huntMinionJitter, ai.huntMinionJitter);
        if (!Walkable(c, r)) continue;  // one attempt each
        MonsterSpawnParams mp;
        mp.baseDef = &mdef;
        mp.alreadyScaled = true;
        mp.tile = TilePos{c, r};
        mp.role = MonsterRole::HuntMinion;
        mp.rollAffixes = false;  // never, even for an elite base
        mp.packId = pack;
        Spawn(mp);
      }
    }

    if (announce) {
      ctx_.events.Log(MakeLoc("zone.quest.huntRevealed", {KeyArg("name", def.nameKey)}), LogType::System);
      ctx_.events.Emit(EvCameraShake{ai.huntRevealShakeMs, ai.huntRevealShakeIntensity});
      ctx_.events.Emit(EvHuntRevealed{hunt.huntId});
    }
  }
}

namespace {
// TickEliteBehaviours: where an elite blink may land (2F; web parity keeps the web's blink anywhere).
bool BlinkInBounds(const MonsterInstance& m, const MonsterAiDef& ai, Vec2 to) {
  if (ai.leashMode != LeashMode::Returning) return true;
  const double range = MonsterLeashRange(m, ai);  // 2F review: a bound fight's leash (MonsterAI.h)
  if (DistSq(to, MonsterLeashCentre(m)) > range * range) return false;
  return !m.hasTether || DistSq(to, m.tetherCentre) <= m.tetherRadius * m.tetherRadius;
}

// findWalkableTile (RandomEventSystem, monsters 6.4): the clamped tile itself, else rings 1..maxRadius (dr outer, dc
// inner, ring edges only) inside [1, size - 2].
bool MonsterSysFindWalkableTile(TilePos preferred, int32_t cols, int32_t rows, int32_t maxRadius,
                                const std::function<bool(int32_t, int32_t)>& walkable, TilePos& out) {
  const int32_t pc = Clamp(preferred.col, 1, cols - 2);
  const int32_t pr = Clamp(preferred.row, 1, rows - 2);
  if (walkable(pc, pr)) {
    out = TilePos{pc, pr};
    return true;
  }
  for (int32_t radius = 1; radius <= maxRadius; ++radius) {
    for (int32_t dr = -radius; dr <= radius; ++dr) {
      for (int32_t dc = -radius; dc <= radius; ++dc) {
        if (std::abs(dr) != radius && std::abs(dc) != radius) continue;
        const int32_t nr = pr + dr, nc = pc + dc;
        if (nr >= 1 && nr < rows - 1 && nc >= 1 && nc < cols - 1 && walkable(nc, nr)) {
          out = TilePos{nc, nr};
          return true;
        }
      }
    }
  }
  return false;
}
}  // namespace

std::vector<EntityId> MonsterSystem::SpawnAmbush(std::span<const std::string> monsterIds, int32_t count, Vec2 centre,
                                                 double minDist, double distRange, MonsterRole role) {
  std::vector<EntityId> out;
  EnsureZoneGrid();
  const std::string zoneId = CurrentZoneId();
  const MonsterTables& tables = ctx_.data.Monsters();
  const ZoneMonsterList* zoneList = tables.ZoneList(zoneId);
  Rng& rng = ctx_.Rand(RngStream::Events);
  int32_t cols = world_.cols, rows = world_.rows;
  if ((cols <= 0 || rows <= 0) && ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) {
    cols = ctx_.sys.zone->Map().cols;
    rows = ctx_.sys.zone->Map().rows;
  }
  const std::function<bool(int32_t, int32_t)> walkable = [this](int32_t c, int32_t r) { return Walkable(c, r); };
  for (int32_t i = 0; i < count; ++i) {
    std::string id;
    if (!monsterIds.empty()) {
      id = monsterIds[rng.Index(monsterIds.size())];  // floor(rand * len)
      if (IsZoneBossMonster(id)) {
        id.clear();
        if (zoneList != nullptr) {
          for (const std::string& candidate : zoneList->monsterIds) {
            if (!IsZoneBossMonster(candidate)) {
              id = candidate;
              break;
            }
          }
        }
        if (id.empty()) continue;
      }
    } else if (zoneList != nullptr && !zoneList->monsterIds.empty()) {
      id = zoneList->monsterIds.front();  // fallback: first non-boss monster in the zone list
      for (const std::string& candidate : zoneList->monsterIds) {
        if (!IsZoneBossMonster(candidate)) {
          id = candidate;
          break;
        }
      }
    } else {
      continue;
    }
    const MonsterDef* base = tables.FindForZone(zoneId, id);
    if (base == nullptr) continue;  // before the placement draws (web order)
    const double angle = rng.Float01() * kTwoPi;
    const double dist = minDist + rng.Float01() * distRange;
    const TilePos preferred{JsRoundInt(centre.x + DetCos(angle) * dist), JsRoundInt(centre.y + DetSin(angle) * dist)};
    TilePos tile;
    if (cols < 3 || rows < 3 || !MonsterSysFindWalkableTile(preferred, cols, rows, 5, walkable, tile)) continue;
    MonsterSpawnParams p;
    p.baseDef = base;  // difficulty-scaled by Spawn; never affixes (monsters 1.3)
    p.tile = tile;
    p.role = role;
    p.rollAffixes = false;
    p.startChasing = true;
    const EntityId e = Spawn(p);
    if (e != kNoEntity) out.push_back(e);
  }
  return out;
}

std::vector<EntityId> MonsterSystem::SpawnChampionPack(const ZoneEventDataDef::AmbushChampionDef& champion, Vec2 centre,
                                                       double minDist, double distRange, MonsterRole role) {
  std::vector<EntityId> out;
  if (!champion.present) return out;
  EnsureZoneGrid();
  const std::string zoneId = CurrentZoneId();
  const MonsterTables& tables = ctx_.data.Monsters();
  int32_t cols = world_.cols, rows = world_.rows;
  if ((cols <= 0 || rows <= 0) && ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) {
    cols = ctx_.sys.zone->Map().cols;
    rows = ctx_.sys.zone->Map().rows;
  }
  // The shared roll (Ai stream, once): the leader's family pool, else the first known member's.
  std::vector<EliteAffixType> shared;
  if (champion.sharedAffix) {
    const MonsterDef* lead = champion.leader.empty() ? nullptr : tables.FindForZone(zoneId, champion.leader);
    for (size_t k = 0; lead == nullptr && k < champion.mix.size(); ++k) {
      lead = tables.FindForZone(zoneId, champion.mix[k].monsterId);
    }
    if (lead != nullptr) {
      shared = RollEliteAffixes(ctx_.data.Combat().eliteAffixes, zoneId, ctx_.Rand(RngStream::Ai), lead->family,
                                MonsterMayRise(role, *lead));
    }
  }
  Rng& rng = ctx_.Rand(RngStream::Events);
  const std::function<bool(int32_t, int32_t)> walkable = [this](int32_t c, int32_t r) { return Walkable(c, r); };
  const uint32_t pack = NewPackId();
  bool led = false;
  for (const MapSpawnMixDef& e : champion.mix) {
    const MonsterDef* base = IsZoneBossMonster(e.monsterId) ? nullptr : tables.FindForZone(zoneId, e.monsterId);
    for (int32_t i = 0; i < e.count; ++i) {
      if (base == nullptr) continue;  // before the placement draws (as SpawnAmbush)
      const double angle = rng.Float01() * kTwoPi;
      const double dist = minDist + rng.Float01() * distRange;
      const TilePos preferred{JsRoundInt(centre.x + DetCos(angle) * dist), JsRoundInt(centre.y + DetSin(angle) * dist)};
      TilePos tile;
      if (cols < 3 || rows < 3 || !MonsterSysFindWalkableTile(preferred, cols, rows, 5, walkable, tile)) continue;
      MonsterSpawnParams p;
      p.baseDef = base;  // difficulty-scaled by Spawn
      p.tile = tile;
      p.role = role;
      p.rollAffixes = false;
      p.givenAffixes = champion.sharedAffix ? &shared : nullptr;
      p.startChasing = true;
      p.packId = pack;
      p.packLeader = !led && !champion.leader.empty() && e.monsterId == champion.leader;
      p.guaranteedLoot = p.packLeader ? champion.leaderLoot : ItemQuality::Normal;
      const EntityId id = Spawn(p);
      if (id == kNoEntity) continue;
      led = led || p.packLeader;
      out.push_back(id);
    }
  }
  return out;
}

std::vector<EntityId> MonsterSystem::SpawnDefendWave(Vec2 target, int32_t waveIndex, const DefendWaveSpec& spec) {
  std::vector<EntityId> out;
  EnsureZoneGrid();
  const std::string zoneId = CurrentZoneId();
  const MonsterTables& tables = ctx_.data.Monsters();
  const MonsterAiDef& ai = tables.ai;
  const ZoneMonsterList* zoneList = tables.ZoneList(zoneId);
  const bool composed = !spec.composition.empty();
  if (waveIndex < 0) return out;
  if (!composed && (zoneList == nullptr || zoneList->monsterIds.empty())) return out;
  int32_t cols = world_.cols, rows = world_.rows;
  if ((cols <= 0 || rows <= 0) && ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) {
    cols = ctx_.sys.zone->Map().cols;
    rows = ctx_.sys.zone->Map().rows;
  }
  // K1 composition: the wave's ids in list order (each entry `count` times).
  std::vector<std::string_view> composedIds;
  for (const DefendWaveEntry& e : spec.composition) {
    for (int32_t c = 0; c < e.count; ++c) composedIds.emplace_back(e.monsterId);
  }
  // Random defend-wave pool (when `spec.composition` is empty): exclude zone/story/final/mini bosses so a defend wave
  // can never spawn a chapter boss or trigger endgame/story boss sequences.
  std::vector<std::string_view> randomPool;
  if (!composed) {
    randomPool.reserve(zoneList->monsterIds.size());
    for (const std::string& id : zoneList->monsterIds) {
      if (!IsZoneBossMonster(id)) randomPool.emplace_back(id);
    }
    if (randomPool.empty()) {
      for (const std::string& id : zoneList->monsterIds) randomPool.emplace_back(id);
    }
  }
  Rng& rng = ctx_.Rand(RngStream::Ai);
  const int32_t n = composed ? static_cast<int32_t>(composedIds.size()) : ai.defendWaveBaseCount + waveIndex;
  const int32_t lo = ai.defendWaveEdgeMargin;
  const double approach = spec.approachDeg * kPi / 180.0;
  for (int32_t i = 0; i < n; ++i) {
    const double k = static_cast<double>(i), count = static_cast<double>(n);
    const double angle = spec.hasApproach ? approach + kPi * ((k + 0.5) / count - 0.5) : kTwoPi * k / count;
    const int32_t col = JsRoundInt(target.x + DetCos(angle) * ai.defendWaveRadius);
    const int32_t row = JsRoundInt(target.y + DetSin(angle) * ai.defendWaveRadius);
    const MonsterDef* base = nullptr;
    if (composed) {
      const std::string_view cid = composedIds[static_cast<size_t>(i)];
      base = IsZoneBossMonster(cid) ? nullptr : tables.FindForZone(zoneId, cid);
    } else {
      const int32_t len = static_cast<int32_t>(randomPool.size());
      base = tables.Find(randomPool[static_cast<size_t>(rng.RandomInt(0, len - 1))]);
    }
    if (base == nullptr) continue;
    const MonsterDef def = ScaleDefendWave(
        ScaleMonsterForDifficulty(*base, ctx_.data.Combat().difficulty, ctx_.session.difficulty), waveIndex, ai);
    MonsterSpawnParams p;
    p.baseDef = &def;
    p.alreadyScaled = true;
    p.tile = TilePos{(std::max)(lo, (std::min)(cols - 1 - lo, col)), (std::max)(lo, (std::min)(rows - 1 - lo, row))};
    p.role = MonsterRole::DefendWave;
    p.rollAffixes = false;
    p.startChasing = true;
    const EntityId e = Spawn(p);
    if (e != kNoEntity) out.push_back(e);
  }
  return out;
}

double MonsterSystem::ChipEscort(Vec2 target, const ChipApply& apply) {
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  const double now = ctx_.Now();
  std::vector<EntityId> ids;
  for (const MonsterInstance& m : monsters_) ids.push_back(m.id);
  double total = 0;
  for (EntityId id : ids) {
    MonsterInstance* m = Find(id);
    if (m == nullptr || !m->IsAlive() || !m->IsAggro()) continue;
    if (!(DistSq(m->pos, target) < ai.escortChipRadiusSq)) continue;
    if (!(now - m->lastEscortChipMs > ai.escortChipIntervalMs)) continue;
    const double dmg = (std::max)(1.0, std::floor(m->def.damage * ai.escortChipDamageMul));
    m->lastEscortChipMs = now;
    total += dmg;
    if (apply && !apply(id, dmg)) break;
  }
  return total;
}

double MonsterSystem::ChipDefendTarget(std::span<const EntityId> waveMonsters, Vec2 target, const ChipApply& apply) {
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  const double now = ctx_.Now();
  const std::vector<EntityId> ids(waveMonsters.begin(), waveMonsters.end());
  double total = 0;
  for (EntityId id : ids) {
    MonsterInstance* m = Find(id);
    if (m == nullptr || !m->IsAlive()) continue;
    if (!(DistSq(m->pos, target) < ai.defendChipRadiusSq)) continue;
    if (!(now - m->lastDefendChipMs > ai.defendChipIntervalMs)) continue;
    const double dmg = (std::max)(1.0, std::floor(m->def.damage * ai.defendChipDamageMul));
    m->lastDefendChipMs = now;
    total += dmg;
    if (apply && !apply(id, dmg)) break;
  }
  return total;
}

// =====================================================================================================================
// per step
// =====================================================================================================================

void MonsterSystem::CheckMiniBossDialogue() {
  if (miniBossDialogueActive_ || miniBoss_ == kNoEntity) return;
  MonsterInstance* boss = Find(miniBoss_);
  if (boss == nullptr || !boss->IsAlive()) return;
  const Hero* hero = ctx_.sys.hero;
  if (hero == nullptr || hero->Life() != HeroLife::Alive || hero->Hp() <= 0) return;  // never on a corpse
  const double aggro = boss->def.aggroRange;
  if (DistSq(hero->Position(), boss->pos) > aggro * aggro) return;
  for (const std::string& seen : miniBossDialogueSeen_) {
    if (seen == boss->def.id) return;
  }
  // Seen before showing (web); the boss holds idle while the panel is open.
  boss->state = MonsterState::Idle;
  boss->hasPatrolTarget = false;
  boss->path.clear();
  miniBossDialogueSeen_.push_back(boss->def.id);
  const DialogueTree* tree = ctx_.data.Monsters().MiniBossDialogue(boss->def.id);
  if (tree == nullptr) return;
  miniBossDialogueActive_ = true;
  miniBossDialogueMonster_ = boss->id;
  // K1: the held boss taunts the hero (MonsterView::holdAction stays Taunt until DismissMiniBossDialogue).
  EvPlayAnim taunt;
  taunt.entity = boss->id;
  taunt.action = AnimAction::Taunt;
  taunt.startMs = ctx_.Now();
  taunt.hasFaceTarget = true;
  taunt.faceTarget = hero->Position();
  ctx_.events.Emit(taunt);
  EvMiniBossDialogue ev;
  ev.opened = true;
  ev.monster = boss->id;
  ev.monsterId = boss->def.id;
  ev.nameKey = boss->def.nameKey;  // FIX Q10 / M8: header and lines are i18n keys
  ev.lineKeys = MiniBossDialogueLineKeys(*tree, boss->def.id);
  ctx_.events.Emit(std::move(ev));
}

void MonsterSystem::DismissMiniBossDialogue() {
  if (!miniBossDialogueActive_) return;
  miniBossDialogueActive_ = false;
  const EntityId id = miniBossDialogueMonster_;
  miniBossDialogueMonster_ = kNoEntity;
  const MonsterInstance* boss = Find(id);
  EvMiniBossDialogue ev;
  ev.opened = false;
  ev.monster = id;
  if (boss != nullptr) ev.monsterId = boss->def.id;
  ctx_.events.Emit(std::move(ev));
  if (boss != nullptr && boss->IsAlive()) ForceChase(id);  // onDismiss: force aggro
}

void MonsterSystem::TickAI(double dtMs) {
  if (monsters_.empty() || ctx_.sys.hero == nullptr) return;
  EnsureZoneGrid();
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  const double now = ctx_.Now();
  const Vec2 heroPos = ctx_.sys.hero->Position();
  for (MonsterInstance& m : monsters_) {
    m.prevPos = m.pos;
    m.groundSpeed = 0;
  }
  RefreshBuffsAndAuras(now);  // K5: the step's auras and buff multipliers (no RNG)

  // Activity set (3.8): every activeRefreshMs (first refresh of a zone immediately), monsters within aiCullRadius of
  // the hero (grid order) plus every aggro monster anywhere (list order).
  if (activeDue_ || now >= nextActiveRefreshMs_) {
    activeDue_ = false;
    nextActiveRefreshMs_ = now + ai.activeRefreshMs;
    grid_.QueryRadius(heroPos.x, heroPos.y, ai.aiCullRadius, active_);
    for (MonsterInstance& m : monsters_) m.active = false;
    for (EntityId id : active_) {
      if (MonsterInstance* m = Find(id)) m->active = true;
    }
    for (MonsterInstance& m : monsters_) {
      // M1: returning monsters reach home; K5: fleeing ones run their flee out.
      if ((m.IsAggro() || m.state == MonsterState::Returning || m.state == MonsterState::Flee) && !m.active) {
        active_.push_back(m.id);
        m.active = true;
      }
    }
  }

  const bool heroInSafe = InSafeZone(heroPos);
  const StatusEffectSystem* status = ctx_.sys.status;
  Rng& rng = ctx_.Rand(RngStream::Ai);
  std::vector<EntityId>& ids = scratchIds_;  // a copy: handlers of MonsterAggroMsg may spawn
  ids.assign(active_.begin(), active_.end());
  std::vector<EntityId>& sepNear = scratchNear_;
  std::vector<Vec2>& neighbours = scratchNeighbours_;
  for (EntityId id : ids) {
    MonsterInstance* m = Find(id);
    if (m == nullptr || !m->IsAlive()) continue;
    if (!m->affixesPinned && m->IsAggro()) PinAffixesInFight(*m);  // 2F review: a named boss's roll, from its fight
    if (miniBossDialogueActive_ && id == miniBossDialogueMonster_) continue;  // frozen during its dialogue
    // K7: a dormant monster a hit or its pack's alarm took out of Idle since its last step wakes now (rooted below
    // while its Rise clip plays).
    if (m->dormant && m->state != MonsterState::Idle) WakeDormant(*m);
    if (m->state == MonsterState::Staggered) {
      if (now >= m->staggerUntilMs) {
        m->state = MonsterState::Chase;
        m->poise = m->maxPoise;
      } else {
        m->groundSpeed = 0.0;
        m->moveSpeed = 0.0;
        continue;
      }
    }
    // 3A Action-RPG eased knockback slide suspends monster AI until slide completes.
    if (m->kbActive) {
      m->groundSpeed = 0.0;
      m->moveSpeed = 0.0;
      continue;
    }
    if (status != nullptr && status->IsImmobilized(id)) continue;           // no AI, safe-zone check or grid update
    if (now < m->abilityRootedUntilMs) continue;                            // K2: rooted while an ability winds up
                                                                            // (K3: a consume channel, a Rise clip)
    if (now < m->phaseActionUntilMs) continue;                              // K4: a phase's enter action
    // K3: a monster that eats corpses may start its consume channel instead of its AI step.
    if (m->def.corpse.consumes && TryStartConsume(*m, now)) continue;
    // K5: a sustain or a fearImmune buff now steadies a fleeing monster (it fights again this step).
    if (m->state == MonsterState::Flee && (m->fearImmune || Sustained(*m))) EndFlee(*m, FleeEnd::Sustained);
    const MonsterState before = m->state;
    // Safe-zone repel: an aggro monster inside a camp radius drops aggro (K5: a fleeing one stops there too).
    if ((m->IsAggro() || m->state == MonsterState::Flee) && InSafeZone(m->pos)) {
      if (m->state == MonsterState::Flee) EndFlee(*m, FleeEnd::Interrupted);
      m->state = MonsterState::Idle;
      m->provokedUntilMs = 0;
      m->kiting = false;
      m->path.clear();
    }
    MonsterAiInput in;
    in.nowMs = now;
    in.dtMs = dtMs;
    in.heroVisible = !(heroInSafe && !m->IsAggro());  // a hero in a camp is invisible to non-aggro monsters
    in.heroPos = heroPos;
    in.speedMul = status != nullptr ? status->SpeedMultiplier(id) : 1.0;
    neighbours.clear();
    if (ai.separationRadius > 0) {
      grid_.QueryRadius(m->pos.x, m->pos.y, ai.separationRadius, sepNear);
      for (EntityId nid : sepNear) {
        if (nid == id) continue;
        const MonsterInstance* n = Find(nid);
        if (n != nullptr && n->IsAlive()) neighbours.push_back(n->pos);
      }
    }
    in.neighbours = neighbours;
    // K5: a kite waits for the monster's own strike on its way (one action at a time).
    in.strikePending = m->def.kite.present && ctx_.sys.combat != nullptr && ctx_.sys.combat->HasPendingStrike(id);
    const MonsterAiResult res = UpdateMonsterAI(*m, ai, in, world_, rng);
    if (res.fleeEnded) {  // K5: the AI ended the flee (expired, blocked, or the leash)
      EvMonsterFlee ev;
      ev.entity = id;
      ev.from = m->fleeFrom;
      ev.untilMs = m->fleeUntilMs;
      ev.ended = true;
      ev.reason = res.fleeEndReason;
      ctx_.events.Emit(ev);
    }
    if (res.leashed) m->abilityClockStarted = false;  // K2: a fight that ends at the leash restarts its ability clock
    if (res.arrivedHome && !m->def.phases.empty()) {  // K4: home again (M1): full life, phase 0, its fight undone
      ResetPhases(*m);
      m = Find(id);
      if (m == nullptr) continue;
    }
    if (dtMs > 0) m->groundSpeed = Dist(m->pos, m->prevPos) * 1000.0 / dtMs;
    grid_.Update(id, m->pos);
    // K7: the hero came inside a dormant monster's wake range (its AI step left Idle): it wakes.
    if (m->dormant && m->state != MonsterState::Idle) WakeDormant(*m);
    if (m->state == MonsterState::Chase &&
        (before == MonsterState::Idle || before == MonsterState::Patrol || before == MonsterState::Returning)) {
      PublishAggro(*m, before);
      PackAlarm(id);  // K5: it entered Chase - its pack within reach joins in
    }
  }
  AlignShieldWalls();  // K5: after every monster moved and turned this step
}

void MonsterSystem::WakeDormant(MonsterInstance& m) {
  if (!m.dormant) return;
  m.dormant = false;
  if (!m.dormantRise || !m.IsAlive()) return;
  const double now = ctx_.Now();
  const double riseMs = RiseMsFor(m.def);
  m.abilityRootedUntilMs = (std::max)(m.abilityRootedUntilMs, now + riseMs);  // rooted while its Rise/Drop clip plays
  if (m.def.id == "hanged_one") {
    ctx_.events.Emit(EvMonsterAmbushDrop{m.id, m.pos});
  }
  EvPlayAnim anim;
  anim.entity = m.id;
  anim.action = AnimAction::Rise;
  anim.clip = "Rise";
  anim.startMs = now;
  anim.durationMs = riseMs;
  ctx_.events.Emit(anim);
}

void MonsterSystem::TickEliteBehaviours() {
  if (monsters_.empty() || ctx_.sys.hero == nullptr) return;
  EnsureZoneGrid();
  const EliteAffixTable& table = ctx_.data.Combat().eliteAffixes;
  const double now = ctx_.Now();
  Hero& hero = *ctx_.sys.hero;
  Rng& rng = ctx_.Rand(RngStream::Ai);
  int32_t cols = world_.cols, rows = world_.rows;
  if ((cols <= 0 || rows <= 0) && ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) {
    cols = ctx_.sys.zone->Map().cols;
    rows = ctx_.sys.zone->Map().rows;
  }
  std::vector<EntityId>& ids = scratchEliteIds_;  // own scratch (a copy: teleports / curses may publish)
  ids.clear();
  for (const MonsterInstance& m : monsters_) {
    if (m.IsAlive() && !m.affixes.empty()) ids.push_back(m.id);
  }
  for (EntityId id : ids) {
    MonsterInstance* m = Find(id);
    if (m == nullptr || !m->IsAlive()) continue;
    const Vec2 heroPos = hero.Position();
    // Teleporting: periodic blink next to the hero while aggro (17.4); no safe-zone check. Dark remake (2F): with the
    // M1 Returning leash a blink never lands outside the monster's own bounds - its leash range (MonsterLeashRange: it
    // would walk home at once, healed in full, its phases reset) or a K4 tether (off the dais its phase holds it on); the
    // draws are made as before, the blink is skipped like one onto a blocked tile.
    if (m->IsAggro() && cols > 2 && rows > 2) {
      TilePos tile;
      if (EliteTeleportTarget(*m, table, heroPos, now, cols, rows, rng, tile) && Walkable(tile.col, tile.row) &&
          BlinkInBounds(*m, ctx_.data.Monsters().ai, tile.Center())) {
        Teleport(id, tile.Center(), TeleportReason::EliteBlink);
        m = Find(id);
        if (m == nullptr) continue;
      }
    }
    // Curse aura: hero within the radius -> one tagged damageAmplify buff, refreshed (17.4).
    bool logNow = false;
    if (EliteCurseAuraInRange(*m, table, heroPos, now, logNow)) {
      ActiveBuff b;
      b.stat = BuffStat::DamageAmplify;
      b.value = table.Def(EliteAffixType::CurseAura).curseAuraReduction;
      b.durationMs = table.curseBuffDurationMs;
      b.startMs = now;
      b.tag = BuffTag::CurseAura;
      b.source = id;
      hero.Buffs().RefreshTagged(b);
      if (logNow) ctx_.events.Log(MakeLoc("zone.combat.curseAura"), LogType::Combat);
    }
  }
}

void MonsterSystem::OnTimer(const Timer& t) {
  if (t.owner != TimerOwner::Monsters) return;
  if (t.kind == static_cast<uint16_t>(MonsterTimerKind::Respawn)) Respawn(t.entity);
  if (t.kind == static_cast<uint16_t>(MonsterTimerKind::DormantEntry)) RespawnDormantEntry(t.param);  // Phase 4 [R4]
}

// =====================================================================================================================
// damage (5)
// =====================================================================================================================

HitWeight MonsterSystem::ApplyDamage(EntityId id, double amount, const DamageFlags& flags) {
  MonsterInstance* m = Find(id);
  if (m == nullptr || m->state == MonsterState::Dead) return HitWeight::Tick;
  const double now = ctx_.Now();
  m->lastDamagedMs = now;
  const bool wasAlive = m->hp > 0;
  m->hp = (std::max)(0.0, m->hp - amount);
  const bool killed = wasAlive && m->hp <= 0;
  const HitWeight weight =
      ClassifyHit(ctx_.data.Combat().hitFeedback, amount, m->maxHp, flags.isCrit, killed, flags.isTick);
  if (flags.hasFrom) {
    m->hasLastHitFrom = true;
    m->lastHitFrom = flags.from;
  }
  if (m->hp <= 0) {
    // die(): the single alive -> dead transition; kill credit exactly once.
    m->state = MonsterState::Dead;
    m->moveSpeed = 0;
    m->groundSpeed = 0;
    m->hasPatrolTarget = false;
    m->path.clear();
    EvPlayAnim anim;
    anim.entity = id;
    anim.action = AnimAction::Death;
    anim.startMs = now;
    anim.durationMs = ctx_.data.Combat().anim.Preset(m->def.animCategory).deathDuration;
    anim.hasFaceTarget = m->hasLastHitFrom;  // thrown away from the last hit source (combat 13.2)
    anim.faceTarget = m->lastHitFrom;
    ctx_.events.Emit(anim);
    MonsterKilledMsg msg;
    msg.monster = id;
    msg.defId = m->def.id;
    msg.level = m->def.level;
    msg.elite = m->def.elite;
    msg.isMiniBoss = m->def.isMiniBoss;
    msg.isSubDungeonMiniBoss = m->def.isSubDungeonMiniBoss;
    msg.eliteAffixCount = m->AffixCount();
    msg.affixLootBonus = m->AffixLootBonus(ctx_.data.Combat().eliteAffixes);
    msg.expReward = m->def.expReward;
    msg.goldMin = m->def.goldMin;
    msg.goldMax = m->def.goldMax;
    msg.pos = m->pos;
    msg.role = m->role;
    msg.killer = flags.attacker;
    msg.source = flags.source;
    msg.killedByEliteBasic = m->def.elite && flags.source == KillSource::HeroBasic;
    msg.element = flags.element;
    msg.crit = flags.isCrit;
    msg.guaranteedLoot = m->guaranteedLoot;
    // K7 (3B review): a sub-dungeon guardian pays once per save. The record is made before the handlers run (a save
    // requested by one of them has it); `spent` is what this kill is.
    msg.spent = m->spent;
    msg.isLabyrinthWarden = m->isLabyrinthWarden;
    if (m->role == MonsterRole::SubDungeonMiniBoss) {
      if (const SubDungeonDef* sd = ZoneSubDungeon()) ctx_.session.SetGuardianSlain(sd->id);
    }
    ctx_.bus.Publish(msg);  // `m` may dangle from here on (hunt reveals grow the list)
    return weight;
  }
  if (flags.provokes) {
    // M2: a hit provokes an idle / patrolling monster, or a chasing one hit from beyond its aggro range.
    const MonsterState before = m->state;
    const double heroDist = ctx_.sys.hero != nullptr ? Dist(m->pos, ctx_.sys.hero->Position()) : 0.0;
    if (ProvokeMonster(*m, ctx_.data.Monsters().ai, now, heroDist)) {
      if (before == MonsterState::Idle || before == MonsterState::Patrol) PublishAggro(*m, before);
      PackAlarm(id);  // K5: a provoked member wakes its pack (`m` may dangle after this)
    }
  }
  return weight;
}

void MonsterSystem::Heal(EntityId id, double amount) {
  MonsterInstance* m = Find(id);
  if (m == nullptr || m->state == MonsterState::Dead || !(amount > 0) || m->hp >= m->maxHp) return;
  m->hp = (std::min)(m->maxHp, m->hp + amount);
}

void MonsterSystem::Teleport(EntityId id, Vec2 to, TeleportReason reason) {
  MonsterInstance* m = Find(id);
  if (m == nullptr) return;
  const Vec2 from = m->pos;
  m->pos = to;
  m->prevPos = to;  // no interpolation across a blink
  m->path.clear();
  grid_.Update(id, to);
  ctx_.events.Emit(EvEntityTeleported{id, from, to, reason});
}

void MonsterSystem::SlideMove(EntityId id, Vec2 to) {
  MonsterInstance* m = Find(id);
  if (m == nullptr) return;
  m->prevPos = m->pos;
  m->pos = to;
  grid_.Update(id, to);
}

bool MonsterSystem::MarkStoryNamed(EntityId id) {
  MonsterInstance* m = Find(id);
  if (m == nullptr || !m->IsAlive() || m->storyNameShown) return false;
  m->storyNameShown = true;
  return true;
}

void MonsterSystem::ForceChase(EntityId id) {
  MonsterInstance* m = Find(id);
  if (m == nullptr || !m->IsAlive()) return;
  const MonsterState before = m->state;
  if (before != MonsterState::Idle && before != MonsterState::Patrol && before != MonsterState::Returning) return;
  m->state = MonsterState::Chase;
  m->hasPatrolTarget = false;
  m->path.clear();
  PublishAggro(*m, before);
  PackAlarm(id);  // K5
}

// =====================================================================================================================
// kill pipeline (last handler) and respawn (7)
// =====================================================================================================================

void MonsterSystem::OnMonsterKilled(const MonsterKilledMsg& msg) {
  const MonsterInstance* m = Find(msg.monster);
  // Log zone.monsterKill with the exp / gold the combat step credited for this kill.
  int64_t exp = 0, gold = 0;
  if (ctx_.sys.combat != nullptr && ctx_.sys.combat->LastKillReward().monster == msg.monster) {
    exp = ctx_.sys.combat->LastKillReward().exp;
    gold = ctx_.sys.combat->LastKillReward().gold;
  }
  const std::string nameKey = m != nullptr ? m->def.nameKey : "data.monster." + msg.defId;
  if (msg.spent) {  // K7 (3B review): he had paid; the line says so in place of "+0EXP +0G"
    ctx_.events.Log(MakeLoc("zone.subDungeon.guardianSpent", {KeyArg("monsterName", nameKey)}), LogType::System);
  } else {
    ctx_.events.Log(
        MakeLoc("zone.monsterKill", {KeyArg("monsterName", nameKey), {"exp", ToStr(exp)}, {"gold", ToStr(gold)}}),
        LogType::Loot);
  }
  // Respawn decision.
  if (msg.monster == miniBoss_) {
    miniBoss_ = kNoEntity;  // never respawns within the visit (M7)
    return;
  }
  if (m == nullptr) return;
  if (m->noRespawn) {
    for (size_t i = 0; i < huntLeaders_.size(); ++i) {
      if (huntLeaders_[i].second == msg.monster) {
        huntLeaders_.erase(huntLeaders_.begin() + static_cast<std::ptrdiff_t>(i));
        break;
      }
    }
    return;
  }
  if (m->dormantEntry) {  // Phase 4 [R4]: the entry comes back as one, never member by member
    QueueDormantEntryRespawn(m->spawnEntry);
    return;
  }
  ctx_.timers.Schedule(ctx_.Now() + ctx_.data.Monsters().ai.respawnDelayMs, TimerOwner::Monsters,
                       static_cast<uint16_t>(MonsterTimerKind::Respawn), msg.monster);
}

bool MonsterSystem::DormantEntryRespawnPending(int32_t entry) const {
  for (const Timer& t : ctx_.timers.Pending()) {
    if (t.owner == TimerOwner::Monsters && t.kind == static_cast<uint16_t>(MonsterTimerKind::DormantEntry) &&
        t.param == entry) {
      return true;
    }
  }
  return false;
}

void MonsterSystem::QueueDormantEntryRespawn(int32_t entry) {
  if (entry < 0) return;
  for (const MonsterInstance& o : monsters_) {
    if (o.dormantEntry && o.spawnEntry == entry && o.IsAlive()) return;  // the entry still stands
  }
  if (DormantEntryRespawnPending(entry)) return;
  ctx_.timers.Schedule(ctx_.Now() + ctx_.data.Monsters().ai.respawnDelayMs, TimerOwner::Monsters,
                       static_cast<uint16_t>(MonsterTimerKind::DormantEntry), kNoEntity, kNoEntity, entry);
}

void MonsterSystem::RespawnDormantEntry(int32_t entry) {
  ZoneRuntime* zone = ctx_.sys.zone;
  if (entry < 0 || zone == nullptr || !zone->HasZone()) return;
  const std::vector<MapSpawnDef>& spawns = zone->Map().spawns;
  if (static_cast<size_t>(entry) >= spawns.size()) return;
  const MapSpawnDef& spawn = spawns[static_cast<size_t>(entry)];
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  // Nothing is ever seen going back up (chapter2.md 1): only while the hero stands farther than the limit from the
  // anchor; else the try comes again retryMs later.
  if (ctx_.sys.hero != nullptr) {
    const double limit = ai.dormantRespawnHeroFartherThan;
    if (!(DistSq(ctx_.sys.hero->Position(), spawn.pos.Center()) > limit * limit)) {
      ctx_.timers.Schedule(ctx_.Now() + ai.dormantRespawnRetryMs, TimerOwner::Monsters,
                           static_cast<uint16_t>(MonsterTimerKind::DormantEntry), kNoEntity, kNoEntity, entry);
      return;
    }
  }
  std::vector<EntityId> dead;
  for (const MonsterInstance& o : monsters_) {
    if (!o.dormantEntry || o.spawnEntry != entry) continue;
    if (o.IsAlive()) return;  // a member stands again (nothing brings one back alone; kept as a guard)
    dead.push_back(o.id);
  }
  // R4 (b): a spawn variant active by now replaces the entry's members, awake, slot by slot (Respawn reads it).
  if (ActiveSpawnVariant(spawn, ctx_.session.worldFlags) != nullptr) {
    for (const EntityId id : dead) Respawn(id);
    return;
  }
  EnsureZoneGrid();
  for (const EntityId deadId : dead) {
    const int32_t found = IndexOf(deadId);
    if (found < 0) continue;
    const size_t idx = static_cast<size_t>(found);
    const MonsterInstance& was = monsters_[idx];
    // Its formation tile: the line's (when walkable; else the anchor, as at the zone's population), else the tile it
    // first stood on (its spawn anchor). No placement draw.
    TilePos tile = was.spawnAnchor;
    if (spawn.dormant.hasLine) {
      const TilePos at = DormantLineTile(spawn, was.spawnMember);
      tile = Walkable(at.col, at.row) ? at : spawn.pos;
    }
    MonsterInstance fresh = MakeInstance(was.originalDef, tile, was.role);
    fresh.spawnAnchor = was.spawnAnchor;
    fresh.homeTile = was.homeTile;
    ApplyPhaseRow(fresh);  // [R6]: the base tether round the authored home
    fresh.huntId = was.huntId;
    fresh.visualScale = was.visualScale;
    fresh.noRespawn = was.noRespawn;
    fresh.packId = was.packId;  // the same pack: it wakes as one again (PackAlarm)
    fresh.packLeader = was.packLeader;
    fresh.spawnEntry = was.spawnEntry;
    fresh.spawnMember = was.spawnMember;
    fresh.dormant = true;
    fresh.dormantEntry = true;
    fresh.dormantWakeRange = spawn.dormant.wakeRange;
    fresh.dormantRise = spawn.dormant.rise;
    if (spawn.dormant.hasFace) {
      const double a = spawn.dormant.faceDeg * (kPi / 180.0);
      fresh.heading = Vec2(DetCos(a), DetSin(a));  // Det*: bit-identical on every platform
    }
    if (fresh.originalDef.elite) RollAffixesInto(fresh, CurrentZoneId());  // re-rolled, never compounded
    grid_.Remove(deadId);
    ctx_.events.Emit(EvEntityDespawned{deadId, EntityKind::Monster, DespawnReason::Died});
    monsters_[idx] = std::move(fresh);
    IndexRemove(deadId);
    IndexAdd(monsters_[idx].id, static_cast<uint32_t>(idx));
    grid_.Insert(monsters_[idx].id, monsters_[idx].pos);
    EmitSpawned(monsters_[idx]);
  }
}

bool MonsterSystem::RespawnPending(EntityId deadId) const {
  for (const Timer& t : ctx_.timers.Pending()) {
    if (t.owner == TimerOwner::Monsters && t.kind == static_cast<uint16_t>(MonsterTimerKind::Respawn) &&
        t.entity == deadId) {
      return true;
    }
  }
  return false;
}

void MonsterSystem::Respawn(EntityId deadId) {
  const int32_t found = IndexOf(deadId);
  if (found < 0) return;
  const size_t idx = static_cast<size_t>(found);
  if (monsters_[idx].IsAlive()) return;
  EnsureZoneGrid();
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  // K6: a map spawn whose entry now has an active spawn variant comes back as the variant's monster; its slot stays down
  // (before any draw) when the variant spawns fewer, or when the variant's monster is unknown in the zone.
  const MapSpawnVariantDef* variant = nullptr;
  MonsterDef variantDef;
  const int32_t entry = monsters_[idx].spawnEntry;
  if (entry >= 0 && ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) {
    const std::vector<MapSpawnDef>& spawns = ctx_.sys.zone->Map().spawns;
    if (static_cast<size_t>(entry) < spawns.size()) {
      variant = ActiveSpawnVariant(spawns[static_cast<size_t>(entry)], ctx_.session.worldFlags);
    }
    if (variant != nullptr) {
      const MonsterDef* base = ctx_.data.Monsters().FindForZone(CurrentZoneId(), variant->monsterId);
      if (base == nullptr || monsters_[idx].spawnMember >= variant->count) return;
      variantDef = ScaleMonsterForDifficulty(*base, ctx_.data.Combat().difficulty, ctx_.session.difficulty);
    }
  }
  Rng& rng = ctx_.Rand(RngStream::Ai);
  // M3: jitter around the ORIGINAL anchor (no drift); up to placementTries walkable tiles outside safe zones, else the
  // anchor itself (no safe-zone check, web).
  const TilePos anchor = monsters_[idx].spawnAnchor;
  TilePos tile = anchor;
  // The margin of MonsterPatrolTargetAllowed for the monster that comes back (< 0: no rule).
  const double freshAggro = variant != nullptr ? variantDef.aggroRange : monsters_[idx].originalDef.aggroRange;
  const double keepOff = ai.patrolCampAggroMul >= 0 ? ai.patrolCampAggroMul * (std::max)(0.0, freshAggro) : -1.0;
  // Phase 4 [R6]: a tethered monster comes back inside its tether (its centre, else its anchor; no draw).
  const PhaseLeashDef& tether = variant != nullptr ? variantDef.tether : monsters_[idx].originalDef.tether;
  if (tether.present && tether.hasCentre && Walkable(tether.centre.col, tether.centre.row)) tile = tether.centre;
  for (int32_t attempt = 0; !tether.present && attempt < ai.placementTries; ++attempt) {
    const int32_t tc = anchor.col + rng.RandomInt(-ai.respawnJitter, ai.respawnJitter);
    const int32_t tr = anchor.row + rng.RandomInt(-ai.respawnJitter, ai.respawnJitter);
    if (!Walkable(tc, tr)) continue;
    if (InSafeZone(Vec2(tc, tr))) continue;
    // Wave 3 close-out review (patrolCampAggroMul): the respawn box is the patrol box, so a tile the patrol refuses is
    // refused here too - or it would stand again inside its aggro range of the camp's edge. A refused try is spent like
    // a tile in the safe zone (the next try draws again); the anchor fallback below stays the web's.
    if (keepOff >= 0 && world_.nearSafeZone && world_.nearSafeZone(TilePos{tc, tr}.Center(), keepOff)) continue;
    tile = TilePos{tc, tr};
    break;
  }
  const MonsterInstance& dead = monsters_[idx];
  MonsterInstance fresh = MakeInstance(variant != nullptr ? variantDef : dead.originalDef, tile, dead.role);
  fresh.spawnAnchor = anchor;  // fresh id, full HP, idle, no swing yet
  fresh.homeTile = dead.homeTile;
  ApplyPhaseRow(fresh);  // [R6]: the base tether round the authored home
  fresh.huntId = dead.huntId;
  fresh.visualScale = dead.visualScale;
  fresh.noRespawn = dead.noRespawn;
  fresh.packId = dead.packId;  // K5: it rejoins its pack (and leads it again)
  fresh.packLeader = variant != nullptr ? false : dead.packLeader;  // K6: a variant's pack has no leader
  fresh.spawnEntry = dead.spawnEntry;
  fresh.spawnMember = dead.spawnMember;
  if (fresh.originalDef.elite) RollAffixesInto(fresh, CurrentZoneId());  // re-rolled, never compounded
  grid_.Remove(deadId);
  ctx_.events.Emit(EvEntityDespawned{deadId, EntityKind::Monster, DespawnReason::Died});
  monsters_[idx] = std::move(fresh);
  IndexRemove(deadId);
  IndexAdd(monsters_[idx].id, static_cast<uint32_t>(idx));
  grid_.Insert(monsters_[idx].id, monsters_[idx].pos);
  EmitSpawned(monsters_[idx]);
}

// =====================================================================================================================
// dark remake K3: corpses, raises, the Unburied rise, consume, collapse (header "K3"; implementation-plan.md 3 K3)
// =====================================================================================================================

namespace {
// A boss role's body never rises again (its death is a story beat; its loot floor would pay twice).
bool MonsterSysBossRole(MonsterRole r) {
  return r == MonsterRole::ZoneMiniBoss || r == MonsterRole::SubDungeonMiniBoss || r == MonsterRole::StoryBoss ||
         r == MonsterRole::SealKeeper || r == MonsterRole::HuntLeader;
}
}  // namespace

void MonsterSystem::SeedCorpses() {
  ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return;
  const MapDef& map = zone->Map();
  const std::string zoneId = zone->MapId();
  const MonsterTables& tables = ctx_.data.Monsters();
  const double now = ctx_.Now();
  for (const MapCorpseSeedDef& seed : map.corpseSeeds) {  // data order
    const MonsterDef* def = tables.FindForZone(zoneId, seed.monsterId);
    if (def == nullptr || def->corpse.leaves == CorpseLeaves::None) continue;  // DataStore reports both
    CorpseEntry e;
    e.defId = def->id;
    e.artId = def->spriteKey;
    e.family = def->family;
    e.kind = def->corpse.leaves == CorpseLeaves::Remains ? CorpseKind::Remains : CorpseKind::Corpse;
    e.pos = seed.pos.Center();
    e.deathMs = now;
    e.expiresMs = 0;
    e.seeded = true;
    std::vector<uint32_t> evicted;  // seeds never evict
    const uint32_t id = corpses_.Add(std::move(e), ctx_.data.Monsters().ai.corpseCap, evicted);
    const CorpseEntry* c = corpses_.Find(id);
    if (c == nullptr) continue;
    EvCorpseAdded ev;
    ev.corpseId = c->id;
    ev.defId = c->defId;
    ev.artId = c->artId;
    ev.family = c->family;
    ev.kind = c->kind;
    ev.pos = c->pos;
    ev.deathMs = c->deathMs;
    ev.seeded = true;
    ctx_.events.Emit(std::move(ev));
  }
}

uint32_t MonsterSystem::AddBody(const MonsterInstance& m, Vec2 pos, bool spent) {
  if (m.def.corpse.leaves == CorpseLeaves::None) return 0;
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  const double now = ctx_.Now();
  CorpseEntry e;
  e.defId = m.def.id;
  e.artId = m.def.spriteKey;
  e.family = m.def.family;
  e.kind = m.def.corpse.leaves == CorpseLeaves::Remains ? CorpseKind::Remains : CorpseKind::Corpse;
  e.pos = pos;
  e.deathMs = now;
  e.expiresMs = now + ai.corpseTtlMs;
  e.spent = spent;
  e.monster = m.id;
  std::vector<uint32_t> evicted;
  const uint32_t id = corpses_.Add(std::move(e), ai.corpseCap, evicted);
  if (const CorpseEntry* c = corpses_.Find(id)) {
    EvCorpseAdded ev;
    ev.corpseId = c->id;
    ev.monster = c->monster;
    ev.defId = c->defId;
    ev.artId = c->artId;
    ev.family = c->family;
    ev.kind = c->kind;
    ev.pos = c->pos;
    ev.deathMs = c->deathMs;
    ev.expiresMs = c->expiresMs;
    ev.spent = c->spent;
    ctx_.events.Emit(std::move(ev));
  }
  for (uint32_t out : evicted) {
    EvCorpseRemoved ev;  // the cap pushed it out
    ev.corpseId = out;
    ev.reason = CorpseRemoveReason::Expired;
    ctx_.events.Emit(ev);
  }
  return id;
}

void MonsterSystem::RemoveCorpse(uint32_t id, CorpseRemoveReason reason, EntityId by, EntityId burner) {
  if (!corpses_.Remove(id)) return;
  EvCorpseRemoved ev;
  ev.corpseId = id;
  ev.reason = reason;
  ev.by = by;
  ev.burner = reason == CorpseRemoveReason::Burned ? burner : kNoEntity;
  ctx_.events.Emit(ev);
}

void MonsterSystem::OnMonsterDied(const MonsterKilledMsg& msg) {
  MonsterInstance* m = Find(msg.monster);
  if (m == nullptr) return;
  const double now = ctx_.Now();
  // Its holds go (a consume channel; a raise winding up was let go by CombatSystem::OnMonsterKilled).
  corpses_.ReleaseAll(msg.monster);
  m->consumeCorpse = 0;
  m->consumeUntilMs = 0;
  // The body: a Raised body rose once already (spent); a fire killing blow burns it at once.
  uint32_t corpse = AddBody(*m, msg.pos, m->role == MonsterRole::Raised);
  if (corpse != 0 && msg.element == DamageType::Fire) {
    RemoveCorpse(corpse, CorpseRemoveReason::Burned, kNoEntity, msg.killer);
    corpse = 0;
  }
  // The Unburied rise (affix first, else the trait).
  m = Find(msg.monster);
  const CorpseEntry* body = corpse != 0 ? corpses_.Find(corpse) : nullptr;
  if (m != nullptr && body != nullptr && body->kind == CorpseKind::Corpse && !body->spent &&
      m->role != MonsterRole::Raised && !MonsterSysBossRole(m->role)) {  // = MonsterMayRise with its body there
    const EliteAffixTable& table = ctx_.data.Combat().eliteAffixes;
    const MonsterRiseAgainDef* rise = nullptr;
    for (const MonsterAffix& a : m->affixes) {
      if (table.Def(a.type).riseAgain.present) {
        rise = &table.Def(a.type).riseAgain;
        break;
      }
    }
    if (rise == nullptr && m->def.riseAgain.present) rise = &m->def.riseAgain;
    if (rise != nullptr && RiseAgainApplies(*rise, msg.element, msg.crit)) {
      const bool rises = rise->chance >= 1 || ctx_.Rand(RngStream::Ai).Float01() < rise->chance;
      if (rises && corpses_.Hold(corpse, msg.monster)) {
        PendingRise r;
        r.corpse = corpse;
        r.dead = msg.monster;
        r.dueMs = now + rise->delayMs;
        r.hpPct = rise->hpPct;
        r.def = m->def;
        r.originalDef = m->originalDef;
        r.affixes = m->affixes;
        r.maxHp = m->maxHp;
        r.visualScale = m->visualScale;
        rises_.push_back(std::move(r));
      }
    }
  }
  // 2F review: a pinned boss roll ends with the boss (the next one rolls anew).
  if (m != nullptr && MonsterSysPinsAffixes(m->role)) {
    const std::string zone = CurrentZoneId();
    const std::string id = m->def.id;
    std::erase_if(bossAffixes_, [&](const BossAffixPin& p) { return p.zone == zone && p.monsterId == id; });
  }
  // K4: its arena and queued phase work, the phase-summon bookkeeping of its body, Feed.
  OnPhaseDeath(msg, corpse);
  // Every Raised it stood up falls with it.
  CollapseRaisedOf(msg.monster);
  // K5: the buffs it gave end with it ("while he drums", monsters.md 2.3: kill the drummer, then the leader), then a
  // pack leader's death breaks its pack (morale).
  DropBuffsOf(msg.monster, now);
  OnPackDeath(msg);
}

void MonsterSystem::CollapseRaisedOf(EntityId raiser) {
  if (raiser == kNoEntity) return;
  std::vector<EntityId> ids;
  for (const MonsterInstance& r : monsters_) {
    if (r.IsAlive() && r.role == MonsterRole::Raised && r.raiserId == raiser) ids.push_back(r.id);
  }
  for (EntityId id : ids) Collapse(id);
}

void MonsterSystem::Collapse(EntityId id) {
  MonsterInstance* m = Find(id);
  if (m == nullptr || !m->IsAlive()) return;
  const double now = ctx_.Now();
  const EntityId raiser = m->raiserId;
  m->hp = 0;
  m->state = MonsterState::Dead;
  m->moveSpeed = 0;
  m->groundSpeed = 0;
  m->hasPatrolTarget = false;
  m->path.clear();
  corpses_.ReleaseAll(id);
  m->consumeCorpse = 0;
  m->consumeUntilMs = 0;
  EvPlayAnim anim;
  anim.entity = id;
  anim.action = AnimAction::Death;
  anim.startMs = now;
  anim.durationMs = ctx_.data.Combat().anim.Preset(m->def.animCategory).deathDuration;
  ctx_.events.Emit(anim);
  ctx_.events.Emit(EvMonsterCollapsed{id, raiser});
  if (ctx_.sys.combat != nullptr) ctx_.sys.combat->OnMonsterCollapsed(id);  // statuses, its pending swing, the target
  m = Find(id);
  if (m != nullptr) ClearArena(*m, true);  // K4: a collapse is no kill, but its phase work ends with it
  DropPhaseWork(id);
  phaseSummons_.erase(std::remove_if(phaseSummons_.begin(), phaseSummons_.end(),
                                     [id](const PhaseSummonEntry& e) { return e.body == id; }),
                      phaseSummons_.end());
  m = Find(id);
  if (m != nullptr) AddBody(*m, m->pos, true);
  CollapseRaisedOf(id);
}

void MonsterSystem::SettleCleansed() {
  rises_.clear();
  phaseSummons_.clear();
  std::vector<EntityId> ids;
  for (const MonsterInstance& m : monsters_) {
    if (m.IsAlive()) ids.push_back(m.id);
  }
  for (EntityId id : ids) Collapse(id);  // a no-op for one that fell with its raiser meanwhile
}

bool MonsterSystem::Despawn(EntityId id, DespawnReason reason) {
  const int32_t found = IndexOf(id);
  if (found < 0) return false;
  // First despawn any Raised minions whose raiser is this monster (no corpse/kill credit).
  std::vector<EntityId> raisedKids;
  for (const MonsterInstance& r : monsters_) {
    if (r.id != id && r.role == MonsterRole::Raised && r.raiserId == id) raisedKids.push_back(r.id);
  }
  for (EntityId kid : raisedKids) Despawn(kid, reason);

  const int32_t idxNow = IndexOf(id);
  if (idxNow < 0) return false;
  const size_t idx = static_cast<size_t>(idxNow);
  MonsterInstance& m = monsters_[idx];
  m.hp = 0;
  m.state = MonsterState::Dead;
  m.path.clear();
  corpses_.ReleaseAll(id);
  ClearArena(m, true);
  DropPhaseWork(id);
  DropBuffsOf(id, ctx_.Now());
  phaseSummons_.erase(std::remove_if(phaseSummons_.begin(), phaseSummons_.end(),
                                     [id](const PhaseSummonEntry& e) { return e.body == id; }),
                      phaseSummons_.end());
  rises_.erase(std::remove_if(rises_.begin(), rises_.end(), [id](const PendingRise& r) { return r.dead == id; }),
               rises_.end());
  if (ctx_.sys.combat != nullptr) ctx_.sys.combat->OnMonsterCollapsed(id);
  ctx_.timers.CancelIf([id](const Timer& t) { return t.owner == TimerOwner::Monsters && t.entity == id; });
  grid_.Remove(id);
  active_.erase(std::remove(active_.begin(), active_.end(), id), active_.end());

  // Re-fetch index in case OnMonsterCollapsed mutated anything (it does not, but stay safe).
  const int32_t eraseIdx = IndexOf(id);
  if (eraseIdx >= 0) {
    const uint32_t uIdx = static_cast<uint32_t>(eraseIdx);
    monsters_.erase(monsters_.begin() + eraseIdx);
    IndexRemove(id);
    for (auto& [eid, slot] : index_) {
      if (slot > uIdx) --slot;
    }
  }
  ctx_.events.Emit(EvEntityDespawned{id, EntityKind::Monster, reason});
  return true;
}

int32_t MonsterSystem::RaisedAliveOf(EntityId raiser) const {
  if (raiser == kNoEntity) return 0;
  int32_t n = 0;
  for (const MonsterInstance& r : monsters_) {
    if (r.IsAlive() && r.role == MonsterRole::Raised && r.raiserId == raiser) ++n;
  }
  return n;
}

double MonsterSystem::RiseMsFor(const MonsterDef& def) const {
  const AssetManifest& manifest = ctx_.data.Assets();
  if (manifest.loaded) {
    const AssetEntryDef* art = manifest.FindByGameId(MonsterArtGameId(manifest, def.spriteKey, def.id));
    const AnimClipDef* clip = art != nullptr ? art->FindClip("Rise") : nullptr;
    if (clip != nullptr && clip->lengthMs > 0) return clip->lengthMs;
  }
  return ctx_.data.Monsters().ai.riseMsDefault;
}

Vec2 MonsterSystem::SummonSpot(Vec2 centre, double radius, int32_t k, int32_t n) const {
  int32_t cols = world_.cols, rows = world_.rows;
  if ((cols <= 0 || rows <= 0) && ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) {
    cols = ctx_.sys.zone->Map().cols;
    rows = ctx_.sys.zone->Map().rows;
  }
  const double angle = n > 0 ? kTwoPi * static_cast<double>(k) / static_cast<double>(n) : 0.0;
  const TilePos preferred{JsRoundInt(centre.x + DetCos(angle) * radius), JsRoundInt(centre.y + DetSin(angle) * radius)};
  if (cols < 3 || rows < 3) return preferred.Center();
  const std::function<bool(int32_t, int32_t)> walkable = [this](int32_t c, int32_t r) { return Walkable(c, r); };
  TilePos tile;
  if (MonsterSysFindWalkableTile(preferred, cols, rows, 3, walkable, tile)) return tile.Center();
  return centre;
}

Vec2 MonsterSystem::DashEnd(const MonsterInstance& m, Vec2 dir, double length) const {
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  const Vec2 centre = MonsterLeashCentre(m);
  const double range = MonsterLeashRange(m, ai);
  return AbilityDashEnd(m.pos, dir, length, [&](Vec2 p) {
    if (!Walkable(JsRoundInt(p.x), JsRoundInt(p.y)) || InSafeZone(p)) return false;
    if (DistSq(p, centre) > range * range) return false;
    return !m.hasTether || DistSq(p, m.tetherCentre) <= m.tetherRadius * m.tetherRadius;
  });
}

EntityId MonsterSystem::StandUp(MonsterInstance&& fresh, Vec2 pos, uint32_t corpseId, EntityId raiser,
                                std::string_view abilityId, bool selfRise) {
  const double now = ctx_.Now();
  const double riseMs = RiseMsFor(fresh.def);
  fresh.role = MonsterRole::Raised;
  fresh.noRespawn = true;
  fresh.raiserId = raiser;
  fresh.def.expReward = 0;  // no rewards (monsters.md 1.3); the kill pipeline also skips them by role
  fresh.def.goldMin = fresh.def.goldMax = 0;
  fresh.pos = pos;
  fresh.prevPos = pos;
  fresh.abilityRootedUntilMs = now + riseMs;  // rooted while its Rise clip plays
  const std::string defId = fresh.def.id;
  const EntityId id = AddInstance(std::move(fresh), /*startChasing=*/true);
  if (raiser != kNoEntity) {
    if (MonsterInstance* caster = Find(raiser)) {
      // A window is at most 10 min (LoadMonsters.cpp): older stamps can never count again.
      std::vector<double>& log = caster->summonedAtMs;
      log.erase(std::remove_if(log.begin(), log.end(), [now](double t) { return now - t >= 600000.0; }), log.end());
      log.push_back(now);
    }
  }
  EvMonsterRaised ev;
  ev.entity = id;
  ev.raiser = raiser;
  ev.corpseId = corpseId;
  ev.defId = defId;
  ev.abilityId = std::string(abilityId);
  ev.pos = pos;
  ev.startMs = now;
  ev.riseMs = riseMs;
  ev.selfRise = selfRise;
  ctx_.events.Emit(std::move(ev));
  EvPlayAnim anim;
  anim.entity = id;
  anim.action = AnimAction::Rise;
  anim.clip = "Rise";
  anim.startMs = now;
  anim.durationMs = riseMs;
  ctx_.events.Emit(anim);
  return id;
}

EntityId MonsterSystem::RaiseCorpse(uint32_t corpseId, const MonsterDef& base, EntityId raiser, double hpPct,
                                    std::string_view abilityId) {
  const CorpseEntry* c = corpses_.Find(corpseId);
  if (c == nullptr) return kNoEntity;
  const Vec2 pos = c->pos;
  RemoveCorpse(corpseId, CorpseRemoveReason::Raised, raiser);
  const MonsterDef def = ScaleMonsterForDifficulty(base, ctx_.data.Combat().difficulty, ctx_.session.difficulty);
  MonsterInstance m = MakeInstance(def, RoundToTile(pos), MonsterRole::Raised);
  m.hp = (std::max)(1.0, std::floor(m.maxHp * hpPct / 100.0));
  return StandUp(std::move(m), pos, corpseId, raiser, abilityId, false);
}

EntityId MonsterSystem::SummonAt(const MonsterDef& base, Vec2 pos, EntityId raiser, double hpPct,
                                 std::string_view abilityId) {
  const MonsterDef def = ScaleMonsterForDifficulty(base, ctx_.data.Combat().difficulty, ctx_.session.difficulty);
  MonsterInstance m = MakeInstance(def, RoundToTile(pos), MonsterRole::Raised);
  m.hp = (std::max)(1.0, std::floor(m.maxHp * hpPct / 100.0));
  return StandUp(std::move(m), pos, 0, raiser, abilityId, false);
}

int32_t MonsterSystem::BurnCorpses(const AbilityShapeDef& shape, Vec2 origin, Vec2 dir, EntityId burner) {
  if (corpses_.Entries().empty()) return 0;
  std::vector<uint32_t> burn;
  for (const CorpseEntry& c : corpses_.Entries()) {
    if (ShapeContains(shape, origin, dir, c.pos)) burn.push_back(c.id);
  }
  for (uint32_t id : burn) RemoveCorpse(id, CorpseRemoveReason::Burned, kNoEntity, burner);
  return static_cast<int32_t>(burn.size());
}

bool MonsterSystem::TryStartConsume(MonsterInstance& m, double now) {
  if (m.consumeCorpse != 0 || m.pendingAbility >= 0 || m.state == MonsterState::Returning ||
      m.state == MonsterState::Flee) {  // K5: a fleeing monster does not stop to eat
    return false;
  }
  // One action at a time: a swing on its way to contact lands first (the channel never bites).
  if (ctx_.sys.combat != nullptr && ctx_.sys.combat->HasPendingStrike(m.id)) return false;
  const MonsterAiDef& ai = ctx_.data.Monsters().ai;
  const bool outOfCombat = m.state == MonsterState::Idle || m.state == MonsterState::Patrol;
  if (!outOfCombat && !(m.hp < m.maxHp * ai.consumeBelowHpFraction)) return false;
  corpses_.Query(m.pos, ai.consumeRadius, CorpseFilter::Consumable, scratchCorpses_);
  if (scratchCorpses_.empty()) return false;
  const uint32_t corpse = scratchCorpses_.front();
  if (!corpses_.Hold(corpse, m.id)) return false;
  const CorpseEntry* c = corpses_.Find(corpse);
  m.consumeCorpse = corpse;
  m.consumeUntilMs = now + ai.consumeChannelMs;
  m.abilityRootedUntilMs = m.consumeUntilMs;  // rooted, no swing (CombatSystem::TickCombat skips an eater)
  m.hasPatrolTarget = false;
  m.path.clear();
  m.moveSpeed = 0;
  EvPlayAnim anim;  // the Consume clip loops for the channel (UE's Attack branch plays a named clip)
  anim.entity = m.id;
  anim.action = AnimAction::Attack;
  anim.clip = "Consume";
  anim.startMs = now;
  anim.durationMs = ai.consumeChannelMs;
  anim.hasFaceTarget = c != nullptr;
  if (c != nullptr) anim.faceTarget = c->pos;
  ctx_.events.Emit(anim);
  return true;
}

void MonsterSystem::EndConsume(MonsterInstance& m, bool cancelled) {
  const uint32_t corpse = m.consumeCorpse;
  m.consumeCorpse = 0;
  m.consumeUntilMs = 0;
  m.abilityRootedUntilMs = 0;
  corpses_.Release(corpse, m.id);
  if (cancelled) ctx_.events.Emit(EvMonsterAttackCancelled{m.id, false});
}

void MonsterSystem::TickCorpses() {
  const double now = ctx_.Now();
  // 1. Bodies whose time ran out.
  if (!corpses_.Entries().empty()) {
    corpses_.CollectExpired(now, scratchCorpses_);
    for (uint32_t id : scratchCorpses_) RemoveCorpse(id, CorpseRemoveReason::Expired, kNoEntity);  // no scratch reuse
  }
  // 2. Consume channels (list order): aborted by a stun / freeze or a vanished corpse, else finished at their end.
  for (MonsterInstance& m : monsters_) {
    if (m.consumeCorpse == 0) continue;
    if (!m.IsAlive()) {
      EndConsume(m, false);
      continue;
    }
    const bool immobilized = ctx_.sys.status != nullptr && ctx_.sys.status->IsImmobilized(m.id);
    if (immobilized || corpses_.Find(m.consumeCorpse) == nullptr) {
      EndConsume(m, true);
      continue;
    }
    if (now + 1e-6 < m.consumeUntilMs) continue;
    const uint32_t corpse = m.consumeCorpse;
    const double heal = std::floor(m.maxHp * ctx_.data.Monsters().ai.consumeHealFraction);
    EndConsume(m, false);
    Heal(m.id, heal);
    RemoveCorpse(corpse, CorpseRemoveReason::Consumed, m.id);
  }
  // 3. Due rises (schedule order): the body stands up if its corpse is still there.
  if (rises_.empty()) return;
  std::vector<PendingRise> due;
  for (size_t i = 0; i < rises_.size();) {
    if (rises_[i].dueMs <= now + 1e-6) {
      due.push_back(std::move(rises_[i]));
      rises_.erase(rises_.begin() + static_cast<std::ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
  for (PendingRise& r : due) {
    const CorpseEntry* c = corpses_.Find(r.corpse);
    if (c == nullptr) continue;  // burned, raised or eaten first
    const Vec2 pos = c->pos;
    RemoveCorpse(r.corpse, CorpseRemoveReason::Raised, kNoEntity);
    MonsterInstance m = MakeInstance(r.def, RoundToTile(pos), MonsterRole::Raised);
    m.originalDef = r.originalDef;
    m.affixes = r.affixes;
    m.visualScale = r.visualScale;
    m.maxHp = r.maxHp;
    m.hp = (std::max)(1.0, std::floor(r.maxHp * r.hpPct / 100.0));
    StandUp(std::move(m), pos, r.corpse, kNoEntity, "riseAgain", true);
  }
}

// =====================================================================================================================
// queries
// =====================================================================================================================

void MonsterSystem::IndexAdd(EntityId id, uint32_t idx) {
  const auto it = std::lower_bound(index_.begin(), index_.end(), id,
                                   [](const std::pair<EntityId, uint32_t>& e, EntityId k) { return e.first < k; });
  index_.insert(it, {id, idx});
}

void MonsterSystem::IndexRemove(EntityId id) {
  const auto it = std::lower_bound(index_.begin(), index_.end(), id,
                                   [](const std::pair<EntityId, uint32_t>& e, EntityId k) { return e.first < k; });
  if (it != index_.end() && it->first == id) index_.erase(it);
}

int32_t MonsterSystem::IndexOf(EntityId id) const {
  const auto it = std::lower_bound(index_.begin(), index_.end(), id,
                                   [](const std::pair<EntityId, uint32_t>& e, EntityId k) { return e.first < k; });
  return it != index_.end() && it->first == id ? static_cast<int32_t>(it->second) : -1;
}

MonsterInstance* MonsterSystem::Find(EntityId id) {
  const int32_t i = IndexOf(id);
  return i >= 0 ? &monsters_[static_cast<size_t>(i)] : nullptr;
}

const MonsterInstance* MonsterSystem::Find(EntityId id) const {
  const int32_t i = IndexOf(id);
  return i >= 0 ? &monsters_[static_cast<size_t>(i)] : nullptr;
}

void MonsterSystem::QueryAlive(Vec2 centre, double radius, std::vector<EntityId>& out) const {
  grid_.QueryRadius(centre.x, centre.y, radius, out);
  out.erase(std::remove_if(out.begin(), out.end(),
                           [this](EntityId id) {
                             const MonsterInstance* m = Find(id);
                             return m == nullptr || !m->IsAlive();
                           }),
            out.end());  // stable: grid order kept
}

void MonsterSystem::PruneBuffs(double nowMs) {
  for (MonsterInstance& m : monsters_) m.buffs.Prune(nowMs);
}

EntityId MonsterSystem::NearestAlive(Vec2 from, double maxRange) const {
  return grid_.FindNearestIf(from.x, from.y, maxRange, [this](EntityId id) {
    const MonsterInstance* m = Find(id);
    return m != nullptr && m->IsAlive();
  });
}

EntityId MonsterSystem::NearestAggro(Vec2 from, double maxRange) const {
  double range = maxRange;
  if (!(range > 0.0)) {
    int32_t extent = (std::max)(world_.cols, world_.rows);
    if (extent <= 0 && ctx_.sys.zone != nullptr && ctx_.sys.zone->HasZone()) {
      extent = (std::max)(ctx_.sys.zone->Map().cols, ctx_.sys.zone->Map().rows);
    }
    range = extent > 0 ? static_cast<double>(extent) : 1e9;
  }
  return grid_.FindNearestIf(from.x, from.y, range, [this](EntityId id) {
    const MonsterInstance* m = Find(id);
    return m != nullptr && m->IsAlive() && m->IsAggro();
  });
}

EntityId MonsterSystem::MonsterAtTile(Vec2 tile) const {
  std::vector<EntityId> nearby;
  grid_.QueryRadius(tile.x, tile.y, 2, nearby);
  for (EntityId id : nearby) {
    const MonsterInstance* m = Find(id);
    if (m == nullptr || !m->IsAlive()) continue;
    if (std::fabs(m->pos.x - tile.x) < 1.5 && std::fabs(m->pos.y - tile.y) < 1.5) return id;
  }
  return kNoEntity;
}

EntityId MonsterSystem::NearestAliveOfDef(std::string_view defId, Vec2 from) const {
  EntityId best = kNoEntity;
  double bestSq = 0;
  for (const MonsterInstance& m : monsters_) {  // list order: the first of equally near instances wins
    if (!m.IsAlive() || m.def.id != defId) continue;
    const double dSq = DistSq(m.pos, from);
    if (best == kNoEntity || dSq < bestSq) {
      best = m.id;
      bestSq = dSq;
    }
  }
  return best;
}

bool MonsterSystem::AnyAttacking() const {
  for (const MonsterInstance& m : monsters_) {
    if (m.IsAlive() && m.state == MonsterState::Attack) return true;
  }
  return false;
}

void MonsterSystem::Candidates(std::vector<TargetCandidate>& out) const {
  out.clear();
  for (const MonsterInstance& m : monsters_) out.push_back({m.id, m.pos, m.IsAlive()});
}

bool MonsterSystem::IsHuntPresent(std::string_view huntId) const {
  for (const auto& [id, leader] : huntLeaders_) {
    if (id != huntId) continue;
    const MonsterInstance* m = Find(leader);
    if (m != nullptr && m->IsAlive()) return true;
  }
  return false;
}

void MonsterSystem::FillSnapshot(Snapshot& out) const {
  out.miniBossDialogue = miniBossDialogueActive_;
  // The views are reused in place (Snapshot::ClearDynamic keeps them): string / vector assignments keep their capacity,
  // so a steady population costs no heap traffic per snapshot.
  out.monsters.resize(monsters_.size());
  for (size_t i = 0; i < monsters_.size(); ++i) {
    const MonsterInstance& m = monsters_[i];
    MonsterView& v = out.monsters[i];
    v.id = m.id;
    v.defId = m.def.id;
    v.artId = m.def.spriteKey;
    v.nameKey = m.def.nameKey;
    v.storyNamed = m.storyNameShown;
    if (m.storyNameShown) {  // story 8.3: the boss label shows the intro name once renamed
      if (const BossIntroDef* intro = ctx_.data.Story().BossIntroFor(m.def.id)) v.nameKey = intro->name;
    }
    v.pos = m.pos;
    v.prevPos = m.prevPos;
    v.heading = m.heading;
    v.speedTilesPerSec = m.groundSpeed;
    v.state = m.state;
    v.role = m.role;
    v.alive = m.IsAlive();
    v.hp = m.hp;
    v.maxHp = m.maxHp;
    v.elite = m.def.elite;
    v.miniBoss = m.def.isMiniBoss;
    v.affixes.clear();
    for (const MonsterAffix& a : m.affixes) v.affixes.push_back(a.type);
    v.statusMask = ctx_.sys.status != nullptr ? ctx_.sys.status->StatusMask(m.id) : 0u;
    v.visualScale = m.visualScale;
    // Wind-up telegraph (combat 10.3): owned by CombatSystem::FillSnapshot (it runs after this one), which knows the
    // pending strike, its windup from the manifest timing and whether it was aborted.
    v.windingUp = false;
    v.holdAction = miniBossDialogueActive_ && m.id == miniBossDialogueMonster_ ? AnimAction::Taunt : AnimAction::Idle;
    v.raiser = m.raiserId;
    v.consumingCorpse = m.consumeCorpse;
    v.phase = m.phase;  // K4
    v.packId = m.packId;  // K5
    v.spent = m.spent;    // K7 (3B review)
    v.packLeader = m.packLeader;
    v.fleeUntilMs = m.state == MonsterState::Flee ? m.fleeUntilMs : 0;
    v.kiting = m.kiting;
    v.buffMask = MonsterBuffMask(m);
    v.auraRadius = m.def.aura.present && m.IsAlive() ? m.def.aura.radius : 0;
    v.auraStat = m.def.aura.stat;
    v.blockArcDeg = m.def.block.present ? m.def.block.arcDeg : 0;
    v.leashCentre = MonsterLeashCentre(m);
    v.leashRange = MonsterLeashRange(m, ctx_.data.Monsters().ai);
    v.dormant = m.dormant && m.IsAlive();  // K7
    v.hasTether = m.hasTether;  // Phase 4 [R6]
    v.tetherCentre = m.tetherCentre;
    v.tetherRadius = m.tetherRadius;
    v.dormantEntry = m.dormantEntry;  // Phase 4 [R4]
    v.poise = m.poise;
    v.maxPoise = m.maxPoise;
    v.staggered = m.state == MonsterState::Staggered;
    v.staggerRemainingMs = v.staggered && m.staggerUntilMs > ctx_.Now() ? (m.staggerUntilMs - ctx_.Now()) : 0.0;
  }
  // K4: the arenas the monsters' phases lit (list order), and Wave 4 Volgan Eclipse snapshot.
  out.eclipse = EclipseSnapshot{};
  for (const MonsterInstance& m : monsters_) {
    if (m.IsAlive() && m.def.id == "volgan") {
      out.eclipse.volganEntity = m.id;
      out.eclipse.volganPhase = m.phase;
    }
    if (!m.arena.active) continue;
    ArenaView a;
    a.entity = m.id;
    a.kind = m.arena.kind;
    a.centre = m.arena.centre;
    a.radius = ArenaRadiusAt(m.arena.fromR, m.arena.toR, m.arena.overMs, ctx_.Now() - m.arena.startMs);
    a.fromRadius = m.arena.fromR;
    a.targetRadius = m.arena.toR;
    a.startMs = m.arena.startMs;
    a.endMs = m.arena.startMs + m.arena.overMs;
    a.dpsPctMaxHp = m.arena.dpsPctMaxHp;
    a.damageType = m.arena.damageType;
    if (m.def.id == "volgan") {
      out.eclipse.active = true;
      out.eclipse.volganEntity = m.id;
      out.eclipse.volganPhase = m.phase;
      out.eclipse.center = a.centre;
      out.eclipse.radius = a.radius;
      out.eclipse.fromRadius = a.fromRadius;
      out.eclipse.targetRadius = a.targetRadius;
    }
    out.arenas.push_back(a);
  }
  // K3: the zone's bodies (registry order).
  out.corpses.reserve(corpses_.Entries().size());
  for (const CorpseEntry& c : corpses_.Entries()) {
    CorpseView v;
    v.id = c.id;
    v.defId = c.defId;
    v.artId = c.artId;
    v.family = c.family;
    v.kind = c.kind;
    v.pos = c.pos;
    v.deathMs = c.deathMs;
    v.expiresMs = c.expiresMs;
    v.seeded = c.seeded;
    v.spent = c.spent;
    v.holder = c.holder;
    out.corpses.push_back(std::move(v));
  }
}

void MonsterSystem::WriteSave(SaveData& out) const {
  out.miniBossDialogueSeen = miniBossDialogueSeen_;
  out.bossAffixes = bossAffixes_;
}

void MonsterSystem::ReadSave(const SaveData& in) {
  miniBossDialogueSeen_ = in.miniBossDialogueSeen;
  bossAffixes_ = in.bossAffixes;
  NormalizeBossAffixPins(bossAffixes_);  // a SaveData built in code is normalised like a parsed one
}

}  // namespace abyss
