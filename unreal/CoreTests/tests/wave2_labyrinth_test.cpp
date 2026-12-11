// Wave 2 comprehensive test suite: Abyss Labyrinth 2.0 (generator, runs, all 15 Boons, all 6 Cursed modifiers),
// Ember Tower Meta-Hub (all 6 wings, all 8 tower commands, HomesteadSnapshot), Save v4/v5->v6 backwards compatibility
// and v6 round-trip, and all 6 Bespoke Boss Uniques (boss lootTable drops + all 6 active combat procs).
#include "abyss/base/Platform.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "SimHarness.h"
#include "doctest/doctest.h"

#include "abyss/combat/Combat.h"
#include "abyss/combat/Projectiles.h"
#include "abyss/combat/StatusEffects.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/hero/Rewards.h"
#include "abyss/items/GroundLoot.h"
#include "abyss/items/Inventory.h"
#include "abyss/items/LootGen.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/pets/Homestead.h"
#include "abyss/pets/PetSystem.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/save/SaveData.h"
#include "abyss/save/SaveIO.h"
#include "abyss/sim/Commands.h"
#include "abyss/sim/Events.h"
#include "abyss/sim/GameSim.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/story/StoryDirector.h"
#include "abyss/world/Labyrinth.h"
#include "abyss/world/MapGen.h"
#include "abyss/world/Zone.h"

using namespace abyss;

namespace {

const DataStore& W2Data() { return test::RealData(); }

void StepMs(GameSim& sim, double ms) {
  const int steps = (std::max)(1, static_cast<int>(std::ceil(ms / kSimStepMs)) + 1);
  for (int i = 0; i < steps; ++i) sim.Step();
}

std::string DefaultDummyMonsterId() {
  const auto& pool = W2Data().Labyrinth2().earlyPackPool;
  REQUIRE_FALSE(pool.empty());
  return pool.front();
}

std::string FindBossIdForUnique(std::string_view legendaryId) {
  for (const auto& u : W2Data().Items().uniqueDrops) {
    if (u.legendaryId == legendaryId && !u.bossId.empty()) return u.bossId;
  }
  return {};
}

std::unique_ptr<GameSim> MakeW2Sim(ClassId cls = ClassId::Warrior, uint64_t seed = 2026) {
  SimConfig cfg;
  cfg.milestone1 = false;
  cfg.enableDebugCommands = true;
  auto sim = GameSim::Create(W2Data(), cfg);
  REQUIRE(sim != nullptr);
  REQUIRE(sim->NewGame(cls, Difficulty::Normal, seed, 0));
  sim->Context().sys.story->FinishAllBeats();
  sim->Step();
  REQUIRE_FALSE(sim->WorldFrozen());
  return sim;
}

void LevelUpHero(GameSim& sim, int32_t targetLevel) {
  while (sim.Context().sys.hero->Level() < targetLevel) {
    const int64_t need = sim.Context().sys.hero->ExpToNext();
    sim.Context().sys.rewards->GrantExp(need, ExpSource::Debug);
  }
  sim.Context().sys.hero->FillHpMana();
  sim.Step();
}

void KillAllMonstersInZone(GameSim& sim) {
  SimContext& ctx = sim.Context();
  std::vector<EntityId> ids;
  for (const MonsterInstance& m : ctx.sys.monsters->All()) {
    if (m.IsAlive()) ids.push_back(m.id);
  }
  for (EntityId id : ids) {
    const MonsterInstance* m = ctx.sys.monsters->Find(id);
    if (m == nullptr || !m->IsAlive()) continue;
    DamageFlags flags;
    flags.attacker = kHeroEntityId;
    flags.source = KillSource::HeroBasic;
    ctx.sys.monsters->ApplyDamage(id, m->maxHp * 4.0 + 100.0, flags);
  }
}

EntityId SpawnDummyMonster(GameSim& sim, Vec2 pos, std::string_view defId = {}, double hp = 5000.0) {
  SimContext& ctx = sim.Context();
  const std::string resolvedId = defId.empty() ? DefaultDummyMonsterId() : std::string(defId);
  const MonsterDef* base = ctx.data.FindMonster(resolvedId);
  REQUIRE(base != nullptr);
  MonsterDef scaled = *base;
  scaled.hp = hp;
  scaled.damage = 25.0;
  MonsterSpawnParams p;
  p.baseDef = &scaled;
  p.alreadyScaled = true;
  p.tile = RoundToTile(pos);
  p.role = MonsterRole::LabyrinthFloor;
  const EntityId id = ctx.sys.monsters->Spawn(p);
  REQUIRE(id != kNoEntity);
  if (MonsterInstance* m = ctx.sys.monsters->Find(id)) {
    m->pos = pos;
    m->prevPos = pos;
    m->noRespawn = true;
  }
  return id;
}

bool EquipUnique(GameSim& sim, std::string_view legendaryId, int32_t level = 20) {
  SimContext& ctx = sim.Context();
  const LootContext lc{&ctx.data, &ctx.Rand(RngStream::Loot), &ctx.sys.inventory->Uids(), true};
  std::optional<ItemInstance> it = CreateLegendaryItem(lc, legendaryId, level);
  if (!it.has_value()) return false;
  const std::string uid = it->uid;
  ctx.sys.rewards->GrantItem(*it, OverflowPolicy::Stash, ItemSource::Debug);
  const InvResult r = ctx.sys.inventory->Equip(uid);
  sim.Step();
  return r == InvResult::Ok;
}

template <class EvT>
std::vector<EvT> CollectEvents(std::span<const Event> events) {
  std::vector<EvT> out;
  for (const Event& e : events) {
    if (const EvT* p = std::get_if<EvT>(&e)) out.push_back(*p);
  }
  return out;
}

}  // namespace

