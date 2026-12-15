// 3A Action-RPG spatial combat, buildcraft, chemistry, morphs, respec, and Save v5 verification suite (Wave 1).
#include "abyss/base/Platform.h"

#include <cmath>
#include <string>
#include <vector>

#include "SimHarness.h"
#include "doctest/doctest.h"

#include "abyss/combat/ActionCombat.h"
#include "abyss/combat/Combat.h"
#include "abyss/combat/Damage.h"
#include "abyss/combat/Projectiles.h"
#include "abyss/combat/StatusEffects.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/hero/Rewards.h"
#include "abyss/items/Inventory.h"
#include "abyss/items/ItemCompare.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/save/SaveIO.h"
#include "abyss/sim/GameSim.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/story/StoryDirector.h"
#include "abyss/world/Locomotion.h"
#include "abyss/world/Zone.h"

namespace abyss {
namespace {

const DataStore& Action3AData() { return test::RealData(); }

template <typename E>
std::vector<E> DrainOf(const EventSink& sink) {
  std::vector<E> out;
  for (const Event& ev : sink.Items()) {
    if (const E* p = std::get_if<E>(&ev)) out.push_back(*p);
  }
  return out;
}

struct ActionRig {
  const DataStore& data = Action3AData();
  test::SimHarness h;
  Hero hero;
  StatusEffectSystem status;
  ZoneRuntime zone;
  HeroLocomotion locomotion;
  MonsterSystem monsters;
  ProjectileSystem projectiles;
  CombatSystem combat;
  InventorySystem inventory;
  RewardService rewards;
  bool ok = false;

  explicit ActionRig(ClassId cls = ClassId::Warrior, uint64_t seed = 42)
      : h(seed, data),
        hero(data, cls),
        status(data.Classes().statusRules),
        zone(h.ctx),
        locomotion(h.ctx),
        monsters(h.ctx),
        projectiles(h.ctx),
        combat(h.ctx),
        inventory(h.ctx),
        rewards(h.ctx) {
    h.ctx.sys.hero = &hero;
    h.ctx.sys.status = &status;
    h.ctx.sys.zone = &zone;
    h.ctx.sys.locomotion = &locomotion;
    h.ctx.sys.monsters = &monsters;
    h.ctx.sys.projectiles = &projectiles;
    h.ctx.sys.combat = &combat;
    h.ctx.sys.inventory = &inventory;
    h.ctx.sys.rewards = &rewards;
    hero.BindStatusEffects(&status);
    hero.Skills().InitStarterLevels();
    h.bus.Subscribe<MonsterKilledMsg>([this](const MonsterKilledMsg& m) { combat.OnMonsterKilled(m); });
    ok = zone.EnterZone("emerald_plains", true, Vec2(40, 40));
    if (ok) {
      locomotion.OnZoneEnter();
      combat.OnZoneEnter();
      RefreshEquip();
      hero.FillHpMana();
    }
  }

  void RefreshEquip() {
    h.ctx.equip = inventory.Items().GearStats();
    const ItemBaseDef* wb = nullptr;
    const ItemBaseDef* ob = nullptr;
    if (const ItemInstance* w = inventory.Items().Equipped(EquipSlot::Weapon)) wb = data.Items().FindBase(w->baseId);
    if (const ItemInstance* o = inventory.Items().Equipped(EquipSlot::Offhand)) ob = data.Items().FindBase(o->baseId);
    hero.RecalcDerived(h.ctx.equip, wb, ob);
  }

  ItemInstance MakeBaseItem(std::string_view baseId, std::string uid) {
    ItemInstance it;
    it.uid = std::move(uid);
    it.baseId = std::string(baseId);
    it.name = std::string(baseId);
    it.quality = ItemQuality::Normal;
    it.level = 1;
    it.identified = true;
    it.quantity = 1;
    return it;
  }

  void EquipBase(std::string_view baseId, EquipSlot slot, std::string uid) {
    inventory.Items().MutableEquipment()[EnumIndex(slot)] = MakeBaseItem(baseId, std::move(uid));
    RefreshEquip();
  }

  EntityId SpawnDummy(Vec2 pos, double hp = 500.0, double damage = 25.0, bool elite = false,
                      MonsterRole role = MonsterRole::Regular) {
    MonsterDef def;
    def.id = "test_dummy";
    def.nameKey = "test.dummy";
    def.spriteKey = "goblin";
    def.level = 1;
    def.hp = hp;
    def.damage = damage;
    def.defense = 0;
    def.speed = 60;
    def.aggroRange = 6;
    def.attackRange = 1.6;
    def.attackSpeedMs = 1200;
    def.expReward = 10;
    def.goldMin = 1;
    def.goldMax = 1;
    def.elite = elite;
    MonsterSpawnParams sp;
    sp.baseDef = &def;
    sp.alreadyScaled = true;
    sp.tile = RoundToTile(pos);
    sp.role = role;
    const EntityId id = monsters.Spawn(sp);
    if (MonsterInstance* m = monsters.Find(id)) m->pos = pos;
    return id;
  }

  void DispatchTimers() {
    Timer t;
    while (h.timers.PopDue(h.clock.NowMs(), t)) {
      if (t.owner == TimerOwner::Combat) combat.OnTimer(t);
      if (t.owner == TimerOwner::Projectiles) projectiles.OnTimer(t);
      if (t.owner == TimerOwner::Monsters) monsters.OnTimer(t);
    }
  }

