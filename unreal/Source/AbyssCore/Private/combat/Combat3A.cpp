// 3A Action-RPG CombatSystem implementation (Wave 1): spatial sweeps, 3-hit combos, ranged basic projectiles,
// Timed Parry / Deflect, Charged Heavy / Shield Guard, Velocity Dodge-Roll + Perfect-Dodge Bullet-Time, Poise/Stagger
// & Visceral Executions, Knockback + Wall-Slam + Soft-Body Separation, Active Class Awakenings, Elemental Surface
// Chemistry & Tar Barrels, Rank-5 Skill Morphs & Respec.
#include "abyss/base/Platform.h"

#include "abyss/combat/Combat.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "abyss/audio/Audio.h"
#include "abyss/base/I18n.h"
#include "abyss/base/Math.h"
#include "abyss/base/StrUtil.h"
#include "abyss/combat/ActionCombat.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/hero/Rewards.h"
#include "abyss/items/Inventory.h"
#include "abyss/monsters/MonsterAI.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/monsters/Packs.h"
#include "abyss/sim/SimContext.h"
#include "abyss/world/BreachIncursion.h"
#include "abyss/world/Labyrinth.h"
#include "abyss/world/Locomotion.h"
#include "abyss/world/Zone.h"

namespace abyss {

namespace {

constexpr double kCombat3APi = 3.14159265358979323846;

Vec2 SafeNormDir(Vec2 v, Vec2 fallback) {
  const double len = v.Length();
  if (len > 1e-9) return v / len;
  const double flen = fallback.Length();
  return flen > 1e-9 ? fallback / flen : Vec2(1.0, 0.0);
}

Vec2 RotateDir(Vec2 dir, double deg) {
  const double rad = deg * kCombat3APi / 180.0;
  const double c = std::cos(rad);
  const double s = std::sin(rad);
  return Vec2(dir.x * c - dir.y * s, dir.x * s + dir.y * c);
}

const ItemBaseDef* ActiveWeaponBase(const SimContext& ctx) {
  if (ctx.sys.inventory == nullptr) return nullptr;
  const ItemInstance* w = ctx.sys.inventory->Items().Equipped(EquipSlot::Weapon);
  return w != nullptr ? ctx.data.Items().FindBase(w->baseId) : nullptr;
}

AnimAction ComboAnimAction(int32_t step) {
  if (step == 1) return AnimAction::Attack02;
  if (step >= 2) return AnimAction::Attack03;
  return AnimAction::Attack;
}

const char* ComboAnimClip(int32_t step) {
  if (step == 1) return "Attack02";
  if (step >= 2) return "Attack03";
  return "Attack01";
}

}  // namespace

void CombatSystem::CancelPendingHeroAttack() {
  if (action_.pendingAttackTimer != kNoTimer) {
    ctx_.timers.Cancel(action_.pendingAttackTimer);
    action_.pendingAttackTimer = kNoTimer;
  }
  action_.pendingHeavy = false;
  action_.pendingLockedTarget = kNoEntity;
}

void CombatSystem::OnWeaponSetSwapped() {
  CancelPendingHeroAttack();
  action_.heavyCharging = false;
  action_.shieldGuarding = false;
  action_.ClearPrimaryBuffer();
  if (ctx_.sys.hero != nullptr) {
    ctx_.sys.hero->Buffs().RemoveTag(BuffTag::ShieldGuard);
    // Wave 2 Boon: breach_swap_strike -> weapon swap grants guaranteed crit + 35%/55%/75% dmg next hit within 3s.
    if (ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->BoonRank("breach_swap_strike") > 0) {
      ActiveBuff b;
      b.stat = BuffStat::SwapStrike;
      b.value = ctx_.sys.labyrinth->BoonValue("breach_swap_strike");
      b.durationMs = ctx_.sys.labyrinth->BoonSecondary("breach_swap_strike");
      b.startMs = ctx_.Now();
      b.tag = BuffTag::SwapStrike;
      b.source = kHeroEntityId;
      ctx_.sys.hero->Buffs().RefreshTagged(b);
    }
  }
}

bool CombatSystem::HasEquippedLegendary(std::string_view legendaryId) const {
  if (ctx_.sys.inventory == nullptr || legendaryId.empty()) return false;
  for (const std::optional<ItemInstance>& slot : ctx_.sys.inventory->Items().Equipment()) {
    if (slot.has_value() && slot->legendaryId == legendaryId) return true;
  }
  return false;
}

void CombatSystem::FireUniqueEmberbrandWave(Vec2 origin, Vec2 aimDir) {
  if (action_.procGuard || !HeroAlive()) return;
  action_.procGuard = true;
  const Hero& hero = *ctx_.sys.hero;
  const Vec2 dir = SafeNormDir(aimDir, hero.Facing());
  const double range = 4.2;
  const double arcDeg = 90.0;
  const double dmg = (std::max)(15.0, std::floor(hero.Derived().baseDamage * 1.35));
  int32_t hitCount = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(origin, range + 0.6, nearby);
    std::vector<SpatialTarget> cands;
    for (EntityId id : nearby) {
      if (const MonsterInstance* m = ctx_.sys.monsters->Find(id); m != nullptr && m->IsAlive()) {
        cands.push_back(SpatialTarget{id, m->pos, 0.4});
      }
    }
    for (EntityId mid : SweepArc(origin, dir, range, arcDeg, cands)) {
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = origin;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Fire;
      req.skillId = "emberbrand_wave";
      req.impactColor = 0xff6b2b;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyPoiseDamage(mid, 18.0);
      ++hitCount;
    }
  }
  const Vec2 patchPos = origin + dir * 2.2;
  TriggerSurfaceChemistry(patchPos, 2.4, DamageType::Fire, dmg, kHeroEntityId);
  PlaceElementalSurface(SurfaceKind::Fire, patchPos, 2.4, 5000.0, (std::max)(8.0, std::floor(dmg * 0.25)),
                        kHeroEntityId, "emberbrand_wave");
  ctx_.events.Emit(EvUniqueProc{kHeroEntityId, "leg_valdras_emberbrand", "emberbrand_wave", origin, dir, range,
                                0xff6b2b, dmg, hitCount});
  action_.procGuard = false;
}

void CombatSystem::FireUniqueOathCounter(Vec2 origin) {
  if (action_.procGuard || !HeroAlive()) return;
  action_.procGuard = true;
  const Hero& hero = *ctx_.sys.hero;
  const double radius = 3.2;
  const double weaponPlusDef = hero.Derived().baseDamage + hero.Derived().defense + ctx_.equip.Get(Stat::Damage);
  const double dmg = (std::max)(18.0, std::floor(weaponPlusDef * 1.8));
  int32_t hitCount = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(origin, radius, nearby);
    for (EntityId mid : nearby) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
      if (m == nullptr || !m->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = origin;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Fire;
      req.skillId = "oath_counter";
      req.impactColor = 0xff9438;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyPoiseDamage(mid, 24.0);
      ++hitCount;
    }
  }
  PlaceElementalSurface(SurfaceKind::Fire, origin, 2.8, 4000.0, (std::max)(6.0, std::floor(dmg * 0.2)), kHeroEntityId,
                        "oath_counter");
  ctx_.events.Emit(EvUniqueProc{kHeroEntityId, "leg_valdras_oathshield", "oath_counter", origin, hero.Facing(), radius,
                                0xff9438, dmg, hitCount});
  action_.procGuard = false;
}

void CombatSystem::FireUniqueBellTollEcho(Vec2 center) {
  if (action_.procGuard || !HeroAlive()) return;
  action_.procGuard = true;
  const Hero& hero = *ctx_.sys.hero;
  const double radius = 3.5;
  const double dmg = (std::max)(14.0, std::floor(hero.Derived().baseDamage * 1.2));
  int32_t hitCount = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(center, radius, nearby);
    for (EntityId mid : nearby) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
      if (m == nullptr || !m->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = center;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Arcane;
      req.skillId = "bell_toll_echo";
      req.impactColor = 0x9b59ff;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyStatus(mid, StatusType::Slow, 30.0, 3000.0, kHeroEntityId);
      ++hitCount;
    }
  }
  // Triggers Overload on Electrified surfaces!
  bool hasElectrified = false;
  for (const HazardEntry& h : hazards_.Entries()) {
    if (h.surface == SurfaceKind::Electrified && Dist(center, h.origin) <= (h.shape.radius + radius)) {
      hasElectrified = true;
      break;
    }
  }
  if (hasElectrified) {
    TriggerSurfaceChemistry(center, radius, DamageType::Fire, dmg, kHeroEntityId);
  }
  ctx_.events.Emit(EvUniqueProc{kHeroEntityId, "leg_corpseherd_bell", "bell_toll_echo", center, hero.Facing(), radius,
                                0x9b59ff, dmg, hitCount});
  action_.procGuard = false;
}

void CombatSystem::FireUniqueGraveCleave(Vec2 center) {
  if (action_.procGuard || !HeroAlive()) return;
  action_.procGuard = true;
  const Hero& hero = *ctx_.sys.hero;
  const double radius = 3.0;
  const double dmg = (std::max)(18.0, std::floor(hero.Derived().baseDamage * 1.5));
  const double poiseDmg = 45.0;  // +50% poise break AoE fracture
  int32_t hitCount = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(center, radius, nearby);
    for (EntityId mid : nearby) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
      if (m == nullptr || !m->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = center;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Physical;
      req.skillId = "grave_cleave";
      req.impactColor = 0xc8a46e;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyPoiseDamage(mid, poiseDmg);
      ++hitCount;
    }
  }
  ctx_.events.Emit(EvUniqueProc{kHeroEntityId, "leg_pitwarden_spade", "grave_cleave", center, hero.Facing(), radius,
                                0xc8a46e, dmg, hitCount});
  action_.procGuard = false;
}

void CombatSystem::FireUniqueAbyssVolley(Vec2 origin, Vec2 aimDir) {
  if (action_.procGuard || !HeroAlive() || ctx_.sys.projectiles == nullptr) return;
  action_.procGuard = true;
  const Hero& hero = *ctx_.sys.hero;
  const Vec2 baseDir = SafeNormDir(aimDir, hero.Facing());
  const double range = 10.0;
  const double travelMs = 520.0;
  static constexpr std::array<double, 3> kAngles = {-14.0, 0.0, 14.0};
  for (double deg : kAngles) {
    const Vec2 udir = SafeNormDir(RotateDir(baseDir, deg), baseDir);
    ProjectileSpec p;
    p.kind = ProjectileKind::HeroBasic;
    p.source = kHeroEntityId;
    p.target = kNoEntity;
    p.from = origin;
    p.to = origin + udir * range;
    p.travelMs = travelMs;
    p.vfxId = "abyss_volley";
    p.color = 0xa855f7;
    p.dir = udir;
    p.damageMul = 0.95;
    p.poiseMul = 1.0;
    p.radius = 0.45;
    p.piercing = true;
    p.damageType = DamageType::Arcane;
    ctx_.sys.projectiles->Launch(p);
  }
  const double estDmg = (std::max)(12.0, std::floor(hero.Derived().baseDamage * 0.95));
  ctx_.events.Emit(EvUniqueProc{kHeroEntityId, "leg_warden_abyssbow", "abyss_volley", origin, baseDir, range, 0xa855f7,
                                estDmg, 3});
  action_.procGuard = false;
}

