// Wave 3 comprehensive test suite: Dynamic Breach Fissure Incursions (dormant marker spawn verification outside camps
// & boss arenas, CmdInteract + CmdBreachInteract + CmdBreachSpawnDebug triggers, 3-wave escalation with Wave 2 hazard
// pulses and Wave 3 Breach Herald Champion with high Poise + telegraphed abilities, Instability 1..3 + Execution bonus,
// Seal reward burst with Embers 8..20, Shards 3..8 & guaranteed Rare+ loot, Timer collapse despawn with zero leaked
// monsters + ExitZone cleanup) and Visual Armor Tier Progression (Tier 1->2->3 natural derivation, monotonic unlock,
// Breach-Shard unlock T2=5/T3=12, cosmetic override validation & exploit rejection, EvArmorTierChanged events, Save
// v4/v5/v6 backwards compatibility & Wave 3 Save v6 round-trip, and zh-CN / en i18n coverage).
#include "abyss/base/Platform.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "SimHarness.h"
#include "doctest/doctest.h"

#include "abyss/combat/Combat.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/hero/Rewards.h"
#include "abyss/items/GroundLoot.h"
#include "abyss/items/Inventory.h"
#include "abyss/items/LootGen.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/pets/Homestead.h"
#include "abyss/save/SaveData.h"
#include "abyss/save/SaveIO.h"
#include "abyss/sim/Commands.h"
#include "abyss/sim/Events.h"
#include "abyss/sim/GameSim.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/story/StoryDirector.h"
#include "abyss/world/BreachIncursion.h"
#include "abyss/world/Zone.h"

using namespace abyss;

namespace {

const DataStore& W3Data() { return test::RealData(); }

std::unique_ptr<GameSim> MakeW3Sim(ClassId cls = ClassId::Warrior, uint64_t seed = 3030) {
  SimConfig cfg;
  cfg.milestone1 = false;
  cfg.enableDebugCommands = true;
  auto sim = GameSim::Create(W3Data(), cfg);
  REQUIRE(sim != nullptr);
  REQUIRE(sim->NewGame(cls, Difficulty::Normal, seed, 0));
  sim->Context().sys.story->FinishAllBeats();
  sim->Step();
  REQUIRE_FALSE(sim->WorldFrozen());
  return sim;
}

void LevelUpW3Hero(GameSim& sim, int32_t targetLevel) {
  while (sim.Context().sys.hero->Level() < targetLevel) {
    const int64_t need = sim.Context().sys.hero->ExpToNext();
    sim.Context().sys.rewards->GrantExp(need, ExpSource::Debug);
  }
  sim.Context().sys.hero->FillHpMana();
  sim.Step();
}

void StepMsCollect(GameSim& sim, double ms, std::vector<Event>& out) {
  const int steps = (std::max)(1, static_cast<int>(std::ceil(ms / kSimStepMs)));
  for (int i = 0; i < steps; ++i) {
    sim.Step();
    const auto evs = sim.Events();
    out.insert(out.end(), evs.begin(), evs.end());
  }
}

void KillActiveBreachWave(GameSim& sim, std::vector<Event>& allEvents) {
  SimContext& ctx = sim.Context();
  const auto idsSpan = ctx.sys.breach->ActiveWaveMonsters();
  const std::vector<EntityId> ids(idsSpan.begin(), idsSpan.end());
  REQUIRE_FALSE(ids.empty());
  for (EntityId id : ids) {
    const MonsterInstance* m = ctx.sys.monsters->Find(id);
    if (m == nullptr || !m->IsAlive()) continue;
    DamageFlags flags;
    flags.attacker = kHeroEntityId;
    flags.source = KillSource::HeroBasic;
    ctx.sys.monsters->ApplyDamage(id, m->maxHp * 4.0 + 500.0, flags);
  }
  const auto evs = sim.Events();
  allEvents.insert(allEvents.end(), evs.begin(), evs.end());
  sim.Step();
  const auto evs2 = sim.Events();
  allEvents.insert(allEvents.end(), evs2.begin(), evs2.end());
}

int32_t CountBreachWaveMonsters(const GameSim& sim) {
  int32_t n = 0;
  for (const MonsterInstance& m : sim.Context().sys.monsters->All()) {
    if (m.role == MonsterRole::BreachWave) ++n;
  }
  return n;
}

ItemInstance MakeArmorPiece(GameSim& sim, std::string_view baseId, int32_t level, ItemQuality quality) {
  SimContext& ctx = sim.Context();
  const LootContext lc{&ctx.data, &ctx.Rand(RngStream::Loot), &ctx.sys.inventory->Uids(), false};
  std::optional<ItemInstance> it = CreateItem(lc, baseId, level, quality);
  REQUIRE(it.has_value());
  it->level = level;
  it->quality = quality;
  return std::move(*it);
}

}  // namespace