  void Step(int n = 1, bool runTickCombat = true) {
    for (int i = 0; i < n; ++i) {
      h.clock.AdvanceStep();
      DispatchTimers();
      combat.ConsumeBufferedSkill();
      RefreshEquip();
      combat.TickPassives(kSimStepMs);
      locomotion.Tick(kSimStepMs);
      combat.TickHeroUpdate(kSimStepMs);
      if (runTickCombat) {
        combat.TickCombat();
      } else {
        combat.TickPoiseAndStagger(kSimStepMs);
        combat.TickKnockbacks(kSimStepMs);
        combat.TickAwakening(kSimStepMs);
        combat.ApplySoftBodySeparation();
        projectiles.TickSpatialProjectiles();
      }
      combat.TickStatusEffects();
      combat.TickHazards();
      combat.TickOnDeath();
      monsters.TickPhases();
      combat.TickCombatState();
    }
  }
};

}  // namespace

TEST_SUITE("combat") {
  TEST_CASE("3A Data: combat_3a.json archetypes & Epic render quality profile loaded") {
    const DataStore& d = Action3AData();
    const Combat3ADef& c3a = d.Combat().action3a;
    REQUIRE(c3a.loaded);
    CHECK(c3a.comboChainWindowMs == doctest::Approx(1650.0));
    CHECK(c3a.meleeLungeTiles == doctest::Approx(0.25));
    CHECK(c3a.Archetype(WeaponArchetypeId::Bow).ranged);
    CHECK(c3a.Archetype(WeaponArchetypeId::Bow).rangeTiles == doctest::Approx(7.5));
    CHECK(c3a.Archetype(WeaponArchetypeId::Bow).primaryStat == PrimaryStat::Dex);
    CHECK(c3a.Archetype(WeaponArchetypeId::Bow).finisher == WeaponFinisherKind::Pierce);
    CHECK(c3a.Archetype(WeaponArchetypeId::Staff).ranged);
    CHECK(c3a.Archetype(WeaponArchetypeId::Staff).rangeTiles == doctest::Approx(6.5));
    CHECK(c3a.Archetype(WeaponArchetypeId::Staff).primaryStat == PrimaryStat::Int);
    CHECK(c3a.Archetype(WeaponArchetypeId::Staff).finisher == WeaponFinisherKind::Splash);
    CHECK(c3a.Archetype(WeaponArchetypeId::Sword).primaryStat == PrimaryStat::Str);
    CHECK(c3a.Archetype(WeaponArchetypeId::Sword).comboMultipliers[0] == doctest::Approx(1.0));
    CHECK(c3a.Archetype(WeaponArchetypeId::Sword).comboMultipliers[1] == doctest::Approx(1.15));
    CHECK(c3a.Archetype(WeaponArchetypeId::Sword).comboMultipliers[2] == doctest::Approx(1.45));
    CHECK(c3a.Archetype(WeaponArchetypeId::Shield).offhand);
    CHECK(c3a.Archetype(WeaponArchetypeId::Shield).blockMitigation == doctest::Approx(0.7));

    const RenderQualityTables& rq = d.RenderQualityProfiles();
    CHECK(rq.profiles.size() == 4);
    const RenderQualityProfileDef& epic = rq.profiles[EnumIndex(RenderQuality::Epic)];
    CHECK(epic.quality == RenderQuality::Epic);
    CHECK(epic.maxDynamicLights == 64);
    CHECK(epic.bloom);
    CHECK(epic.colorGrading);
    CHECK(epic.resolutionScale == doctest::Approx(1.0));
  }

  TEST_CASE("3A Geometry: SweepArc, SweepCapsule, CircleSeparation, Knockback & zero-vector safety") {
    const std::vector<SpatialTarget> targets{
        {10, Vec2(1.0, 0.0), 0.35},
        {11, Vec2(1.5, 0.4), 0.35},
        {12, Vec2(-1.2, 0.0), 0.35},  // behind
        {13, Vec2(4.0, 0.0), 0.35},   // out of range
    };
    const auto arcHits = SweepArc(Vec2(0, 0), Vec2(1, 0), 2.2, 120.0, targets);
    REQUIRE(arcHits.size() == 2);
    CHECK(arcHits[0] == 10);
    CHECK(arcHits[1] == 11);

    // Zero aimDir never produces NaN and safely falls back to +X.
    const auto zeroArc = SweepArc(Vec2(0, 0), Vec2(0, 0), 2.2, 120.0, targets);
    CHECK(zeroArc.size() == 2);

    // SweepCapsule along +X from 0 to 5 hits 10, 11, 13 in ascending projection order.
    const auto capHits = SweepCapsule(Vec2(0, 0), Vec2(5, 0), 0.5, targets);
    REQUIRE(capHits.size() == 3);
    CHECK(capHits[0] == 10);
    CHECK(capHits[1] == 11);
    CHECK(capHits[2] == 13);

    // Degenerate zero-length capsule never divides by zero (hits targets 10 and 11 within 0.5 + 0.35 = 0.85 radius).
    const auto zeroCap = SweepCapsule(Vec2(1, 0), Vec2(1, 0), 0.5, targets);
    REQUIRE(zeroCap.size() == 2);
    CHECK(zeroCap[0] == 10);
    CHECK(zeroCap[1] == 11);

    // CircleSeparationDelta: overlapping pushes apart, identical positions push deterministically, separated -> zero.
    const Vec2 push = CircleSeparationDelta(Vec2(0, 0), Vec2(0.2, 0), 0.38);
    CHECK(std::isfinite(push.x));
    CHECK(std::isfinite(push.y));
    CHECK(push.x < 0.0);
    const Vec2 samePush = CircleSeparationDelta(Vec2(5, 5), Vec2(5, 5), 0.38);
    CHECK(std::isfinite(samePush.x));
    CHECK(samePush.Length() > 0.0);
    const Vec2 noPush = CircleSeparationDelta(Vec2(0, 0), Vec2(1.0, 0), 0.38);
    CHECK(noPush.LengthSq() == 0.0);

    // Knockback wall-slam & M1 leash bound.
    auto wallAtX3 = [](int32_t c, int32_t) { return c < 3; };
    const KnockbackResult slam = ComputeKnockbackDestination(Vec2(2.0, 2.0), Vec2(1, 0), 2.0, wallAtX3);
    CHECK(slam.wallSlam);
    CHECK(slam.destination.x < 3.0);

    auto alwaysWalkable = [](int32_t, int32_t) { return true; };
    const KnockbackResult leashed = ComputeKnockbackDestination(
        Vec2(10.0, 10.0), Vec2(1, 0), 5.0, alwaysWalkable, true, Vec2(10.0, 10.0), 2.0);
    CHECK_FALSE(leashed.wallSlam);
    CHECK(Dist(leashed.destination, Vec2(10.0, 10.0)) <= 2.0 + 1e-6);

    // Elemental surface reaction matrix (and no self-reaction for Electrified + Lightning).
    ElementalReactionKind rx{};
    CHECK(EvaluateSurfaceReaction(SurfaceKind::Ice, DamageType::Physical, rx));
    CHECK(rx == ElementalReactionKind::Shatter);
    CHECK(EvaluateSurfaceReaction(SurfaceKind::Oil, DamageType::Fire, rx));
    CHECK(rx == ElementalReactionKind::Detonate);
    CHECK(EvaluateSurfaceReaction(SurfaceKind::PoisonMiasma, DamageType::Lightning, rx));
    CHECK(rx == ElementalReactionKind::Overload);
    CHECK(EvaluateSurfaceReaction(SurfaceKind::Electrified, DamageType::Fire, rx));
    CHECK(rx == ElementalReactionKind::Overload);
    CHECK_FALSE(EvaluateSurfaceReaction(SurfaceKind::Electrified, DamageType::Lightning, rx));
  }

  TEST_CASE("3A Spatial Primary Combo: 3-hit chain, multi-target cleave, micro-lunge, destructible props without lock") {
    ActionRig rig(ClassId::Warrior, 101);
    REQUIRE(rig.ok);
    rig.EquipBase("w_short_sword", EquipSlot::Weapon, "sw1");
    const Vec2 start = rig.hero.Position();
    const EntityId m1 = rig.SpawnDummy(start + Vec2(1.2, 0.2), 2000.0);
    const EntityId m2 = rig.SpawnDummy(start + Vec2(1.3, -0.3), 2000.0);
    const EntityId crate = rig.zone.SpawnDestructibleProp(DestructiblePropKind::Crate, start + Vec2(1.1, 0.0), 10.0);

    // Advance 1 step so sim clock > 0 (matching GameSim's first-step clock).
    rig.Step(1, false);
    // No target lock set: free-aim +X hits BOTH monsters and destroys the crate!
    CHECK(rig.combat.AttackTarget() == kNoEntity);
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    CHECK(rig.hero.Position().x > start.x);  // micro-lunge forward
    rig.Step(25, false);
    CHECK(rig.monsters.Find(m1)->hp < 2000.0);
    CHECK(rig.monsters.Find(m2)->hp < 2000.0);
    CHECK(rig.zone.FindProp(crate)->destroyed);
    CHECK(DrainOf<EvPropDestroyed>(rig.h.events).size() == 1);

    // Step 2 (Attack02) via 200 ms combo input buffer: press ~100 ms early and let ConsumeBufferedSkill fire it!
    rig.Step(23, false);  // 48 steps = 800 ms < 900 ms attackSpeedMs
    rig.h.events.Clear();
    CHECK_FALSE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));  // buffered!
    rig.Step(10, false);  // crosses 900 ms -> buffered Attack02 auto-fires!
    const auto anim2 = DrainOf<EvPlayAnim>(rig.h.events);
    REQUIRE(!anim2.empty());
    CHECK(anim2[0].action == AnimAction::Attack02);
    rig.Step(60, false);
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    const auto anim3 = DrainOf<EvPlayAnim>(rig.h.events);
    REQUIRE(!anim3.empty());
    CHECK(anim3[0].action == AnimAction::Attack03);