bool CombatSystem::FireUniqueAshPhoenixPulse(bool fatalDefiance) {
  if (action_.procGuard || ctx_.sys.hero == nullptr) return false;
  Hero& hero = *ctx_.sys.hero;
  const double now = ctx_.Now();
  if (fatalDefiance) {
    if (now < action_.ashPhoenixReadyAtMs) return false;
    action_.ashPhoenixReadyAtMs = now + 60000.0;
  }
  action_.procGuard = true;
  const Vec2 origin = hero.Position();
  const double healAmt = (std::max)(1.0, std::floor(hero.MaxHp() * 0.25));
  if (fatalDefiance) {
    hero.SetHp(healAmt);
  } else {
    hero.Heal(healAmt);
  }
  dodge_.Reset();

  const double radius = 4.0;
  const double dmg = (std::max)(22.0, std::floor(hero.Derived().baseDamage * 2.0));
  int32_t hitCount = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(origin, radius, nearby);
    for (EntityId mid : nearby) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
      if (m == nullptr || !m->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.isCrit = true;
      req.hasFrom = true;
      req.from = origin;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Fire;
      req.skillId = "ash_phoenix_pulse";
      req.impactColor = 0xffd166;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyPoiseDamage(mid, 30.0);
      ++hitCount;
    }
  }
  ctx_.events.Emit(EvUniqueProc{kHeroEntityId, "leg_warden_ashring", "ash_phoenix_pulse", origin, hero.Facing(), radius,
                                0xffd166, dmg, hitCount});
  EvFloatingText ft;
  ft.kind = FloatingTextKind::Heal;
  ft.anchor = kHeroEntityId;
  ft.pos = origin;
  ft.value = healAmt;
  ctx_.events.Emit(ft);
  action_.procGuard = false;
  return true;
}

void CombatSystem::FireUniqueEclipseHowl(Vec2 center) {
  if (action_.procGuard || !HeroAlive()) return;
  action_.procGuard = true;
  Hero& hero = *ctx_.sys.hero;
  const double now = ctx_.Now();
  const double radius = 4.0;
  const double dmg = (std::max)(20.0, std::floor(hero.Derived().baseDamage * 1.45));
  int32_t hitCount = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(center, radius, nearby);
    for (EntityId mid : nearby) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
      if (m == nullptr || !m->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = center;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Arcane;
      req.skillId = "eclipse_howl";
      req.impactColor = 0x9fe0c8;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyPoiseDamage(mid, 24.0);
      ++hitCount;
    }
  }
  ActiveBuff aspdBuff;
  aspdBuff.stat = BuffStat::AttackSpeed;
  aspdBuff.value = 0.25;
  aspdBuff.durationMs = 5000.0;
  aspdBuff.startMs = now;
  aspdBuff.tag = BuffTag::EclipseHowlAspd;
  aspdBuff.source = kHeroEntityId;
  hero.Buffs().RefreshTagged(aspdBuff);

  ActiveBuff moveBuff;
  moveBuff.stat = BuffStat::MoveSpeed;
  moveBuff.value = 0.25;
  moveBuff.durationMs = 5000.0;
  moveBuff.startMs = now;
  moveBuff.tag = BuffTag::EclipseHowlMove;
  moveBuff.source = kHeroEntityId;
  hero.Buffs().RefreshTagged(moveBuff);

  ctx_.events.Emit(EvUniqueProc{kHeroEntityId, "leg_volgan_moonfang", "eclipse_howl", center, hero.Facing(), radius,
                                0x9fe0c8, dmg, hitCount});
  action_.procGuard = false;
}

void CombatSystem::FireUniqueCantorChoirRing(Vec2 origin) {
  if (action_.procGuard || !HeroAlive()) return;
  action_.procGuard = true;
  const Hero& hero = *ctx_.sys.hero;
  const double radius = 4.0;
  const double dmg = (std::max)(16.0, std::floor(hero.Derived().baseDamage * 1.30));
  int32_t hitCount = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(origin, radius, nearby);
    for (EntityId mid : nearby) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
      if (m == nullptr || !m->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = origin;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Arcane;
      req.skillId = "cantor_choir_ring";
      req.impactColor = 0x7fdcc0;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyStatus(mid, StatusType::Slow, 35.0, 3500.0, kHeroEntityId);
      ApplyPoiseDamage(mid, 16.0);
      ++hitCount;
    }
  }
  ctx_.events.Emit(EvUniqueProc{kHeroEntityId, "leg_cantor_lantern", "cantor_choir_ring", origin, hero.Facing(), radius,
                                0x7fdcc0, dmg, hitCount});
  action_.procGuard = false;
}

void CombatSystem::OnParryTriggered(EntityId /*attacker*/, Vec2 dir) {
  if (!HeroAlive()) return;
  const Hero& hero = *ctx_.sys.hero;
  const Vec2 origin = hero.Position();
  const Vec2 aimDir = SafeNormDir(dir, hero.Facing());
  const LabyrinthSystem* lab = ctx_.sys.labyrinth;

  // Wave 2 Boon: ember_parry_nova -> 3.2+t fire nova + burning surface.
  if (lab != nullptr && lab->BoonRank("ember_parry_nova") > 0) {
    const double mult = lab->BoonValue("ember_parry_nova");
    const double radius = lab->BoonSecondary("ember_parry_nova");
    const double dmg = (std::max)(16.0, std::floor(hero.Derived().baseDamage * mult));
    if (ctx_.sys.monsters != nullptr) {
      std::vector<EntityId> nearby;
      ctx_.sys.monsters->QueryAlive(origin, radius, nearby);
      for (EntityId mid : nearby) {
        const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
        if (m == nullptr || !m->IsAlive()) continue;
        MonsterHitRequest req;
        req.monster = mid;
        req.amount = dmg;
        req.hasFrom = true;
        req.from = origin;
        req.attacker = kHeroEntityId;
        req.source = KillSource::HeroSkill;
        req.element = DamageType::Fire;
        req.skillId = "ember_parry_nova";
        req.impactColor = 0xff6b2b;
        req.impactBurst = true;
        DamageMonster(req);
      }
    }
    PlaceElementalSurface(SurfaceKind::Fire, origin, radius, 5000.0, (std::max)(8.0, std::floor(dmg * 0.25)),
                          kHeroEntityId, "ember_parry_nova");
  }

  // Wave 2 Boon: frost_parry_lance -> fires 3/4/5 piercing ice lances in a fan.
  if (lab != nullptr && lab->BoonRank("frost_parry_lance") > 0 && ctx_.sys.projectiles != nullptr) {
    const int32_t count = (std::max)(3, static_cast<int32_t>(std::round(lab->BoonValue("frost_parry_lance"))));
    const double dmgMul = lab->BoonSecondary("frost_parry_lance");
    const double spread = 28.0;
    const double stepDeg = count > 1 ? spread / static_cast<double>(count - 1) : 0.0;
    const double startDeg = -spread * 0.5;
    for (int32_t i = 0; i < count; ++i) {
      const Vec2 udir = SafeNormDir(RotateDir(aimDir, startDeg + stepDeg * static_cast<double>(i)), aimDir);
      ProjectileSpec p;
      p.kind = ProjectileKind::HeroBasic;
      p.source = kHeroEntityId;
      p.target = kNoEntity;
      p.from = origin;
      p.to = origin + udir * 9.5;
      p.travelMs = 460.0;
      p.vfxId = "frost_parry_lance";
      p.color = 0x7dd3fc;
      p.dir = udir;
      p.damageMul = dmgMul;
      p.poiseMul = 0.85;
      p.radius = 0.42;
      p.piercing = true;
      p.damageType = DamageType::Ice;
      ctx_.sys.projectiles->Launch(p);
    }
  }

  // Wave 2 Boss Unique: leg_valdras_oathshield (oath_counter) on Timed Parry.
  if (HasEquippedLegendary("leg_valdras_oathshield")) {
    FireUniqueOathCounter(origin);
  }
  // Wave 4 Boss Unique: leg_cantor_lantern (cantor_choir_ring) on Timed Parry.
  if (HasEquippedLegendary("leg_cantor_lantern")) {
    FireUniqueCantorChoirRing(origin);
  }
}

void CombatSystem::OnShieldBlockTriggered(EntityId /*attacker*/) {
  if (!HeroAlive()) return;
  if (HasEquippedLegendary("leg_valdras_oathshield")) {
    FireUniqueOathCounter(ctx_.sys.hero->Position());
  }
}

void CombatSystem::OnPerfectDodgeTriggered(EntityId /*attacker*/) {
  if (!HeroAlive()) return;
  const Hero& hero = *ctx_.sys.hero;
  const Vec2 origin = hero.Position();
  const LabyrinthSystem* lab = ctx_.sys.labyrinth;

  // Wave 2 Boon: frost_dodge_shatter -> perfect dodge erupts 1.8s+ freeze nova.
  if (lab != nullptr && lab->BoonRank("frost_dodge_shatter") > 0 && ctx_.sys.monsters != nullptr) {
    const double freezeMs = lab->BoonValue("frost_dodge_shatter");
    const double radius = lab->BoonSecondary("frost_dodge_shatter");
    const double dmg = (std::max)(10.0, std::floor(hero.Derived().baseDamage * 0.8));
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(origin, radius, nearby);
    for (EntityId mid : nearby) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
      if (m == nullptr || !m->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.hasFrom = true;
      req.from = origin;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Ice;
      req.skillId = "frost_dodge_shatter";
      req.impactColor = 0x7dd3fc;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyStatus(mid, StatusType::Freeze, 1.0, freezeMs, kHeroEntityId);
    }
  }

  // Wave 2 Boss Unique: leg_warden_abyssbow (abyss_volley) on Perfect Dodge.
  if (HasEquippedLegendary("leg_warden_abyssbow")) {
    FireUniqueAbyssVolley(origin, hero.Facing());
  }
}

EntityId CombatSystem::FindExecutableTarget() const {
  if (!HeroAlive() || ctx_.sys.monsters == nullptr) return kNoEntity;
  const double range = ctx_.data.Combat().action3a.poise.executionRangeTiles;
  const Vec2 heroPos = ctx_.sys.hero->Position();
  std::vector<EntityId> nearby;
  ctx_.sys.monsters->QueryAlive(heroPos, range + 0.5, nearby);
  EntityId best = kNoEntity;
  double bestSq = range * range + 1e-9;
  for (EntityId id : nearby) {
    const MonsterInstance* m = ctx_.sys.monsters->Find(id);
    if (m == nullptr || !m->IsAlive() || m->state != MonsterState::Staggered) continue;
    const double dSq = DistSq(heroPos, m->pos);
    if (dSq <= bestSq) {
      bestSq = dSq;
      best = id;
    }
  }
  return best;
}