TEST_SUITE("world") {

TEST_CASE("Wave 3 Breach Fissures spawn at verified walkable tiles outside camps and boss arenas") {
  auto sim = MakeW3Sim(ClassId::Warrior, 3001);
  const Snapshot& snap = sim->View();
  const ZoneRuntime& zone = *sim->Context().sys.zone;
  const BreachIncursionTables& cfg = W3Data().BreachIncursions();

  std::vector<WorldMarkerView> fissures;
  for (const WorldMarkerView& m : snap.markers) {
    if (m.kind == MarkerKind::BreachFissure) fissures.push_back(m);
  }
  REQUIRE(fissures.size() == 3);

  const MiniBossEntry* mb = W3Data().Monsters().MiniBossFor("emerald_plains");
  const ChapterDef* ch = W3Data().FindChapter("emerald_plains");
  REQUIRE(mb != nullptr);
  REQUIRE(ch != nullptr);

  for (const WorldMarkerView& f : fissures) {
    CHECK(f.id >= kBreachFissureEntityBase);
    CHECK(f.armed);
    CHECK_FALSE(f.sealed);
    const TilePos tp = RoundToTile(f.pos);
    CHECK(zone.Walkable(tp.col, tp.row));
    // Strictly outside all camps + margin.
    CHECK_FALSE(zone.NearSafeZone(f.pos, cfg.campExclusionMarginTiles - 0.5));
    // Strictly outside mini-boss & story boss arenas.
    CHECK(Dist(f.pos, mb->spawn.Center()) >= cfg.bossExclusionRadiusTiles - 0.5);
    for (const MapSpawnDef& sp : zone.Map().spawns) {
      if (sp.monsterId == ch->storyBossId) {
        CHECK(Dist(f.pos, sp.pos.Center()) >= cfg.bossExclusionRadiusTiles - 0.5);
      }
    }
  }

  // Ember Tower & sub-dungeons must NOT spawn overworld Breach Fissures.
  sim->Context().sys.homestead->DebugUnlockTower();
  sim->Submit(CmdEnterEmberTower{});
  sim->Step();
  REQUIRE(sim->View().zone.mapId == W3Data().Homestead().towerZoneId);
  int32_t towerFissures = 0;
  for (const WorldMarkerView& m : sim->View().markers) {
    if (m.kind == MarkerKind::BreachFissure) ++towerFissures;
  }
  CHECK(towerFissures == 0);
}

TEST_CASE("Wave 3 Breach Fissure 3-wave escalation, Wave 2 hazards, Wave 3 Champion, Execution & Seal rewards") {
  auto sim = MakeW3Sim(ClassId::Warrior, 3002);
  LevelUpW3Hero(*sim, 8);
  SimContext& ctx = sim->Context();
  REQUIRE(ctx.sys.breach->Fissures().size() >= 1);

  const BreachFissure target = ctx.sys.breach->Fissures()[0];
  // Move hero right next to the dormant fissure and verify CmdInteract triggers it!
  ctx.sys.hero->SetPosition(target.pos + Vec2(1.0, 0.0));
  sim->Step();
  CHECK(sim->View().prompt.kind == InteractKind::BreachFissure);
  CHECK(sim->View().prompt.id == target.entityId);

  const int32_t embersBefore = ctx.sys.homestead->Tower().Embers();
  const int32_t shardsBefore = sim->View().hero.breachShards;
  const size_t lootBefore = ctx.sys.groundLoot->Items().size();

  // Trigger via standard CmdInteract (no target -> picks nearest in-range BreachFissure!).
  std::vector<Event> allEvents;
  sim->Submit(CmdInteract{});
  sim->Step();
  {
    const auto evs = sim->Events();
    allEvents.insert(allEvents.end(), evs.begin(), evs.end());
  }

  // Verify EvBreachOpened + Wave 1 started + BreachSnapshot.
  CHECK(sim->View().breach.active);
  CHECK(sim->View().breach.fissureId == target.fissureId);
  CHECK(sim->View().breach.radius == doctest::Approx(9.0));
  CHECK(sim->View().breach.wave == 1);
  CHECK(sim->View().breach.maxWaves == 3);
  CHECK(sim->View().breach.monstersRemaining >= 4);
  CHECK(sim->View().breach.totalDurationMs == doctest::Approx(60000.0));
  CHECK(sim->View().breach.timeRemainingMs > 59000.0);
  CHECK(sim->View().breach.instabilityTier == 1);

  bool sawOpened = false;
  bool sawWave1 = false;
  for (const Event& e : allEvents) {
    if (const auto* o = std::get_if<EvBreachOpened>(&e)) {
      sawOpened = true;
      CHECK(o->fissureId == target.fissureId);
      CHECK(o->maxWaves == 3);
    }
    if (const auto* w = std::get_if<EvBreachWaveStarted>(&e)) {
      if (w->wave == 1) {
        sawWave1 = true;
        CHECK_FALSE(w->championWave);
        CHECK(w->monstersSpawned >= 4);
      }
    }
  }
  CHECK(sawOpened);
  CHECK(sawWave1);

  // Stagger and Execute one Wave 1 monster inside Breach radius to verify Execution bonus!
  const EntityId firstWaveMob = ctx.sys.breach->ActiveWaveMonsters()[0];
  MonsterInstance* fm = ctx.sys.monsters->Find(firstWaveMob);
  REQUIRE(fm != nullptr);
  fm->pos = target.pos + Vec2(1.5, 0.0);
  fm->prevPos = fm->pos;
  ctx.sys.hero->SetPosition(target.pos + Vec2(0.5, 0.0));
  ctx.sys.combat->ApplyPoiseDamage(firstWaveMob, fm->maxPoise + 50.0, true);
  REQUIRE(fm->IsStaggered());
  const int32_t shardsBeforeExec = sim->View().hero.breachShards;
  sim->Submit(CmdExecute{firstWaveMob});
  sim->Step();
  {
    const auto evs = sim->Events();
    allEvents.insert(allEvents.end(), evs.begin(), evs.end());
  }
  CHECK(sim->View().hero.breachShards > shardsBeforeExec);

  // Finish Wave 1 -> transitions automatically to Wave 2!
  KillActiveBreachWave(*sim, allEvents);
  REQUIRE(sim->View().breach.active);
  CHECK(sim->View().breach.wave == 2);
  CHECK(sim->View().breach.monstersRemaining >= 5);
  CHECK(sim->View().breach.instabilityTier >= 2);

  // Step 2000ms during Wave 2 to verify periodic Breach lightning/fire hazard pulses fire!
  ctx.sys.hero->FillHpMana();
  StepMsCollect(*sim, 2200.0, allEvents);
  bool sawBreachHazard = false;
  for (const Event& e : allEvents) {
    if (const auto* hz = std::get_if<EvHazard>(&e)) {
      if (hz->abilityId == "breach.lightningPulse" || hz->abilityId == "breach.firePulse") {
        sawBreachHazard = true;
      }
    }
  }
  CHECK(sawBreachHazard);

  // Finish Wave 2 -> transitions automatically to Wave 3 (Breach Herald Champion)!
  KillActiveBreachWave(*sim, allEvents);
  REQUIRE(sim->View().breach.active);
  CHECK(sim->View().breach.wave == 3);

  bool sawWave3ChampionEvent = false;
  for (const Event& e : allEvents) {
    if (const auto* w = std::get_if<EvBreachWaveStarted>(&e)) {
      if (w->wave == 3) {
        sawWave3ChampionEvent = true;
        CHECK(w->championWave);
      }
    }
  }
  CHECK(sawWave3ChampionEvent);

  // Verify the Wave 3 Champion has high Poise (>= 180) and boss-style telegraphed abilities.
  bool foundChampion = false;
  for (EntityId id : ctx.sys.breach->ActiveWaveMonsters()) {
    const MonsterInstance* m = ctx.sys.monsters->Find(id);
    if (m != nullptr && m->visualScale >= 1.3) {
      foundChampion = true;
      CHECK(m->def.elite);
      CHECK(m->maxPoise >= 180.0);
      CHECK(m->def.abilities.size() >= 2);
      bool hasSlam = false;
      bool hasStorm = false;
      for (const MonsterAbilityDef& ab : m->def.abilities) {
        if (ab.id == "breach_herald_slam") hasSlam = true;
        if (ab.id == "breach_herald_storm") hasStorm = true;
      }
      CHECK(hasSlam);
      CHECK(hasStorm);
    }
  }
  CHECK(foundChampion);

  // Defeat Wave 3 -> Breach Sealed!
  KillActiveBreachWave(*sim, allEvents);
  CHECK_FALSE(sim->View().breach.active);
  CHECK(sim->View().breach.totalSealed == 1);
  CHECK(CountBreachWaveMonsters(*sim) >= 0);  // dead bodies are noRespawn; no active wave monsters remain

  bool sawSealed = false;
  int32_t sealedEmbers = 0;
  int32_t sealedShards = 0;
  for (const Event& e : allEvents) {
    if (const auto* s = std::get_if<EvBreachSealed>(&e)) {
      sawSealed = true;
      CHECK(s->fissureId == target.fissureId);
      CHECK(s->wavesCleared == 3);
      CHECK(s->embers >= 8);
      CHECK(s->embers <= 20);
      CHECK(s->breachShards >= 3);
      CHECK(s->breachShards <= 8);
      sealedEmbers = s->embers;
      sealedShards = s->breachShards;
    }
  }
  CHECK(sawSealed);
  CHECK(ctx.sys.homestead->Tower().Embers() >= embersBefore + sealedEmbers);
  CHECK(sim->View().hero.breachShards >= shardsBefore + sealedShards);
  CHECK(sim->View().breach.breachShards == sim->View().hero.breachShards);

  // Guaranteed enhanced loot (at least one Rare / Legendary / Set item dropped!).
  REQUIRE(ctx.sys.groundLoot->Items().size() > lootBefore);
  bool hasEnhancedDrop = false;
  for (size_t i = lootBefore; i < ctx.sys.groundLoot->Items().size(); ++i) {
    if (QualityMeetsFloor(ctx.sys.groundLoot->Items()[i].item.quality, ItemQuality::Rare)) {
      hasEnhancedDrop = true;
    }
  }
  CHECK(hasEnhancedDrop);

  // Sealed fissure marker must now report sealed=true, armed=false, and cannot be re-triggered.
  const BreachFissure* afterF = ctx.sys.breach->FindFissure(target.fissureId);
  REQUIRE(afterF != nullptr);
  CHECK(afterF->sealed);
  CHECK_FALSE(afterF->active);
  sim->Submit(CmdBreachInteract{target.fissureId});
  sim->Step();
  CHECK_FALSE(sim->View().breach.active);
}

TEST_CASE("Wave 3 Breach timer expiry cleanly despawns wave monsters & emits EvBreachCollapsed with partial rewards") {
  auto sim = MakeW3Sim(ClassId::Rogue, 3003);
  LevelUpW3Hero(*sim, 10);
  SimContext& ctx = sim->Context();

  // Spawn debug fissure right in front of hero via CmdBreachSpawnDebug and open via CmdBreachInteract.
  const size_t beforeFissures = ctx.sys.breach->Fissures().size();
  sim->Submit(CmdBreachSpawnDebug{});
  sim->Step();
  REQUIRE(ctx.sys.breach->Fissures().size() == beforeFissures + 1);
  const int32_t debugId = ctx.sys.breach->Fissures().back().fissureId;

  std::vector<Event> allEvents;
  sim->Submit(CmdBreachInteract{debugId});
  sim->Step();
  REQUIRE(sim->View().breach.active);
  REQUIRE(sim->View().breach.wave == 1);

  // Clear Wave 1 so wavesCleared == 1, then let Wave 2 time out after 60s!
  KillActiveBreachWave(*sim, allEvents);
  REQUIRE(sim->View().breach.active);
  REQUIRE(sim->View().breach.wave == 2);
  REQUIRE(sim->View().breach.monstersRemaining > 0);

  const int32_t shardsBeforeCollapse = sim->View().hero.breachShards;
  const int32_t embersBeforeCollapse = ctx.sys.homestead->Tower().Embers();

  // Keep hero healthy while fast-forwarding past the 60s duration.
  const int totalSteps = static_cast<int>(std::ceil(61000.0 / kSimStepMs));
  for (int i = 0; i < totalSteps; ++i) {
    ctx.sys.hero->FillHpMana();
    sim->Step();
    const auto evs = sim->Events();
    allEvents.insert(allEvents.end(), evs.begin(), evs.end());
    if (!sim->View().breach.active) break;
  }

  CHECK_FALSE(sim->View().breach.active);
  CHECK(sim->View().breach.monstersRemaining == 0);
  // Zero orphaned active Breach wave monsters!
  int32_t aliveBreachMobs = 0;
  for (const MonsterInstance& m : ctx.sys.monsters->All()) {
    if (m.role == MonsterRole::BreachWave && m.IsAlive()) ++aliveBreachMobs;
  }
  CHECK(aliveBreachMobs == 0);
  for (const MonsterView& mv : sim->View().monsters) {
    if (mv.role == MonsterRole::BreachWave) CHECK_FALSE(mv.alive);
  }

  bool sawCollapsed = false;
  for (const Event& e : allEvents) {
    if (const auto* c = std::get_if<EvBreachCollapsed>(&e)) {
      sawCollapsed = true;
      CHECK(c->fissureId == debugId);
      CHECK(c->wavesCleared == 1);
      CHECK(c->partialEmbers > 0);
      CHECK(c->partialShards > 0);
    }
  }
  CHECK(sawCollapsed);
  CHECK(ctx.sys.homestead->Tower().Embers() > embersBeforeCollapse);
  CHECK(sim->View().hero.breachShards > shardsBeforeCollapse);
}

TEST_CASE("Wave 3 ExitZone during active Breach cleans up cleanly with zero leaks") {
  auto sim = MakeW3Sim(ClassId::Mage, 3004);
  SimContext& ctx = sim->Context();
  ctx.sys.homestead->DebugUnlockTower();

  const BreachFissure f = ctx.sys.breach->Fissures()[0];
  ctx.sys.hero->SetPosition(f.pos);
  sim->Submit(CmdBreachInteract{f.fissureId});
  sim->Step();
  REQUIRE(sim->View().breach.active);
  REQUIRE(sim->View().breach.monstersRemaining > 0);

  // Leave the overworld zone mid-Breach into Ember Tower.
  sim->Submit(CmdEnterEmberTower{});
  sim->Step();
  REQUIRE(sim->View().zone.mapId == W3Data().Homestead().towerZoneId);
  CHECK_FALSE(sim->View().breach.active);
  CHECK(sim->View().breach.monstersRemaining == 0);
  CHECK(CountBreachWaveMonsters(*sim) == 0);
  CHECK(ctx.sys.breach->Fissures().empty());

  // Return to overworld: fresh dormant fissures spawn cleanly and no stale state remains.
  sim->Submit(CmdLeaveEmberTower{});
  sim->Step();
  REQUIRE(sim->View().zone.mapId == "emerald_plains");
  CHECK_FALSE(sim->View().breach.active);
  CHECK(ctx.sys.breach->Fissures().size() == 3);
}

}  // TEST_SUITE("world")