TEST_SUITE("sim") {
  // ===================================================================================================================
  // 1. Deterministic 36x36 Arena Floor Generator
  // ===================================================================================================================
  TEST_CASE("Wave 2 Labyrinth: deterministic 36x36 floor generator + Warden on floor 3/6/9") {
    const DataStore& d = W2Data();
    const LabyrinthFloorLayout a = GenerateLabyrinthFloor(123456789ull, 1, false, "", d, 12);
    const LabyrinthFloorLayout b = GenerateLabyrinthFloor(123456789ull, 1, false, "", d, 12);
    CHECK(a.mapDef.cols == 36);
    CHECK(a.mapDef.rows == 36);
    CHECK(a.mapDef.tiles == b.mapDef.tiles);
    CHECK(a.mapDef.collisions == b.mapDef.collisions);
    CHECK(a.props.size() == b.props.size());
    CHECK(a.monsters.size() == b.monsters.size());
    CHECK(a.props.size() >= 8);
    CHECK_FALSE(a.wardenFloor);
    // Verify playerStart and all monster/prop tiles are walkable, and arena has interior wall pillars.
    const ZoneGrid grid = BuildZoneGrid(d, a.mapDef);
    CHECK(grid.Walkable(a.mapDef.playerStart.col, a.mapDef.playerStart.row));
    int32_t interiorWalls = 0;
    for (int32_t r = 3; r < 33; ++r) {
      for (int32_t c = 3; c < 33; ++c) {
        if (!grid.Walkable(c, r)) ++interiorWalls;
      }
    }
    CHECK(interiorWalls >= 16);
    for (const LabyrinthMonsterSpawn& sp : a.monsters) {
      CHECK(grid.Walkable(sp.tile.col, sp.tile.row));
    }
    // Floor 3 spawns Abyssal Warden boss.
    const LabyrinthFloorLayout f3 = GenerateLabyrinthFloor(123456789ull, 3, true, "cursed_blood_moon", d, 15);
    CHECK(f3.wardenFloor);
    bool hasWarden = false;
    for (const LabyrinthMonsterSpawn& sp : f3.monsters) {
      if (sp.warden) hasWarden = true;
    }
    CHECK(hasWarden);
  }

  // ===================================================================================================================
  // 2. Full Labyrinth 2.0 Run Lifecycle: Unlock -> Floor 1 -> Boon Draft -> Cursed Floor 2 -> Warden Floor 3 -> Extract
  //    + Death Run (50% banked embers, 100% gold/loot kept, returns to Ember Tower)
  // ===================================================================================================================
  TEST_CASE("Wave 2 Labyrinth: full run, Boon Draft, Cursed Heroic guarantee, Warden Floor 3, Extract & Death") {
    auto sim = MakeW2Sim(ClassId::Warrior, 4242);
    LevelUpHero(*sim, 15);

    // Locked initially -> CmdLabyrinthEnter rejected without clobbering TowerReturn.
    CHECK_FALSE(sim->View().labyrinth.unlocked);
    CHECK_FALSE(sim->Context().sys.homestead->Tower().Return().has_value());
    sim->Submit(CmdLabyrinthEnter{false});
    sim->Step();
    CHECK_FALSE(sim->View().labyrinth.active);
    CHECK_FALSE(sim->Context().sys.homestead->Tower().Return().has_value());

    // Unlock via debug helper + unlock Ember Tower so return/extract lands in ember_tower.
    sim->Submit(CmdDebug{"unlockLabyrinth", "", 0, {}});
    sim->Submit(CmdDebug{"unlockTower", "", 0, {}});
    sim->Step();
    CHECK(sim->View().labyrinth.unlocked);

    // Enter Floor 1 (standard).
    sim->Submit(CmdLabyrinthEnter{false});
    sim->Step();
    CHECK(sim->View().zone.mapId == "abyss_labyrinth");
    CHECK(sim->View().labyrinth.active);
    CHECK(sim->View().labyrinth.floor == 1);
    CHECK_FALSE(sim->View().labyrinth.cursed);
    CHECK(sim->View().labyrinth.enemiesRemaining > 0);
    CHECK_FALSE(sim->View().labyrinth.floorCleared);
    CHECK_FALSE(sim->View().labyrinth.canDescend);
    CHECK(sim->View().props.size() >= 8);  // TarBarrels + Crates spawned

    // Clear Floor 1 -> Boon Draft (3 distinct boons) opens + Floor 1 unlocks gem_workshop & altar!
    sim->ClearEvents();
    KillAllMonstersInZone(*sim);
    sim->Step();
    CHECK(sim->View().labyrinth.floorCleared);
    CHECK(sim->View().labyrinth.boonDraftOpen);
    CHECK(sim->View().labyrinth.boonOffers.size() == 3);
    CHECK(sim->View().labyrinth.boonOffers[0].boonId != sim->View().labyrinth.boonOffers[1].boonId);
    CHECK(sim->View().labyrinth.boonOffers[1].boonId != sim->View().labyrinth.boonOffers[2].boonId);
    CHECK(sim->View().labyrinth.boonOffers[0].boonId != sim->View().labyrinth.boonOffers[2].boonId);
    CHECK_FALSE(sim->View().labyrinth.canDescend);  // must pick boon first
    CHECK(sim->View().labyrinth.canExtract);
    CHECK(sim->View().labyrinth.deepestFloor == 1);
    CHECK(sim->View().labyrinth.bankedRunEmbers > 0);
    CHECK(sim->Context().sys.homestead->Tower().IsBuildingUnlocked("gem_workshop"));
    CHECK(sim->Context().sys.homestead->Tower().IsBuildingUnlocked("altar"));

    // Pick Boon choice 0 -> closes draft and unlocks descent.
    const std::string pickedId = sim->View().labyrinth.boonOffers[0].boonId;
    sim->Submit(CmdLabyrinthPickBoon{0});
    sim->Step();
    CHECK_FALSE(sim->View().labyrinth.boonDraftOpen);
    CHECK(sim->View().labyrinth.canDescend);
    CHECK(sim->Context().sys.labyrinth->BoonRank(pickedId) == 1);
    CHECK(CollectEvents<EvLabyrinthBoonPicked>(sim->Events()).size() == 1);

    // Descend into CURSED Floor 2 -> +60% MF, cursed modifier active, guaranteed Heroic Boon slot on clear!
    sim->Submit(CmdLabyrinthDescend{true});
    sim->Step();
    CHECK(sim->View().labyrinth.floor == 2);
    CHECK(sim->View().labyrinth.cursed);
    CHECK_FALSE(sim->View().labyrinth.curseId.empty());
    CHECK(sim->Context().sys.labyrinth->MagicFindBonus() >= 60.0);

    KillAllMonstersInZone(*sim);
    sim->Step();
    CHECK(sim->View().labyrinth.floorCleared);
    CHECK(sim->View().labyrinth.deepestFloor == 2);
    // Floor 2 clear unlocks pet_house & training_ground!
    CHECK(sim->Context().sys.homestead->Tower().IsBuildingUnlocked("pet_house"));
    CHECK(sim->Context().sys.homestead->Tower().IsBuildingUnlocked("training_ground"));
    // Guaranteed Heroic boon slot on Cursed floor!
    bool hasHeroicOffer = false;
    for (const LabyrinthBoonOfferView& o : sim->View().labyrinth.boonOffers) {
      if (o.rarity == LabyrinthBoonRarity::Heroic) hasHeroicOffer = true;
    }
    CHECK(hasHeroicOffer);
    sim->Submit(CmdLabyrinthPickBoon{0});
    sim->Step();

    // Descend to Floor 3 -> Abyssal Warden Boss floor!
    sim->Submit(CmdLabyrinthDescend{false});
    sim->Step();
    CHECK(sim->View().labyrinth.floor == 3);
    CHECK(sim->View().labyrinth.wardenFloor);
    bool wardenFound = false;
    for (const MonsterInstance& m : sim->Context().sys.monsters->All()) {
      if (m.IsAlive() && m.isLabyrinthWarden) wardenFound = true;
    }
    CHECK(wardenFound);

    KillAllMonstersInZone(*sim);
    sim->Step();
    CHECK(sim->View().labyrinth.deepestFloor == 3);
    const int32_t embersBeforeExtract = sim->View().homesteadView.embers;
    const int32_t banked = sim->View().labyrinth.bankedRunEmbers;
    REQUIRE(banked > 0);

    // Extract keeps 100% banked embers + floor streak bonus, returns to Ember Tower.
    sim->Submit(CmdLabyrinthExtract{});
    sim->Step();
    CHECK_FALSE(sim->View().labyrinth.active);
    CHECK(sim->View().zone.mapId == "ember_tower");
    const auto ended = CollectEvents<EvLabyrinthRunEnded>(sim->Events());
    REQUIRE(ended.size() == 1);
    CHECK(ended[0].extracted);
    CHECK(ended[0].embersKept == banked);
    CHECK(ended[0].streakBonusEmbers > 0);
    CHECK(sim->View().homesteadView.embers == embersBeforeExtract + banked + ended[0].streakBonusEmbers);

    // Death run: enter, clear Floor 1 (bank embers), descend Floor 2, die -> keep 100% gold & 50% run embers!
    sim->Submit(CmdDebug{"addGold", "", 500, {}});
    sim->Step();
    sim->Submit(CmdLabyrinthEnter{false});
    sim->Step();
    KillAllMonstersInZone(*sim);
    sim->Step();
    const int32_t deathRunBanked = sim->View().labyrinth.bankedRunEmbers;
    const int32_t embersBeforeDeath = sim->View().homesteadView.embers;
    REQUIRE(deathRunBanked > 0);
    sim->Submit(CmdLabyrinthPickBoon{0});
    sim->Step();
    sim->Submit(CmdLabyrinthDescend{false});
    sim->Step();
    const int64_t goldBeforeDeath = sim->View().hero.gold;
    sim->Context().sys.combat->KillHero(HeroDeathCause::MonsterHit);
    // Advance past deathRespawnMs (1100 ms) + zone transition.
    StepMs(*sim, 2500.0);
    CHECK(sim->View().zone.mapId == "ember_tower");
    CHECK_FALSE(sim->View().labyrinth.active);
    CHECK(sim->View().hero.gold == goldBeforeDeath);  // Zero gold lost!
    CHECK(sim->View().hero.life == HeroLife::Alive);
    CHECK(sim->View().hero.hp == sim->View().hero.maxHp);
    const int32_t expectedKept = static_cast<int32_t>(std::floor(deathRunBanked * 0.5));
    CHECK(sim->View().homesteadView.embers == embersBeforeDeath + expectedKept);
  }

  // ===================================================================================================================
  // 3. ALL 15 Run Boons Individually Wired Into Wave 1 3A Combat
  // ===================================================================================================================
  TEST_CASE("Wave 2 Labyrinth: all 15 Run Boons produce genuine combat effects") {
    // (1) ember_parry_nova + (8) frost_parry_lance
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 1001);
      sim->Context().sys.labyrinth->DebugGrantBoon("ember_parry_nova", 1);
      sim->Context().sys.labyrinth->DebugGrantBoon("frost_parry_lance", 1);
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(1.5, 0.0));
      const double hpBefore = sim->Context().sys.monsters->Find(mId)->hp;
      sim->Context().sys.combat->OnParryTriggered(mId, Vec2(1.0, 0.0));
      CHECK(sim->Context().sys.monsters->Find(mId)->hp < hpBefore);  // ember_parry_nova dealt Fire dmg
      bool hasFireSurface = false;
      for (const HazardEntry& h : sim->Context().sys.combat->Hazards().Entries()) {
        if (h.surface == SurfaceKind::Fire && h.abilityId == "ember_parry_nova") hasFireSurface = true;
      }
      CHECK(hasFireSurface);
      int32_t iceLances = 0;
      for (const Projectile& p : sim->Context().sys.projectiles->Projectiles()) {
        if (p.spec.vfxId == "frost_parry_lance" && p.spec.piercing && p.spec.damageType == DamageType::Ice) {
          ++iceLances;
        }
      }
      CHECK(iceLances == 3);  // frost_parry_lance Rank 1 = 3 piercing ice lances
    }

    // (2) ember_heavy_quake
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 1002);
      sim->Context().sys.labyrinth->DebugGrantBoon("ember_heavy_quake", 1);
      const Vec2 hp = sim->View().hero.pos;
      const EntityId nearM = SpawnDummyMonster(*sim, hp + Vec2(1.4, 0.0));
      const EntityId farM = SpawnDummyMonster(*sim, hp + Vec2(3.5, 0.0));  // outside melee swing, inside quake radius
      const double farBefore = sim->Context().sys.monsters->Find(farM)->hp;
      sim->Submit(CmdHeavyAttack{false, 0.0, Vec2(1.0, 0.0)});
      StepMs(*sim, 600.0);
      sim->Submit(CmdHeavyAttack{true, 600.0, Vec2(1.0, 0.0)});
      StepMs(*sim, 800.0);
      CHECK(sim->Context().sys.monsters->Find(nearM)->hp < 5000.0);
      CHECK(sim->Context().sys.monsters->Find(farM)->hp < farBefore);  // shockwave hit far target
    }

    // (3) ember_exec_frenzy
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 1003);
      sim->Context().sys.labyrinth->DebugGrantBoon("ember_exec_frenzy", 1);
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(1.2, 0.0));
      sim->Context().sys.hero->ApplyDamage(sim->Context().sys.hero->MaxHp() * 0.5);
      const double aspdBefore = sim->Context().sys.hero->Derived().attackSpeedMs;
      const double hpBefore = sim->Context().sys.hero->Hp();
      sim->Context().sys.combat->ApplyPoiseDamage(mId, 99999.0);
      REQUIRE(sim->Context().sys.monsters->Find(mId)->IsStaggered());
      REQUIRE(sim->Context().sys.combat->RequestExecute(mId));
      sim->Step();
      CHECK(sim->Context().sys.hero->Buffs().FindTag(BuffTag::ExecFrenzy) != nullptr);
      CHECK(sim->Context().sys.hero->Derived().attackSpeedMs < aspdBefore);  // +25% ASPD applied
      CHECK(sim->Context().sys.hero->Hp() > hpBefore + std::floor(sim->Context().sys.hero->MaxHp() * 0.25));
      CHECK(sim->Context().sys.hero->GetSpirit().Value() >= 55.0);  // base 25 + 30 frenzy spirit
    }

    // (4) ember_awaken_surge
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 1004);
      sim->Context().sys.labyrinth->DebugGrantBoon("ember_awaken_surge", 1);
      sim->Context().sys.hero->GetSpirit().Gain(100.0, false);
      const double baseDur = W2Data().Combat().action3a.awakening.durationMs;
      REQUIRE(sim->Context().sys.combat->RequestActivateSpirit());
      sim->Step();
      CHECK(sim->View().hero.awakenedRemainingMs >= baseDur * 1.35);  // +40% duration
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(2.8, 0.0));
      sim->ClearEvents();
      sim->Submit(CmdPrimaryAttack{Vec2(1.0, 0.0), false, {}, kNoEntity});
      StepMs(*sim, 900.0);
      CHECK(sim->Context().sys.monsters->Find(mId)->hp < 5000.0);

      // Verify ember_awaken_surge also fires combo shockwaves on Ranged weapons (e.g., Mage with Staff).
      auto mSim = MakeW2Sim(ClassId::Mage, 10040);
      LevelUpHero(*mSim, 10);
      const LootContext mlc{&W2Data(), &mSim->Context().Rand(RngStream::Loot), &mSim->Context().sys.inventory->Uids(),
                            true};
      auto staff = CreateItem(mlc, "w_arcane_staff", 10, ItemQuality::Normal);
      REQUIRE(staff.has_value());
      const std::string staffUid = staff->uid;
      mSim->Context().sys.rewards->GrantItem(*staff, OverflowPolicy::Stash, ItemSource::Debug);
      REQUIRE(mSim->Context().sys.inventory->Equip(staffUid) == InvResult::Ok);
      mSim->Step();
      mSim->Context().sys.labyrinth->DebugGrantBoon("ember_awaken_surge", 1);
      mSim->Context().sys.hero->GetSpirit().Gain(100.0, false);
      REQUIRE(mSim->Context().sys.combat->RequestActivateSpirit());
      const Vec2 mhp = mSim->View().hero.pos;
      const EntityId rmId = SpawnDummyMonster(*mSim, mhp + Vec2(2.6, 0.0));
      mSim->Submit(CmdPrimaryAttack{Vec2(1.0, 0.0), false, {}, kNoEntity});
      bool sawRangedSurge = false;
      for (int i = 0; i < 60; ++i) {
        mSim->Step();
        for (const EvHit& h : CollectEvents<EvHit>(mSim->Events())) {
          if (h.target == rmId && h.skillId == "ember_awaken_surge") sawRangedSurge = true;
        }
      }
      CHECK(sawRangedSurge);
      CHECK(mSim->Context().sys.monsters->Find(rmId)->hp < 5000.0);
    }

    // (5) ember_tar_alchemist + (7) frost_combo_chill
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 1005);
      sim->Context().sys.labyrinth->DebugGrantBoon("ember_tar_alchemist", 1);
      sim->Context().sys.labyrinth->DebugGrantBoon("frost_combo_chill", 1);
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(1.4, 0.0));
      // Drive 3-hit combo chain (step 0 -> step 1 -> step 2).
      const double swingWaitMs = sim->Context().sys.hero->Derived().attackSpeedMs + 60.0;
      for (int swing = 0; swing < 3; ++swing) {
        sim->Submit(CmdPrimaryAttack{Vec2(1.0, 0.0), false, {}, kNoEntity});
        StepMs(*sim, swingWaitMs);
      }
      bool hasOil = false;
      for (const HazardEntry& h : sim->Context().sys.combat->Hazards().Entries()) {
        if (h.surface == SurfaceKind::Oil && h.abilityId == "ember_tar_alchemist") hasOil = true;
      }
      CHECK(hasOil);
      const MonsterInstance* m = sim->Context().sys.monsters->Find(mId);
      REQUIRE(m != nullptr);
      CHECK(sim->Context().sys.status->Has(mId, StatusType::Slow));
      CHECK(m->buffs.FindTag(BuffTag::FrostChillVuln) != nullptr);
      CHECK(m->buffs.RawSum(BuffStat::DamageAmplify) >= 0.20);
    }

    // (6) frost_dodge_shatter
    {
      auto sim = MakeW2Sim(ClassId::Rogue, 1006);
      sim->Context().sys.labyrinth->DebugGrantBoon("frost_dodge_shatter", 1);
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(1.8, 0.0));
      sim->Context().sys.combat->OnPerfectDodgeTriggered(mId);
      CHECK(sim->Context().sys.status->Has(mId, StatusType::Freeze));
      CHECK(sim->Context().sys.monsters->Find(mId)->hp < 5000.0);
    }

    // (9) frost_shatter_echo
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 1007);
      sim->Context().sys.labyrinth->DebugGrantBoon("frost_shatter_echo", 1);
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(1.4, 0.0));
      sim->Context().sys.status->Apply(mId, StatusType::Freeze, 1.0, 3000.0, kHeroEntityId, sim->NowMs());
      REQUIRE(sim->Context().sys.combat->TriggerSurfaceChemistry(hp + Vec2(1.4, 0.0), 2.0, DamageType::Physical, 40.0,
                                                                 kHeroEntityId));
      const double barrier = sim->Context().sys.combat->ActionState().frostBarrier;
      CHECK(barrier >= std::floor(sim->Context().sys.hero->MaxHp() * 0.14));
      // Verify Frost Barrier absorbs incoming hero damage before HP loss!
      const double heroHpBefore = sim->Context().sys.hero->Hp();
      HeroHitRequest hreq;
      hreq.amount = barrier;
      hreq.source = mId;
      sim->Context().sys.combat->DamageHero(hreq);
      CHECK(sim->Context().sys.hero->Hp() == heroHpBefore);
      CHECK(sim->Context().sys.combat->ActionState().frostBarrier == 0.0);
    }

    // (10) frost_ranged_barrage
    {
      auto sim = MakeW2Sim(ClassId::Rogue, 1008);
      LevelUpHero(*sim, 20);
      // Equip a Bow so weapon archetype is Ranged.
      const LootContext lc{&W2Data(), &sim->Context().Rand(RngStream::Loot), &sim->Context().sys.inventory->Uids(), true};
      auto bow = CreateItem(lc, "w_war_bow", 15, ItemQuality::Normal);
      REQUIRE(bow.has_value());
      const std::string bowUid = bow->uid;
      sim->Context().sys.rewards->GrantItem(*bow, OverflowPolicy::Stash, ItemSource::Debug);
      REQUIRE(sim->Context().sys.inventory->Equip(bowUid) == InvResult::Ok);
      sim->Context().sys.labyrinth->DebugGrantBoon("frost_ranged_barrage", 1);
      sim->Step();
      // Drive combo to hit 3.
      const double bowSwingMs = sim->Context().sys.hero->Derived().attackSpeedMs + 50.0;
      int32_t splitBolts = 0;
      for (int swing = 0; swing < 3; ++swing) {
        sim->Submit(CmdPrimaryAttack{Vec2(1.0, 0.0), false, {}, kNoEntity});
        if (swing < 2) {
          StepMs(*sim, bowSwingMs);
        } else {
          // Step in small increments until the 3rd-hit ranged contact launches split bolts.
          for (int i = 0; i < 60 && splitBolts == 0; ++i) {
            sim->Step();
            for (const Projectile& p : sim->Context().sys.projectiles->Projectiles()) {
              if (p.spec.vfxId == "frost_ranged_barrage" && p.spec.damageType == DamageType::Ice) ++splitBolts;
            }
          }
        }
      }
      CHECK(splitBolts == 2);
    }

    // (11) breach_swap_strike
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 1009);
      sim->Context().sys.labyrinth->DebugGrantBoon("breach_swap_strike", 1);
      sim->Submit(CmdSwapWeaponSet{});
      sim->Step();
      CHECK(sim->Context().sys.hero->Buffs().Has(BuffStat::SwapStrike));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(1.2, 0.0));
      sim->Context().Rand(RngStream::Combat).Script({0.99, 0.99, 0.99});  // no natural crit
      sim->Submit(CmdPrimaryAttack{Vec2(1.0, 0.0), false, {}, kNoEntity});
      bool sawCrit = false;
      for (int i = 0; i < 60; ++i) {
        sim->Step();
        for (const EvHit& h : CollectEvents<EvHit>(sim->Events())) {
          if (h.target == mId && h.crit) sawCrit = true;
        }
      }
      CHECK(sawCrit);
      CHECK_FALSE(sim->Context().sys.hero->Buffs().Has(BuffStat::SwapStrike));  // consumed on hit
    }

    // (12) breach_poison_roll
    {
      auto sim = MakeW2Sim(ClassId::Rogue, 1010);
      sim->Context().sys.labyrinth->DebugGrantBoon("breach_poison_roll", 1);
      sim->Submit(CmdDodge{Vec2(1.0, 0.0)});
      sim->Step();
      bool hasPoison = false;
      for (const HazardEntry& h : sim->Context().sys.combat->Hazards().Entries()) {
        if (h.surface == SurfaceKind::PoisonMiasma && h.abilityId == "breach_poison_roll") hasPoison = true;
      }
      CHECK(hasPoison);
    }

    // (13) breach_wallslam_reaper
    {
      auto runWallSlam = [](bool withBoon) {
        auto sim = MakeW2Sim(ClassId::Warrior, 1011);
        sim->Context().sys.labyrinth->DebugUnlock();
        sim->Submit(CmdLabyrinthEnter{false});
        sim->Step();
        if (withBoon) sim->Context().sys.labyrinth->DebugGrantBoon("breach_wallslam_reaper", 1);
        // Place monster 1 tile right of outer wall (col 2 is walkable, col 1 is wall) and knock left!
        const EntityId mId = SpawnDummyMonster(*sim, Vec2(2.4, 18.0));
        sim->Context().sys.hero->SetPosition(Vec2(4.0, 18.0));
        // Directly trigger knockback via heavy strike or ApplyHeroKnockback via CombatSystem.
        MonsterInstance* m = sim->Context().sys.monsters->Find(mId);
        REQUIRE(m != nullptr);
        m->kbActive = true;
        m->kbOrigin = m->pos;
        m->kbDir = Vec2(-1.0, 0.0);
        m->kbTotalDist = 3.0;
        m->kbElapsedMs = 0.0;
        m->kbDurationMs = 150.0;
        m->kbBaseDamage = 100.0;
        m->kbBasePoise = 50.0;
        double slamDmg = 0.0, slamPoise = 0.0;
        for (int i = 0; i < 20; ++i) {
          sim->Step();
          for (const EvWallSlam& ws : CollectEvents<EvWallSlam>(sim->Events())) {
            slamDmg = ws.bonusDamage;
            slamPoise = ws.bonusPoise;
          }
        }
        return std::pair<double, double>{slamDmg, slamPoise};
      };
      const auto base = runWallSlam(false);
      const auto boosted = runWallSlam(true);
      REQUIRE(base.first > 0.0);
      CHECK(boosted.first >= base.first * 1.9);
      CHECK(boosted.second >= base.second * 1.55);
    }

    // (14) breach_chain_lightning
    {
      auto sim = MakeW2Sim(ClassId::Mage, 1012);
      sim->Context().sys.labyrinth->DebugGrantBoon("breach_chain_lightning", 1);
      const Vec2 hp = sim->View().hero.pos;
      const EntityId m1 = SpawnDummyMonster(*sim, hp + Vec2(1.2, 0.0));
      const EntityId m2 = SpawnDummyMonster(*sim, hp + Vec2(3.0, 1.5));
      const EntityId m3 = SpawnDummyMonster(*sim, hp + Vec2(3.0, -1.5));
      // Guarantee crit via Riposte buff.
      ActiveBuff rip;
      rip.stat = BuffStat::Riposte;
      rip.value = 0.35;
      rip.durationMs = 5000.0;
      rip.startMs = sim->NowMs();
      rip.tag = BuffTag::Riposte;
      sim->Context().sys.hero->Buffs().RefreshTagged(rip);
      sim->Submit(CmdPrimaryAttack{Vec2(1.0, 0.0), false, {}, m1});
      StepMs(*sim, 1000.0);
      CHECK(sim->Context().sys.monsters->Find(m1)->hp < 5000.0);
      CHECK(sim->Context().sys.monsters->Find(m2)->hp < 5000.0);
      CHECK(sim->Context().sys.monsters->Find(m3)->hp < 5000.0);
      bool hasElec = false;
      for (const HazardEntry& h : sim->Context().sys.combat->Hazards().Entries()) {
        if (h.surface == SurfaceKind::Electrified && h.abilityId == "breach_chain_lightning") hasElec = true;
      }
      CHECK(hasElec);
    }

    // (15) breach_cursed_greed
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 1013);
      sim->Context().sys.labyrinth->DebugGrantBoon("breach_cursed_greed", 1);
      CHECK(sim->Context().sys.labyrinth->OutgoingDamageMul() == doctest::Approx(1.35));
      CHECK(sim->Context().sys.labyrinth->IncomingDamageMul() == doctest::Approx(1.15));
      CHECK(sim->Context().sys.labyrinth->MagicFindBonus() == doctest::Approx(50.0));
      CHECK(sim->Context().sys.labyrinth->EmberMultiplier() == doctest::Approx(1.5));
      const double hpBefore = sim->Context().sys.hero->Hp();
      HeroHitRequest req;
      req.amount = 100.0;
      sim->Context().sys.combat->DamageHero(req);
      CHECK(hpBefore - sim->Context().sys.hero->Hp() == doctest::Approx(115.0));
    }
  }

  // ===================================================================================================================
  // 4. ALL 6 Cursed Floor Modifiers Individually Verified
  // ===================================================================================================================
  TEST_CASE("Wave 2 Labyrinth: all 6 Cursed Floor Modifiers") {
    auto enterWithCurse = [](std::string_view curseId, uint64_t seed = 7777) {
      auto sim = MakeW2Sim(ClassId::Warrior, seed);
      LevelUpHero(*sim, 12);
      sim->Context().sys.labyrinth->DebugUnlock();
      sim->Context().sys.labyrinth->SetForcedCurseForTesting(curseId);
      sim->Submit(CmdLabyrinthEnter{!curseId.empty()});
      sim->Step();
      return sim;
    };

    // Baseline uncursed floor
    auto baseSim = enterWithCurse("");
    const MonsterInstance* baseM = nullptr;
    for (const MonsterInstance& m : baseSim->Context().sys.monsters->All()) {
      if (m.IsAlive()) {
        baseM = &m;
        break;
      }
    }
    REQUIRE(baseM != nullptr);
    const double basePoise = baseM->maxPoise;
    const double baseAspd = baseM->def.attackSpeedMs;
    const int32_t baseCount = baseSim->View().labyrinth.enemiesTotal;

    // 1. cursed_blood_moon (+25% dmg & speed)
    {
      auto s = enterWithCurse("cursed_blood_moon");
      const MonsterInstance* nonElite = nullptr;
      for (const MonsterInstance& cand : s->Context().sys.monsters->All()) {
        if (cand.IsAlive() && !cand.def.elite) {
          nonElite = &cand;
          break;
        }
      }
      REQUIRE(nonElite != nullptr);
      const MonsterDef* rawDef = s->Context().data.FindMonster(nonElite->def.id);
      REQUIRE(rawDef != nullptr);
      CHECK(nonElite->def.damage >= std::floor(rawDef->damage * 1.2));
      CHECK(nonElite->def.speed > rawDef->speed * 1.2);
    }

    // 2. cursed_iron_poise (+45% poise)
    {
      auto s = enterWithCurse("cursed_iron_poise");
      const MonsterInstance& m = s->Context().sys.monsters->All().front();
      CHECK(m.maxPoise >= std::floor(basePoise * 1.4));
    }

    // 3. cursed_volatile_ash (monsters explode on death into fire hazard)
    {
      auto s = enterWithCurse("cursed_volatile_ash");
      const EntityId firstId = s->Context().sys.monsters->All().front().id;
      DamageFlags f;
      f.attacker = kHeroEntityId;
      f.source = KillSource::HeroBasic;
      s->Context().sys.monsters->ApplyDamage(firstId, 999999.0, f);
      CHECK_FALSE(s->Context().sys.combat->PendingOnDeathEffects().empty());
      StepMs(*s, 1200.0);  // advance past 900 ms fuse
      bool hasFireHazard = false;
      for (const HazardEntry& h : s->Context().sys.combat->Hazards().Entries()) {
        if (h.abilityId == "curse.cursed_volatile_ash" && h.surface == SurfaceKind::Fire) hasFireHazard = true;
      }
      CHECK(hasFireHazard);
    }

    // 4. cursed_haste_swarm (+20% monster count & faster attack)
    {
      auto s = enterWithCurse("cursed_haste_swarm");
      CHECK(s->View().labyrinth.enemiesTotal > baseCount);
      const MonsterInstance& m = s->Context().sys.monsters->All().front();
      CHECK(m.def.attackSpeedMs < baseAspd);
    }

    // 5. cursed_chilling_mist (periodic frost hazards near hero)
    {
      auto s = enterWithCurse("cursed_chilling_mist");
      StepMs(*s, 6200.0);  // > 5500 ms interval
      bool hasIceMist = false;
      for (const HazardEntry& h : s->Context().sys.combat->Hazards().Entries()) {
        if (h.abilityId == "curse.cursed_chilling_mist" && h.surface == SurfaceKind::Ice) hasIceMist = true;
      }
      CHECK(hasIceMist);
    }

    // 6. cursed_ember_tax (-25% potion healing, +80% Embers)
    {
      auto s = enterWithCurse("cursed_ember_tax");
      CHECK(s->Context().sys.labyrinth->PotionHealMultiplier() == doctest::Approx(0.75));
      CHECK(s->Context().sys.labyrinth->EmberMultiplier() >= 1.4 * 1.79);
      // Verify HP potion heals 75% (50 -> 37).
      const LootContext lc{&W2Data(), &s->Context().Rand(RngStream::Loot), &s->Context().sys.inventory->Uids(), true};
      auto pot = CreateItem(lc, "c_hp_potion_s", 1, ItemQuality::Normal);
      REQUIRE(pot.has_value());
      const std::string potUid = pot->uid;
      s->Context().sys.rewards->GrantItem(*pot, OverflowPolicy::Stash, ItemSource::Debug);
      s->Context().sys.hero->ApplyDamage(100.0);
      const double hpBefore = s->Context().sys.hero->Hp();
      s->Submit(CmdUseItem{potUid});
      s->Step();
      // Potion heals 75% (50 -> 37) plus 1 tick (~0.05) of natural HP regen.
      CHECK(s->Context().sys.hero->Hp() - hpBefore == doctest::Approx(37.0).epsilon(0.02));
    }
  }

  // ===================================================================================================================
  // 5. Ember Tower Meta-Hub Unlocked & Live: All 6 Wings, All 8 Commands, HomesteadSnapshot & Anti-Exploit Checks
  // ===================================================================================================================
  TEST_CASE("Wave 2 Ember Tower: all 6 wings, all 8 commands, snapshot & insufficient-funds validation") {
    // Negative test: while Ember Tower is still locked, CmdHomesteadUpgrade{"warehouse"} MUST be rejected
    // (even with ample gold/embers) and snapshot canUpgrade MUST be false!
    {
      auto lockedSim = MakeW2Sim(ClassId::Warrior, 5554);
      lockedSim->Submit(CmdDebug{"addGold", "", 5000, {}});
      lockedSim->Submit(CmdDebug{"addEmbers", "", 200, {}});
      lockedSim->Step();
      CHECK_FALSE(lockedSim->View().homesteadView.towerUnlocked);
      for (const HomesteadWingView& w : lockedSim->View().homesteadView.wings) {
        CHECK_FALSE(w.canUpgrade);
      }
      const int32_t lockedLv = lockedSim->Context().sys.homestead->BuildingLevel("warehouse");
      lockedSim->Submit(CmdHomesteadUpgrade{"warehouse"});
      lockedSim->Step();
      CHECK(lockedSim->Context().sys.homestead->BuildingLevel("warehouse") == lockedLv);
    }

    auto sim = MakeW2Sim(ClassId::Warrior, 5555);
    LevelUpHero(*sim, 20);
    // Complete Chapter 1 finale quest -> unlocks Ember Tower + ALL 6 wings!
    const std::string& ch1Final = W2Data().Labyrinth2().unlockQuest;
    sim->Context().sys.quests->Load({QuestProgress{W2Data().Homestead().towerUnlockQuest, QuestStatus::TurnedIn, {}},
                                     QuestProgress{ch1Final, QuestStatus::TurnedIn, {}}});
    sim->Context().sys.homestead->OnQuestTurnedIn(QuestTurnedInMsg{ch1Final});
    sim->Step();
    CHECK(sim->View().homesteadView.towerUnlocked);
    CHECK(sim->View().homesteadView.wings.size() == 6);
    for (const HomesteadWingView& w : sim->View().homesteadView.wings) {
      CHECK(w.unlocked);
    }

    // Enter & Leave Ember Tower preserves return zone.
    const std::string origMap = sim->View().zone.mapId;
    sim->Submit(CmdEnterEmberTower{});
    sim->Step();
    CHECK(sim->View().zone.mapId == "ember_tower");
    CHECK(sim->View().homesteadView.inTower);

    // Upgrade without enough gold/embers fails safely (no corruption).
    const int32_t lvBeforeFail = sim->Context().sys.homestead->BuildingLevel("warehouse");
    sim->Submit(CmdHomesteadUpgrade{"warehouse"});
    sim->Step();
    CHECK(sim->Context().sys.homestead->BuildingLevel("warehouse") == lvBeforeFail);

    // Grant gold & embers -> Upgrade warehouse succeeds + emits EvEmberTowerUpdated.
    sim->Submit(CmdDebug{"addGold", "", 5000, {}});
    sim->Submit(CmdDebug{"addEmbers", "", 200, {}});
    sim->Step();
    sim->Submit(CmdHomesteadUpgrade{"warehouse"});
    sim->Step();
    CHECK(sim->Context().sys.homestead->BuildingLevel("warehouse") == lvBeforeFail + 1);
    CHECK_FALSE(CollectEvents<EvEmberTowerUpdated>(sim->Events()).empty());

    // Harvest garden stock.
    sim->Context().sys.homestead->MutableTower().ReturnToGarden("c_hp_potion_s", 2);
    sim->Step();
    CHECK(sim->View().homesteadView.gardenStock == 2);
    sim->Submit(CmdHomesteadHarvest{});
    sim->Step();
    CHECK(sim->View().homesteadView.gardenStock == 0);
    CHECK(sim->Context().sys.inventory->Items().CountOf("c_hp_potion_s") >= 2);

    // Combine 3 tier-1 gems -> 1 tier-2 gem.
    const LootContext lc{&W2Data(), &sim->Context().Rand(RngStream::Loot), &sim->Context().sys.inventory->Uids(), false};
    for (int i = 0; i < 3; ++i) {
      auto g = CreateItem(lc, "g_ruby_1", 1, ItemQuality::Normal);
      REQUIRE(g.has_value());
      sim->Context().sys.rewards->GrantItem(*g, OverflowPolicy::Stash, ItemSource::Debug);
    }
    sim->Submit(CmdHomesteadCombineGem{"g_ruby_1"});
    sim->Step();
    CHECK(sim->Context().sys.inventory->Items().CountOf("g_ruby_1") == 0);
    CHECK(sim->Context().sys.inventory->Items().CountOf("g_ruby_2") == 1);

    // Send & Claim Pet Expedition.
    REQUIRE_FALSE(W2Data().Pets().pets.empty());
    const std::string petId = W2Data().Pets().pets.front().id;
    sim->Context().sys.pets->AddPet(petId);
    sim->Context().sys.pets->SetActivePet("");  // rest so pet can go on expedition
    sim->Submit(CmdHomesteadSendExpedition{petId, "short"});
    sim->Step();
    CHECK(sim->View().homesteadView.expeditionActive);
    CHECK_FALSE(sim->View().homesteadView.expeditionComplete);
    // Complete expedition timer via remainingMs = 0 and claim.
    sim->Context().sys.homestead->MutableTower().Expedition()->remainingMs = 0.0;
    const int64_t goldBeforeClaim = sim->View().hero.gold;
    sim->Submit(CmdHomesteadClaimExpedition{});
    sim->Step();
    CHECK_FALSE(sim->View().homesteadView.expeditionActive);
    CHECK(sim->View().hero.gold > goldBeforeClaim);

    // Buy Altar Blessing -> visible in HomesteadSnapshot & merged into EquipStats.
    const std::string blessId = W2Data().Homestead().blessings.front().id;
    sim->Submit(CmdHomesteadBuyBlessing{blessId});
    sim->Step();
    CHECK(sim->View().homesteadView.blessingActive);
    CHECK(sim->View().homesteadView.blessingId == blessId);

    // Leave Ember Tower returns to saved overworld map.
    sim->Submit(CmdLeaveEmberTower{});
    sim->Step();
    CHECK(sim->View().zone.mapId == origMap);
    CHECK_FALSE(sim->View().homesteadView.inTower);
  }

  // ===================================================================================================================
  // 6. Save v4/v5 -> v6 Backwards Compatibility & Save v6 Round-Trip (including in-Labyrinth safe remap)
  // ===================================================================================================================
  TEST_CASE("Wave 2 Save v6: v4/v5 backwards compatibility, LabyrinthMeta round-trip & safe in-Labyrinth remap") {
    const DataStore& d = W2Data();
    // Migrate legacy v4 & v5 JSON saves cleanly to v6.
    const std::string v4Json = R"({"id":"slot0","version":4,"timestamp":1,"classId":"warrior","player":{"level":5,"exp":0,"gold":100,"hp":100,"mana":50,"stats":{"str":10,"dex":10,"vit":10,"int":10,"spi":10,"lck":10},"currentMap":"emerald_plains","tileCol":10,"tileRow":10}})";
    const std::string v5Json = R"({"id":"slot0","version":5,"timestamp":1,"classId":"mage","player":{"level":8,"exp":0,"gold":200,"hp":120,"mana":80,"stats":{"str":10,"dex":10,"vit":10,"int":15,"spi":12,"lck":10},"currentMap":"emerald_plains","tileCol":10,"tileRow":10},"activeWeaponSet":1})";
    SaveData s4, s5;
    std::string err;
    REQUIRE(ParseSave(v4Json, s4, &err, &d) == SaveError::None);
    CHECK(s4.version == 6);
    CHECK(s4.labyrinth.deepestFloor == 0);
    CHECK_FALSE(s4.labyrinth.unlocked);
    REQUIRE(ParseSave(v5Json, s5, &err, &d) == SaveError::None);
    CHECK(s5.version == 6);
    CHECK(s5.activeWeaponSet == 1);
    CHECK(s5.labyrinth.totalRuns == 0);

    // Round-trip v6 with LabyrinthMeta + safe remap when saved inside abyss_labyrinth.
    auto sim = MakeW2Sim(ClassId::Warrior, 9001);
    sim->Submit(CmdDebug{"unlockLabyrinth", "", 0, {}});
    sim->Submit(CmdDebug{"unlockTower", "", 0, {}});
    sim->Step();
    sim->Submit(CmdLabyrinthEnter{false});
    sim->Step();
    KillAllMonstersInZone(*sim);
    sim->Step();
    const std::string firstKillKey = FindBossIdForUnique("leg_valdras_emberbrand") + ":leg_valdras_emberbrand";
    sim->Context().session.MarkBossFirstKilled(firstKillKey);

    const std::string saved = sim->SaveGame(1760000099000);
    SaveData parsed;
    REQUIRE(ParseSave(saved, parsed, &err, &d) == SaveError::None);
    CHECK(parsed.version == 6);
    CHECK(parsed.player.currentMap == "ember_tower");  // remapped out of procedural abyss_labyrinth!
    CHECK(parsed.labyrinth.unlocked);
    CHECK(parsed.labyrinth.deepestFloor == 1);
    CHECK(parsed.labyrinth.totalRuns == 1);
    CHECK(parsed.labyrinth.bestStreak == 1);
    CHECK(parsed.labyrinth.bossesFirstKilled == std::vector<std::string>{firstKillKey});

    auto sim2 = GameSim::Create(d, SimConfig{});
    REQUIRE(sim2->LoadGame(saved, &err) == SaveError::None);
    CHECK(sim2->View().zone.mapId == "ember_tower");
    CHECK(sim2->View().labyrinth.unlocked);
    CHECK(sim2->View().labyrinth.deepestFloor == 1);
    CHECK(sim2->View().labyrinth.totalRuns == 1);
    CHECK(sim2->Context().session.HasBossFirstKilled(firstKillKey));
  }

  // ===================================================================================================================
  // 7. ALL 6 Bespoke Boss Uniques: Boss LootTable Drops & All 6 Active Combat Procs
  // ===================================================================================================================
  TEST_CASE("Wave 2 Boss Uniques: guaranteed first-kill drops, Labyrinth Warden drops & all 6 active procs") {
    // Part A: Boss drop tables (Valdras, Corpseherd, Pitwarden, Labyrinth Warden, Cursed Warden).
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 8080);
      SimContext& ctx = sim->Context();
      const Vec2 p = sim->View().hero.pos;

      auto killBossAndCollectUniques = [&](std::string_view bossId, bool warden) {
        MonsterKilledMsg m;
        m.monster = ctx.ids.Next();
        m.defId = std::string(bossId);
        m.level = 15;
        m.elite = true;
        m.isMiniBoss = true;
        m.pos = p;
        m.isLabyrinthWarden = warden;
        ctx.sys.groundLoot->OnMonsterKilled(m);
        std::vector<std::string> ids;
        for (const GroundItem& g : ctx.sys.groundLoot->Items()) {
          if (!g.item.legendaryId.empty()) ids.push_back(g.item.legendaryId);
        }
        return ids;
      };

      const std::string emberBossId = FindBossIdForUnique("leg_valdras_emberbrand");
      const std::string bellBossId = FindBossIdForUnique("leg_corpseherd_bell");
      const std::string spadeBossId = FindBossIdForUnique("leg_pitwarden_spade");
      REQUIRE_FALSE(emberBossId.empty());
      REQUIRE_FALSE(bellBossId.empty());
      REQUIRE_FALSE(spadeBossId.empty());

      const auto emberBossDrops = killBossAndCollectUniques(emberBossId, false);
      CHECK(std::find(emberBossDrops.begin(), emberBossDrops.end(), "leg_valdras_emberbrand") != emberBossDrops.end());
      CHECK(std::find(emberBossDrops.begin(), emberBossDrops.end(), "leg_valdras_oathshield") != emberBossDrops.end());

      const auto bellBossDrops = killBossAndCollectUniques(bellBossId, false);
      CHECK(std::find(bellBossDrops.begin(), bellBossDrops.end(), "leg_corpseherd_bell") != bellBossDrops.end());

      const auto spadeBossDrops = killBossAndCollectUniques(spadeBossId, false);
      CHECK(std::find(spadeBossDrops.begin(), spadeBossDrops.end(), "leg_pitwarden_spade") != spadeBossDrops.end());

      // Labyrinth Cursed Floor 3 Warden rolls both abyssbow & ashring (script Loot RNG low to verify drop path).
      sim->Context().sys.labyrinth->DebugUnlock();
      sim->Submit(CmdLabyrinthEnter{false});
      sim->Step();
      KillAllMonstersInZone(*sim);
      sim->Step();
      sim->Submit(CmdLabyrinthPickBoon{0});
      sim->Step();
      sim->Submit(CmdLabyrinthDescend{false});
      sim->Step();
      KillAllMonstersInZone(*sim);
      sim->Step();
      sim->Submit(CmdLabyrinthPickBoon{0});
      sim->Step();
      sim->Submit(CmdLabyrinthDescend{true});
      sim->Step();
      REQUIRE(sim->View().labyrinth.floor == 3);
      REQUIRE(sim->View().labyrinth.cursed);
      ctx.Rand(RngStream::Loot).Script({0.99, 0.99, 0.99, 0.99, 0.99, 0.99, 0.99, 0.99, 0.01, 0.01, 0.01, 0.01});
      // Actually find the real Floor 3 Warden and kill it!
      EntityId wardenId = kNoEntity;
      for (const MonsterInstance& m : ctx.sys.monsters->All()) {
        if (m.IsAlive() && m.isLabyrinthWarden) {
          wardenId = m.id;
          break;
        }
      }
      REQUIRE(wardenId != kNoEntity);
      // Script plenty of low floats for unique drop checks after standard loot rolls.
      std::vector<double> lowRolls(64, 0.01);
      ctx.Rand(RngStream::Loot).Script(lowRolls);
      DamageFlags df;
      df.attacker = kHeroEntityId;
      df.source = KillSource::HeroBasic;
      ctx.sys.monsters->ApplyDamage(wardenId, 999999.0, df);
      bool sawBow = false, sawRing = false;
      for (const GroundItem& g : ctx.sys.groundLoot->Items()) {
        if (g.item.legendaryId == "leg_warden_abyssbow") sawBow = true;
        if (g.item.legendaryId == "leg_warden_ashring") sawRing = true;
      }
      CHECK(sawBow);
      CHECK(sawRing);
    }

    // Part B: All 6 Active Combat Procs emit EvUniqueProc with genuine combat impact!
    // 1. leg_valdras_emberbrand (emberbrand_wave)
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 8101);
      LevelUpHero(*sim, 25);
      REQUIRE(EquipUnique(*sim, "leg_valdras_emberbrand", 20));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(2.5, 0.0));
      sim->Submit(CmdHeavyAttack{false, 0.0, Vec2(1.0, 0.0)});
      StepMs(*sim, 500.0);
      sim->Submit(CmdHeavyAttack{true, 500.0, Vec2(1.0, 0.0)});
      bool fired = false;
      for (int i = 0; i < 60; ++i) {
        sim->Step();
        for (const EvUniqueProc& ev : CollectEvents<EvUniqueProc>(sim->Events())) {
          if (ev.legendaryId == "leg_valdras_emberbrand" && ev.procId == "emberbrand_wave" && ev.hitCount >= 1) {
            fired = true;
          }
        }
      }
      CHECK(fired);
      CHECK(sim->Context().sys.monsters->Find(mId)->hp < 5000.0);
    }

    // 2. leg_valdras_oathshield (oath_counter)
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 8102);
      LevelUpHero(*sim, 25);
      REQUIRE(EquipUnique(*sim, "leg_valdras_oathshield", 20));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(1.8, 0.0));
      sim->ClearEvents();
      sim->Context().sys.combat->OnParryTriggered(mId, Vec2(1.0, 0.0));
      const auto procs = CollectEvents<EvUniqueProc>(sim->Events());
      REQUIRE(procs.size() == 1);
      CHECK(procs[0].legendaryId == "leg_valdras_oathshield");
      CHECK(procs[0].procId == "oath_counter");
      CHECK(procs[0].hitCount >= 1);
      CHECK(sim->Context().sys.monsters->Find(mId)->hp < 5000.0);
    }

    // 3. leg_corpseherd_bell (bell_toll_echo + Overload on Electrified)
    {
      auto sim = MakeW2Sim(ClassId::Mage, 8103);
      LevelUpHero(*sim, 25);
      REQUIRE(EquipUnique(*sim, "leg_corpseherd_bell", 20));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(1.5, 0.0));
      sim->Context().sys.combat->PlaceElementalSurface(SurfaceKind::Electrified, hp + Vec2(1.5, 0.0), 2.5, 5000.0, 0.0,
                                                       kHeroEntityId, "test_elec");
      sim->Context().sys.combat->ApplyPoiseDamage(mId, 99999.0);
      sim->ClearEvents();
      REQUIRE(sim->Context().sys.combat->RequestExecute(mId));
      const auto procs = CollectEvents<EvUniqueProc>(sim->Events());
      bool bellFired = false;
      for (const EvUniqueProc& ev : procs) {
        if (ev.legendaryId == "leg_corpseherd_bell" && ev.procId == "bell_toll_echo") bellFired = true;
      }
      CHECK(bellFired);
      CHECK(sim->Context().sys.status->Has(mId, StatusType::Slow));
      bool overloadTriggered = false;
      for (const EvElementalReaction& r : CollectEvents<EvElementalReaction>(sim->Events())) {
        if (r.kind == ElementalReactionKind::Overload) overloadTriggered = true;
      }
      CHECK(overloadTriggered);
    }

    // 4. leg_pitwarden_spade (grave_cleave on Kill / Execution)
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 8104);
      LevelUpHero(*sim, 25);
      REQUIRE(EquipUnique(*sim, "leg_pitwarden_spade", 20));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId m1 = SpawnDummyMonster(*sim, hp + Vec2(1.4, 0.0), {}, 20.0);
      const EntityId m2 = SpawnDummyMonster(*sim, hp + Vec2(2.2, 0.0), {}, 5000.0);
      const double m2PoiseBefore = sim->Context().sys.monsters->Find(m2)->poise;
      sim->ClearEvents();
      DamageFlags f;
      f.attacker = kHeroEntityId;
      f.source = KillSource::HeroBasic;
      sim->Context().sys.monsters->ApplyDamage(m1, 500.0, f);
      const auto procs = CollectEvents<EvUniqueProc>(sim->Events());
      REQUIRE(procs.size() == 1);
      CHECK(procs[0].legendaryId == "leg_pitwarden_spade");
      CHECK(procs[0].procId == "grave_cleave");
      CHECK(sim->Context().sys.monsters->Find(m2)->hp < 5000.0);
      CHECK((sim->Context().sys.monsters->Find(m2)->poise < m2PoiseBefore ||
             sim->Context().sys.monsters->Find(m2)->IsStaggered()));
    }

    // 5. leg_warden_abyssbow (abyss_volley on Perfect Dodge)
    {
      auto sim = MakeW2Sim(ClassId::Rogue, 8105);
      LevelUpHero(*sim, 25);
      REQUIRE(EquipUnique(*sim, "leg_warden_abyssbow", 20));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(3.0, 0.0));
      sim->ClearEvents();
      sim->Context().sys.combat->OnPerfectDodgeTriggered(mId);
      const auto procs = CollectEvents<EvUniqueProc>(sim->Events());
      REQUIRE(procs.size() == 1);
      CHECK(procs[0].legendaryId == "leg_warden_abyssbow");
      CHECK(procs[0].procId == "abyss_volley");
      int32_t arrows = 0;
      for (const Projectile& p : sim->Context().sys.projectiles->Projectiles()) {
        if (p.spec.vfxId == "abyss_volley" && p.spec.piercing) ++arrows;
      }
      CHECK(arrows == 3);
    }

    // 6. leg_warden_ashring (ash_phoenix_pulse on Awakening AND Fatal-Damage Defiance)
    {
      auto sim = MakeW2Sim(ClassId::Warrior, 8106);
      LevelUpHero(*sim, 25);
      REQUIRE(EquipUnique(*sim, "leg_warden_ashring", 20));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId mId = SpawnDummyMonster(*sim, hp + Vec2(2.0, 0.0));
      // Put dodge on cooldown first so we verify Ash-Phoenix resets Dodge CD!
      sim->Submit(CmdDodge{Vec2(1.0, 0.0)});
      sim->Step();
      CHECK(sim->View().hero.dodgeCooldownRemainingMs > 0.0);
      // Fatal damage defiance!
      sim->ClearEvents();
      HeroHitRequest fatal;
      fatal.amount = sim->Context().sys.hero->MaxHp() * 5.0;
      fatal.source = mId;
      fatal.allowDeathSave = true;
      sim->Context().sys.combat->DamageHero(fatal);
      CHECK(sim->Context().sys.hero->Life() == HeroLife::Alive);
      CHECK(sim->Context().sys.hero->Hp() == doctest::Approx(std::floor(sim->Context().sys.hero->MaxHp() * 0.25)));
      CHECK(sim->Context().sys.combat->Dodge().CooldownRemainingMs(sim->NowMs()) == 0.0);
      const auto procs = CollectEvents<EvUniqueProc>(sim->Events());
      REQUIRE(procs.size() == 1);
      CHECK(procs[0].legendaryId == "leg_warden_ashring");
      CHECK(procs[0].procId == "ash_phoenix_pulse");
      CHECK(sim->Context().sys.monsters->Find(mId)->hp < 5000.0);

      // Awakening (R) also triggers Ash-Phoenix Pulse!
      sim->Context().sys.hero->GetSpirit().Gain(100.0, false);
      sim->ClearEvents();
      REQUIRE(sim->Context().sys.combat->RequestActivateSpirit());
      bool sawAwakenPulse = false;
      for (const EvUniqueProc& ev : CollectEvents<EvUniqueProc>(sim->Events())) {
        if (ev.legendaryId == "leg_warden_ashring" && ev.procId == "ash_phoenix_pulse") sawAwakenPulse = true;
      }
      CHECK(sawAwakenPulse);
    }
  }
}