bool CombatSystem::RequestPrimaryAttack(Vec2 aimDir, bool hasPoint, Vec2 point, EntityId hoverTarget) {
  if (!HeroAlive() || ctx_.session.transitioning || HeroImmobilized()) return false;
  HeroLocomotion* loco = ctx_.sys.locomotion;
  if (loco != nullptr && loco->IsDashing()) return false;

  Hero& hero = *ctx_.sys.hero;
  const double now = ctx_.Now();
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;

  // Smart visceral execution: if a staggered monster is hovered or within execution range, execute it immediately!
  if (!(loco != nullptr && loco->IsRolling())) {
    if (hoverTarget != kNoEntity && ctx_.sys.monsters != nullptr) {
      const MonsterInstance* hm = ctx_.sys.monsters->Find(hoverTarget);
      if (hm != nullptr && hm->IsAlive() && hm->state == MonsterState::Staggered &&
          Dist(hero.Position(), hm->pos) <= c3a.poise.executionRangeTiles + 1e-6) {
        action_.ClearPrimaryBuffer();
        return RequestExecute(hoverTarget);
      }
    }
    const EntityId execTarget = FindExecutableTarget();
    if (execTarget != kNoEntity) {
      action_.ClearPrimaryBuffer();
      return RequestExecute(execTarget);
    }
  }

  // Drop guard / heavy charge when starting a primary combo swing.
  action_.heavyCharging = false;
  action_.shieldGuarding = false;
  hero.Buffs().RemoveTag(BuffTag::ShieldGuard);

  const HeroDerived& d = hero.Derived();
  const bool rolling = loco != nullptr && loco->IsRolling();
  const bool rollRecoveryCancel =
      rolling && IsInRecoveryCancelWindow(now - action_.rollStartMs, c3a.dodgeRoll.durationMs, 0.70);
  const bool onCooldown = hero.lastAttackMs != 0 && now - hero.lastAttackMs + 1e-6 < d.attackSpeedMs;
  if ((rolling && !rollRecoveryCancel) || onCooldown) {
    // 200 ms primary combo input buffer so early LMB clicks during swing recovery or roll chain smoothly!
    action_.bufferedPrimary = true;
    action_.bufferedPrimaryUntilMs = now + 200.0;
    action_.bufferedPrimaryAimDir = aimDir;
    action_.bufferedPrimaryHasPoint = hasPoint;
    action_.bufferedPrimaryPoint = point;
    action_.bufferedPrimaryHover = hoverTarget;
    return false;
  }
  if (rollRecoveryCancel && loco != nullptr) {
    loco->CancelRoll();
  }
  action_.ClearPrimaryBuffer();

  // Resolve free-aim direction: aimDir > (point - hero) > (hoverTarget - hero) > facing.
  Vec2 dir = aimDir;
  if (dir.LengthSq() <= 1e-12 && hasPoint) dir = point - hero.Position();
  if (dir.LengthSq() <= 1e-12 && hoverTarget != kNoEntity && ctx_.sys.monsters != nullptr) {
    if (const MonsterInstance* hm = ctx_.sys.monsters->Find(hoverTarget); hm != nullptr && hm->IsAlive()) {
      dir = hm->pos - hero.Position();
    }
  }
  dir = SafeNormDir(dir, hero.Facing());
  hero.SetFacing(dir);

  // Advance 3-hit combo chain (Attack01 -> Attack02 -> Attack03) within comboChainWindowMs (1650 ms).
  if (now > action_.comboResetAtMs) action_.comboStep = 0;
  const int32_t step = action_.comboStep;
  action_.comboStep = (step + 1) % 3;
  action_.comboResetAtMs = now + c3a.comboChainWindowMs;
  hero.lastAttackMs = now;

  const WeaponArchetypeDef& arch = ResolveWeaponArchetype(c3a, ActiveWeaponBase(ctx_));
  if (!arch.ranged && loco != nullptr) {
    const double lunge = arch.lungeTiles > 0.0 ? arch.lungeTiles : c3a.meleeLungeTiles;
    loco->ApplyMicroLunge(dir, lunge);
  }

  const AnimTimingTable& at = ctx_.data.Combat().anim;
  const std::string art = HeroArtGameId(ctx_.data.Assets(), hero.Class());
  // M2: Play dedicated Riposte animation when consuming a Parry/Perfect-Dodge Riposte buff!
  const bool isRiposte = hero.Buffs().Has(BuffStat::Riposte);
  const char* clipName = isRiposte ? "Riposte" : ComboAnimClip(step);
  const ActionTiming timing = ComputeAttackTiming(at, ctx_.data.Assets(), art, HeroRig(hero.Class()), d.attackSpeedMs,
                                                  clipName);

  EvPlayAnim anim;
  anim.entity = kHeroEntityId;
  anim.action = isRiposte ? AnimAction::Riposte : ComboAnimAction(step);
  anim.clip = clipName;
  anim.startMs = now;
  anim.contactMs = timing.contactMs;
  anim.windupMs = 0;
  anim.durationMs = timing.durationMs;
  anim.playRate = timing.playRate;
  anim.hasFaceTarget = true;
  anim.faceTarget = hero.Position() + dir * 2.0;
  ctx_.events.Emit(anim);

  CancelPendingHeroAttack();
  action_.pendingAimDir = dir;
  action_.pendingComboStep = step;
  action_.pendingHeavy = false;
  action_.pendingHeavyChargeMs = 0.0;
  action_.pendingLockedTarget = hoverTarget;
  action_.pendingAttackTimer = ctx_.timers.Schedule(
      now + timing.contactMs, TimerOwner::Combat, static_cast<uint16_t>(CombatTimerKind::SpatialAttackContact),
      kHeroEntityId);
  return true;
}

bool CombatSystem::RequestParry(Vec2 aimDir) {
  if (!HeroAlive() || ctx_.session.transitioning || HeroImmobilized()) return false;
  const double now = ctx_.Now();
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  if (now < action_.parryCooldownUntilMs) return false;

  Hero& hero = *ctx_.sys.hero;
  const Vec2 dir = SafeNormDir(aimDir, hero.Facing());
  hero.SetFacing(dir);
  CancelPendingHeroAttack();
  action_.heavyCharging = false;
  action_.shieldGuarding = false;
  hero.Buffs().RemoveTag(BuffTag::ShieldGuard);

  action_.parryAimDir = dir;
  action_.parryActiveUntilMs = now + c3a.parry.windowMs;
  action_.parryCooldownUntilMs = now + c3a.parry.cooldownMs;

  EvPlayAnim anim;
  anim.entity = kHeroEntityId;
  anim.action = AnimAction::Parry;
  anim.clip = "Parry";
  anim.startMs = now;
  anim.durationMs = c3a.parry.windowMs;
  anim.hasFaceTarget = true;
  anim.faceTarget = hero.Position() + dir * 2.0;
  ctx_.events.Emit(anim);
  // M2: Subtle stance whoosh on parry press; metallic Block + Crit clash plays only on actual parry contact.
  EmitSfx(SfxId::Dodge, hero.Position(), kHeroEntityId);

  // Immediately deflect any incoming enemy projectiles near the hero!
  if (ctx_.sys.projectiles != nullptr) {
    std::vector<EntityId> sources;
    if (ctx_.sys.projectiles->ReflectMonsterBoltsNear(hero.Position(), 2.8, c3a.parry.reflectSpeedMul,
                                                      c3a.parry.reflectDamageMul, sources)) {
      const double spGain = c3a.parry.spiritGain;
      const SpiritGainResult g = hero.GetSpirit().Gain(spGain, false);
      if (g.gained > 0.0) {
        ctx_.events.Emit(EvSpiritChanged{hero.GetSpirit().Value(), hero.GetSpirit().MaxValue(),
                                         hero.GetSpirit().IsResonating(), g.gained, true, SpiritSource::Parry});
      }
      ActiveBuff rip;
      rip.stat = BuffStat::Riposte;
      rip.value = c3a.parry.riposteDamageBonus;
      rip.durationMs = c3a.parry.riposteDurationMs;
      rip.startMs = now;
      rip.tag = BuffTag::Riposte;
      rip.source = kHeroEntityId;
      hero.Buffs().RefreshTagged(rip);
      for (EntityId src : sources) {
        ctx_.events.Emit(EvParry{src, hero.Position(), true, 0.0, g.gained});
      }
      OnParryTriggered(sources.empty() ? kNoEntity : sources.front(), dir);
      EvFloatingText ft;
      ft.kind = FloatingTextKind::Custom;
      ft.anchor = kHeroEntityId;
      ft.pos = hero.Position();
      ft.text = MakeLoc("ui.combat3a.deflect");
      ctx_.events.Emit(ft);
      EmitSfx(SfxId::Block, hero.Position(), kHeroEntityId);
      EmitSfx(SfxId::Crit, hero.Position(), kHeroEntityId);
      ctx_.clock.StartDilation(0.15, 70.0);
      ctx_.events.Emit(EvSlowMotion{0.15, 70.0});
      if (hero.Class() == ClassId::Warrior) hero.RestoreMana(18.0);
      Shake(110, 0.006);
    }
  }
  return true;
}

bool CombatSystem::RequestHeavyAttack(bool release, double chargeMs, Vec2 aimDir) {
  if (!HeroAlive() || ctx_.session.transitioning || HeroImmobilized()) return false;
  Hero& hero = *ctx_.sys.hero;
  const double now = ctx_.Now();
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  const Vec2 dir = SafeNormDir(aimDir, hero.Facing());
  hero.SetFacing(dir);

  // When holding a Shield offhand, RMB hold activates Directional Shield Guard (70% front-arc mitigation).
  if (hero.Derived().hasShield) {
    if (!release) {
      action_.shieldGuarding = true;
      action_.guardAimDir = dir;
      action_.heavyCharging = false;
      ActiveBuff guard;
      guard.stat = BuffStat::ShieldGuard;
      guard.value = c3a.heavy.shieldGuardMitigation;
      guard.durationMs = 500.0;
      guard.startMs = now;
      guard.tag = BuffTag::ShieldGuard;
      guard.source = kHeroEntityId;
      hero.Buffs().RefreshTagged(guard);
      return true;
    }
    action_.shieldGuarding = false;
    hero.Buffs().RemoveTag(BuffTag::ShieldGuard);
    return true;
  }

  if (!release) {
    if (!action_.heavyCharging) {
      action_.heavyCharging = true;
      action_.heavyChargeStartMs = now;
      action_.heavyAimDir = dir;
      EvPlayAnim anim;
      anim.entity = kHeroEntityId;
      anim.action = AnimAction::HeavyCharge;
      anim.clip = "HeavyCharge";
      anim.startMs = now;
      anim.durationMs = c3a.heavy.maxChargeMs;
      anim.hasFaceTarget = true;
      anim.faceTarget = hero.Position() + dir * 2.0;
      ctx_.events.Emit(anim);
    } else {
      action_.heavyAimDir = dir;
    }
    return true;
  }

  // Release Charged Heavy Attack! Require active server-side charge (sim clock authoritative; client chargeMs is an upper clamp).
  if (!action_.heavyCharging) return false;
  const double simElapsed = (std::max)(0.0, now - action_.heavyChargeStartMs);
  const double elapsed = chargeMs > 0.0 ? (std::min)(simElapsed, chargeMs) : simElapsed;
  const double clampedCharge = Clamp(elapsed, 0.0, c3a.heavy.maxChargeMs);
  action_.heavyCharging = false;
  action_.ClearPrimaryBuffer();

  const HeroDerived& d = hero.Derived();
  hero.lastAttackMs = now;
  const WeaponArchetypeDef& arch = ResolveWeaponArchetype(c3a, ActiveWeaponBase(ctx_));
  if (!arch.ranged && ctx_.sys.locomotion != nullptr) {
    ctx_.sys.locomotion->ApplyMicroLunge(dir, (std::max)(arch.lungeTiles, c3a.meleeLungeTiles) * 1.4);
  }

  const AnimTimingTable& at = ctx_.data.Combat().anim;
  const std::string art = HeroArtGameId(ctx_.data.Assets(), hero.Class());
  const ActionTiming timing =
      ComputeAttackTiming(at, ctx_.data.Assets(), art, HeroRig(hero.Class()), d.attackSpeedMs, "Attack01");

  EvPlayAnim anim;
  anim.entity = kHeroEntityId;
  anim.action = AnimAction::HeavyRelease;
  anim.clip = "HeavyRelease";
  anim.startMs = now;
  anim.contactMs = timing.contactMs;
  anim.durationMs = timing.durationMs;
  anim.playRate = timing.playRate;
  anim.hasFaceTarget = true;
  anim.faceTarget = hero.Position() + dir * 2.0;
  ctx_.events.Emit(anim);

  CancelPendingHeroAttack();
  action_.pendingAimDir = dir;
  action_.pendingComboStep = 2;
  action_.pendingHeavy = true;
  action_.pendingHeavyChargeMs = clampedCharge;
  action_.pendingLockedTarget = kNoEntity;
  action_.pendingAttackTimer = ctx_.timers.Schedule(
      now + timing.contactMs, TimerOwner::Combat, static_cast<uint16_t>(CombatTimerKind::SpatialAttackContact),
      kHeroEntityId);
  return true;
}