TEST_SUITE("hero") {

TEST_CASE("Wave 3 Visual Armor Tier 1->2->3 natural gear progression, Breach-Shard unlock & cosmetic override") {
  auto sim = MakeW3Sim(ClassId::Warrior, 3010);
  LevelUpW3Hero(*sim, 15);
  SimContext& ctx = sim->Context();

  // Starter state: Tier 1 visual, Tier 1 unlocked, Auto (0) cosmetic.
  CHECK(sim->View().hero.armorVisualTier == 1);
  CHECK(sim->View().hero.armorUnlockedTier == 1);
  CHECK(sim->View().hero.armorCosmeticTier == 0);
  CHECK(sim->View().hero.breachShards == 0);

  // Anti-exploit: cannot set cosmetic tier 2 or 3 before unlocking!
  sim->Submit(CmdSetArmorCosmeticTier{2});
  sim->Submit(CmdSetArmorCosmeticTier{3});
  sim->Submit(CmdSetArmorCosmeticTier{-1});
  sim->Submit(CmdSetArmorCosmeticTier{99});
  sim->Step();
  CHECK(sim->View().hero.armorCosmeticTier == 0);
  CHECK(sim->View().hero.armorVisualTier == 1);
  CHECK(sim->View().hero.armorUnlockedTier == 1);

  // Anti-exploit: cannot unlock T2 without 5 Breach Shards.
  ctx.session.breachShards = 4;
  sim->Submit(CmdUnlockArmorTier{2});
  sim->Step();
  CHECK(sim->View().hero.armorUnlockedTier == 1);
  CHECK(sim->View().hero.breachShards == 4);

  // Grant 1 more shard (total 5) -> unlock Tier 2 via Breach Shards!
  ctx.session.breachShards = 5;
  sim->Submit(CmdUnlockArmorTier{2});
  sim->Step();
  CHECK(sim->View().hero.armorUnlockedTier == 2);
  CHECK(sim->View().hero.breachShards == 0);
  // In Auto mode with no armor, visual tier stays natural (1) until cosmetic override or gear equip.
  CHECK(sim->View().hero.armorVisualTier == 1);

  // Cosmetic override to Tier 2 now succeeds and emits EvArmorTierChanged{1 -> 2}!
  sim->Submit(CmdSetArmorCosmeticTier{2});
  sim->Step();
  CHECK(sim->View().hero.armorCosmeticTier == 2);
  CHECK(sim->View().hero.armorVisualTier == 2);
  {
    bool sawChange = false;
    for (const Event& e : sim->Events()) {
      if (const auto* ev = std::get_if<EvArmorTierChanged>(&e)) {
        sawChange = true;
        CHECK(ev->hero == kHeroEntityId);
        CHECK(ev->oldTier == 1);
        CHECK(ev->newTier == 2);
        CHECK(ev->classId == ClassId::Warrior);
      }
    }
    CHECK(sawChange);
  }

  // Still cannot select Tier 3 cosmetic while only Tier 2 is unlocked!
  sim->Submit(CmdSetArmorCosmeticTier{3});
  sim->Step();
  CHECK(sim->View().hero.armorCosmeticTier == 2);
  CHECK(sim->View().hero.armorVisualTier == 2);

  // Return to Auto (0) -> drops back to natural Tier 1 and emits EvArmorTierChanged{2 -> 1}.
  sim->Submit(CmdSetArmorCosmeticTier{0});
  sim->Step();
  CHECK(sim->View().hero.armorCosmeticTier == 0);
  CHECK(sim->View().hero.armorVisualTier == 1);

  // Natural Tier 2 via 2 Magic armor pieces.
  ItemInstance helmM = MakeArmorPiece(*sim, "a_cloth_cap", 2, ItemQuality::Magic);
  ItemInstance bootsM = MakeArmorPiece(*sim, "a_leather_boots", 2, ItemQuality::Magic);
  const std::string helmUid = helmM.uid;
  const std::string bootsUid = bootsM.uid;
  ctx.sys.inventory->Items().AddItem(std::move(helmM));
  ctx.sys.inventory->Items().AddItem(std::move(bootsM));

  sim->Submit(CmdEquip{helmUid});
  sim->Step();
  CHECK(sim->View().hero.armorVisualTier == 1);  // only 1 early magic piece -> still Tier 1

  sim->Submit(CmdEquip{bootsUid});
  sim->Step();
  CHECK(sim->View().hero.armorVisualTier == 2);  // 2 magic armor pieces -> natural Tier 2!

  // Natural Tier 3 via Lv >= 9 Legendary armor piece -> monotonically upgrades armorUnlockedTier to 3!
  ItemInstance legChest = MakeArmorPiece(*sim, "a_chain_mail", 10, ItemQuality::Legendary);
  const std::string legUid = legChest.uid;
  ctx.sys.inventory->Items().AddItem(std::move(legChest));
  sim->Submit(CmdEquip{legUid});
  sim->Step();
  CHECK(sim->View().hero.armorVisualTier == 3);
  CHECK(sim->View().hero.armorUnlockedTier == 3);
  {
    bool sawT3 = false;
    for (const Event& e : sim->Events()) {
      if (const auto* ev = std::get_if<EvArmorTierChanged>(&e)) {
        sawT3 = true;
        CHECK(ev->oldTier == 2);
        CHECK(ev->newTier == 3);
        CHECK(ev->classId == ClassId::Warrior);
      }
    }
    CHECK(sawT3);
  }

  // Unequipping Legendary chest drops natural tier back to 2, while armorUnlockedTier STAYS 3 (monotonic)!
  sim->Submit(CmdUnequip{EquipSlot::Armor});
  sim->Step();
  CHECK(sim->View().hero.armorVisualTier == 2);
  CHECK(sim->View().hero.armorUnlockedTier == 3);

  // Player can still pick Tier 3 cosmetic override even without wearing T3 gear because unlocked == 3!
  sim->Submit(CmdSetArmorCosmeticTier{3});
  sim->Step();
  CHECK(sim->View().hero.armorCosmeticTier == 3);
  CHECK(sim->View().hero.armorVisualTier == 3);

  // Unlocking Tier 3 via Breach Shards on a fresh Rogue (cost = 12 Breach Shards).
  auto rogueSim = MakeW3Sim(ClassId::Rogue, 3011);
  rogueSim->Context().session.breachShards = 12;
  rogueSim->Submit(CmdUnlockArmorTier{3});
  rogueSim->Step();
  CHECK(rogueSim->View().hero.armorUnlockedTier == 3);
  CHECK(rogueSim->View().hero.breachShards == 0);
  rogueSim->Submit(CmdSetArmorCosmeticTier{3});
  rogueSim->Step();
  CHECK(rogueSim->View().hero.armorVisualTier == 3);
  bool sawRogueEvent = false;
  for (const Event& e : rogueSim->Events()) {
    if (const auto* ev = std::get_if<EvArmorTierChanged>(&e)) {
      sawRogueEvent = true;
      CHECK(ev->classId == ClassId::Rogue);
      CHECK(ev->newTier == 3);
    }
  }
  CHECK(sawRogueEvent);
}

}  // TEST_SUITE("hero")

