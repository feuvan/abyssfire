// Data layer tests: load the real unreal/Data/*.json and spot-check every table against the port specs.
#include <algorithm>
#include <initializer_list>
#include <string>
#include <vector>

#include "TestContent.h"
#include "TestUtil.h"
#include "abyss/base/Json.h"
#include "abyss/base/StrUtil.h"
#include "abyss/data/DataStore.h"
#include "doctest/doctest.h"

using namespace abyss;

TEST_SUITE("data") {

TEST_CASE("DataStore loads every exported table without errors") {
  DataStore store;
  DataLoadReport report;
  const bool ok = store.LoadAll(
      [](std::string_view name, std::string& out) {
        out = test::ReadFile(test::DataDir() + "/" + std::string(name));
        return !out.empty();
      },
      report);
  INFO(report.Summary(80));
  CHECK(ok);
  CHECK(report.errors.empty());
  CHECK(store.IsFinalized());
  CHECK(report.loadedFiles.size() >= RequiredDataFiles().size());
  CHECK(store.RawTable("terrain_styles.json") != nullptr);
  CHECK(store.RawTable("music.json") != nullptr);
  CHECK(store.RawTable("classes.json") == nullptr);
}

TEST_CASE("classes, skills, formulas, spirit") {
  const DataStore& d = test::RealData();
  REQUIRE(d.IsFinalized());
  const ClassTables& c = d.Classes();
  REQUIRE(c.classes.size() == 3);
  const ClassDef* w = c.Find(ClassId::Warrior);
  REQUIRE(w);
  CHECK(w->baseStats == PrimaryStats{12, 8, 10, 5, 5, 5});
  CHECK(w->skills.size() == 15);
  const SkillDef* slash = d.FindSkill("slash");
  REQUIRE(slash);
  CHECK(slash->tier == 1);
  CHECK(slash->manaCost == 8);
  CHECK(slash->cooldownMs == 2000);
  CHECK(slash->range == 1.5);
  CHECK(slash->damageMultiplier == 1.5);
  CHECK(slash->scaling.damagePerLevel == 0.18);
  CHECK(slash->scaling.Has(ScalingField::DamagePerLevel));          // stated in the JSON
  CHECK(slash->scaling.buffValuePerLevel == 0.02);                  // default filled from skill_rules
  CHECK_FALSE(slash->scaling.Has(ScalingField::BuffValuePerLevel));  // explicit presence bit, no NaN sentinel
  // C4 persistent ground effects carry their lifetime / tick count / trigger as data (never a core constant).
  const SkillDef* wall = d.FindSkill("fire_wall");
  REQUIRE(wall);
  CHECK(wall->port.persistentGround);
  CHECK(wall->port.groundDurationMs == 3000);
  CHECK(wall->port.groundTicks == 6);
  CHECK(wall->port.groundTrigger == GroundTrigger::Periodic);
  for (const char* id : {"explosive_trap", "slow_trap", "chain_trap"}) {
    const SkillDef* trap = d.FindSkill(id);
    REQUIRE(trap);
    CHECK(trap->port.persistentGround);
    CHECK(trap->port.groundTrigger == GroundTrigger::Armed);
    CHECK(trap->port.groundTicks == 1);
    CHECK(trap->port.groundDurationMs > 0);
  }
  CHECK(d.FindSkill("arrow_rain")->port.groundDurationMs == 3000);  // "持续3秒" in the web description
  CHECK_FALSE(slash->port.persistentGround);
  CHECK(slash->port.groundTicks == 0);
  CHECK(slash->execKind == SkillExecKind::Single);
  CHECK(slash->animKind == SkillAnimKind::Attack);
  REQUIRE(slash->synergies.size() == 1);
  CHECK(slash->synergies[0].skillId == "whirlwind");
  const SkillDef* fireball = d.FindSkill("fireball");
  REQUIRE(fireball);
  CHECK(fireball->hasProjectile);
  CHECK(fireball->projectile.minMs == 300);
  REQUIRE(fireball->statusRules.size() == 1);
  CHECK(fireball->statusRules[0].status == StatusType::Burn);
  CHECK(fireball->statusRules[0].hasChance);
  CHECK(fireball->statusRules[0].chance == 0.6);
  CHECK(fireball->statusRules[0].valueKind == StatusValueKind::Damage);
  const SkillDef* slowTrap = d.FindSkill("slow_trap");
  REQUIRE(slowTrap);
  CHECK(slowTrap->execKind == SkillExecKind::SlowTrap);
  REQUIRE(slowTrap->statusRules.size() == 1);
  CHECK_FALSE(slowTrap->statusRules[0].hasDuration);
  CHECK(slowTrap->statusRules[0].valueKind == StatusValueKind::BuffPercent);
  const SkillDef* lifeRegen = d.FindSkill("life_regen");
  REQUIRE(lifeRegen);
  CHECK(lifeRegen->passive);
  CHECK(lifeRegen->passiveRule.kind == PassiveRuleKind::Regen);
  CHECK(lifeRegen->passiveRule.hpPerSecondPerLevel == 2);
  const SkillDef* teleport = d.FindSkill("teleport");
  REQUIRE(teleport);
  CHECK(teleport->port.hasTeleport);
  CHECK(teleport->port.teleportMaxRangeTiles == 8);
  CHECK(d.FindSkill("charge")->port.hasDash);
  CHECK(d.FindSkill("combustion")->hasBonusVsStatus);
  CHECK(d.FindSkill("piercing_arrow")->hasLineTarget);

  CHECK(c.trees.size() == 9);
  CHECK(c.skillRules.RequiredPlayerLevel(2) == 6);
  CHECK(c.skillRules.RequiredTreePoints(3) == 9);
  CHECK(c.skillRules.RequiredPlayerLevel(4) == 19);  // fallback 1 + 3*6
  CHECK(c.skillRules.loadoutSize == 6);
  CHECK(c.skillRules.groundAoeSkills.size() == 6);
  CHECK(c.skillRules.cooldownFloorMs == 500);

  CHECK(c.formulas.ExpToNext(1) == 28);
  CHECK(c.formulas.ExpToNext(20) == 1700);
  CHECK(c.formulas.maxHpPerVit == 10);
  CHECK(c.formulas.critCapPercent == 75);
  CHECK(c.buffCaps.Apply(BuffStat::DamageReduction, 2.0) == 0.9);
  CHECK(c.buffCaps.Apply(BuffStat::DamageAmplify, 2.0) == 2.0);
  CHECK(c.spirit.For(ClassId::Warrior).hitGain == 8);
  CHECK(c.spirit.For(ClassId::Rogue).resonanceDurationMs == 5500);
  CHECK(c.spirit.spiGainFactor == 0.015);
  CHECK(c.statusRules.TickInterval(StatusType::Burn) == 1000);
  CHECK(c.statusRules.Stacking(StatusType::Poison) == StatusStacking::RefreshKeepStronger);
  CHECK(c.statusRules.Diminishes(StatusType::Stun));
  CHECK_FALSE(c.statusRules.Diminishes(StatusType::Burn));
}

TEST_CASE("combat tables") {
  const CombatTables& c = test::RealData().Combat();
  CHECK(c.input.inputBufferMs == 180);
  CHECK(c.input.dodgeDistanceTiles[EnumIndex(ClassId::Rogue)] == 2.6);
  CHECK(c.anim.Contact(AnimRig::Warrior).contactMsAtSpeed1 == 308);
  CHECK(c.anim.Contact(AnimRig::Humanoid).contactMsAtSpeed1 == 250);
  CHECK(c.anim.Preset(AnimRig::Mage).castDuration == 500);
  CHECK(c.anim.TransitionMs("idle", "walk") == 90);
  CHECK(c.anim.TransitionMs("nope", "x") == 80);
  CHECK(c.hitFeedback.Profile(HitWeight::Normal).targetStopMs == 60);
  CHECK(c.hitFeedback.Profile(HitWeight::Kill).sparks == 14);
  CHECK(c.hitFeedback.heavyRatio == 0.25);
  CHECK(c.eliteAffixes.order.size() == 8);  // the web's seven, then the remake's `unburied` (2F, monsters.md 3)
  CHECK(c.eliteAffixes.Def(EliteAffixType::ExtraStrong).damageMult == 1.35);
  int32_t mn = 0, mx = 0;
  c.eliteAffixes.CountFor("abyss_rift", mn, mx);
  CHECK(mn == 2);
  c.eliteAffixes.CountFor("unknown_zone", mn, mx);
  CHECK(mn == 1);
  CHECK(c.difficulty.Def(Difficulty::Nightmare).hpMul == 1.5);
  CHECK(c.difficulty.Def(Difficulty::Hell).lootQualityBonus == 12);
  CHECK(c.soulEcho.minLevel == 5);
  CHECK(c.soulEcho.goldShare[EnumIndex(Difficulty::Hell)] == 0.2);
}

TEST_CASE("item tables") {
  const ItemTables& it = test::RealData().Items();
  CHECK(it.bases.size() == 97);
  const ItemBaseDef* sword = it.FindBase("w_rusty_sword");
  REQUIRE(sword);
  CHECK(sword->IsEquipment());
  CHECK(sword->slot == EquipSlot::Weapon);
  CHECK(sword->hasBaseDamage);
  CHECK(sword->weaponType == WeaponType::Sword);
  const ItemBaseDef* hp = it.FindBase("c_hp_potion_s");
  REQUIRE(hp);
  CHECK(hp->consumableEffect == ConsumableEffect::Heal);
  CHECK(hp->consumableValue == 50);
  CHECK(hp->isGroundPotion);
  CHECK(hp->groundPotionAmount == 50);
  const ItemBaseDef* ruby = it.FindBase("g_ruby_1");
  REQUIRE(ruby);
  CHECK(ruby->isGem);
  CHECK(ruby->gemStat == Stat::Str);
  CHECK(it.FindBase("c_ley_fruit")->consumableEffect == ConsumableEffect::None);
  CHECK(it.prefixes.size() == 29);
  CHECK(it.suffixes.size() == 39);
  CHECK(it.FindAffix("pre_sharp")->kind == AffixKind::Prefix);
  CHECK(it.sets.size() == 6);
  CHECK(it.legendaries.size() == 19);
  CHECK(it.uniqueDrops.size() == 8);
  CHECK(it.FindLegendaryForBase("w_demon_blade")->id == "leg_soulreaver");
  CHECK(it.FindLegendaryForBase("w_broad_sword")->id == "leg_grief");  // boss-exclusive uniques excluded from generic base lookup
  CHECK(test::RealData().Labyrinth2().boons.size() == 15);
  CHECK(test::RealData().Labyrinth2().curses.size() == 6);
  CHECK(test::RealData().BreachIncursions().zones.size() == 5);
  CHECK(test::RealData().BreachIncursions().durationMs == 60000.0);
  CHECK(test::RealData().BreachIncursions().radiusTiles == 9.0);
  CHECK(test::RealData().BreachIncursions().armorTiers.tier2ShardCost == 5);
  CHECK(test::RealData().BreachIncursions().armorTiers.tier3ShardCost == 12);
  CHECK(test::RealData().Strings().Lookup(LocaleId::ZhCN, "breach.title") != nullptr);
  CHECK(test::RealData().Strings().Lookup(LocaleId::En, "breach.title") != nullptr);
  CHECK(test::RealData().Strings().Lookup(LocaleId::ZhCN, "armorTier.title") != nullptr);
  CHECK(test::RealData().Strings().Lookup(LocaleId::En, "armorTier.title") != nullptr);
  CHECK(it.economy.buyPriceMultiplier == 3);
  CHECK(it.economy.sellQualityMultiplier[EnumIndex(ItemQuality::Rare)] == 2.5);
  CHECK(it.economy.bagCapacity == 100);
  CHECK(it.loot.qualityThresholds.size() == 4);
  CHECK(it.loot.qualityThresholds[0].quality == ItemQuality::Legendary);
  CHECK(it.loot.equipmentWindowBelow == -10);
  CHECK(it.loot.affixTierBands.size() == 5);
  CHECK(it.crafting.Cost(CraftAction::Reforge, ItemQuality::Magic, false).allowed);
  CHECK(it.crafting.Cost(CraftAction::Reforge, ItemQuality::Magic, false).goldUnits == 1);
  CHECK_FALSE(it.crafting.Cost(CraftAction::Upgrade, ItemQuality::Rare, false).allowed);
  CHECK_FALSE(it.crafting.Cost(CraftAction::Socket, ItemQuality::Normal, true).allowed);
  CHECK(it.FindShop("blacksmith")->items.size() == 12);
}

TEST_CASE("shops: milestone-removed wares are not sold (I4 TP scroll, I2 ID scroll)") {
  const DataStore& d = test::RealData();
  for (const ShopDef& shop : d.Items().shops) {
    for (const std::string& item : shop.items) {
      CHECK(item != "c_tp_scroll");
      CHECK(item != "c_id_scroll");
    }
  }
  const NpcDef* merchant = d.FindNpc("merchant");
  REQUIRE(merchant);
  CHECK(std::find(merchant->shopItems.begin(), merchant->shopItems.end(), "c_tp_scroll") == merchant->shopItems.end());
  CHECK(std::find(merchant->shopItems.begin(), merchant->shopItems.end(), "c_hp_potion_s") != merchant->shopItems.end());
  CHECK(d.Items().FindBase("c_tp_scroll") != nullptr);  // the base stays (old data / later milestones)
}

TEST_CASE("monster tables") {
  // The roster spot checks (definition and hunt counts, the Chapter 1 monsters): content_ch1_test.cpp.
  const MonsterTables& m = test::RealData().Monsters();
  CHECK(m.ai.leashMode == LeashMode::Returning);
  CHECK(m.ai.placementTries == 8);
  CHECK(m.ai.respawnDelayMs == 15000);
}

TEST_CASE("world tables") {
  const WorldTables& w = test::RealData().World();
  CHECK(w.maps.size() == 6);
  CHECK(w.mapOrder.size() == 5);
  // The emerald_plains map facts, its event pool and its camp NPCs: content_ch1_test.cpp.
  const MapDef* tower = w.FindMap("ember_tower");
  REQUIRE(tower);
  CHECK_FALSE(tower->generated);
  CHECK(tower->tiles.size() == 48);
  CHECK(tower->orderIndex == -1);
  CHECK(w.subDungeons.size() == 4);  // the web's two generated ones, the Pit (Wave 3), and the Root Barrow (Wave 4)
  CHECK(w.mapGen.Theme(MapTheme::Plains).wallDensity == 0.03);
  CHECK(w.mapGen.Theme(MapTheme::Forest).grove.size() == 4);
  CHECK(w.mapGen.rngMultiplier == 16807);
  CHECK(w.constants.townPortalChannelMs == 1500);
  CHECK(w.constants.cameraPitchDeg == -50);
  CHECK(w.randomEvents.types.size() == 5);
  // W7: the sealed gate message is an i18n key.
  // W7 / DR18 [R1]: the gate table (the Chapter 2 gate stays shut until the content switch gives it an openWhen).
  REQUIRE(w.constants.sealedGates.size() >= 1);
  const SealedGateDef* gate = w.constants.SealedGateTo("twilight_forest");
  REQUIRE(gate != nullptr);
  CHECK(gate->messageKey == "zone.exit.sealedChapter2");
  CHECK(test::RealData().Strings().Lookup(LocaleId::ZhCN, gate->messageKey) != nullptr);
  CHECK(test::RealData().Strings().Lookup(LocaleId::En, gate->messageKey) != nullptr);
  MapTheme t{};
  CHECK(w.moods.ThemeFor("ember_tower", t));
  CHECK(t == MapTheme::Plains);
  // DECISIONS P14 (art pass): the per-mood UE height fog (zone_moods.json port.fog).
  const ZoneMoodDef& plains = w.moods.moods[EnumIndex(MapTheme::Plains)];
  CHECK(plains.fogColor == 0xF2E8CCu);
  CHECK(plains.fogMaxOpacity == 0.22);
  CHECK(plains.fogDensity == 0.85);
  const ZoneMoodDef& abyssMood = w.moods.moods[EnumIndex(MapTheme::Abyss)];
  CHECK(abyssMood.fogColor == 0x6E2A40u);
  CHECK(abyssMood.fogMaxOpacity == 0.35);
  CHECK(abyssMood.fogDensity == 1.2);
  // W1 (art pass): 13.4 tiles across the horizontal FOV at the focus = the 2125 cm default distance.
  CHECK(w.constants.cameraFramingTilesW == 13.4);
  CHECK(w.constants.cameraFramingTilesH == 10.4);
}

TEST_CASE("quests, npcs, dialogue, story, lore") {
  const DataStore& d = test::RealData();
  // The table sizes and the Chapter 1 quests, NPCs, dialogue, beats and lore: content_ch1_test.cpp.
  const QuestTables& q = d.Quests();
  CHECK(q.achievementsCountKillOnce);
  CHECK(q.ItemKindFor("unknown") == "relic");

  const StoryScript& s = d.Story();
  CHECK(s.timing.beatDelayQuestTurnedInMs == 650);
  // Presentation phases the core step player times (M1 fast cold-open): chapter card 1400 + 1400 + 800 = 3.6 s uncut.
  CHECK(s.timing.chapterIntroMs + s.timing.chapterHoldMs + s.timing.chapterOutroMs == 3600);
  CHECK(s.timing.titleHoldMs == 2200);
  CHECK(s.timing.title.inMs == 980);
  CHECK(s.timing.title.outMs == 450);
  CHECK(s.timing.narrate.inMs == 1100);
  CHECK(s.timing.narrate.outMs == 650);
  CHECK(s.timing.whisper.inMs == 1300);
  CHECK(s.timing.say.inMs == 220);
  CHECK(s.timing.slidePartInMs == 650);
  CHECK(s.timing.sequenceBackdropInMs == 600);
}

TEST_CASE("pets, homestead, audio, ui, abyss run") {
  const DataStore& d = test::RealData();
  CHECK(d.Pets().pets.size() == 8);
  const PetDef* sprite = d.FindPet("pet_sprite");
  REQUIRE(sprite);
  CHECK(sprite->passiveStat == Stat::ExpBonus);
  CHECK(sprite->abilities.size() == 2);
  CHECK(sprite->primaryAbilityId == "sprite_heal_pulse");
  CHECK(d.Pets().evolutionMult.size() == 3);
  CHECK(d.Pets().system.feedExp == 120);
  CHECK(d.Homestead().buildings.size() == 6);
  // The wing opens on a quest the data holds (which one is content: content_ch1_test.cpp pins M5).
  const BuildingDef* garden = d.Homestead().FindBuilding("herb_garden");
  REQUIRE(garden != nullptr);
  CHECK(d.FindQuest(garden->unlockQuest) != nullptr);
  CHECK(d.Homestead().gardenIntervalByLevel.size() == 7);
  CHECK(d.Audio().cues.size() == EnumCount<SfxId>());  // 33 web cues + the A7 port cues
  const AudioCueDef* aggro = d.Audio().Find(SfxId::MonsterAggro);
  REQUIRE(aggro);
  CHECK_FALSE(aggro->webReachable);
  CHECK(aggro->families == std::vector<AnimRig>{AnimRig::Humanoid, AnimRig::Slime});
  CHECK(d.Audio().rules.monsterAggro == SfxId::MonsterAggro);
  CHECK(d.Audio().rules.monsterHurt == SfxId::MonsterHurt);
  CHECK(d.Audio().rules.skillUsedByDamageType[EnumIndex(DamageType::Fire)] == SfxId::SkillFire);
  CHECK(d.Audio().music.bossVictoryHoldMs == 8000);
  CHECK(d.UiTheme().designWidth == 1280);
  CHECK(d.RenderQualityProfiles().profiles[EnumIndex(RenderQuality::High)].maxDynamicLights == 32);
  CHECK(d.AbyssRun().boons.size() == 16);
  CHECK(d.AbyssRun().floorThemes.size() == 4);
  CHECK(d.Strings().HasLocale(LocaleId::ZhCN));
  CHECK(d.Strings().HasLocale(LocaleId::En));
}

TEST_CASE("validation errors carry file and JSON path") {
  DataStore store;
  DataLoadReport report;
  CHECK_FALSE(store.LoadFile("classes.json", "{\"schemaVersion\":1,\"classOrder\":[],\"classes\":[{\"id\":\"warrior\"}]}",
                             report));
  REQUIRE_FALSE(report.errors.empty());
  bool sawPath = false;
  for (const DataIssue& e : report.errors) {
    CHECK(e.file == "classes.json");
    if (e.path == "classes[0].name") sawPath = true;
  }
  CHECK(sawPath);

  DataLoadReport r2;
  CHECK_FALSE(store.LoadFile("soul_echo.json", "{\"schemaVersion\":2}", r2));
  CHECK(Contains(r2.Summary(), "schemaVersion"));

  DataLoadReport r3;
  CHECK_FALSE(store.LoadFile("difficulty.json", "{not json", r3));
  CHECK(Contains(r3.errors[0].message, "JSON parse error"));

  DataLoadReport r4;
  CHECK_FALSE(store.LoadFile("skill_trees.json",
                             "{\"schemaVersion\":1,\"trees\":[{\"id\":\"x\",\"classId\":\"paladin\",\"tabOrder\":0,"
                             "\"nameKey\":\"k\",\"color\":1}],\"damageTypeColors\":{}}",
                             r4));
  CHECK(Contains(r4.Summary(), "unknown value 'paladin'"));

  DataStore missing;
  DataLoadReport r5;
  CHECK_FALSE(missing.LoadAll([](std::string_view, std::string&) { return false; }, r5));
  CHECK(r5.errors.size() >= RequiredDataFiles().size());
}

namespace {
// Loads the real tables with one file replaced by `edit(parsed JSON)`; returns the report.
template <class Edit>
DataLoadReport LoadWithEdit(std::string_view fileName, Edit edit) {
  JsonValue doc;
  REQUIRE(ParseJson(test::ReadFile(test::DataDir() + "/" + std::string(fileName)), doc));
  edit(doc);
  const std::string edited = WriteJson(doc);
  DataStore store;
  DataLoadReport report;
  store.LoadAll(
      [&](std::string_view name, std::string& out) {
        out = name == fileName ? edited : test::ReadFile(test::DataDir() + "/" + std::string(name));
        return !out.empty();
      },
      report);
  return report;
}
bool HasError(const DataLoadReport& r, std::string_view file, std::string_view pathPrefix, std::string_view text) {
  for (const DataIssue& e : r.errors) {
    if (e.file == file && StartsWith(e.path, pathPrefix) && Contains(e.message, text)) return true;
  }
  return false;
}
JsonValue* Path(JsonValue& root, std::initializer_list<std::string_view> keys) {
  JsonValue* v = &root;
  for (std::string_view k : keys) {
    v = v->FindMutable(k);
    if (v == nullptr) return nullptr;
  }
  return v;
}
}  // namespace

TEST_CASE("map geometry is validated (sizes, positions, counts, level ranges)") {
  for (const int64_t bad : {int64_t{0}, int64_t{-5}, int64_t{60000}}) {
    const DataLoadReport r = LoadWithEdit("maps.json", [&](JsonValue& d) {
      Path(d, {"maps", "emerald_plains"})->Set("cols", JsonValue::Integer(bad));
    });
    INFO(r.Summary(5));
    CHECK(HasError(r, "maps.json", "maps.emerald_plains", "outside 1..512"));
  }
  const DataLoadReport spawn = LoadWithEdit("maps.json", [](JsonValue& d) {
    JsonValue& s0 = Path(d, {"maps", "emerald_plains", "spawns"})->MutableItems()[0];
    s0.Set("col", JsonValue::Integer(500));
    s0.Set("count", JsonValue::Integer(-1));
  });
  CHECK(HasError(spawn, "maps.json", "maps.emerald_plains.spawns[0]", "outside the 120x120 grid"));
  CHECK(HasError(spawn, "maps.json", "maps.emerald_plains.spawns[0].count", "negative"));
  const DataLoadReport hidden = LoadWithEdit("maps.json", [](JsonValue& d) {
    JsonValue& area = Path(d, {"maps", "emerald_plains", "hiddenAreas"})->MutableItems()[0];
    area.FindMutable("rewards")->MutableItems()[0].Set("col", JsonValue::Integer(-3));
  });
  CHECK(HasError(hidden, "maps.json", "maps.emerald_plains.hiddenAreas[0].rewards[0]", "outside"));
  const DataLoadReport range = LoadWithEdit("maps.json", [](JsonValue& d) {
    JsonValue arr = JsonValue::Array();
    arr.Append(JsonValue::Integer(9));
    arr.Append(JsonValue::Integer(2));
    Path(d, {"maps", "emerald_plains"})->Set("levelRange", arr);
  });
  CHECK(HasError(range, "maps.json", "maps.emerald_plains.levelRange", "levelMin > levelMax"));
}

TEST_CASE("keyed tables must list every enum value; [a, b] pairs must have two entries") {
  const DataLoadReport keyed = LoadWithEdit("hit_feedback.json", [](JsonValue& d) {
    CHECK(Path(d, {"profiles"})->Remove("kill"));
  });
  CHECK(HasError(keyed, "hit_feedback.json", "profiles", "missing key 'kill'"));
  const DataLoadReport dodge = LoadWithEdit("combat_input.json", [](JsonValue& d) {
    CHECK(Path(d, {"dodge", "distanceTiles"})->Remove("rogue"));
  });
  CHECK(HasError(dodge, "combat_input.json", "dodge.distanceTiles", "missing key 'rogue'"));
  const DataLoadReport pair = LoadWithEdit("world_constants.json", [](JsonValue& d) {
    JsonValue one = JsonValue::Array();
    one.Append(JsonValue::Number(0.75));
    Path(d, {"camera"})->Set("zoomRange", one);
  });
  CHECK(HasError(pair, "world_constants.json", "camera.zoomRange", "expected [min, max]"));
  const DataLoadReport ground = LoadWithEdit("classes.json", [](JsonValue& d) {
    for (JsonValue& c : Path(d, {"classes"})->MutableItems()) {
      for (JsonValue& sk : c.FindMutable("skills")->MutableItems()) {
        if (sk.Get("id").AsString() == "fire_wall") Path(sk, {"derived", "port"})->Set("groundTicks", JsonValue::Integer(0));
      }
    }
  });
  CHECK(HasError(ground, "classes.json", "classes.mage.skills.fire_wall.derived.port.groundTicks", "groundTicks >= 1"));
}

TEST_CASE("zone mood fog (P14): defaults without port.fog, range checks") {
  // Without the port block every mood falls back to the haze / ambient mix, opacity .25, density .9.
  JsonValue doc;
  REQUIRE(ParseJson(test::ReadFile(test::DataDir() + "/zone_moods.json"), doc));
  REQUIRE(doc.Remove("port"));
  const std::string edited = WriteJson(doc);
  DataStore store;
  DataLoadReport report;
  store.LoadAll(
      [&](std::string_view name, std::string& out) {
        out = name == "zone_moods.json" ? edited : test::ReadFile(test::DataDir() + "/" + std::string(name));
        return !out.empty();
      },
      report);
  INFO(report.Summary(5));
  CHECK(report.errors.empty());
  const ZoneMoodDef& plains = store.World().moods.moods[EnumIndex(MapTheme::Plains)];
  CHECK(plains.haze == 0xFFE6A0u);
  CHECK(plains.ambient == 0xFFF0D2u);
  CHECK(plains.fogColor == 0xFFEBB9u);  // per sRGB channel (a + b + 1) / 2
  CHECK(plains.fogMaxOpacity == 0.25);
  CHECK(plains.fogDensity == 0.9);

  const DataLoadReport bad = LoadWithEdit("zone_moods.json", [](JsonValue& d) {
    Path(d, {"port", "fog", "plains"})->Set("maxOpacity", JsonValue::Number(1.5));
    Path(d, {"port", "fog", "forest"})->Set("density", JsonValue::Number(-1.0));
    Path(d, {"port", "fog"})->Set("swamp", JsonValue::Object());
  });
  CHECK(HasError(bad, "zone_moods.json", "port.fog.plains.maxOpacity", "expected 0..1"));
  CHECK(HasError(bad, "zone_moods.json", "port.fog.forest.density", "expected >= 0"));
  CHECK(HasError(bad, "zone_moods.json", "port.fog.swamp", "unknown theme"));
}

}  // TEST_SUITE