void CombatSystem::FireHeroBasicProjectile(Vec2 aimDir, int32_t comboStep, bool heavy, double dmgMul, double poiseMul,
                                           bool piercing, bool splash, double splashRadius, bool splitAwakened) {
  if (ctx_.sys.projectiles == nullptr) return;
  Hero& hero = *ctx_.sys.hero;
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  const WeaponArchetypeDef& arch = ResolveWeaponArchetype(c3a, ActiveWeaponBase(ctx_));
  const Vec2 origin = hero.Position();
  const double range = (std::max)(arch.rangeTiles, hero.Derived().attackRange) +
                       (comboStep == 2 ? arch.finisherRangeBonus : 0.0);
  const double speed = arch.projectileSpeedTilesPerSec > 0.0 ? arch.projectileSpeedTilesPerSec : 15.0;
  const double travelMs = Clamp(range / speed * 1000.0, 140.0, 900.0);
  const DamageType dtype = (arch.id == WeaponArchetypeId::Staff || arch.id == WeaponArchetypeId::Wand)
                               ? DamageType::Arcane
                               : DamageType::Physical;

  auto launchOne = [&](Vec2 dir, double mulOverride, HitNumberSlot slotHint) {
    const Vec2 udir = SafeNormDir(dir, hero.Facing());
    ProjectileSpec p;
    p.kind = ProjectileKind::HeroBasic;
    p.source = kHeroEntityId;
    p.target = kNoEntity;
    p.from = origin;
    p.to = origin + udir * range;
    p.travelMs = travelMs;
    p.vfxId = dtype == DamageType::Arcane ? "arcane_bolt" : "arrow_basic";
    p.color = dtype == DamageType::Arcane ? 0x99ccff : 0xffe4a0;
    p.dir = udir;
    p.damageMul = mulOverride;
    p.poiseMul = poiseMul;
    p.radius = c3a.basicProjectileRadius;
    p.piercing = piercing;
    p.splash = splash;
    p.splashRadius = splashRadius;
    p.comboStep = comboStep;
    p.heavy = heavy;
    p.damageType = dtype;
    p.payload = static_cast<int32_t>(slotHint);
    ctx_.sys.projectiles->Launch(p);
  };

  if (splitAwakened && hero.Class() == ClassId::Mage) {
    // Astral Archon: 3-star split bolts!
    const int32_t count = (std::max)(3, c3a.awakening.mageSplitCount);
    const double spread = c3a.awakening.mageSplitSpreadDeg;
    const double stepDeg = count > 1 ? spread / static_cast<double>(count - 1) : 0.0;
    const double startDeg = -spread * 0.5;
    for (int32_t i = 0; i < count; ++i) {
      launchOne(RotateDir(aimDir, startDeg + stepDeg * static_cast<double>(i)), dmgMul, HitNumberSlot::Primary);
    }
  } else {
    launchOne(aimDir, dmgMul, HitNumberSlot::Primary);
  }

  // Stat::DoubleShot active for Bow/Staff/Wand ranged basic attacks!
  const double doubleShotPct = ctx_.equip.Get(Stat::DoubleShot);
  if (doubleShotPct > 0.0 && CheckDoubleShot(doubleShotPct, range, ctx_.Rand(RngStream::Combat))) {
    launchOne(RotateDir(aimDir, 4.0), dmgMul, HitNumberSlot::DoubleShot);
    ctx_.events.Log(MakeLoc("zone.combat.doubleArrow"), LogType::Combat);
  }
  // Wave 2 Boon: frost_ranged_barrage -> bow/staff/wand combo hit 3 fires +2 split ice bolts at 45%/60%/75%.
  if (comboStep == 2 && ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->BoonRank("frost_ranged_barrage") > 0) {
    const double splitMul = dmgMul * ctx_.sys.labyrinth->BoonValue("frost_ranged_barrage");
    for (double deg : {-12.0, 12.0}) {
      const Vec2 udir = SafeNormDir(RotateDir(aimDir, deg), hero.Facing());
      ProjectileSpec p;
      p.kind = ProjectileKind::HeroBasic;
      p.source = kHeroEntityId;
      p.target = kNoEntity;
      p.from = origin;
      p.to = origin + udir * range;
      p.travelMs = travelMs;
      p.vfxId = "frost_ranged_barrage";
      p.color = 0x7dd3fc;
      p.dir = udir;
      p.damageMul = splitMul;
      p.poiseMul = poiseMul * 0.6;
      p.radius = c3a.basicProjectileRadius;
      p.piercing = piercing;
      p.comboStep = comboStep;
      p.damageType = DamageType::Ice;
      p.payload = static_cast<int32_t>(HitNumberSlot::DoubleShot);
      ctx_.sys.projectiles->Launch(p);
    }
  }
  // Wave 2 Boss Unique: leg_warden_abyssbow (abyss_volley) on Combo Hit 3.
  if (comboStep == 2 && HasEquippedLegendary("leg_warden_abyssbow")) {
    FireUniqueAbyssVolley(origin, aimDir);
  }
}