    // Blocking barricade (`blocksWalk == true`) blocks Walkable until destroyed!
    const TilePos barTile = RoundToTile(rig.hero.Position() + Vec2(1.0, 0.0));
    REQUIRE(rig.zone.Walkable(barTile.col, barTile.row));
    const EntityId barricade =
        rig.zone.SpawnDestructibleProp(DestructiblePropKind::Barricade, barTile.Center(), 10.0, true);
    CHECK_FALSE(rig.zone.Walkable(barTile.col, barTile.row));
    rig.Step(180, false);
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    const auto animReset = DrainOf<EvPlayAnim>(rig.h.events);
    REQUIRE(!animReset.empty());
    CHECK(animReset[0].action == AnimAction::Attack);
    rig.Step(25, false);
    CHECK(rig.zone.FindProp(barricade)->destroyed);
    CHECK(rig.zone.Walkable(barTile.col, barTile.row));
  }

  TEST_CASE("3A Ranged Basic Projectiles: Bow range 7.5 pierce + DoubleShot, Staff range 6.5 arcane splash") {
    ActionRig rig(ClassId::Rogue, 202);
    REQUIRE(rig.ok);
    ItemInstance bow = rig.MakeBaseItem("w_short_bow", "bow1");
    bow.quality = ItemQuality::Rare;
    bow.affixes.push_back(ItemAffix{"pre_ds", "ds", Stat::DoubleShot, 100.0});
    ComputeItemStats(bow);
    rig.inventory.Items().MutableEquipment()[EnumIndex(EquipSlot::Weapon)] = bow;
    rig.RefreshEquip();
    CHECK(rig.hero.Derived().weaponArchetype == WeaponArchetypeId::Bow);
    CHECK(rig.hero.Derived().attackRange == doctest::Approx(7.5));

    const Vec2 start = rig.hero.Position();
    const EntityId front = rig.SpawnDummy(start + Vec2(3.0, 0.0), 1000.0);
    const EntityId back = rig.SpawnDummy(start + Vec2(5.2, 0.0), 1000.0);

    // Fire 3-hit combo so shot 3 is the piercing finisher; DoubleShot also spawns an extra HeroBasic projectile!
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    rig.Step(80, false);
    const auto launched = DrainOf<EvProjectileLaunched>(rig.h.events);
    CHECK(launched.size() >= 2);  // primary arrow + DoubleShot extra arrow
    CHECK(rig.monsters.Find(front)->hp < 1000.0);

    // Combo step 2 -> step 3 (piercing line hits BOTH front and back, and hits EACH target EXACTLY ONCE!).
    REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    rig.Step(80, false);
    // Test a single piercing arrow (without DoubleShot) through one dummy -> EXACTLY 1 EvHit!
    ActionRig prig(ClassId::Rogue, 204);
    REQUIRE(prig.ok);
    prig.EquipBase("w_short_bow", EquipSlot::Weapon, "bow_single");
    const Vec2 ps = prig.hero.Position();
    const EntityId singleTarget = prig.SpawnDummy(ps + Vec2(2.5, 0.0), 5000.0);
    const EntityId secondTarget = prig.SpawnDummy(ps + Vec2(5.0, 0.0), 5000.0);
    REQUIRE(prig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    prig.Step(80, false);
    REQUIRE(prig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    prig.Step(80, false);
    prig.h.events.Clear();
    REQUIRE(prig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));  // step 3 piercing arrow!
    prig.Step(50, false);
    int hitsOnFirst = 0;
    int hitsOnSecond = 0;
    for (const EvHit& eh : DrainOf<EvHit>(prig.h.events)) {
      if (eh.target == singleTarget) ++hitsOnFirst;
      if (eh.target == secondTarget) ++hitsOnSecond;
    }
    CHECK(hitsOnFirst == 1);   // piercing arrow hits each target ONCE, never every tick!
    CHECK(hitsOnSecond == 1);  // pierced through first target to hit second!

    const double backBefore = rig.monsters.Find(back)->hp;
    REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    rig.Step(45, false);
    CHECK(rig.monsters.Find(back)->hp < backBefore);

    // Staff finisher arcane AoE splash.
    ActionRig mrig(ClassId::Mage, 203);
    REQUIRE(mrig.ok);
    mrig.EquipBase("w_oak_staff", EquipSlot::Weapon, "st1");
    CHECK(mrig.hero.Derived().weaponArchetype == WeaponArchetypeId::Staff);
    CHECK(mrig.hero.Derived().attackRange == doctest::Approx(6.5));
    const Vec2 ms = mrig.hero.Position();
    const EntityId sMain = mrig.SpawnDummy(ms + Vec2(4.0, 0.0), 1000.0);
    const EntityId sSide = mrig.SpawnDummy(ms + Vec2(4.0, 1.1), 1000.0);  // inside 1.65 splash radius
    REQUIRE(mrig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    mrig.Step(80, false);
    REQUIRE(mrig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    mrig.Step(80, false);
    const double sideBefore = mrig.monsters.Find(sSide)->hp;
    REQUIRE(mrig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    mrig.Step(45, false);
    CHECK(mrig.monsters.Find(sMain)->hp < 1000.0);
    CHECK(mrig.monsters.Find(sSide)->hp < sideBefore);
  }

  TEST_CASE("3A Timed Parry / Deflect: melee negate + poise break + Riposte, and enemy bolt reflection") {
    ActionRig rig(ClassId::Warrior, 303);
    REQUIRE(rig.ok);
    const Vec2 start = rig.hero.Position();
    const EntityId attacker = rig.SpawnDummy(start + Vec2(1.0, 0.0), 1000.0, 40.0);
    MonsterInstance* m = rig.monsters.Find(attacker);
    REQUIRE(m != nullptr);
    m->state = MonsterState::Attack;

    // Bolts aimed at non-hero (e.g. pet) or outside deflection radius (even at progress >= 72%) MUST NOT be reflected!
    ProjectileSpec petBolt;
    petBolt.kind = ProjectileKind::MonsterBolt;
    petBolt.source = attacker;
    petBolt.target = 99999;  // pet, not hero!
    petBolt.from = start + Vec2(0.5, 0.0);
    petBolt.to = start + Vec2(0.2, 0.0);
    petBolt.travelMs = 200.0;
    rig.projectiles.Launch(petBolt);

    ProjectileSpec farBolt;
    farBolt.kind = ProjectileKind::MonsterBolt;
    farBolt.source = attacker;
    farBolt.target = kHeroEntityId;
    farBolt.from = start + Vec2(25.0, 0.0);
    farBolt.to = start + Vec2(10.0, 0.0);
    farBolt.travelMs = 100.0;
    rig.projectiles.Launch(farBolt);
    rig.Step(5, false);  // farBolt at ~83% progress, still > 10 tiles away!
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestParry(Vec2(1, 0)));
    CHECK(DrainOf<EvParry>(rig.h.events).empty());  // neither petBolt nor farBolt reflected!

    // Wait out parry cooldown, then deflect a real hero-targeted bolt at close range -> SpiritSource::Parry & fast ReflectedBolt!
    rig.Step(60, false);
    const double hpBefore = rig.hero.Hp();
    rig.h.events.Clear();
    ProjectileSpec bolt;
    bolt.kind = ProjectileKind::MonsterBolt;
    bolt.source = attacker;
    bolt.target = kHeroEntityId;
    bolt.from = start + Vec2(6.0, 0.0);
    bolt.to = start;
    bolt.travelMs = 100.0;
    bolt.vfxId = "monster_bolt";
    m->pos = start + Vec2(6.0, 0.0);  // 6 tiles away -> fast ReflectedBolt tests swept-capsule anti-tunneling!
    rig.projectiles.Launch(bolt);
    rig.Step(4, false);
    REQUIRE(rig.combat.RequestParry(Vec2(1, 0)));
    rig.Step(8, false);
    CHECK(rig.hero.Hp() == doctest::Approx(hpBefore));
    const auto parries = DrainOf<EvParry>(rig.h.events);
    REQUIRE(!parries.empty());
    CHECK(parries[0].reflected);
    bool sawParrySpirit = false;
    for (const EvSpiritChanged& sc : DrainOf<EvSpiritChanged>(rig.h.events)) {
      if (sc.hasSource && sc.source == SpiritSource::Parry) sawParrySpirit = true;
    }
    CHECK(sawParrySpirit);
    CHECK(rig.hero.GetSpirit().Value() >= 30.0);
    CHECK(rig.hero.Buffs().Has(BuffStat::Riposte));
    rig.Step(15, false);  // fast reflected bolt hits attacker 6 tiles away without tunneling!
    CHECK(rig.monsters.Find(attacker)->hp < 1000.0);

    // Wait out parry cooldown (750 ms) and test melee parry on a fresh attacker negating hit + breaking poise!
    rig.Step(60);
    const EntityId meleeAttacker = rig.SpawnDummy(rig.hero.Position() + Vec2(1.0, 0.0), 1000.0, 40.0);
    MonsterInstance* m2 = rig.monsters.Find(meleeAttacker);
    REQUIRE(m2 != nullptr);
    m2->state = MonsterState::Attack;
    m2->lastAttackMs = 0;
    rig.h.events.Clear();
    rig.Step(1);  // monster starts swing; read exact contactMs from EvPlayAnim
    double contactMs = 300.0;
    for (const EvPlayAnim& a : DrainOf<EvPlayAnim>(rig.h.events)) {
      if (a.entity == meleeAttacker && a.contactMs > 0.0) contactMs = a.contactMs;
    }
    const int stepsBeforeParry = (std::max)(1, static_cast<int>(std::floor((contactMs - 60.0) / kSimStepMs)));
    rig.Step(stepsBeforeParry, false);
    REQUIRE(rig.combat.RequestParry(Vec2(1, 0)));
    const double hpPreMelee = rig.hero.Hp();
    rig.Step(8, false);
    CHECK(rig.hero.Hp() >= hpPreMelee);
    const auto meleeParries = DrainOf<EvParry>(rig.h.events);
    bool gotMeleeParry = false;
    for (const EvParry& ep : meleeParries) {
      if (!ep.reflected && ep.poiseDamage >= 70.0) gotMeleeParry = true;
    }
    CHECK(gotMeleeParry);
    CHECK(rig.monsters.Find(meleeAttacker)->state == MonsterState::Staggered);
  }

  TEST_CASE("3A Charged Heavy Attack, Wall-Slam, Shield Guard (70% front-arc) & Passive Block") {
    ActionRig rig(ClassId::Warrior, 404);
    REQUIRE(rig.ok);
    rig.EquipBase("w_short_sword", EquipSlot::Weapon, "sw_h");
    const Vec2 start = rig.hero.Position();
    const EntityId mId = rig.SpawnDummy(start + Vec2(1.4, 0.0), 2000.0, 30.0);

    // Server-authoritative Heavy Attack: releasing without first starting charge MUST be refused!
    CHECK_FALSE(rig.combat.RequestHeavyAttack(true, 650.0, Vec2(1, 0)));

    // Place a blocking barricade behind the dummy to verify eased 150 ms knockback slide + Wall-Slam!
    const TilePos wallTile = RoundToTile(start + Vec2(2.4, 0.0));
    rig.zone.SpawnDestructibleProp(DestructiblePropKind::Barricade, wallTile.Center(), 999.0, true);
    const Vec2 dummyPosBefore = rig.monsters.Find(mId)->pos;

    // Hold for genuine 650 ms sim charge (40 steps) -> release -> eased knockback slide hits barricade -> EvWallSlam!
    REQUIRE(rig.combat.RequestHeavyAttack(false, 0.0, Vec2(1, 0)));
    CHECK(rig.combat.ActionState().heavyCharging);
    rig.Step(40, false);
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestHeavyAttack(true, 0.0, Vec2(1, 0)));
    CHECK_FALSE(rig.combat.ActionState().heavyCharging);
    rig.Step(35, false);
    CHECK(rig.monsters.Find(mId)->hp < 2000.0);
    CHECK(rig.monsters.Find(mId)->pos.x > dummyPosBefore.x);
    CHECK(DrainOf<EvEntityTeleported>(rig.h.events).empty());  // smooth slide, NOT 1-tick teleport!
    CHECK(!DrainOf<EvWallSlam>(rig.h.events).empty());         // wall-slam triggered during slide!

    // Shield Guard: equip wooden shield -> RMB hold enters Directional Shield Guard (70% front-arc mitigation).
    rig.EquipBase("w_wooden_shield", EquipSlot::Offhand, "sh1");
    CHECK(rig.hero.Derived().hasShield);
    REQUIRE(rig.combat.RequestHeavyAttack(false, 0.0, Vec2(1, 0)));
    CHECK(rig.combat.ActionState().shieldGuarding);
    MonsterInstance* m = rig.monsters.Find(mId);
    m->pos = rig.hero.Position() + Vec2(1.0, 0.0);
    m->state = MonsterState::Attack;
    m->lastAttackMs = 0;
    rig.h.events.Clear();
    // Run long enough for monster to swing into our front shield guard.
    rig.Step(35);
    const auto blocks = DrainOf<EvBlock>(rig.h.events);
    bool heroBlocked = false;
    for (const EvBlock& b : blocks) {
      if (b.entity == kHeroEntityId && b.blocked > 0.0) heroBlocked = true;
    }
    CHECK(heroBlocked);
    REQUIRE(rig.combat.RequestHeavyAttack(true, 0.0, Vec2(1, 0)));
    CHECK_FALSE(rig.combat.ActionState().shieldGuarding);
  }

  TEST_CASE("3A Continuous Velocity Dodge-Roll (swing cancel) & Perfect-Dodge Bullet-Time") {
    ActionRig rig(ClassId::Rogue, 505);
    REQUIRE(rig.ok);
    const Vec2 start = rig.hero.Position();
    const EntityId mId = rig.SpawnDummy(start + Vec2(1.0, 0.0), 1000.0, 30.0);

    // Start a primary swing, then immediately dodge-roll: swing is cancelled and roll moves continuously!
    REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    CHECK(rig.combat.ActionState().pendingAttackTimer != kNoTimer);
    const Vec2 beforeDodge = rig.hero.Position();
    REQUIRE(rig.combat.RequestDodge(Vec2(0, 1)));
    CHECK(rig.combat.ActionState().pendingAttackTimer == kNoTimer);  // swing cancelled immediately!
    CHECK(rig.locomotion.IsRolling());
    CHECK(rig.hero.Position() == beforeDodge);  // continuous velocity, NOT 1-tick teleport!
    rig.Step(5);
    CHECK(Dist(rig.hero.Position(), beforeDodge) > 0.3);
    CHECK(Dist(rig.hero.Position(), beforeDodge) < 2.5);
    rig.Step(15);
    CHECK_FALSE(rig.locomotion.IsRolling());
    CHECK(rig.monsters.Find(mId)->hp == 1000.0);  // cancelled swing never dealt damage!

    // Put a skill on cooldown, wait out dodge cooldown, then Perfect-Dodge an incoming monster bolt inside 160 ms!
    rig.Step(60);
    const int32_t sk = 0;
    rig.hero.Skills().StartCooldown(sk, rig.h.clock.NowMs() + 5000.0);
    const double cdBefore = rig.hero.Skills().ReadyAtMs(sk);
    const double spBefore = rig.hero.GetSpirit().Value();
    rig.h.events.Clear();

    ProjectileSpec bolt;
    bolt.kind = ProjectileKind::MonsterBolt;
    bolt.source = mId;
    bolt.target = kHeroEntityId;
    bolt.from = rig.monsters.Find(mId)->pos;
    bolt.to = rig.hero.Position();
    bolt.travelMs = 40.0;
    bolt.vfxId = "monster_bolt";
    rig.projectiles.Launch(bolt);
    REQUIRE(rig.combat.RequestDodge(Vec2(0, -1)));
    rig.Step(5);  // bolt arrives ~40 ms after rollStartMs (< 160 ms perfectWindowMs)
    const auto pds = DrainOf<EvPerfectDodge>(rig.h.events);
    const auto slos = DrainOf<EvSlowMotion>(rig.h.events);
    REQUIRE(pds.size() == 1);
    REQUIRE(!slos.empty());
    CHECK(slos[0].timeScale == doctest::Approx(0.35));
    CHECK(slos[0].realDurationMs == doctest::Approx(140.0));
    CHECK(rig.hero.GetSpirit().Value() > spBefore);
    CHECK(rig.hero.Skills().ReadyAtMs(sk) < cdBefore);  // 1500 ms CDR applied!
    CHECK(rig.hero.Buffs().Has(BuffStat::Riposte));
  }

  TEST_CASE("3A Poise/Stagger Gauge & Visceral Execution (400% normal, 220% storyBoss)") {
    ActionRig rig(ClassId::Warrior, 606);
    REQUIRE(rig.ok);
    const Vec2 start = rig.hero.Position();
    const EntityId normalId = rig.SpawnDummy(start + Vec2(1.2, 0.0), 2000.0, 10.0, false, MonsterRole::Regular);
    rig.hero.ApplyDamage(40.0);
    const double hpDamaged = rig.hero.Hp();

    // Break poise -> Staggered -> EvPoiseBroken!
    rig.h.events.Clear();
    REQUIRE(rig.combat.ApplyPoiseDamage(normalId, 999.0));
    CHECK(rig.monsters.Find(normalId)->state == MonsterState::Staggered);
    CHECK(rig.combat.FindExecutableTarget() == normalId);
    CHECK(DrainOf<EvPoiseBroken>(rig.h.events).size() == 1);

    // Visceral Execution -> EvExecution, massive 400% hit, HP/Spirit burst, ends stagger cleanly!
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestExecute(normalId));
    const auto execs = DrainOf<EvExecution>(rig.h.events);
    REQUIRE(execs.size() == 1);
    CHECK(execs[0].target == normalId);
    CHECK(execs[0].damage > 0.0);
    CHECK(execs[0].healAmount > 0.0);
    CHECK(rig.hero.Hp() > hpDamaged);
    CHECK(rig.monsters.Find(normalId)->state != MonsterState::Staggered);
    CHECK_FALSE(rig.combat.RequestExecute(normalId));  // cannot double-execute same break!

    // StoryBoss execution scales by 220% (less than regular 400%).
    const EntityId bossId = rig.SpawnDummy(start + Vec2(-1.2, 0.0), 5000.0, 10.0, true, MonsterRole::StoryBoss);
    REQUIRE(rig.combat.ApplyPoiseDamage(bossId, 9999.0));
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestExecute(bossId));
    const auto bossExecs = DrainOf<EvExecution>(rig.h.events);
    REQUIRE(bossExecs.size() == 1);
    CHECK(bossExecs[0].damage < execs[0].damage);
  }

  TEST_CASE("3A Dual Weapon-Set Swap, Active Weapon Scaling (STR/DEX/INT) & ItemWeaponDps") {
    ActionRig rig(ClassId::Rogue, 707);
    REQUIRE(rig.ok);
    rig.EquipBase("w_short_sword", EquipSlot::Weapon, "sw_set1");
    rig.inventory.Items().MutableBag().push_back(rig.MakeBaseItem("w_short_bow", "bow_set2"));
    REQUIRE(rig.inventory.EquipSecondary("bow_set2", false) == InvResult::Ok);
    CHECK(rig.hero.Derived().weaponArchetype == WeaponArchetypeId::Sword);
    CHECK(rig.inventory.Items().ActiveWeaponSet() == 0);

    // Instant Dual Weapon-Set Swap (I <-> II) cancels any pending swing or heavy charge so Bow never morphs into Melee!
    REQUIRE(rig.combat.RequestHeavyAttack(false, 0.0, Vec2(1, 0)));
    CHECK(rig.combat.ActionState().heavyCharging);
    rig.h.events.Clear();
    REQUIRE(rig.inventory.SwapWeaponSet());
    CHECK_FALSE(rig.combat.ActionState().heavyCharging);
    CHECK(rig.combat.ActionState().pendingAttackTimer == kNoTimer);
    rig.RefreshEquip();
    CHECK(rig.inventory.Items().ActiveWeaponSet() == 1);
    CHECK(rig.hero.Derived().weaponArchetype == WeaponArchetypeId::Bow);
    CHECK(rig.hero.Derived().attackRange == doctest::Approx(7.5));
    CHECK(DrainOf<EvWeaponSetSwapped>(rig.h.events).size() == 1);

    // Active Weapon DPS helper > 0 for weapons and == 0 for shields.
    CHECK(ItemWeaponDps(rig.data, rig.MakeBaseItem("w_short_sword", "x")) > 0.0);
    CHECK(ItemWeaponDps(rig.data, rig.MakeBaseItem("w_wooden_shield", "y")) == 0.0);

    // Primary stat scaling: Rogue Physical/Poison skills use DEX, Mage Fire uses INT, Warrior Physical uses STR.
    CHECK(SkillScalingStat(ClassId::Rogue, DamageType::Physical) == PrimaryStat::Dex);
    CHECK(SkillScalingStat(ClassId::Rogue, DamageType::Poison) == PrimaryStat::Dex);
    CHECK(SkillScalingStat(ClassId::Mage, DamageType::Fire) == PrimaryStat::Int);
    CHECK(SkillScalingStat(ClassId::Warrior, DamageType::Physical) == PrimaryStat::Str);
  }

  TEST_CASE("3A Active Class Awakenings: Warrior (CC-immune + leech + shockwave), Mage (0-mana + 2x CDR + 3-star), Rogue (speed + echo)") {
    // Warrior Awakening
    {
      ActionRig rig(ClassId::Warrior, 801);
      REQUIRE(rig.ok);
      const Vec2 start = rig.hero.Position();
      const EntityId farMob = rig.SpawnDummy(start + Vec2(3.6, 0.0), 2000.0);
      rig.hero.ApplyDamage(30.0);
      // Fill Spirit to 100 without auto-starting resonance.
      rig.hero.GetSpirit().Gain(100.0, false);
      CHECK(rig.hero.GetSpirit().Value() == doctest::Approx(100.0));
      CHECK_FALSE(rig.hero.GetSpirit().IsResonating());

      rig.h.events.Clear();
      REQUIRE(rig.combat.RequestActivateSpirit());
      CHECK(rig.combat.ActionState().awakened);
      CHECK(DrainOf<EvSpiritUltimate>(rig.h.events).size() == 1);
      // CC-immunity: applying Stun while Warrior Awakened does not block primary attacks!
      rig.status.Apply(kHeroEntityId, StatusType::Stun, 1.0, 2000.0, farMob, rig.h.clock.NowMs());
      const double hpBeforeSwing = rig.hero.Hp();
      REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));  // shockwave reaches 3.6 tiles!
      rig.Step(25);
      CHECK(rig.monsters.Find(farMob)->hp < 2000.0);
      CHECK(rig.hero.Hp() >= hpBeforeSwing);  // leech healed
    }
    // Mage Awakening
    {
      ActionRig rig(ClassId::Mage, 802);
      REQUIRE(rig.ok);
      rig.EquipBase("w_oak_staff", EquipSlot::Weapon, "st_aw");
      rig.hero.GetSpirit().Gain(100.0, false);
      REQUIRE(rig.combat.RequestActivateSpirit());
      // 0 mana cost + 3-star split bolts on primary attack!
      const double manaBefore = rig.hero.Mana();
      rig.h.events.Clear();
      REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
      rig.Step(25);
      CHECK(DrainOf<EvProjectileLaunched>(rig.h.events).size() >= 3);
      CHECK(rig.hero.Mana() >= manaBefore);
      // 2x cooldown tick rate verified on a cooled-down skill.
      rig.hero.Skills().StartCooldown(0, rig.h.clock.NowMs() + 4000.0);
      const double readyBefore = rig.hero.Skills().ReadyAtMs(0);
      rig.Step(60);  // 1000 ms elapsed -> extra 1000 ms subtracted!
      CHECK(rig.hero.Skills().ReadyAtMs(0) < readyBefore - 500.0);
    }
    // Rogue Awakening
    {
      ActionRig rig(ClassId::Rogue, 803);
      REQUIRE(rig.ok);
      rig.EquipBase("w_dagger", EquipSlot::Weapon, "dg_aw");
      const double baseSpeed = rig.hero.Derived().moveSpeed;
      rig.hero.GetSpirit().Gain(100.0, false);
      REQUIRE(rig.combat.RequestActivateSpirit());
      rig.RefreshEquip();
      CHECK(rig.hero.Derived().moveSpeed > baseSpeed * 1.25);
    }
  }

  TEST_CASE("3A Elemental Surface Chemistry (Shatter / Detonate / Overload) & Explosive Tar Barrels") {
    ActionRig rig(ClassId::Mage, 909);
    REQUIRE(rig.ok);
    const Vec2 start = rig.hero.Position();
    const EntityId mob = rig.SpawnDummy(start + Vec2(1.5, 0.0), 2000.0);

    // Oil + Fire -> Detonate!
    rig.combat.PlaceElementalSurface(SurfaceKind::Oil, start + Vec2(1.5, 0.0), 2.0, 5000.0, 0.0, kHeroEntityId, "oil");
    rig.h.events.Clear();
    REQUIRE(rig.combat.TriggerSurfaceChemistry(start + Vec2(1.5, 0.0), 2.0, DamageType::Fire, 50.0, kHeroEntityId));
    const auto rxDet = DrainOf<EvElementalReaction>(rig.h.events);
    REQUIRE(rxDet.size() == 1);
    CHECK(rxDet[0].kind == ElementalReactionKind::Detonate);
    CHECK(rxDet[0].targetsHit >= 1);

    // Ice + Lightning -> Overload (with Stun)!
    rig.combat.PlaceElementalSurface(SurfaceKind::Ice, start + Vec2(1.5, 0.0), 2.0, 5000.0, 0.0, kHeroEntityId, "ice");
    rig.h.events.Clear();
    REQUIRE(rig.combat.TriggerSurfaceChemistry(start + Vec2(1.5, 0.0), 2.0, DamageType::Lightning, 50.0, kHeroEntityId));
    const auto rxOv = DrainOf<EvElementalReaction>(rig.h.events);
    REQUIRE(rxOv.size() == 1);
    CHECK(rxOv[0].kind == ElementalReactionKind::Overload);
    CHECK(rig.status.Has(mob, StatusType::Stun));

    // Explosive Tar Barrel destroyed by spatial sweep -> EvPropDestroyed{exploded=true}, NO self-double-detonate,
    // and leaves a persistent hero-faction Fire surface patch that reacts cleanly with follow-up Lightning!
    const EntityId barrel = rig.zone.SpawnDestructibleProp(DestructiblePropKind::TarBarrel, start + Vec2(1.3, 0.0), 10.0);
    const double mobHpBefore = rig.monsters.Find(mob)->hp;
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestPrimaryAttack(Vec2(1, 0), false, Vec2(), kNoEntity));
    rig.Step(25, false);
    CHECK(rig.zone.FindProp(barrel)->destroyed);
    const auto destroyed = DrainOf<EvPropDestroyed>(rig.h.events);
    REQUIRE(destroyed.size() == 1);
    CHECK(destroyed[0].exploded);
    CHECK(DrainOf<EvElementalReaction>(rig.h.events).empty());  // no bogus self-detonation!
    CHECK(rig.monsters.Find(mob)->hp < mobHpBefore);
    // Persistent hero-faction Fire surface emitted on EvHazard with sourceFaction == Hero!
    bool foundHeroFirePatch = false;
    for (const EvHazard& hz : DrainOf<EvHazard>(rig.h.events)) {
      if (hz.surface == SurfaceKind::Fire && hz.sourceFaction == Faction::Hero) foundHeroFirePatch = true;
    }
    CHECK(foundHeroFirePatch);
    // Follow-up Lightning triggers Overload on the persistent Fire surface!
    rig.h.events.Clear();
    REQUIRE(rig.combat.TriggerSurfaceChemistry(start + Vec2(1.3, 0.0), 2.0, DamageType::Lightning, 40.0, kHeroEntityId));
    CHECK(DrainOf<EvElementalReaction>(rig.h.events).size() == 1);
  }

  TEST_CASE("3A Real Phased StoryBoss: poise break during phase/arena, tether holds under heavy KB, execution preserves phase gates & AI resumes") {
    ActionRig rig(ClassId::Warrior, 950);
    REQUIRE(rig.ok);
    rig.EquipBase("w_short_sword", EquipSlot::Weapon, "sw_boss");
    // Locate the real multi-phase StoryBoss from DataStore without spelling content IDs (K1 isolation gate).
    const MonsterDef* bossDef = nullptr;
    for (const MonsterDef& md : rig.data.Monsters().defs) {
      if (md.phases.size() >= 2 && !md.abilities.empty()) {
        bossDef = &md;
        break;
      }
    }
    REQUIRE(bossDef != nullptr);
    REQUIRE(bossDef->phases.size() >= 2);

    const Vec2 dais = rig.hero.Position() + Vec2(1.4, 0.0);
    MonsterSpawnParams sp;
    sp.baseDef = bossDef;
    sp.alreadyScaled = true;
    sp.tile = RoundToTile(dais);
    sp.hasHome = true;
    sp.home = RoundToTile(dais);
    sp.role = MonsterRole::StoryBoss;
    sp.startChasing = true;
    const EntityId bossId = rig.monsters.Spawn(sp);
    REQUIRE(bossId != kNoEntity);
    rig.monsters.Find(bossId)->pos = dais;

    // 1. Cross Phase 1 threshold -> TickPhases enters Phase 1 (lighting tether / arena / summons).
    rig.monsters.Find(bossId)->hp =
        rig.monsters.Find(bossId)->maxHp * (bossDef->phases[0].hpBelowPct / 100.0) - 10.0;
    rig.h.events.Clear();
    rig.monsters.TickPhases();
    CHECK(rig.monsters.Find(bossId)->phase >= 1);
    CHECK(!DrainOf<EvMonsterPhase>(rig.h.events).empty());

    // 2. Break boss poise while in Phase 1 (always re-fetch pointer after TickPhases may spawn adds).
    rig.h.events.Clear();
    REQUIRE(rig.combat.ApplyPoiseDamage(bossId, rig.monsters.Find(bossId)->maxPoise + 10.0));
    CHECK(rig.monsters.Find(bossId)->state == MonsterState::Staggered);
    CHECK(DrainOf<EvPoiseBroken>(rig.h.events).size() == 1);

    // 3. Position HP just above Phase 2 gate and Execute boss -> Execution MUST NOT skip Phase 2 gate!
    const double p2GateHp = rig.monsters.Find(bossId)->maxHp * (bossDef->phases[1].hpBelowPct / 100.0);
    rig.monsters.Find(bossId)->hp = p2GateHp + 5.0;
    rig.h.events.Clear();
    REQUIRE(rig.combat.RequestExecute(bossId));
    CHECK(DrainOf<EvExecution>(rig.h.events).size() == 1);
    CHECK(rig.monsters.Find(bossId)->state != MonsterState::Staggered);
    rig.monsters.TickPhases();
    CHECK(rig.monsters.Find(bossId)->phase >= 2);  // Phase 2 still triggered cleanly after Execution!

    // 4. Charged heavy knockback on tethered boss -> boss knockback resistance & M1 tether BOTH hold!
    {
      MonsterInstance* boss = rig.monsters.Find(bossId);
      REQUIRE(boss != nullptr);
      boss->hasTether = true;
      boss->tetherCentre = dais;
      boss->tetherRadius = 3.0;
      boss->pos = dais + Vec2(2.85, 0.0);
    }
    rig.hero.SetPosition(dais + Vec2(1.4, 0.0));
    REQUIRE(rig.combat.RequestHeavyAttack(false, 0.0, Vec2(1, 0)));
    rig.Step(40, false);
    REQUIRE(rig.combat.RequestHeavyAttack(true, 0.0, Vec2(1, 0)));
    rig.Step(35, false);
    {
      const MonsterInstance* boss = rig.monsters.Find(bossId);
      REQUIRE(boss != nullptr);
      CHECK(Dist(boss->pos, boss->tetherCentre) <= boss->tetherRadius + 1e-6);
    }

    // 5. After stagger recovery AND after execution, boss resumes AI & moves toward the hero!
    {
      MonsterInstance* boss = rig.monsters.Find(bossId);
      REQUIRE(boss != nullptr);
      boss->phaseActionUntilMs = 0.0;
      boss->abilityRootedUntilMs = 0.0;
      boss->pos = dais;
    }
    rig.hero.SetPosition(dais + Vec2(4.0, 0.0));
    const Vec2 beforeAi = rig.monsters.Find(bossId)->pos;
    for (int i = 0; i < 30; ++i) {
      rig.h.clock.AdvanceStep();
      rig.monsters.TickAI(kSimStepMs);
    }
    CHECK(rig.monsters.Find(bossId)->IsAggro());
    CHECK(Dist(rig.monsters.Find(bossId)->pos, beforeAi) > 0.1);
  }

  TEST_CASE("3A Rank-5 Skill Morphs (Branch A/B), Respec (Token & Gold), and Save v5 Round-Trip") {
    const DataStore& data = Action3AData();
    SimConfig cfg;
    cfg.enableDebugCommands = true;
    auto sim = GameSim::Create(data, cfg);
    REQUIRE(sim != nullptr);
    REQUIRE(sim->NewGame(ClassId::Warrior, Difficulty::Normal, 777, 1));
    // Finish opening story beats so gameplay commands are completely unblocked.
    sim->Context().sys.story->FinishAllBeats();
    sim->Step();
    REQUIRE_FALSE(sim->View().inputBlocked);

    // Morph refused below rank 5.
    sim->Submit(CmdSetSkillMorph{0, 1});
    sim->Step();
    CHECK(sim->View().skills->Morph(0) == 0);

    // Grant levels (one AddExp call per level) + gold via debug commands, invest skill 0 to rank 5, set Morph Branch A.
    for (int i = 0; i < 10; ++i) {
      sim->Submit(CmdDebug{"addExp", "", 2000.0, Vec2()});
      sim->Step();
    }
    sim->Submit(CmdDebug{"addGold", "", 5000.0, Vec2()});
    sim->Step();
    for (int i = 0; i < 6; ++i) {
      sim->Submit(CmdLearnSkill{0});
      sim->Submit(CmdAllocStat{PrimaryStat::Str, 1});
      sim->Step();
    }
    REQUIRE(sim->View().skills->Level(0) >= 5);
    sim->Submit(CmdSetSkillMorph{0, static_cast<uint8_t>(SkillMorphBranch::BranchA)});
    sim->Step();
    CHECK(sim->View().skills->Morph(0) == 1);

    // Save v5 round-trip preserves activeWeaponSet, weaponSet2, and skillMorphs!
    sim->Submit(CmdSwapWeaponSet{});
    sim->Step();
    CHECK(sim->View().hero.activeWeaponSet == 1);
    const std::string savedJson = sim->SaveGame(1760000001000);
    REQUIRE_FALSE(savedJson.empty());

    SaveData parsed;
    std::string err;
    REQUIRE(ParseSave(savedJson, parsed, &err, &data) == SaveError::None);
    CHECK(parsed.version == 6);
    CHECK(parsed.activeWeaponSet == 1);
    CHECK_FALSE(parsed.skillMorphs.empty());

    auto sim2 = GameSim::Create(data, SimConfig{});
    REQUIRE(sim2->LoadGame(savedJson, &err) == SaveError::None);
    CHECK(sim2->View().hero.activeWeaponSet == 1);
    CHECK(sim2->View().skills->Morph(0) == 1);

    // Respec spends gold, refunds allocated stats & skill levels, and clears morphs cleanly!
    const int64_t goldBefore = sim2->View().hero.gold;
    const int32_t freeStatBefore = sim2->View().hero.freeStatPoints;
    const int32_t freeSkillBefore = sim2->View().hero.freeSkillPoints;
    sim2->Submit(CmdRespec{true, true});
    sim2->Step();
    CHECK(sim2->View().hero.gold < goldBefore);
    CHECK(sim2->View().hero.freeStatPoints > freeStatBefore);
    CHECK(sim2->View().hero.freeSkillPoints > freeSkillBefore);
    CHECK(sim2->View().skills->Morph(0) == 0);
  }

  TEST_CASE("ARPG Feel: prevPos 120Hz stability, non-intrusive auto-combat, cursor-aimed RMB skill & save compat") {
    const DataStore& data = Action3AData();
    SimConfig cfg;
    cfg.responsiveDirectMove = true;
    cfg.autoCombatNeverChase = true;
    cfg.cursorPriorityCasting = true;
    auto sim = GameSim::Create(data, cfg);
    REQUIRE(sim != nullptr);
    REQUIRE(sim->NewGame(ClassId::Mage, Difficulty::Normal, 8842));
    sim->Context().sys.story->FinishAllBeats();
    sim->Step();

    // 1. Default RMB skill bound on new game (Mage -> fireball) and exposed in Snapshot.
    CHECK(sim->View().hero.rmbSkill.skillIndex >= 0);
    CHECK(sim->View().hero.rmbSkill.skillId == "fireball");

    // 2. 120Hz 0-step render frames NEVER overwrite hero.prevPos (eliminates 9:1 sawtooth stutter).
    sim->Submit(CmdSetMoveInput{Vec2(1, 0), false});
    const int32_t steps1 = sim->Frame(17.0);  // 1 sim step
    REQUIRE(steps1 >= 1);
    const Vec2 posAfterStep = sim->View().hero.pos;
    const Vec2 prevAfterStep = sim->View().hero.prevPos;
    CHECK(DistSq(posAfterStep, prevAfterStep) > 1e-8);
    const int32_t steps0 = sim->Frame(4.0);  // 0 sim steps (120Hz intermediate frame)
    CHECK(steps0 == 0);
    CHECK(sim->View().hero.pos == posAfterStep);
    CHECK(sim->View().hero.prevPos == prevAfterStep);  // prevPos MUST stay intact!

    // 3. RMB skill binding, swap, clear, and save/load round-trip.
    const int32_t iceArrow = sim->View().skills->IndexOf("ice_arrow");
    REQUIRE(iceArrow >= 0);
    sim->Submit(CmdSetHotbar{SkillBook::kRmbSlot, iceArrow});
    sim->Step();
    CHECK(sim->View().hero.rmbSkill.skillId == "ice_arrow");
    const std::string json = sim->SaveGame(1760000002000);
    REQUIRE_FALSE(json.empty());
    std::string err;
    auto sim2 = GameSim::Create(data, cfg);
    REQUIRE(sim2->LoadGame(json, &err) == SaveError::None);
    CHECK(sim2->View().hero.rmbSkill.skillId == "ice_arrow");

    // Clear RMB slot and confirm empty slot persists across save/load.
    sim2->Submit(CmdSetHotbar{SkillBook::kRmbSlot, -1});
    sim2->Step();
    CHECK(sim2->View().hero.rmbSkill.skillIndex == -1);
    const std::string jsonCleared = sim2->SaveGame(1760000003000);
    auto sim3 = GameSim::Create(data, cfg);
    REQUIRE(sim3->LoadGame(jsonCleared, &err) == SaveError::None);
    CHECK(sim3->View().hero.rmbSkill.skillIndex == -1);

    // 4. Non-intrusive auto-combat NEVER chases out-of-range monsters.
    ActionRig arig(ClassId::Warrior, 901);
    REQUIRE(arig.ok);
    arig.h.config.autoCombatNeverChase = true;
    arig.h.config.responsiveDirectMove = true;
    const Vec2 origin = arig.hero.Position();
    const EntityId farMob = arig.SpawnDummy(origin + Vec2(5.5, 0.0), 1000.0);
    REQUIRE(farMob != kNoEntity);
    arig.hero.autoCombat = true;
    arig.Step(60, false);  // 1 full second with AUTO ON and mob 5.5 tiles away
    CHECK(DistSq(arig.hero.Position(), origin) < 1e-6);  // stood ground, NEVER walked toward mob!
    CHECK_FALSE(arig.locomotion.IsApproaching());

    // 5. Cursor-priority casting: free-aimed Fireball flies toward cursor & collides spatially along flight path!
    ActionRig mrig(ClassId::Mage, 902);
    REQUIRE(mrig.ok);
    mrig.h.config.cursorPriorityCasting = true;
    const Vec2 mStart = mrig.hero.Position();
    const EntityId staleLock = mrig.SpawnDummy(mStart + Vec2(0.0, 5.0), 1000.0);
    const EntityId inLineMob = mrig.SpawnDummy(mStart + Vec2(4.0, 0.0), 1000.0);
    REQUIRE(staleLock != kNoEntity);
    REQUIRE(inLineMob != kNoEntity);
    mrig.combat.SetAttackTarget(staleLock, false);  // stale lock is to the South
    SkillAim cursorEast;
    cursorEast.hasPoint = true;
    cursorEast.point = mStart + Vec2(6.0, 0.0);  // player aims East past inLineMob
    const double eastHpBefore = mrig.monsters.Find(inLineMob)->hp;
    const double staleHpBefore = mrig.monsters.Find(staleLock)->hp;
    REQUIRE(mrig.combat.RequestSkillSlot(SkillBook::kRmbSlot, cursorEast) == SkillRequestResult::Executed);
    mrig.Step(45, false);
    CHECK(mrig.monsters.Find(inLineMob)->hp < eastHpBefore);  // free-aimed RMB fireball hit monster in cursor path!
    CHECK(mrig.monsters.Find(staleLock)->hp == doctest::Approx(staleHpBefore));  // did NOT snap onto stale lock!
  }

  TEST_CASE("unified priority action input buffer: dodge > skill > primary and roll recovery cancel") {
    // 1. Pure arbitration & recovery-cancel rules.
    CHECK(SelectHighestPriorityBufferedAction(true, true, true) == BufferedActionKind::Dodge);
    CHECK(SelectHighestPriorityBufferedAction(false, true, true) == BufferedActionKind::Skill);
    CHECK(SelectHighestPriorityBufferedAction(false, false, true) == BufferedActionKind::Primary);
    CHECK(SelectHighestPriorityBufferedAction(false, false, false) == BufferedActionKind::None);
    CHECK_FALSE(IsInRecoveryCancelWindow(150.0, 250.0, 0.70));
    CHECK(IsInRecoveryCancelWindow(175.0, 250.0, 0.70));
    CHECK(IsInRecoveryCancelWindow(250.0, 250.0, 0.70));

    // 2. Dodge buffered within 160 ms of cooldown completion fires automatically on exact ready tick and beats primary.
    ActionRig rig(ClassId::Warrior, 910);
    REQUIRE(rig.ok);
    const Vec2 dirEast(1.0, 0.0);
    REQUIRE(rig.combat.RequestDodge(dirEast));
    const double cdMs = rig.combat.Dodge().CooldownMs();
    // Advance to 80 ms before dodge cooldown finishes (well inside 160 ms buffer window).
    const int stepsToWindow = static_cast<int>(std::floor((cdMs - 80.0) / kSimStepMs));
    rig.Step(stepsToWindow, true);
    CHECK(rig.combat.Dodge().CooldownRemainingMs(rig.h.clock.NowMs()) <= 100.0);
    CHECK(rig.combat.Dodge().CooldownRemainingMs(rig.h.clock.NowMs()) > 0.0);

    // Queue primary attack first (during active cooldown or normal), then press Dodge slightly before cooldown expires.
    rig.combat.RequestPrimaryAttack(dirEast, false, Vec2{}, kNoEntity);
    rig.combat.RequestPrimaryAttack(dirEast, false, Vec2{}, kNoEntity);  // buffered primary
    CHECK_FALSE(rig.combat.RequestDodge(dirEast));                        // buffered dodge (clears lower-priority primary)
    CHECK(rig.combat.PendingDodgeBuffer().HasPending());
    CHECK_FALSE(rig.combat.ActionState().bufferedPrimary);

    // Step across the cooldown boundary: buffered dodge fires automatically!
    rig.h.events.Clear();
    rig.Step(10, false);
    const auto dodges = DrainOf<EvDodgeStarted>(rig.h.events);
    CHECK(dodges.size() == 1);
    CHECK_FALSE(rig.combat.PendingDodgeBuffer().HasPending());

    // 3. Roll recovery cancel: pressing primary attack at >= 70% of dodge roll duration cancels tail into attack!
    ActionRig rrig(ClassId::Warrior, 911);
    REQUIRE(rrig.ok);
    REQUIRE(rrig.combat.RequestDodge(Vec2(1.0, 0.0)));
    const double rollDurMs = rrig.data.Combat().action3a.dodgeRoll.durationMs;
    const int stepsToRecovery = static_cast<int>(std::ceil((rollDurMs * 0.75) / kSimStepMs));
    rrig.Step(stepsToRecovery, true);
    CHECK(rrig.locomotion.IsRolling());
    CHECK(rrig.combat.RequestPrimaryAttack(Vec2(1.0, 0.0), false, Vec2{}, kNoEntity));
    CHECK_FALSE(rrig.locomotion.IsRolling());

    // 4. Freeze clears pending dodge buffer (D13 F1 invariant).
    ActionRig frig(ClassId::Warrior, 912);
    REQUIRE(frig.ok);
    REQUIRE(frig.combat.RequestDodge(Vec2(1.0, 0.0)));
    frig.Step(stepsToWindow, true);
    CHECK_FALSE(frig.combat.RequestDodge(Vec2(1.0, 0.0)));
    CHECK(frig.combat.PendingDodgeBuffer().HasPending());
    frig.combat.OnFreezeBegin(false);
    CHECK_FALSE(frig.combat.PendingDodgeBuffer().HasPending());
  }
}

}  // namespace abyss
