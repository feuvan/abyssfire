// Wave 4 comprehensive test suite: Chapter 2 (The Hanging Wood 4A-4G), Campaign Unsealing (Ch1->Ch2->Ch3-5),
// hanged_one overhead ambush drop (EvMonsterAmbushDrop), miniboss_cantor, full 3-Act Volgan boss fight + Snapshot::eclipse,
// Root Barrow (sub_hw_barrow) + sub_rootbound -> hw_chapter_dawn, moods & i18n parity, and both Ch2 Boss Uniques
// (leg_volgan_moonfang / eclipse_howl and leg_cantor_lantern / cantor_choir_ring).
#include "abyss/base/Platform.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "SimHarness.h"
#include "doctest/doctest.h"

#include "abyss/combat/Combat.h"
#include "abyss/combat/StatusEffects.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/hero/Rewards.h"
#include "abyss/items/GroundLoot.h"
#include "abyss/items/Inventory.h"
#include "abyss/items/LootGen.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/pets/PetSystem.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/quests/QuestWorld.h"
#include "abyss/save/SaveData.h"
#include "abyss/sim/Commands.h"
#include "abyss/sim/Events.h"
#include "abyss/sim/GameSim.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/story/StoryDirector.h"
#include "abyss/world/Locomotion.h"
#include "abyss/world/Zone.h"

using namespace abyss;