void CombatSystem::ResolveSpatialAttack() {
  action_.pendingAttackTimer = kNoTimer;
  if (!HeroAlive() || ctx_.session.transitioning || HeroImmobilized()) return;
  Hero& hero = *ctx_.sys.hero;
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  const WeaponArchetypeDef& arch = ResolveWeaponArchetype(c3a, ActiveWeaponBase(ctx_));
  const Vec2 origin = hero.Position();
  const Vec2 aimDir = SafeNormDir(action_.pendingAimDir, hero.Facing());
  const int32_t step = Clamp(action_.pendingComboStep, 0, 2);
  const bool heavy = action_.pendingHeavy;

  double dmgMul = arch.comboMultipliers[static_cast<size_t>(step)];
  double poiseMul = 1.0 + (step == 2 ? 0.45 : step * 0.15);
  if (heavy) {
    const double ratio = c3a.heavy.maxChargeMs > 0.0 ? Clamp(action_.pendingHeavyChargeMs / c3a.heavy.maxChargeMs, 0.0, 1.0)
                                                     : 1.0;
    dmgMul = Lerp(c3a.heavy.minDamageMul, c3a.heavy.maxDamageMul, ratio);
    poiseMul = Lerp(c3a.heavy.minPoiseMul, c3a.heavy.maxPoiseMul, ratio);
    // Wave 2 Boon: ember_heavy_quake -> +45%/65%/85% heavy poise break!
    if (ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->BoonRank("ember_heavy_quake") > 0) {
      poiseMul *= (1.0 + ctx_.sys.labyrinth->BoonValue("ember_heavy_quake"));
    }
  }

  const LabyrinthSystem* lab = ctx_.sys.labyrinth;
  // Wave 2 Boon: ember_awaken_surge -> combo swings while Awakened emit a Fire shockwave cone (both melee & ranged).
  auto emitAwakenSurgeShockwave = [&]() {
    if (!action_.awakened || lab == nullptr || lab->BoonRank("ember_awaken_surge") <= 0 ||
        ctx_.sys.monsters == nullptr) {
      return;
    }
    const double waveDmg =
        (std::max)(12.0, std::floor(hero.Derived().baseDamage * lab->BoonSecondary("ember_awaken_surge")));
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(origin, 3.8, nearby);
    std::vector<SpatialTarget> waveCands;
    for (EntityId wid : nearby) {
      if (const MonsterInstance* wm = ctx_.sys.monsters->Find(wid); wm != nullptr && wm->IsAlive()) {
        waveCands.push_back(SpatialTarget{wid, wm->pos, 0.4});
      }
    }
    for (EntityId wid : SweepArc(origin, aimDir, 3.4, 100.0, waveCands)) {
      MonsterHitRequest req;
      req.monster = wid;
      req.amount = waveDmg;
      req.hasFrom = true;
      req.from = origin;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Fire;
      req.skillId = "ember_awaken_surge";
      req.impactColor = 0xff7b29;
      req.impactBurst = true;
      DamageMonster(req);
    }
  };

  // Ranged weapons (Bow, Staff, Wand): fire free-aim spatial basic projectile(s)!
  if (arch.ranged) {
    const bool piercing = (step == 2 && arch.finisher == WeaponFinisherKind::Pierce) || heavy;
    const bool splash = (step == 2 && arch.finisher == WeaponFinisherKind::Splash);
    const double splashR = splash ? c3a.staffFinisherSplashRadius : 0.0;
    const bool splitAwakened = action_.awakened && hero.Class() == ClassId::Mage;
    FireHeroBasicProjectile(aimDir, step, heavy, dmgMul, poiseMul, piercing, splash, splashR, splitAwakened);
    emitAwakenSurgeShockwave();
    if ((step == 2 || heavy) && HasEquippedLegendary("leg_valdras_emberbrand")) {
      FireUniqueEmberbrandWave(origin, aimDir);
    }
    // Wave 4 Boss Unique: leg_cantor_lantern (cantor_choir_ring) on Combo Hit 3 (ranged staff).
    if (step == 2 && !heavy && HasEquippedLegendary("leg_cantor_lantern")) {
      FireUniqueCantorChoirRing(origin);
    }
    return;
  }

  // Melee free-aim spatial sweep (cleaves ALL monsters & destructible props in the arc!).
  double range = (std::max)(arch.rangeTiles, hero.Derived().attackRange);
  double arcDeg = arch.arcDeg;
  if (step == 2) {
    if (arch.finisher == WeaponFinisherKind::Cleave) {
      range += arch.finisherRangeBonus;
      arcDeg = (std::max)(arcDeg, arch.finisherArcDeg * 1.12);
    }
    // M2: Differentiated weapon archetype combo finishers (Sword lunge, Axe wide cleave, Mace poise/stun, Dagger double-strike).
    if (arch.id == WeaponArchetypeId::Sword) {
      range += 0.45;
    } else if (arch.id == WeaponArchetypeId::Axe) {
      arcDeg = (std::max)(arcDeg, 155.0);
      poiseMul *= 1.25;
    } else if (arch.id == WeaponArchetypeId::Mace) {
      poiseMul *= 1.35;
    }
  }
  if (heavy) {
    range += 0.35;
    arcDeg = (std::max)(arcDeg, 165.0);
  }
  // Warrior Awakening (Avatar of Ember): shockwave swings extend reach to 4.2 tiles / 140 deg!
  if (action_.awakened && hero.Class() == ClassId::Warrior) {
    range = (std::max)(range, c3a.awakening.warriorShockwaveRange);
    arcDeg = (std::max)(arcDeg, c3a.awakening.warriorShockwaveArcDeg);
  }

  std::vector<SpatialTarget> monsterCandidates;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(origin, range + 1.0, nearby);
    for (EntityId id : nearby) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(id);
      if (m != nullptr && m->IsAlive()) monsterCandidates.push_back(SpatialTarget{id, m->pos, 0.38});
    }
  }
  std::vector<EntityId> hitMonsters = SweepArc(origin, aimDir, range, arcDeg, monsterCandidates);
  // Backward-compatible target-lock courtesy: if a locked target is in range, ensure it's included in the swing.
  if (hitMonsters.empty() && action_.pendingLockedTarget != kNoEntity && ctx_.sys.monsters != nullptr) {
    const MonsterInstance* lm = ctx_.sys.monsters->Find(action_.pendingLockedTarget);
    if (lm != nullptr && lm->IsAlive() && Dist(origin, lm->pos) <= range + 0.5) {
      hitMonsters.push_back(action_.pendingLockedTarget);
    }
  }

  // Consume dodgeCounter once per swing if armed.
  const bool dodgeCounter = hero.dodgeCounterReady;
  if (dodgeCounter && !hitMonsters.empty()) {
    hero.dodgeCounterReady = false;
    ctx_.events.Log(MakeLoc("zone.combat.dodgeCounterCrit"), LogType::Combat);
  }

  bool anyLanded = false;
  for (EntityId mid : hitMonsters) {
    HeroHitSpec spec;
    spec.target = mid;
    spec.forceCrit = dodgeCounter;
    spec.basicMultiplier = dmgMul;
    spec.poiseMultiplier = poiseMul;
    spec.isHeavy = heavy;
    spec.hasFrom = true;
    spec.from = origin;
    const HeroHitOutcome o = HeroHitMonster(spec);
    if (o.landed) {
      anyLanded = true;
      // M2 (2.A): Distinct class resource generation on melee hit (Warrior Rage, Rogue Combo Points).
      if (hero.Class() == ClassId::Warrior) {
        hero.RestoreMana((heavy || o.crit) ? 14.0 : 10.0);
      } else if (hero.Class() == ClassId::Rogue) {
        hero.GainComboPoints(o.crit ? 2 : 1);
      }
      // M2: Weapon archetype combo finishers (Dagger double-strike echo, Mace stun shockwave).
      if (step == 2 && !heavy) {
        if (arch.id == WeaponArchetypeId::Dagger) {
          const MonsterInstance* afterD = ctx_.sys.monsters != nullptr ? ctx_.sys.monsters->Find(mid) : nullptr;
          if (afterD != nullptr && afterD->IsAlive()) {
            HeroHitSpec echo;
            echo.target = mid;
            echo.basicMultiplier = dmgMul * 0.45;
            echo.poiseMultiplier = 0.5;
            echo.numberSlot = HitNumberSlot::DoubleStrike;
            echo.hasFrom = true;
            echo.from = origin;
            HeroHitMonster(echo);
          }
        } else if (arch.id == WeaponArchetypeId::Mace && ctx_.Rand(RngStream::Combat).Float01() < 0.25) {
          ApplyStatus(mid, StatusType::Stun, 1.0, 1000.0, kHeroEntityId);
        }
      }
      // Wave 2 Boon: frost_combo_chill -> combo hit 3 chills (Slow 35%) + Vulnerable (+20%/30%/40% dmg taken, 4s+).
      if (step == 2 && lab != nullptr && lab->BoonRank("frost_combo_chill") > 0 && ctx_.sys.monsters != nullptr) {
        if (MonsterInstance* targetM = ctx_.sys.monsters->Find(mid); targetM != nullptr && targetM->IsAlive()) {
          const double durMs = lab->BoonSecondary("frost_combo_chill");
          ApplyStatus(mid, StatusType::Slow, 35.0, durMs, kHeroEntityId);
          ActiveBuff vuln;
          vuln.stat = BuffStat::DamageAmplify;
          vuln.value = lab->BoonValue("frost_combo_chill");
          vuln.durationMs = durMs;
          vuln.startMs = ctx_.Now();
          vuln.tag = BuffTag::FrostChillVuln;
          vuln.source = kHeroEntityId;
          targetM->buffs.RefreshTagged(vuln);
        }
      }
      // Rogue Awakening (Phantom Reaper): shadow-echo follow-up hit on combo finisher!
      if (action_.awakened && hero.Class() == ClassId::Rogue && step == 2) {
        const MonsterInstance* after = ctx_.sys.monsters != nullptr ? ctx_.sys.monsters->Find(mid) : nullptr;
        if (after != nullptr && after->IsAlive()) {
          HeroHitSpec echo;
          echo.target = mid;
          echo.basicMultiplier = dmgMul * c3a.awakening.rogueEchoDamageMul;
          echo.poiseMultiplier = 0.5;
          echo.numberSlot = HitNumberSlot::DoubleStrike;
          echo.hasFrom = true;
          echo.from = origin;
          HeroHitMonster(echo);
        }
      }
      // CritDoubleStrike & M3 melee DoubleShot procs
      const double cds = ctx_.equip.Get(Stat::CritDoubleStrike);
      const MonsterInstance* after = ctx_.sys.monsters != nullptr ? ctx_.sys.monsters->Find(mid) : nullptr;
      if (o.crit && cds > 0.0 && after != nullptr && after->IsAlive() &&
          CheckCritDoubleStrike(cds, true, ctx_.Rand(RngStream::Combat))) {
        HeroHitSpec extra;
        extra.target = mid;
        extra.basicMultiplier = dmgMul;
        extra.numberSlot = HitNumberSlot::DoubleStrike;
        const HeroHitOutcome eo = HeroHitMonster(extra);
        if (eo.landed) ctx_.events.Log(MakeLoc("zone.combat.comboTrigger"), LogType::Combat);
      }
      const double dsPct = ctx_.equip.Get(Stat::DoubleShot);
      const MonsterInstance* afterDs = ctx_.sys.monsters != nullptr ? ctx_.sys.monsters->Find(mid) : nullptr;
      if (dsPct > 0.0 && afterDs != nullptr && afterDs->IsAlive() &&
          CheckDoubleShot(dsPct, 3.0, ctx_.Rand(RngStream::Combat))) {
        HeroHitSpec extra;
        extra.target = mid;
        extra.basicMultiplier = dmgMul;
        extra.numberSlot = HitNumberSlot::DoubleShot;
        HeroHitMonster(extra);
      }
    }
  }
  if (anyLanded) {
    hero.Buffs().RemoveStat(BuffStat::StealthDamage);
  }

  // Wave 2 Boon: ember_tar_alchemist -> combo hit 3 splashes an Oil surface ahead.
  if (step == 2 && !heavy && lab != nullptr && lab->BoonRank("ember_tar_alchemist") > 0) {
    const Vec2 oilPos = origin + aimDir * 1.8;
    PlaceElementalSurface(SurfaceKind::Oil, oilPos, lab->BoonValue("ember_tar_alchemist"),
                          lab->BoonSecondary("ember_tar_alchemist"), 0.0, kHeroEntityId, "ember_tar_alchemist");
  }
  // Wave 2 Boon: ember_heavy_quake -> heavy slam unleashes Fire shockwave + extra poise break.
  if (heavy && lab != nullptr && lab->BoonRank("ember_heavy_quake") > 0 && ctx_.sys.monsters != nullptr) {
    const Vec2 quakePos = origin + aimDir * 1.6;
    const double quakeR = lab->BoonSecondary("ember_heavy_quake");
    const double quakeDmg = (std::max)(14.0, std::floor(hero.Derived().baseDamage * 0.85));
    const double extraPoise = 24.0 * (1.0 + lab->BoonValue("ember_heavy_quake"));
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(quakePos, quakeR, nearby);
    for (EntityId qid : nearby) {
      const MonsterInstance* qm = ctx_.sys.monsters->Find(qid);
      if (qm == nullptr || !qm->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = qid;
      req.amount = quakeDmg;
      req.hasFrom = true;
      req.from = quakePos;
      req.attacker = kHeroEntityId;
      req.source = KillSource::HeroSkill;
      req.element = DamageType::Fire;
      req.skillId = "ember_heavy_quake";
      req.impactColor = 0xff6b2b;
      req.impactBurst = true;
      DamageMonster(req);
      ApplyPoiseDamage(qid, extraPoise);
    }
  }
  // Wave 2 Boon: ember_awaken_surge -> combo swings while Awakened emit a Fire shockwave cone.
  emitAwakenSurgeShockwave();
  // Wave 2 Boss Unique: leg_valdras_emberbrand (emberbrand_wave) on Combo Hit 3 or Charged Heavy.
  if ((step == 2 || heavy) && HasEquippedLegendary("leg_valdras_emberbrand")) {
    FireUniqueEmberbrandWave(origin, aimDir);
  }
  // Wave 2 Boss Unique: leg_warden_abyssbow (abyss_volley) on Combo Hit 3.
  if (step == 2 && !heavy && HasEquippedLegendary("leg_warden_abyssbow")) {
    FireUniqueAbyssVolley(origin, aimDir);
  }
  // Wave 4 Boss Unique: leg_volgan_moonfang (eclipse_howl) on landing Charged Heavy.
  if (heavy && anyLanded && HasEquippedLegendary("leg_volgan_moonfang")) {
    FireUniqueEclipseHowl(origin);
  }
  // Wave 4 Boss Unique: leg_cantor_lantern (cantor_choir_ring) on Combo Hit 3.
  if (step == 2 && !heavy && HasEquippedLegendary("leg_cantor_lantern")) {
    FireUniqueCantorChoirRing(origin);
  }

  // Sweep destructible battlefield props in the exact same spatial arc!
  if (ctx_.sys.zone != nullptr) {
    std::vector<SpatialTarget> propCandidates;
    for (const DestructibleProp& p : ctx_.sys.zone->Props()) {
      if (!p.destroyed) propCandidates.push_back(SpatialTarget{p.id, p.pos, p.radius});
    }
    const std::vector<EntityId> hitProps = SweepArc(origin, aimDir, range, arcDeg, propCandidates);
    const double propDmg = (std::max)(15.0, hero.Derived().baseDamage * dmgMul);
    for (EntityId pid : hitProps) {
      bool destroyed = false;
      bool exploded = false;
      Vec2 propPos;
      if (ctx_.sys.zone->DamageProp(pid, propDmg, aimDir, destroyed, exploded, propPos) && destroyed) {
        if (exploded) DetonateTarBarrel(propPos, kHeroEntityId);
      }
    }
  }
}