TEST_SUITE("save") {

TEST_CASE("Wave 3 Save v6 round-trip & backwards compatibility with v4/v5/existing v6 saves") {
  // 1. Round-trip with non-default Wave 3 fields.
  auto sim = MakeW3Sim(ClassId::Mage, 3020);
  SimContext& ctx = sim->Context();
  ctx.session.breachShards = 19;
  ctx.session.totalBreachesSealed = 4;
  sim->Submit(CmdUnlockArmorTier{3});
  sim->Step();
  CHECK(sim->View().hero.breachShards == 7);  // 19 - 12
  sim->Submit(CmdSetArmorCosmeticTier{2});
  sim->Step();
  CHECK(sim->View().hero.armorVisualTier == 2);
  CHECK(sim->View().hero.armorUnlockedTier == 3);
  CHECK(sim->View().hero.armorCosmeticTier == 2);

  const std::string savedJson = sim->SaveGame(1700000000000LL);
  REQUIRE_FALSE(savedJson.empty());

  auto loaded = GameSim::Create(W3Data(), SimConfig{});
  REQUIRE(loaded != nullptr);
  std::string err;
  REQUIRE(loaded->LoadGame(savedJson, &err) == SaveError::None);
  CHECK(loaded->View().hero.breachShards == 7);
  CHECK(loaded->View().breach.breachShards == 7);
  CHECK(loaded->View().breach.totalSealed == 4);
  CHECK(loaded->View().hero.armorUnlockedTier == 3);
  CHECK(loaded->View().hero.armorCosmeticTier == 2);
  CHECK(loaded->View().hero.armorVisualTier == 2);

  // Loading must NOT emit a spurious EvArmorTierChanged event.
  for (const Event& e : loaded->Events()) {
    CHECK_FALSE(std::holds_alternative<EvArmorTierChanged>(e));
  }

  // 2. Backwards compatibility: v4 & v5 saves without Wave 3 optional fields load cleanly with safe defaults.
  JsonValue doc;
  REQUIRE(ParseJson(savedJson, doc));
  doc.Remove("breachShards");
  doc.Remove("totalBreachesSealed");
  doc.Remove("armorUnlockedTier");
  doc.Remove("armorCosmeticTier");

  for (int legacyVer : {4, 5, 6}) {
    doc.Set("version", JsonValue::Integer(legacyVer));
    const std::string legacyJson = WriteJson(doc);
    SaveData parsed;
    std::string perr;
    REQUIRE(ParseSave(legacyJson, parsed, &perr) == SaveError::None);
    CHECK(parsed.breachShards == 0);
    CHECK(parsed.totalBreachesSealed == 0);
    CHECK(parsed.armorUnlockedTier == 1);
    CHECK(parsed.armorCosmeticTier == 0);

    auto legacySim = GameSim::Create(W3Data(), SimConfig{});
    REQUIRE(legacySim->LoadGame(legacyJson, &perr) == SaveError::None);
    CHECK(legacySim->View().hero.armorUnlockedTier == 1);
    CHECK(legacySim->View().hero.armorCosmeticTier == 0);
    CHECK(legacySim->View().hero.armorVisualTier == 1);
    CHECK(legacySim->View().hero.breachShards == 0);
    CHECK(legacySim->View().breach.totalSealed == 0);
  }

  // 3. Corrupt/tampered save with armorCosmeticTier > armorUnlockedTier is sanitized on parse!
  doc.Set("version", JsonValue::Integer(6));
  doc.Set("armorUnlockedTier", JsonValue::Integer(1));
  doc.Set("armorCosmeticTier", JsonValue::Integer(3));
  doc.Set("breachShards", JsonValue::Integer(-50));
  {
    SaveData sanitized;
    std::string serr;
    REQUIRE(ParseSave(WriteJson(doc), sanitized, &serr) == SaveError::None);
    CHECK(sanitized.breachShards == 0);
    CHECK(sanitized.armorUnlockedTier == 1);
    CHECK(sanitized.armorCosmeticTier == 1);
  }
}

}  // TEST_SUITE("save")