namespace {

const DataStore& W4Data() { return test::RealData(); }

void W4StepMs(GameSim& sim, double ms) {
  const int steps = (std::max)(1, static_cast<int>(std::ceil(ms / kSimStepMs)) + 1);
  for (int i = 0; i < steps; ++i) sim.Step();
}

std::unique_ptr<GameSim> MakeW4Sim(ClassId cls = ClassId::Warrior, uint64_t seed = 4040) {
  SimConfig cfg;
  cfg.milestone1 = false;
  cfg.enableDebugCommands = true;
  auto sim = GameSim::Create(W4Data(), cfg);
  REQUIRE(sim != nullptr);
  REQUIRE(sim->NewGame(cls, Difficulty::Normal, seed, 0));
  sim->Context().sys.story->FinishAllBeats();
  sim->Step();
  REQUIRE_FALSE(sim->WorldFrozen());
  return sim;
}

void W4LevelUp(GameSim& sim, int32_t targetLevel) {
  while (sim.Context().sys.hero->Level() < targetLevel) {
    const int64_t need = sim.Context().sys.hero->ExpToNext();
    sim.Context().sys.rewards->GrantExp(need, ExpSource::Debug);
  }
  sim.Context().sys.hero->FillHpMana();
  sim.Step();
}

void W4EnterZone(GameSim& sim, std::string_view mapId, Vec2 pos = Vec2{}, bool hasPos = false) {
  SimContext& ctx = sim.Context();
  if (hasPos) {
    ctx.sys.zone->RequestZoneChange(mapId, pos);
  } else {
    const MapDef* m = ctx.data.FindMap(mapId);
    REQUIRE(m != nullptr);
    ctx.sys.zone->RequestZoneChange(mapId, m->playerStart.Center());
  }
  for (int i = 0; i < 60 && ctx.session.currentMap != mapId; ++i) {
    sim.Step();
    if (ctx.sys.story->IsBusy()) ctx.sys.story->FinishAllBeats();
  }
  if (ctx.sys.story->IsBusy()) ctx.sys.story->FinishAllBeats();
  sim.Step();
  REQUIRE(ctx.session.currentMap == mapId);
}

bool W4EquipUnique(GameSim& sim, std::string_view legendaryId, int32_t level = 22) {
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

EntityId W4SpawnDummy(GameSim& sim, Vec2 pos, double hp = 5000.0) {
  SimContext& ctx = sim.Context();
  const MonsterDef* base = ctx.data.FindMonster("fenbound");
  REQUIRE(base != nullptr);
  MonsterDef scaled = *base;
  scaled.hp = hp;
  scaled.damage = 10.0;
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

template <class EvT>
std::vector<EvT> W4Collect(std::span<const Event> events) {
  std::vector<EvT> out;
  for (const Event& e : events) {
    if (const EvT* p = std::get_if<EvT>(&e)) out.push_back(*p);
  }
  return out;
}

MonsterInstance* FindAliveByDef(MonsterSystem& ms, std::string_view defId) {
  for (const MonsterInstance& m : ms.All()) {
    if (m.IsAlive() && m.def.id == defId) return ms.Find(m.id);
  }
  return nullptr;
}

int32_t CountAliveByDef(const MonsterSystem& ms, std::string_view defId) {
  int32_t n = 0;
  for (const MonsterInstance& m : ms.All()) {
    if (m.IsAlive() && m.def.id == defId) ++n;
  }
  return n;
}

}  // namespace

// =====================================================================================================================
// 1. Campaign Progression Unsealing (Ch1 -> Ch2 -> Ch3-5), 5 Chapter 2 Moods & zh-CN / en-US i18n parity
// =====================================================================================================================
TEST_SUITE("world") {
  TEST_CASE("Wave4: campaign gates unseal cleanly on rf_chapter_dawn (Ch2) and hw_chapter_dawn (Ch3-5), moods & i18n") {
    const DataStore& data = W4Data();
    // Chapter table has Chapter 1 and Chapter 2 rows.
    REQUIRE(data.Monsters().ai.chapters.size() == 2);
    const ChapterDef* ch2 = data.FindChapter("twilight_forest");
    REQUIRE(ch2 != nullptr);
    CHECK(ch2->storyBossId == "volgan");
    CHECK(ch2->storyBossNotAfterQuestTurnIn == "q_kill_werewolf_alpha");
    CHECK(ch2->chapterCompleteQuest == "q_seal_dark_source");
    CHECK(ch2->chapterFinaleCutscene == "cs_tf_finale");
    CHECK(ch2->dawnFlag == "hw_chapter_dawn");

    // All 5 Chapter 2 zone moods exist in ZoneMoodTables.
    const ZoneMoodTables& moods = data.World().moods;
    for (MapTheme t : {MapTheme::Hangwood, MapTheme::HangwoodDawn, MapTheme::GallowsOak, MapTheme::Barrow,
                       MapTheme::BarrowCleansed}) {
      CHECK(moods.moods[EnumIndex(t)].lightScale > 0.0);
    }

    // Both zh-CN and en i18n catalogs carry key Chapter 2 strings + both Boss Uniques.
    for (std::string_view key : {
             "data.monster.hanged_one",
             "data.monster.fenbound",
             "data.monster.moon_hound",
             "data.monster.moonsick",
             "data.monster.lamp_netter",
             "data.monster.lamp_warden",
             "data.monster.hound_packleader",
             "data.monster.volgan",
             "data.monster.miniboss_cantor",
             "data.monster.sub_rootbound",
             "data.legendary.leg_volgan_moonfang.name",
             "data.legendary.leg_volgan_moonfang.effect",
             "data.legendary.leg_cantor_lantern.name",
             "data.legendary.leg_cantor_lantern.effect",
             "data.subDungeon.sub_hw_barrow.name",
             "data.quest.q_seal_dark_source.name",
         }) {
      CAPTURE(key);
      CHECK(data.Strings().Lookup(LocaleId::ZhCN, key) != nullptr);
      CHECK(data.Strings().Lookup(LocaleId::En, key) != nullptr);
    }

    // Gate 0: emerald_plains -> twilight_forest sealed until rf_chapter_dawn.
    auto sim = MakeW4Sim(ClassId::Warrior, 4101);
    SimContext& ctx = sim->Context();
    REQUIRE(ctx.session.currentMap == "emerald_plains");
    REQUIRE(ctx.sys.zone->Exits().size() == 1);
    CHECK(ctx.sys.zone->Exits()[0].def.targetMap == "twilight_forest");
    CHECK(ctx.sys.zone->Exits()[0].sealed);

    ctx.session.worldFlags = {"rf_chapter_dawn"};
    sim->Step();
    CHECK_FALSE(ctx.sys.zone->Exits()[0].sealed);

    // Walking into the unsealed Ch2 exit transitions cleanly into twilight_forest.
    const MapExitDef ch2Exit = ctx.sys.zone->Exits()[0].def;
    ctx.sys.locomotion->Teleport(ch2Exit.pos.Center() + Vec2(-1.2, 0.0), TeleportReason::Debug);
    W4StepMs(*sim, 600.0);
    if (ctx.sys.story->IsBusy()) ctx.sys.story->FinishAllBeats();
    sim->Step();
    REQUIRE(ctx.session.currentMap == "twilight_forest");
    const MapDef* tfMap = ctx.data.FindMap("twilight_forest");
    REQUIRE(tfMap != nullptr);
    CHECK(tfMap->hasPresentationTheme);
    CHECK(tfMap->presentationTheme == MapTheme::Hangwood);
    REQUIRE(tfMap->regions.size() == 1);
    CHECK(tfMap->regions[0].id == "gallows_oak");
    CHECK(tfMap->regions[0].mood == MapTheme::GallowsOak);

    // Gate 1: twilight_forest -> anvil_mountains sealed until hw_chapter_dawn.
    int eastIdx = -1;
    for (size_t i = 0; i < ctx.sys.zone->Exits().size(); ++i) {
      if (ctx.sys.zone->Exits()[i].def.targetMap == "anvil_mountains") eastIdx = static_cast<int>(i);
    }
    REQUIRE(eastIdx >= 0);
    CHECK(ctx.sys.zone->Exits()[static_cast<size_t>(eastIdx)].sealed);

    ctx.session.worldFlags = {"hw_chapter_dawn", "rf_chapter_dawn"};
    sim->Step();
    CHECK_FALSE(ctx.sys.zone->Exits()[static_cast<size_t>(eastIdx)].sealed);

    // Walking into the unsealed Ch3 exit (within exitRadius 1.5) transitions cleanly into anvil_mountains.
    const MapExitDef ch3Exit = ctx.sys.zone->Exits()[static_cast<size_t>(eastIdx)].def;
    ctx.sys.locomotion->Teleport(ch3Exit.pos.Center() + Vec2(-0.8, -0.8), TeleportReason::Debug);
    W4StepMs(*sim, 600.0);
    if (ctx.sys.story->IsBusy()) ctx.sys.story->FinishAllBeats();
    sim->Step();
    CHECK(ctx.session.currentMap == "anvil_mountains");
  }

  TEST_CASE("Wave4: Root Barrow (sub_hw_barrow) + sub_rootbound -> hw_barrow_cleansed -> q_seal_dark_source -> hw_chapter_dawn") {
    auto sim = MakeW4Sim(ClassId::Warrior, 4102);
    W4LevelUp(*sim, 22);
    SimContext& ctx = sim->Context();
    ctx.session.worldFlags = {"rf_chapter_dawn"};
    W4EnterZone(*sim, "twilight_forest");

    // Entrance at (79, 95) is unsealed.
    const MapDef* tfMap = ctx.data.FindMap("twilight_forest");
    REQUIRE(tfMap != nullptr);
    REQUIRE(tfMap->subDungeonEntrances.size() == 1);
    CHECK(tfMap->subDungeonEntrances[0].id == "entrance_hw_barrow");
    CHECK(tfMap->subDungeonEntrances[0].pos == TilePos{79, 95});
    CHECK_FALSE(tfMap->subDungeonEntrances[0].sealed);

    // Activate q_seal_dark_source (M5) so clearing sub_hw_barrow triggers the K7 cleanse and sets hw_barrow_cleansed.
    ctx.sys.quests->Load({QuestProgress{"q_kill_werewolf_alpha", QuestStatus::TurnedIn, {1, 4}},
                          QuestProgress{"q_seal_dark_source", QuestStatus::Active, {0, 0}}});

    // Enter sub_hw_barrow.
    W4EnterZone(*sim, "sub_hw_barrow");
    const MapDef* barrowMap = ctx.data.FindMap("sub_hw_barrow");
    REQUIRE(barrowMap != nullptr);
    CHECK(barrowMap->hasPresentationTheme);
    CHECK(barrowMap->presentationTheme == MapTheme::Barrow);
    const SubDungeonDef* barrow = ctx.data.World().FindEnterableSubDungeon("sub_hw_barrow");
    REQUIRE(barrow != nullptr);
    CHECK(barrow->cols == 36);
    CHECK(barrow->rows == 26);
    CHECK(barrow->miniBossId == "sub_rootbound");
    CHECK(barrow->cleansedFlag == "hw_barrow_cleansed");

    // Verify 6 dormant hanged_one in Hanging Gallery + 2 dormant guard hanged_one + sub_rootbound in Seal Chamber.
    int32_t dormantHanged = 0;
    int32_t totalHanged = 0;
    MonsterInstance* guardian = nullptr;
    for (const MonsterInstance& m : ctx.sys.monsters->All()) {
      if (!m.IsAlive()) continue;
      if (m.def.id == "hanged_one") {
        ++totalHanged;
        if (m.dormant) ++dormantHanged;
      }
      if (m.def.id == "sub_rootbound") guardian = ctx.sys.monsters->Find(m.id);
    }
    CHECK(totalHanged == 8);
    CHECK(dormantHanged == 8);
    REQUIRE(guardian != nullptr);
    CHECK(guardian->role == MonsterRole::SubDungeonMiniBoss);

    // Clear sub_hw_barrow (kill sub_rootbound and remaining hostiles) -> K7 cleanse sets hw_barrow_cleansed!
    std::vector<EntityId> toKill;
    for (const MonsterInstance& m : ctx.sys.monsters->All()) {
      if (m.IsAlive()) toKill.push_back(m.id);
    }
    DamageFlags df;
    df.attacker = kHeroEntityId;
    df.source = KillSource::HeroBasic;
    for (EntityId mid : toKill) {
      if (const MonsterInstance* m = ctx.sys.monsters->Find(mid); m != nullptr && m->IsAlive()) {
        ctx.sys.monsters->ApplyDamage(mid, m->maxHp * 4.0 + 100.0, df);
      }
    }
    sim->Step();
    CHECK(ctx.session.HasFlag("hw_barrow_cleansed"));
    CHECK(sim->View().zone.subDungeon.cleansed);

    // Return to twilight_forest, turn in q_seal_dark_source -> sets hw_chapter_dawn, plays cs_tf_finale, unseals Ch3!
    W4EnterZone(*sim, "twilight_forest");
    REQUIRE(ctx.sys.questWorld->TurnIn("q_seal_dark_source", 0));
    CHECK(ctx.session.HasFlag("hw_chapter_dawn"));
    W4StepMs(*sim, 800.0);
    if (ctx.sys.story->IsBusy()) {
      CHECK(ctx.sys.story->Playback().beat.id == "cs_tf_finale");
      ctx.sys.story->FinishAllBeats();
    }
    sim->Step();
    bool eastOpen = false;
    for (const ExitState& ex : ctx.sys.zone->Exits()) {
      if (ex.def.targetMap == "anvil_mountains") eastOpen = !ex.sealed;
    }
    CHECK(eastOpen);
  }
}  // TEST_SUITE("world")

// =====================================================================================================================
// 2. hanged_one Overhead Ambush Drop, miniboss_cantor & Full 3-Act Volgan Fight + Snapshot::eclipse
// =====================================================================================================================
TEST_SUITE("monsters") {
  TEST_CASE("Wave4: hanged_one drops from branches emitting EvMonsterAmbushDrop; miniboss_cantor drops leg_cantor_lantern") {
    auto sim = MakeW4Sim(ClassId::Warrior, 4201);
    W4LevelUp(*sim, 22);
    SimContext& ctx = sim->Context();
    ctx.session.worldFlags = {"rf_chapter_dawn"};
    W4EnterZone(*sim, "twilight_forest");

    // 1. hanged_one starts dormant and emits EvMonsterAmbushDrop on hero approach.
    MonsterInstance* hanged = nullptr;
    for (const MonsterInstance& m : ctx.sys.monsters->All()) {
      if (m.IsAlive() && m.def.id == "hanged_one" && m.dormant) {
        hanged = ctx.sys.monsters->Find(m.id);
        break;
      }
    }
    REQUIRE(hanged != nullptr);
    const EntityId hangedId = hanged->id;
    const Vec2 hangedPos = hanged->pos;
    ctx.sys.locomotion->Teleport(hangedPos + Vec2(1.5, 0.0), TeleportReason::Debug);
    sim->ClearEvents();
    bool sawDrop = false;
    for (int i = 0; i < 30 && !sawDrop; ++i) {
      sim->Step();
      for (const EvMonsterAmbushDrop& ev : W4Collect<EvMonsterAmbushDrop>(sim->Events())) {
        if (ev.entity == hangedId) {
          sawDrop = true;
          CHECK(DistSq(ev.pos, hangedPos) < 4.0);
        }
      }
    }
    CHECK(sawDrop);
    CHECK_FALSE(ctx.sys.monsters->Find(hangedId)->dormant);

    // 2. miniboss_cantor stands at (55, 30) with 3-line dialogue, bell aura, raise_hanged, the_rest, and guaranteed unique drop.
    const MiniBossEntry* cantorEntry = ctx.data.Monsters().MiniBossFor("twilight_forest");
    REQUIRE(cantorEntry != nullptr);
    CHECK(cantorEntry->monsterId == "miniboss_cantor");
    CHECK(cantorEntry->spawn == TilePos{55, 30});
    const DialogueTree* cantorDlg = ctx.data.Monsters().MiniBossDialogue("miniboss_cantor");
    REQUIRE(cantorDlg != nullptr);
    CHECK(cantorDlg->nodes.size() == 3);

    MonsterInstance* cantor = FindAliveByDef(*ctx.sys.monsters, "miniboss_cantor");
    REQUIRE(cantor != nullptr);
    CHECK(cantor->role == MonsterRole::ZoneMiniBoss);
    CHECK(cantor->def.aura.present);
    CHECK(cantor->def.aura.radius > 0.0);
    bool hasRaise = false, hasRing = false;
    for (const MonsterAbilityDef& ab : cantor->def.abilities) {
      if (ab.kind == AbilityKind::Raise) hasRaise = true;
      if (ab.id == "the_rest" && ab.shape.kind == AbilityShapeKind::Ring) hasRing = true;
    }
    CHECK(hasRaise);
    CHECK(hasRing);

    // Guaranteed first-kill drop of leg_cantor_lantern.
    DamageFlags df;
    df.attacker = kHeroEntityId;
    df.source = KillSource::HeroBasic;
    ctx.sys.monsters->ApplyDamage(cantor->id, cantor->maxHp * 4.0 + 100.0, df);
    sim->Step();
    bool droppedLantern = false;
    for (const GroundItem& g : ctx.sys.groundLoot->Items()) {
      if (g.item.legendaryId == "leg_cantor_lantern") droppedLantern = true;
    }
    CHECK(droppedLantern);
    CHECK(ctx.session.HasBossFirstKilled("miniboss_cantor:leg_cantor_lantern"));
  }

  TEST_CASE("Wave4: full 3-Act Volgan boss fight (tether, 7 moon_hounds, Eclipse ringShrink + Snapshot::eclipse, leg_volgan_moonfang)") {
    auto sim = MakeW4Sim(ClassId::Warrior, 4202);
    W4LevelUp(*sim, 25);
    SimContext& ctx = sim->Context();
    ctx.session.worldFlags = {"rf_chapter_dawn"};
    W4EnterZone(*sim, "twilight_forest");
    // Volgan stays absent until his main quest (`q_kill_werewolf_alpha`) is first triggered.
    CHECK(FindAliveByDef(*ctx.sys.monsters, "volgan") == nullptr);
    {
      const QuestDef* qd = ctx.data.FindQuest("q_kill_werewolf_alpha");
      REQUIRE(qd != nullptr);
      QuestProgress qp;
      qp.questId = qd->id;
      qp.status = QuestStatus::Active;
      qp.objectives.resize(qd->objectives.size());
      ctx.sys.quests->Load({qp});
      ctx.sys.monsters->SpawnStoryBossForQuests();
    }

    MonsterInstance* volgan = FindAliveByDef(*ctx.sys.monsters, "volgan");
    REQUIRE(volgan != nullptr);
    const EntityId volganId = volgan->id;
    CHECK(volgan->role == MonsterRole::StoryBoss);
    CHECK(volgan->def.tether.present);
    CHECK(volgan->def.tether.radius == doctest::Approx(5.0));
    REQUIRE(volgan->def.phases.size() == 4);

    // Pre-Eclipse snapshot reports Volgan alive at phase 0, eclipse inactive.
    sim->Step();
    {
      const EclipseSnapshot& ec = sim->View().eclipse;
      CHECK_FALSE(ec.active);
      CHECK(ec.volganEntity == volganId);
      CHECK(ec.volganPhase == 0);
    }

    // Act 1: aggro Volgan and verify 5-tile tether holds even when hero kites 11 tiles away.
    const Vec2 home = volgan->homeTile.Center();
    ctx.sys.locomotion->Teleport(home + Vec2(3.0, 0.0), TeleportReason::Debug);
    W4StepMs(*sim, 300.0);
    if (ctx.sys.story->IsBusy()) ctx.sys.story->FinishAllBeats();
    ctx.sys.locomotion->Teleport(home + Vec2(-11.0, 0.0), TeleportReason::Debug);
    W4StepMs(*sim, 2000.0);
    volgan = ctx.sys.monsters->Find(volganId);
    REQUIRE(volgan != nullptr);
    CHECK(std::sqrt(DistSq(volgan->pos, home)) <= 5.5);

    // Move hero back close to fight Volgan through Acts 2 and 3.
    ctx.sys.locomotion->Teleport(home + Vec2(2.5, 0.0), TeleportReason::Debug);
    ctx.sys.hero->FillHpMana();

    const auto dealVolganPct = [&](double targetHpFrac) {
      MonsterInstance* v = ctx.sys.monsters->Find(volganId);
      REQUIRE(v != nullptr);
      const double wantHp = v->maxHp * targetHpFrac;
      if (v->hp > wantHp) {
        DamageFlags df;
        df.attacker = kHeroEntityId;
        df.source = KillSource::HeroBasic;
        ctx.sys.monsters->ApplyDamage(volganId, v->hp - wantHp, df);
      }
      ctx.sys.hero->FillHpMana();
    };

    const int32_t houndsBefore = CountAliveByDef(*ctx.sys.monsters, "moon_hound");

    // Act 2 Phase 1 (<60%): tether breaks + 3 moon_hounds summoned!
    sim->ClearEvents();
    dealVolganPct(0.58);
    W4StepMs(*sim, 1200.0);
    volgan = ctx.sys.monsters->Find(volganId);
    REQUIRE(volgan != nullptr);
    CHECK(volgan->phase == 1);
    CHECK(CountAliveByDef(*ctx.sys.monsters, "moon_hound") >= houndsBefore + 3);

    // Act 2 Phase 2 (<50%): +2 moon_hounds (total +5)!
    dealVolganPct(0.48);
    W4StepMs(*sim, 1200.0);
    volgan = ctx.sys.monsters->Find(volganId);
    REQUIRE(volgan != nullptr);
    CHECK(volgan->phase == 2);
    CHECK(CountAliveByDef(*ctx.sys.monsters, "moon_hound") >= houndsBefore + 5);

    // Act 2 Phase 3 (<40%): +2 moon_hounds (total +7)!
    dealVolganPct(0.38);
    W4StepMs(*sim, 1200.0);
    volgan = ctx.sys.monsters->Find(volganId);
    REQUIRE(volgan != nullptr);
    CHECK(volgan->phase == 3);
    CHECK(CountAliveByDef(*ctx.sys.monsters, "moon_hound") >= houndsBefore + 7);

    // Verify tether was broken in Act 2 (Volgan can now chase well past 5 tiles from home).
    ctx.sys.locomotion->Teleport(home + Vec2(-9.5, 0.0), TeleportReason::Debug);
    for (int i = 0; i < 6; ++i) {
      ctx.sys.hero->FillHpMana();
      W4StepMs(*sim, 1000.0);
      volgan = ctx.sys.monsters->Find(volganId);
      REQUIRE(volgan != nullptr);
      if (std::sqrt(DistSq(volgan->pos, home)) > 5.2) break;
    }
    CHECK(std::sqrt(DistSq(volgan->pos, home)) > 5.2);

    // Act 3 Phase 4 (<30%): Eclipse! EvMonsterPhase 4 + ringShrink arena + Snapshot::eclipse active!
    ctx.sys.locomotion->Teleport(volgan->pos + Vec2(2.0, 0.0), TeleportReason::Debug);
    ctx.sys.hero->FillHpMana();
    sim->ClearEvents();
    bool sawPhase4 = false;
    bool sawRingShrink = false;
    dealVolganPct(0.25);
    for (int i = 0; i < 60; ++i) {
      sim->Step();
      for (const EvMonsterPhase& ev : W4Collect<EvMonsterPhase>(sim->Events())) {
        if (ev.entity == volganId && ev.phase == 4) sawPhase4 = true;
      }
      for (const EvArena& ev : W4Collect<EvArena>(sim->Events())) {
        if (ev.entity == volganId && ev.kind == ArenaKind::RingShrink) sawRingShrink = true;
      }
    }
    CHECK(sawPhase4);
    CHECK(sawRingShrink);

    // Snapshot::eclipse reflects active Eclipse ringShrink (10 -> 6 over 20s).
    const double rStart = sim->View().eclipse.radius;
    {
      const EclipseSnapshot& ec = sim->View().eclipse;
      CHECK(ec.active);
      CHECK(ec.volganEntity == volganId);
      CHECK(ec.volganPhase == 4);
      CHECK(ec.fromRadius == doctest::Approx(10.0));
      CHECK(ec.targetRadius == doctest::Approx(6.0));
      CHECK(ec.radius <= 10.0);
      CHECK(ec.radius >= 6.0);
    }
    ctx.sys.hero->FillHpMana();
    W4StepMs(*sim, 6000.0);
    CHECK(sim->View().eclipse.active);
    CHECK(sim->View().eclipse.radius < rStart);

    // Kill Volgan -> guaranteed first-kill drop leg_volgan_moonfang, cs_tf_moonfang -> pet_storm_wolf, eclipse ends!
    DamageFlags killDf;
    killDf.attacker = kHeroEntityId;
    killDf.source = KillSource::HeroBasic;
    ctx.sys.monsters->ApplyDamage(volganId, 999999.0, killDf);
    sim->Step();
    if (ctx.sys.story->IsBusy()) {
      CHECK(ctx.sys.story->Playback().beat.id == "cs_tf_moonfang");
      ctx.sys.story->FinishAllBeats();
    }
    sim->Step();
    CHECK_FALSE(sim->View().eclipse.active);
    CHECK(ctx.sys.pets->Has("pet_storm_wolf"));
    bool droppedMoonfang = false;
    for (const GroundItem& g : ctx.sys.groundLoot->Items()) {
      if (g.item.legendaryId == "leg_volgan_moonfang") droppedMoonfang = true;
    }
    CHECK(droppedMoonfang);
    CHECK(ctx.session.HasBossFirstKilled("volgan:leg_volgan_moonfang"));
  }
}  // TEST_SUITE("monsters")

// =====================================================================================================================
// 3. Both Bespoke Chapter 2 Boss Uniques Combat Procs (leg_volgan_moonfang & leg_cantor_lantern)
// =====================================================================================================================
TEST_SUITE("combat") {
  TEST_CASE("Wave4: leg_volgan_moonfang (eclipse_howl) procs on Charged Heavy and Execution, granting +25% ASPD/MoveSpeed 5s") {
    // Trigger 1: Charged Heavy Hit.
    {
      auto sim = MakeW4Sim(ClassId::Warrior, 4301);
      W4LevelUp(*sim, 25);
      REQUIRE(W4EquipUnique(*sim, "leg_volgan_moonfang", 22));
      const double baseAspdMs = sim->Context().sys.hero->Derived().attackSpeedMs;
      const double baseMove = sim->Context().sys.hero->Derived().moveSpeed;

      const Vec2 hp = sim->View().hero.pos;
      const EntityId m1 = W4SpawnDummy(*sim, hp + Vec2(1.8, 0.0), 5000.0);
      const EntityId m2 = W4SpawnDummy(*sim, hp + Vec2(3.2, 0.0), 5000.0);  // hit by Eclipse Nova AoE
      sim->Submit(CmdHeavyAttack{false, 0.0, Vec2(1.0, 0.0)});
      W4StepMs(*sim, 500.0);
      sim->ClearEvents();
      sim->Submit(CmdHeavyAttack{true, 500.0, Vec2(1.0, 0.0)});
      bool fired = false;
      for (int i = 0; i < 60 && !fired; ++i) {
        sim->Step();
        for (const EvUniqueProc& ev : W4Collect<EvUniqueProc>(sim->Events())) {
          if (ev.legendaryId == "leg_volgan_moonfang" && ev.procId == "eclipse_howl" && ev.hitCount >= 1) fired = true;
        }
      }
      CHECK(fired);
      CHECK(sim->Context().sys.monsters->Find(m1)->hp < 5000.0);
      CHECK(sim->Context().sys.monsters->Find(m2)->hp < 5000.0);
      // +25% ASPD (lower interval) and +25% MoveSpeed while buff is active.
      CHECK(sim->Context().sys.hero->Derived().attackSpeedMs < baseAspdMs);
      CHECK(sim->Context().sys.hero->Derived().moveSpeed > baseMove * 1.15);
      // Buff expires after 5s.
      W4StepMs(*sim, 5300.0);
      CHECK(sim->Context().sys.hero->Derived().moveSpeed == doctest::Approx(baseMove).epsilon(0.01));
    }

    // Trigger 2: Visceral Execution.
    {
      auto sim = MakeW4Sim(ClassId::Warrior, 4302);
      W4LevelUp(*sim, 25);
      REQUIRE(W4EquipUnique(*sim, "leg_volgan_moonfang", 22));
      const double baseMove = sim->Context().sys.hero->Derived().moveSpeed;
      const Vec2 hp = sim->View().hero.pos;
      const EntityId m1 = W4SpawnDummy(*sim, hp + Vec2(1.5, 0.0), 5000.0);
      const EntityId m2 = W4SpawnDummy(*sim, hp + Vec2(3.0, 0.0), 5000.0);
      sim->Context().sys.combat->ApplyPoiseDamage(m1, 99999.0);
      sim->ClearEvents();
      REQUIRE(sim->Context().sys.combat->RequestExecute(m1));
      bool fired = false;
      for (const EvUniqueProc& ev : W4Collect<EvUniqueProc>(sim->Events())) {
        if (ev.legendaryId == "leg_volgan_moonfang" && ev.procId == "eclipse_howl") fired = true;
      }
      CHECK(fired);
      CHECK(sim->Context().sys.monsters->Find(m2)->hp < 5000.0);
      sim->Step();
      CHECK(sim->Context().sys.hero->Derived().moveSpeed > baseMove * 1.15);
    }
  }

  TEST_CASE("Wave4: leg_cantor_lantern (cantor_choir_ring) procs on Timed Parry and Combo Hit 3, dealing arcane damage & chill") {
    // Trigger 1: Timed Parry.
    {
      auto sim = MakeW4Sim(ClassId::Mage, 4303);
      W4LevelUp(*sim, 25);
      REQUIRE(W4EquipUnique(*sim, "leg_cantor_lantern", 22));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId m1 = W4SpawnDummy(*sim, hp + Vec2(2.2, 0.0), 5000.0);
      sim->ClearEvents();
      sim->Context().sys.combat->OnParryTriggered(m1, Vec2(1.0, 0.0));
      bool fired = false;
      for (const EvUniqueProc& ev : W4Collect<EvUniqueProc>(sim->Events())) {
        if (ev.legendaryId == "leg_cantor_lantern" && ev.procId == "cantor_choir_ring" && ev.hitCount >= 1) fired = true;
      }
      CHECK(fired);
      CHECK(sim->Context().sys.monsters->Find(m1)->hp < 5000.0);
      CHECK(sim->Context().sys.status->Has(m1, StatusType::Slow));
    }

    // Trigger 2: Combo Hit 3 (3 ranged arcane staff attacks in sequence).
    {
      auto sim = MakeW4Sim(ClassId::Mage, 4304);
      W4LevelUp(*sim, 25);
      REQUIRE(W4EquipUnique(*sim, "leg_cantor_lantern", 22));
      const Vec2 hp = sim->View().hero.pos;
      const EntityId m1 = W4SpawnDummy(*sim, hp + Vec2(2.8, 0.0), 5000.0);
      sim->ClearEvents();
      int32_t procCount = 0;
      for (int swing = 0; swing < 3; ++swing) {
        sim->Submit(CmdPrimaryAttack{Vec2(1.0, 0.0), false, Vec2{}, kNoEntity});
        for (int i = 0; i < 80; ++i) {
          sim->Step();
          for (const EvUniqueProc& ev : W4Collect<EvUniqueProc>(sim->Events())) {
            if (ev.legendaryId == "leg_cantor_lantern" && ev.procId == "cantor_choir_ring" && ev.hitCount >= 1) {
              ++procCount;
            }
          }
        }
      }
      CHECK(procCount == 1);
      CHECK(sim->Context().sys.monsters->Find(m1)->hp < 5000.0);
      CHECK(sim->Context().sys.status->Has(m1, StatusType::Slow));
    }
  }
}  // TEST_SUITE("combat")