void CombatSystem::OnHeroBasicProjectileHit(const Projectile& p, EntityId target, bool isProp) {
  if (!HeroAlive() || ctx_.session.transitioning) return;
  if (isProp) {
    if (ctx_.sys.zone == nullptr) return;
    bool destroyed = false;
    bool exploded = false;
    Vec2 propPos;
    const double propDmg = (std::max)(15.0, ctx_.sys.hero->Derived().baseDamage * p.spec.damageMul);
    if (ctx_.sys.zone->DamageProp(target, propDmg, p.spec.dir, destroyed, exploded, propPos) && destroyed && exploded) {
      DetonateTarBarrel(propPos, kHeroEntityId);
    }
    return;
  }

  Hero& hero = *ctx_.sys.hero;
  const bool dodgeCounter = hero.dodgeCounterReady;
  if (dodgeCounter) {
    hero.dodgeCounterReady = false;
    ctx_.events.Log(MakeLoc("zone.combat.dodgeCounterCrit"), LogType::Combat);
  }
  HeroHitSpec spec;
  spec.target = target;
  spec.forceCrit = dodgeCounter;
  spec.basicMultiplier = p.spec.damageMul;
  spec.poiseMultiplier = p.spec.poiseMul;
  spec.basicType = p.spec.damageType;
  spec.isHeavy = p.spec.heavy;
  spec.skillIdOverride = p.spec.vfxId.empty() ? "basic_projectile" : p.spec.vfxId;
  spec.hasFrom = true;
  spec.from = p.spec.from;
  spec.numberSlot = static_cast<HitNumberSlot>(p.spec.payload);
  const HeroHitOutcome o = HeroHitMonster(spec);
  if (o.landed) {
    hero.Buffs().RemoveStat(BuffStat::StealthDamage);
    // M2 (2.A): Ranged resource generation (Rogue Combo Points, Mage Staff/Wand finisher Mana restore).
    if (hero.Class() == ClassId::Rogue) {
      hero.GainComboPoints(o.crit ? 2 : 1);
    } else if (hero.Class() == ClassId::Mage && p.spec.comboStep == 2) {
      hero.RestoreMana(8.0);
    }
    if (p.spec.heavy && HasEquippedLegendary("leg_volgan_moonfang")) {
      Vec2 novaPos = p.spec.to;
      if (ctx_.sys.monsters != nullptr) {
        if (const MonsterInstance* tm = ctx_.sys.monsters->Find(target)) novaPos = tm->pos;
      }
      FireUniqueEclipseHowl(novaPos);
    }
    if (p.spec.vfxId == "frost_parry_lance") {
      ApplyStatus(target, StatusType::Slow, 30.0, 3000.0, kHeroEntityId);
    }
    const LabyrinthSystem* lab = ctx_.sys.labyrinth;
    if (p.spec.comboStep == 2 && lab != nullptr) {
      if (lab->BoonRank("frost_combo_chill") > 0 && ctx_.sys.monsters != nullptr) {
        if (MonsterInstance* targetM = ctx_.sys.monsters->Find(target); targetM != nullptr && targetM->IsAlive()) {
          const double durMs = lab->BoonSecondary("frost_combo_chill");
          ApplyStatus(target, StatusType::Slow, 35.0, durMs, kHeroEntityId);
          ActiveBuff vuln;
          vuln.stat = BuffStat::DamageAmplify;
          vuln.value = lab->BoonValue("frost_combo_chill");
          vuln.durationMs = durMs;
          vuln.startMs = ctx_.Now();
          vuln.tag = BuffTag::FrostChillVuln;
          vuln.source = kHeroEntityId;
          targetM->buffs.RefreshTagged(vuln);
        }
      }
      if (lab->BoonRank("ember_tar_alchemist") > 0) {
        Vec2 oilPos = p.spec.to;
        if (ctx_.sys.monsters != nullptr) {
          if (const MonsterInstance* tm = ctx_.sys.monsters->Find(target)) oilPos = tm->pos;
        }
        PlaceElementalSurface(SurfaceKind::Oil, oilPos, lab->BoonValue("ember_tar_alchemist"),
                              lab->BoonSecondary("ember_tar_alchemist"), 0.0, kHeroEntityId, "ember_tar_alchemist");
      }
    }
  }

  // Staff / Wand combo finisher arcane AoE splash!
  if (p.spec.splash && p.spec.splashRadius > 0.0 && ctx_.sys.monsters != nullptr) {
    Vec2 splashCenter = p.spec.to;
    if (const MonsterInstance* primary = ctx_.sys.monsters->Find(target)) splashCenter = primary->pos;
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(splashCenter, p.spec.splashRadius, nearby);
    for (EntityId nid : nearby) {
      if (nid == target) continue;
      HeroHitSpec sp;
      sp.target = nid;
      sp.basicMultiplier = p.spec.damageMul * 0.7;
      sp.poiseMultiplier = p.spec.poiseMul * 0.6;
      sp.basicType = p.spec.damageType;
      sp.skillIdOverride = "basic_projectile_splash";
      sp.hasFrom = true;
      sp.from = splashCenter;
      HeroHitMonster(sp);
    }
  }
}

void CombatSystem::OnReflectedBoltHit(const Projectile& p, EntityId target) {
  if (ctx_.sys.monsters == nullptr) return;
  const MonsterInstance* m = ctx_.sys.monsters->Find(target);
  if (m == nullptr || !m->IsAlive()) return;
  MonsterHitRequest req;
  req.monster = target;
  req.amount = (std::max)(1.0, std::floor(p.spec.reflectedDamage));
  req.isCrit = true;
  req.hasFrom = true;
  req.from = p.spec.from;
  req.attacker = kHeroEntityId;
  req.source = KillSource::HeroSkill;
  req.element = DamageType::Arcane;
  req.skillId = "parry_reflect";
  req.impactColor = 0xffe066;
  req.impactBurst = true;
  DamageMonster(req);
  ApplyPoiseDamage(target, ctx_.data.Combat().action3a.parry.poiseDamage);
}

bool CombatSystem::ApplyPoiseDamage(EntityId monsterId, double poiseDamage, bool interruptTelegraph) {
  if (!(poiseDamage > 0.0) || ctx_.sys.monsters == nullptr) return false;
  MonsterInstance* m = ctx_.sys.monsters->Find(monsterId);
  if (m == nullptr || !m->IsAlive()) return false;
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  if (!(m->maxPoise > 0.0)) {
    m->maxPoise = ComputeMonsterMaxPoise(c3a, *m);
    m->poise = m->maxPoise;
  }
  if (m->state == MonsterState::Staggered) return false;

  const double now = ctx_.Now();
  m->lastPoiseDamageMs = now;
  m->poise = (std::max)(0.0, m->poise - poiseDamage);
  if (m->poise > 0.0) return false;

  // Poise Broken -> Staggered for 2600 ms, interrupting active telegraphs/swings without breaking boss phases!
  m->state = MonsterState::Staggered;
  m->staggerUntilMs = now + c3a.poise.staggerDurationMs;
  m->moveSpeed = 0.0;
  m->groundSpeed = 0.0;
  m->path.clear();
  if (interruptTelegraph) {
    CancelMonsterStrike(monsterId);
  }
  EvPlayAnim anim;
  anim.entity = monsterId;
  anim.action = AnimAction::Staggered;
  anim.clip = "Staggered";
  anim.startMs = now;
  anim.durationMs = c3a.poise.staggerDurationMs;
  ctx_.events.Emit(anim);
  ctx_.events.Emit(EvPoiseBroken{monsterId, m->pos, c3a.poise.staggerDurationMs});
  EvFloatingText ft;
  ft.kind = FloatingTextKind::Custom;
  ft.anchor = monsterId;
  ft.pos = m->pos;
  ft.text = MakeLoc("ui.combat3a.poiseBreak");
  ctx_.events.Emit(ft);
  Shake(120, 0.007);
  return true;
}

bool CombatSystem::RequestExecute(EntityId target) {
  if (!HeroAlive() || ctx_.session.transitioning || HeroImmobilized()) return false;
  if (ctx_.sys.monsters == nullptr) return false;
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  if (target == kNoEntity) target = FindExecutableTarget();
  if (target == kNoEntity) return false;

  MonsterInstance* m = ctx_.sys.monsters->Find(target);
  if (m == nullptr || !m->IsAlive() || m->state != MonsterState::Staggered) return false;
  Hero& hero = *ctx_.sys.hero;
  if (Dist(hero.Position(), m->pos) > c3a.poise.executionRangeTiles + 1e-6) return false;

  const double now = ctx_.Now();
  const Vec2 targetPos = m->pos;
  const bool isStoryBoss = m->role == MonsterRole::StoryBoss || m->def.isMiniBoss || m->def.isSubDungeonMiniBoss;
  const double mult = isStoryBoss ? c3a.poise.executionBossDamageMul : c3a.poise.executionDamageMul;
  hero.SetFacing(SafeNormDir(targetPos - hero.Position(), hero.Facing()));
  CancelPendingHeroAttack();
  hero.lastAttackMs = now;

  // End stagger cleanly so the boss/elite cannot be chain-executed twice on the same break.
  m->state = MonsterState::Chase;
  m->staggerUntilMs = 0.0;
  m->poise = m->maxPoise;

  EvPlayAnim anim;
  anim.entity = kHeroEntityId;
  anim.action = AnimAction::Execution;
  anim.clip = "Execution";
  anim.startMs = now;
  anim.durationMs = 450.0;
  anim.hasFaceTarget = true;
  anim.faceTarget = targetPos;
  ctx_.events.Emit(anim);

  HeroHitSpec spec;
  spec.target = target;
  spec.forceCrit = true;
  spec.basicMultiplier = mult;
  spec.allowPoiseDamage = false;
  spec.skillIdOverride = "execution";
  spec.hasFrom = true;
  spec.from = hero.Position();
  const HeroHitOutcome o = HeroHitMonster(spec);

  double healPct = c3a.poise.executionHealPct;
  double spiritGain = c3a.poise.executionSpiritGain;
  // Wave 2 Boon: ember_exec_frenzy -> +20%/28%/35% HP, +30/40/50 Spirit, +25%/35%/45% ASPD for 6s!
  if (ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->BoonRank("ember_exec_frenzy") > 0) {
    const int32_t rk = ctx_.sys.labyrinth->BoonRank("ember_exec_frenzy");
    healPct += ctx_.sys.labyrinth->BoonValue("ember_exec_frenzy");
    spiritGain += 30.0 + static_cast<double>(rk - 1) * 10.0;
    ActiveBuff frenzy;
    frenzy.stat = BuffStat::AttackSpeed;
    frenzy.value = ctx_.sys.labyrinth->BoonSecondary("ember_exec_frenzy");
    frenzy.durationMs = 6000.0;
    frenzy.startMs = now;
    frenzy.tag = BuffTag::ExecFrenzy;
    frenzy.source = kHeroEntityId;
    hero.Buffs().RefreshTagged(frenzy);
  }
  const double healAmt = hero.Heal(std::floor(hero.MaxHp() * healPct));
  const SpiritGainResult spg = hero.GetSpirit().Gain(spiritGain, false);
  if (spg.gained > 0.0) {
    ctx_.events.Emit(EvSpiritChanged{hero.GetSpirit().Value(), hero.GetSpirit().MaxValue(),
                                     hero.GetSpirit().IsResonating(), spg.gained, true, SpiritSource::Hit});
  }
  ctx_.events.Emit(EvExecution{target, targetPos, static_cast<double>(o.damage), o.killed, healAmt, spg.gained});
  if (ctx_.sys.breach != nullptr) ctx_.sys.breach->OnExecution(target, targetPos, o.killed);
  // Wave 2 Boss Uniques on Execution: leg_corpseherd_bell & leg_pitwarden_spade.
  if (HasEquippedLegendary("leg_corpseherd_bell")) FireUniqueBellTollEcho(targetPos);
  if (HasEquippedLegendary("leg_pitwarden_spade")) FireUniqueGraveCleave(targetPos);
  // Wave 4 Boss Unique on Execution: leg_volgan_moonfang (eclipse_howl).
  if (HasEquippedLegendary("leg_volgan_moonfang")) FireUniqueEclipseHowl(targetPos);
  EvFloatingText ft;
  ft.kind = FloatingTextKind::Custom;
  ft.anchor = target;
  ft.pos = targetPos;
  ft.text = MakeLoc("ui.combat3a.execution");
  ctx_.events.Emit(ft);
  Shake(180, 0.011);
  return true;
}

bool CombatSystem::RequestActivateSpirit() {
  if (!HeroAlive() || ctx_.session.transitioning) return false;
  Hero& hero = *ctx_.sys.hero;
  Spirit& sp = hero.GetSpirit();
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  double awakenDurMs = c3a.awakening.durationMs;
  // Wave 2 Boon: ember_awaken_surge -> +40%/60%/80% awakening duration!
  if (ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->BoonRank("ember_awaken_surge") > 0) {
    awakenDurMs = std::floor(awakenDurMs * (1.0 + ctx_.sys.labyrinth->BoonValue("ember_awaken_surge")));
  }
  if (!sp.ActivateAwakening(awakenDurMs)) return false;

  const double now = ctx_.Now();
  action_.awakened = true;
  action_.awakenedUntilMs = now + awakenDurMs;

  ActiveBuff awBuff;
  awBuff.stat = BuffStat::Awakened;
  awBuff.value = 1.0;
  awBuff.durationMs = awakenDurMs;
  awBuff.startMs = now;
  awBuff.tag = BuffTag::Awakening;
  awBuff.source = kHeroEntityId;
  hero.Buffs().RefreshTagged(awBuff);

  // Warrior Awakening cleanses active crowd control immediately (CC-immunity form).
  if (hero.Class() == ClassId::Warrior && ctx_.sys.status != nullptr) {
    ctx_.sys.status->Remove(kHeroEntityId, StatusType::Stun);
    ctx_.sys.status->Remove(kHeroEntityId, StatusType::Freeze);
    ctx_.sys.status->Remove(kHeroEntityId, StatusType::Slow);
  }

  const Vec2 pos = hero.Position();
  const double radius = c3a.awakening.aoeRadius;
  int32_t hits = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(pos, radius, nearby);
    const DamageType ultType = hero.Class() == ClassId::Warrior   ? DamageType::Fire
                               : hero.Class() == ClassId::Mage    ? DamageType::Arcane
                                                                  : DamageType::Physical;
    for (EntityId mid : nearby) {
      HeroHitSpec spec;
      spec.target = mid;
      spec.forceCrit = true;
      spec.basicMultiplier = c3a.awakening.aoeDamageMul;
      spec.poiseMultiplier = 2.5;
      spec.basicType = ultType;
      spec.isHeavy = true;
      spec.skillIdOverride = "awakening";
      spec.hasFrom = true;
      spec.from = pos;
      const HeroHitOutcome o = HeroHitMonster(spec);
      if (o.landed) ++hits;
    }
  }

  EvPlayAnim anim;
  anim.entity = kHeroEntityId;
  anim.action = AnimAction::Awaken;
  anim.clip = "Awaken";
  anim.startMs = now;
  anim.durationMs = 500.0;
  ctx_.events.Emit(anim);
  ctx_.events.Emit(EvResonance{true, sp.Profile().id, awakenDurMs});
  ctx_.events.Emit(EvSpiritUltimate{hero.Class(), pos, radius, awakenDurMs, hits});
  EmitSfx(ctx_.data.Audio().rules.resonanceStarted, pos, kHeroEntityId);
  // Wave 2 Boss Unique: leg_warden_ashring (ash_phoenix_pulse) on Awakening (R)!
  if (HasEquippedLegendary("leg_warden_ashring")) {
    FireUniqueAshPhoenixPulse(false);
  }

  const char* calloutKey = hero.Class() == ClassId::Warrior   ? "ui.combat3a.awaken.warrior"
                           : hero.Class() == ClassId::Mage    ? "ui.combat3a.awaken.mage"
                                                              : "ui.combat3a.awaken.rogue";
  EvFloatingText ft;
  ft.kind = FloatingTextKind::Custom;
  ft.anchor = kHeroEntityId;
  ft.pos = pos;
  ft.text = MakeLoc(calloutKey);
  ctx_.events.Emit(ft);
  Shake(220, 0.012);
  return true;
}

void CombatSystem::TickAwakening(double dtMs) {
  if (!action_.awakened) return;
  Hero& hero = *ctx_.sys.hero;
  const double now = ctx_.Now();
  if (!hero.GetSpirit().IsAwakened() || now >= action_.awakenedUntilMs) {
    action_.awakened = false;
    action_.awakenedUntilMs = 0.0;
    hero.Buffs().RemoveTag(BuffTag::Awakening);
    return;
  }
  // Mage Awakening (Astral Archon): 2x cooldown tick rate (add 1x extra tick per step).
  if (hero.Class() == ClassId::Mage) {
    const double extraRate = (std::max)(0.0, ctx_.data.Combat().action3a.awakening.mageCooldownRateMul - 1.0);
    if (extraRate > 0.0) {
      hero.Skills().ReduceAllCooldowns(dtMs * extraRate, now);
    }
  }
}

void CombatSystem::TickPoiseAndStagger(double dtMs) {
  if (ctx_.sys.monsters == nullptr) return;
  const double now = ctx_.Now();
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  const double dtSec = dtMs / 1000.0;
  for (const MonsterInstance& mc : ctx_.sys.monsters->All()) {
    if (!mc.IsAlive()) continue;
    MonsterInstance* m = ctx_.sys.monsters->Find(mc.id);
    if (m == nullptr) continue;
    if (!(m->maxPoise > 0.0)) {
      m->maxPoise = ComputeMonsterMaxPoise(c3a, *m);
      m->poise = m->maxPoise;
    }
    if (m->state == MonsterState::Staggered) {
      if (now >= m->staggerUntilMs) {
        m->state = MonsterState::Chase;
        m->staggerUntilMs = 0.0;
        m->poise = m->maxPoise;
      }
      continue;
    }
    if (m->poise < m->maxPoise && now - m->lastPoiseDamageMs >= c3a.poise.regenDelayMs) {
      m->poise = (std::min)(m->maxPoise, m->poise + m->maxPoise * c3a.poise.regenPerSecPct * dtSec);
    }
  }
}

void CombatSystem::ApplyHeroKnockback(EntityId monsterId, Vec2 fromPos, double distanceTiles, double baseDamage,
                                      double basePoise) {
  if (!(distanceTiles > 0.0) || ctx_.sys.monsters == nullptr || ctx_.sys.zone == nullptr || !ctx_.sys.zone->HasZone()) {
    return;
  }
  MonsterInstance* m = ctx_.sys.monsters->Find(monsterId);
  if (m == nullptr || !m->IsAlive()) return;
  // Boss & elite knockback resistance so heavy strikes never shove tethered bosses across their dais.
  double resistMul = 1.0;
  if (m->role == MonsterRole::StoryBoss) {
    resistMul = 0.15;
  } else if (m->role == MonsterRole::ZoneMiniBoss || m->role == MonsterRole::SubDungeonMiniBoss || m->def.isMiniBoss ||
             m->def.isSubDungeonMiniBoss) {
    resistMul = 0.25;
  } else if (m->def.elite) {
    resistMul = 0.60;
  }
  const double scaledDist = distanceTiles * resistMul;
  if (!(scaledDist > 0.02)) return;

  const Vec2 dir = SafeNormDir(m->pos - fromPos, ctx_.sys.hero->Facing());
  const Vec2 leashCentre = m->hasTether ? m->tetherCentre : MonsterLeashCentre(*m);
  const double leashRange = m->hasTether ? m->tetherRadius : MonsterLeashRange(*m, ctx_.data.Monsters().ai);

  // Start a continuous 150 ms eased knockback slide (AI suspended; wall-slam & M1 leash checked each step).
  m->kbActive = true;
  m->kbOrigin = m->pos;
  m->kbDir = dir;
  m->kbTotalDist = scaledDist;
  m->kbElapsedMs = 0.0;
  m->kbDurationMs = 150.0;
  m->kbBaseDamage = baseDamage;
  m->kbBasePoise = basePoise;
  m->kbHasLeash = leashRange > 0.0;
  m->kbLeashCentre = leashCentre;
  m->kbLeashRange = leashRange;
  m->path.clear();
}

void CombatSystem::TickKnockbacks(double dtMs) {
  if (ctx_.sys.monsters == nullptr || ctx_.sys.zone == nullptr || !ctx_.sys.zone->HasZone()) return;
  std::vector<EntityId> sliding;
  for (const MonsterInstance& mc : ctx_.sys.monsters->All()) {
    if (mc.IsAlive() && mc.kbActive) sliding.push_back(mc.id);
  }
  const ZoneRuntime* zone = ctx_.sys.zone;
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  for (EntityId id : sliding) {
    MonsterInstance* m = ctx_.sys.monsters->Find(id);
    if (m == nullptr || !m->IsAlive() || !m->kbActive) continue;
    m->kbElapsedMs += dtMs;
    const double u = m->kbDurationMs > 0.0 ? Clamp(m->kbElapsedMs / m->kbDurationMs, 0.0, 1.0) : 1.0;
    const double eased = 1.0 - (1.0 - u) * (1.0 - u);  // ease-out quadratic slide
    const Vec2 desired = m->kbOrigin + m->kbDir * (m->kbTotalDist * eased);
    const double stepLen = Dist(m->pos, desired);
    Vec2 lastValid = m->pos;
    bool hitWall = false;
    bool hitLeash = false;
    if (stepLen > 1e-6) {
      const int subSteps = (std::max)(1, static_cast<int>(std::ceil(stepLen / 0.1)));
      for (int s = 1; s <= subSteps; ++s) {
        const double frac = static_cast<double>(s) / static_cast<double>(subSteps);
        const Vec2 cand = m->pos + (desired - m->pos) * frac;
        if (m->kbHasLeash && Dist(cand, m->kbLeashCentre) > m->kbLeashRange) {
          hitLeash = true;
          break;
        }
        const TilePos t = RoundToTile(cand);
        if (!zone->Walkable(t.col, t.row)) {
          hitWall = true;
          break;
        }
        lastValid = cand;
      }
      ctx_.sys.monsters->SlideMove(id, lastValid);
    }
    if (hitWall) {
      const double baseDmg = m->kbBaseDamage;
      const double basePoise = m->kbBasePoise;
      const Vec2 origin = m->kbOrigin;
      const Vec2 slamPos = lastValid;
      m->kbActive = false;
      double bonusDmg = (std::max)(1.0, std::floor(baseDmg * c3a.physics.wallSlamDamageBonus));
      double bonusPoise = (std::max)(5.0, basePoise * c3a.physics.wallSlamPoiseBonus);
      // Wave 2 Boon: breach_wallslam_reaper -> 2x/2.5x/3x wall-slam dmg & +60%/90%/120% poise shred!
      if (ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->BoonRank("breach_wallslam_reaper") > 0) {
        bonusDmg = std::floor(bonusDmg * ctx_.sys.labyrinth->BoonValue("breach_wallslam_reaper"));
        bonusPoise = bonusPoise * (1.0 + ctx_.sys.labyrinth->BoonSecondary("breach_wallslam_reaper"));
      }
      ctx_.events.Emit(EvWallSlam{id, slamPos, bonusDmg, bonusPoise});
      EvFloatingText ft;
      ft.kind = FloatingTextKind::Custom;
      ft.anchor = id;
      ft.pos = slamPos;
      ft.text = MakeLoc("ui.combat3a.wallSlam");
      ctx_.events.Emit(ft);
      MonsterHitRequest req;
      req.monster = id;
      req.amount = bonusDmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = origin;
      req.attacker = kHeroEntityId;
      req.source = KillSource::Environment;
      req.element = DamageType::Physical;
      req.skillId = "wall_slam";
      req.impactBurst = true;
      DamageMonster(req);
      ApplyPoiseDamage(id, bonusPoise);
    } else if (hitLeash || u >= 1.0) {
      m->kbActive = false;
    }
  }
}

void CombatSystem::ApplySoftBodySeparation() {
  if (!HeroAlive() || ctx_.sys.locomotion == nullptr || ctx_.sys.monsters == nullptr) return;
  if (ctx_.sys.locomotion->IsDashing() || ctx_.sys.locomotion->IsRolling()) return;
  const double minDist = ctx_.data.Combat().action3a.physics.separationRadiusTiles;
  if (!(minDist > 0.0)) return;
  const Vec2 heroPos = ctx_.sys.hero->Position();
  std::vector<EntityId> nearby;
  ctx_.sys.monsters->QueryAlive(heroPos, minDist + 0.25, nearby);
  Vec2 totalPush;
  for (EntityId id : nearby) {
    const MonsterInstance* m = ctx_.sys.monsters->Find(id);
    if (m == nullptr || !m->IsAlive()) continue;
    totalPush = totalPush + CircleSeparationDelta(heroPos, m->pos, minDist);
  }
  if (totalPush.LengthSq() > 1e-12) {
    const double len = totalPush.Length();
    if (len > minDist * 0.5) totalPush = totalPush * (minDist * 0.5 / len);
    ctx_.sys.locomotion->ApplySoftSeparation(totalPush);
  }
}

void CombatSystem::PlaceElementalSurface(SurfaceKind surface, Vec2 origin, double radius, double durationMs, double dps,
                                         EntityId source, std::string_view abilityId) {
  if (surface == SurfaceKind::None || !(radius > 0.0) || !(durationMs > 0.0)) return;
  const double now = ctx_.Now();
  HazardEntry h;
  h.source = source;
  h.abilityId = std::string(abilityId);
  h.shape.kind = AbilityShapeKind::Circle;
  h.shape.radius = radius;
  h.origin = origin;
  h.dir = Vec2(1.0, 0.0);
  h.startMs = now;
  h.tickMs = 1000.0;
  h.pulseAtStart = false;
  if (source == kHeroEntityId) {
    h.heroTickDamage = 0.0;
    h.hitsMonsters = dps > 0.0;
    h.monsterTickDamage = dps;
  } else {
    h.heroTickDamage = dps;
    h.hitsMonsters = false;
    h.monsterTickDamage = 0.0;
    if (surface == SurfaceKind::Ice) {
      h.hasStatus = true;
      h.status.status = StatusType::Slow;
      h.status.valueKind = StatusValueKind::Fixed;
      h.status.amount = 30.0;
      h.status.hasDuration = true;
      h.status.durationMs = 2000;
    }
  }
  h.damageType = surface == SurfaceKind::Fire          ? DamageType::Fire
                 : surface == SurfaceKind::Ice         ? DamageType::Ice
                 : surface == SurfaceKind::PoisonMiasma ? DamageType::Poison
                 : surface == SurfaceKind::Electrified ? DamageType::Lightning
                                                       : DamageType::Physical;
  h.surface = surface;
  h.sourceFaction = source == kHeroEntityId ? Faction::Hero : Faction::Monster;
  const uint32_t id = hazards_.Add(h, durationMs);
  ctx_.events.Emit(EvHazard{id, h.source, h.abilityId, h.shape, h.origin, h.dir, h.damageType, now, now + durationMs,
                            h.tickMs, h.surface, h.sourceFaction});
}

bool CombatSystem::TriggerSurfaceChemistry(Vec2 center, double radius, DamageType hitType, double baseDamage,
                                           EntityId source) {
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  uint32_t matchedHazardId = 0;
  ElementalReactionKind reaction = ElementalReactionKind::Detonate;
  Vec2 reactionPos = center;
  bool found = false;

  // Check overlapping elemental surfaces in HazardField first.
  for (const HazardEntry& h : hazards_.Entries()) {
    if (h.surface == SurfaceKind::None) continue;
    const double hr = h.shape.radius > 0.0 ? h.shape.radius : 1.5;
    if (Dist(center, h.origin) > hr + radius) continue;
    if (EvaluateSurfaceReaction(h.surface, hitType, reaction)) {
      matchedHazardId = h.id;
      reactionPos = h.origin;
      found = true;
      break;
    }
  }

  // Also check Frozen status on nearby monsters for Shatter (Physical/Fire hit vs Frozen target)!
  if (!found && (hitType == DamageType::Physical || hitType == DamageType::Fire) && ctx_.sys.monsters != nullptr &&
      ctx_.sys.status != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(center, (std::max)(1.0, radius), nearby);
    for (EntityId id : nearby) {
      if (ctx_.sys.status->Has(id, StatusType::Freeze)) {
        reaction = ElementalReactionKind::Shatter;
        if (const MonsterInstance* m = ctx_.sys.monsters->Find(id)) reactionPos = m->pos;
        found = true;
        break;
      }
    }
  }

  if (!found) return false;
  if (matchedHazardId != 0) hazards_.Remove(matchedHazardId);
  // M2 (2.A): Mage refunds +8% Max Mana when triggering an Elemental Reaction (Shatter / Detonate / Overload).
  if (source == kHeroEntityId && ctx_.sys.hero != nullptr && ctx_.sys.hero->Class() == ClassId::Mage) {
    ctx_.sys.hero->RestoreMana(std::floor(ctx_.sys.hero->MaxMana() * 0.08));
  }

  double blastRadius = c3a.chemistry.detonateRadius;
  double dmgMul = c3a.chemistry.detonateDamageMul;
  DamageType blastType = DamageType::Fire;
  const char* labelKey = "ui.combat3a.reaction.detonate";
  if (reaction == ElementalReactionKind::Shatter) {
    blastRadius = c3a.chemistry.shatterRadius;
    dmgMul = c3a.chemistry.shatterDamageMul;
    blastType = DamageType::Ice;
    labelKey = "ui.combat3a.reaction.shatter";
    // Wave 2 Boon: frost_shatter_echo -> Shatter +60%/95%/130% AoE dmg + 15%/22%/30% MaxHP frost barrier!
    if (ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->BoonRank("frost_shatter_echo") > 0) {
      dmgMul *= (1.0 + ctx_.sys.labyrinth->BoonValue("frost_shatter_echo"));
      if (ctx_.sys.hero != nullptr) {
        const double shield = std::floor(ctx_.sys.hero->MaxHp() * ctx_.sys.labyrinth->BoonSecondary("frost_shatter_echo"));
        action_.frostBarrier = (std::max)(action_.frostBarrier, shield);
        action_.frostBarrierUntilMs = ctx_.Now() + 8000.0;
      }
    }
  } else if (reaction == ElementalReactionKind::Overload) {
    blastRadius = c3a.chemistry.overloadRadius;
    dmgMul = c3a.chemistry.overloadDamageMul;
    blastType = DamageType::Lightning;
    labelKey = "ui.combat3a.reaction.overload";
  }

  const double reactionDmg = (std::max)(15.0, std::floor((std::max)(baseDamage, 20.0) * dmgMul));
  int32_t targetsHit = 0;
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> blastTargets;
    ctx_.sys.monsters->QueryAlive(reactionPos, blastRadius, blastTargets);
    for (EntityId mid : blastTargets) {
      const MonsterInstance* m = ctx_.sys.monsters->Find(mid);
      if (m == nullptr || !m->IsAlive()) continue;
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = reactionDmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = reactionPos;
      req.attacker = source;
      req.source = KillSource::Environment;
      req.element = blastType;
      req.skillId = "elemental_reaction";
      req.impactBurst = true;
      DamageMonster(req);
      ++targetsHit;
      if (reaction == ElementalReactionKind::Overload) {
        ApplyStatus(mid, StatusType::Stun, 1.0, c3a.chemistry.overloadStunMs, source);
      } else if (reaction == ElementalReactionKind::Shatter && ctx_.sys.status != nullptr) {
        ctx_.sys.status->Remove(mid, StatusType::Freeze);
      }
      ApplyPoiseDamage(mid, 22.0);
    }
  }

  ctx_.events.Emit(EvElementalReaction{reaction, reactionPos, blastRadius, reactionDmg, targetsHit});
  EvFloatingText ft;
  ft.kind = FloatingTextKind::Custom;
  ft.anchor = kNoEntity;
  ft.pos = reactionPos;
  ft.text = MakeLoc(labelKey);
  ctx_.events.Emit(ft);
  Shake(140, 0.009);
  return true;
}

void CombatSystem::DetonateTarBarrel(Vec2 pos, EntityId source) {
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  const int32_t level = ctx_.sys.hero != nullptr ? ctx_.sys.hero->Level() : 1;
  const double dmg = c3a.chemistry.barrelDamageBase + static_cast<double>(level) * c3a.chemistry.barrelDamagePerLevel;
  const double radius = c3a.chemistry.barrelExplosionRadius;

  // 1. React with any pre-existing overlapping surface FIRST (never self-detonating our own fresh patch).
  TriggerSurfaceChemistry(pos, radius, DamageType::Fire, dmg, source);

  // 2. Chain-detonate adjacent tar barrels within blast radius.
  if (ctx_.sys.zone != nullptr) {
    std::vector<EntityId> adjacentBarrels;
    for (const DestructibleProp& p : ctx_.sys.zone->Props()) {
      if (!p.destroyed && Dist(pos, p.pos) <= radius) adjacentBarrels.push_back(p.id);
    }
    for (EntityId pid : adjacentBarrels) {
      bool destroyed = false;
      bool exploded = false;
      Vec2 propPos;
      if (ctx_.sys.zone->DamageProp(pid, dmg, Vec2(1.0, 0.0), destroyed, exploded, propPos) && destroyed && exploded) {
        DetonateTarBarrel(propPos, source);
      }
    }
  }

  // 3. Blast nearby monsters with the barrel's fire explosion.
  if (ctx_.sys.monsters != nullptr) {
    std::vector<EntityId> nearby;
    ctx_.sys.monsters->QueryAlive(pos, radius, nearby);
    for (EntityId mid : nearby) {
      MonsterHitRequest req;
      req.monster = mid;
      req.amount = dmg;
      req.isCrit = false;
      req.hasFrom = true;
      req.from = pos;
      req.attacker = source;
      req.source = KillSource::Environment;
      req.element = DamageType::Fire;
      req.skillId = "tar_barrel";
      req.impactBurst = true;
      DamageMonster(req);
      ApplyPoiseDamage(mid, 35.0);
    }
  }
  // 4. Leave a persistent burning Fire surface patch for follow-up Ice/Lightning chemistry!
  PlaceElementalSurface(SurfaceKind::Fire, pos, radius * 0.85, 6000.0, 0.0, source, "tar_barrel_fire");
  EvFloatingText ft;
  ft.kind = FloatingTextKind::Custom;
  ft.anchor = kNoEntity;
  ft.pos = pos;
  ft.text = MakeLoc("ui.combat3a.barrelExplode");
  ctx_.events.Emit(ft);
}

bool CombatSystem::SetSkillMorph(int32_t skillIndex, uint8_t morph) {
  Hero& hero = *ctx_.sys.hero;
  if (hero.Life() != HeroLife::Alive) return false;
  const int32_t unlockRank = ctx_.data.Combat().action3a.morph.unlockRank;
  SkillBook& book = hero.Skills();
  if (!book.SetMorph(skillIndex, morph, unlockRank)) return false;
  ctx_.events.Emit(EvSkillMorphChanged{book.Skill(skillIndex).id, skillIndex, morph});
  return true;
}

bool CombatSystem::Respec(bool stats, bool skills) {
  if (!HeroAlive() || (!stats && !skills)) return false;
  Hero& hero = *ctx_.sys.hero;
  const Combat3ADef& c3a = ctx_.data.Combat().action3a;
  const int64_t goldCost = static_cast<int64_t>(c3a.respec.baseGoldCost) +
                           static_cast<int64_t>(hero.Level()) * static_cast<int64_t>(c3a.respec.goldPerLevel);

  // Spend 1 respec token if available from K6 permanent rewards, otherwise gold.
  if (ctx_.session.permanentRewards.respecTokens > 0) {
    --ctx_.session.permanentRewards.respecTokens;
    ctx_.events.Log(MakeLoc("ui.combat3a.respec.usedToken"), LogType::Info);
  } else {
    if (ctx_.sys.rewards == nullptr || !ctx_.sys.rewards->SpendGold(goldCost, GoldReason::Respec)) {
      ctx_.events.Log(MakeLoc("ui.combat3a.respec.noGold", {{"cost", ToStr(goldCost)}}), LogType::System);
      ctx_.events.Sfx(SfxId::Error);
      return false;
    }
  }

  if (stats) {
    hero.ResetAllocatedStats();
  }
  if (skills) {
    const int32_t refunded = hero.Skills().ResetForRespec();
    hero.GrantFreePoints(0, refunded);
    ctx_.events.Emit(EvHotbarChanged{});
  }
  const ItemBaseDef* wb = ActiveWeaponBase(ctx_);
  const ItemBaseDef* ob = nullptr;
  if (ctx_.sys.inventory != nullptr) {
    if (const ItemInstance* off = ctx_.sys.inventory->Items().Equipped(EquipSlot::Offhand)) {
      ob = ctx_.data.Items().FindBase(off->baseId);
    }
  }
  hero.RecalcDerived(ctx_.equip, wb, ob);
  ctx_.events.Log(MakeLoc("ui.combat3a.respec.done"), LogType::Info);
  return true;
}

}  // namespace abyss
