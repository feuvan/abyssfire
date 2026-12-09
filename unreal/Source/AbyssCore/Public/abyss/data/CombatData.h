// Combat constants: input/dodge, projectile & animation timing, hit feedback, elite affixes, difficulty, soul echo.
// Sources: combat_input.json, projectile_timing.json, anim_timing.json, hit_feedback.json, elite_affixes.json,
// difficulty.json, soul_echo.json. Spec: combat-feel.md (all sections), monsters-ai.md 4.2.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Platform.h"
#include "abyss/base/Stats.h"
#include "abyss/data/MonsterData.h"

namespace abyss {

// combat_input.json (combat-feel.md 6.1, 8, 9).
struct CombatInputDef {
  double inputBufferMs = 180;
  double dodgeCooldownMs = 900;
  double dodgeInvulnerabilityMs = 220;
  std::array<double, EnumCount<ClassId>()> dodgeDistanceTiles{};  // per class
  double dodgeStepTiles = 0.25;
  double dodgeMinTiles = 0.5;
  double dodgeDefaultDirX = 1, dodgeDefaultDirY = -1;
  int32_t gamepadDodgeButton = 1;
  int32_t gamepadTargetCycleButton = 4;
  std::vector<int32_t> gamepadSkillButtons;
  double targetCycleRangeTiles = 14;
  double monsterSwingScanRadiusTiles = 12;
  double monsterMeleeReachMul = 1.35, monsterMeleeReachAdd = 0.5;
  double monsterRangedThreshold = 2.5;
  double monsterProjectileMsPerPx = 2, monsterProjectileMinMs = 200, monsterProjectileMaxMs = 500;
  double combatStateOffDebounceMs = 1500;
  double monsterRespawnMs = 15000;
  double holdMoveRepathMs = 120;
};

// projectile_timing.json (combat-feel.md 6.4-6.5, 10).
struct ProjectileTimingTable {
  double isoTileWidthPx = 64, isoTileHeightPx = 32;
  double pxPerTileProjectile = 36, pxPerTileVfx = 45;  // must equal Units.h (validated)
  double chestHeightPx = 18;
  double monsterProjectileMsPerPx = 2, monsterProjectileMinMs = 200, monsterProjectileMaxMs = 500;
  // hero beats at speed 1 (validated against anim_timing.contact)
  std::array<double, EnumCount<ClassId>()> heroContactMsAtSpeed1{};
  std::array<double, EnumCount<ClassId>()> heroCastReleaseMs{};
};

// One CharacterAnimator preset (anim_timing.json presets.<rig>), every field verbatim.
struct AnimConfigDef {
  double idleBobAmount = 0, idleBobSpeed = 0, idleScalePulse = 0, idleSwayX = 0;
  double walkBobAmount = 0, walkBobSpeed = 0, walkTilt = 0, walkSquash = 0;
  double attackLunge = 0, attackDuration = 0, attackSquash = 0, attackWindup = 0;
  bool attackShake = false;
  double attackContact = 1;
  double castLean = 0, castDuration = 0;
  bool castGlow = false;
  double dodgeDuration = 0;
  double hurtKnockback = 0, hurtDuration = 0;
  bool hurtFlash = false;
  std::string deathStyle;
  double deathDuration = 0;
  double idleFrameRate = 0, walkFrameRate = 0, attackFrameRate = 0, castFrameRate = 0, hurtFrameRate = 0,
         dodgeFrameRate = 0, deathFrameRate = 0;
};

// Derived contact table per rig (anim_timing.json contact.<rig>, combat-feel.md 10.1).
struct RigContactDef {
  int32_t attackFrames = 0;
  double attackFps = 0;
  int32_t contactFrame = 0;
  double contactMsAtSpeed1 = 0;
  double frameContactMs = 0;
  bool hasCastReleaseMs = false;
  double castReleaseMs = 0;
  double fullSpeedBelowIntervalMs = 0;
};

struct AnimTransition {
  std::string from, to;
  double ms = 0;
};

struct ABYSS_API AnimTimingTable {
  std::array<AnimConfigDef, EnumCount<AnimRig>()> presets{};
  std::array<RigContactDef, EnumCount<AnimRig>()> contact{};
  AnimRig fallbackPreset = AnimRig::Humanoid;
  double castPhaseCharge = 0.46, castPhaseRelease = 0.2, castPhaseRecover = 0.34;
  double attackWindupOfContact = 0.62, attackStrikeOfContact = 0.38, attackRecoverMinMs = 70;
  double attackSpeedIntervalFactor = 0.9, attackSpeedScaleMin = 0.35, attackSpeedScaleMax = 1;
  std::vector<AnimTransition> transitions;
  double transitionDefaultMs = 80;

  const AnimConfigDef& Preset(AnimRig r) const { return presets[static_cast<size_t>(r)]; }
  const RigContactDef& Contact(AnimRig r) const { return contact[static_cast<size_t>(r)]; }
  double TransitionMs(std::string_view from, std::string_view to) const;
};

// hit_feedback.json (combat-feel.md 11).
struct HitProfileDef {
  double targetStopMs = 0, attackerStopMs = 0, flashMs = 0, recoil = 0, shakeMs = 0, shakeIntensity = 0;
  int32_t sparks = 0;
  double ringRadius = 0;
};

// Skill-authored camera shake (hit_feedback.json skillShakes, combat-feel 11.5): SkillEffectSystem's FxEngine.shake with
// its own throttle. Vfx: when the skill's VFX starts (EvSkillVfx) + delayMs; Impact: when its projectile / fall lands.
enum class SkillShakeAnchor : uint8_t { Vfx, Impact };
ABYSS_ENUM_STRINGS(SkillShakeAnchor, "vfx", "impact")

struct SkillShakeDef {
  std::string skillId;
  double durationMs = 0;
  double intensity = 0;
  double delayMs = 0;
  SkillShakeAnchor at = SkillShakeAnchor::Vfx;
};

struct HitFeedbackTable {
  std::array<HitProfileDef, EnumCount<HitWeight>()> profiles{};
  double heavyRatio = 0.25, normalRatio = 0.06;
  double monsterHitAttackerStopFactor = 0.6;
  double eliteKillSlowMoDurationMs = 200, eliteKillSlowMoTimeScale = 0.4;
  std::array<uint32_t, EnumCount<ClassId>()> classImpactColors{};
  uint32_t fallbackImpactColor = 0;
  double aoeHitShakeDurationMs = 100, aoeHitShakeBase = 0.004, aoeHitShakePerHit = 0.001;
  double playerHitShakeCritMs = 150, playerHitShakeCritIntensity = 0.008;
  double playerHitShakePerRatio = 0.01, playerHitShakeMin = 0.002, playerHitShakeMax = 0.006;
  double playerHitShakeMsBase = 50, playerHitShakeMsPerRatio = 100, playerHitShakeMsMin = 50,
         playerHitShakeMsMax = 120;
  double shakeThrottleMs = 100;
  double skillShakeThrottleMs = 120;
  std::vector<SkillShakeDef> skillShakes;  // file order
  uint32_t painTintColor = 0;
  double painTintMs = 100;
  double lowHpBelowRatio = 0.3;
  double lowHpStrengthBase = 0.2, lowHpStrengthPerSeverity = 0.25, lowHpPulse = 0.05, lowHpPulseRate = 0.005;
  double lowHpRadiusBase = 0.7, lowHpRadiusPerSeverity = 0.15;

  const HitProfileDef& Profile(HitWeight w) const { return profiles[static_cast<size_t>(w)]; }
  // The skill's authored shake: its index in skillShakes (-1 when none) / the row (nullptr).
  int32_t SkillShakeIndex(std::string_view skillId) const {
    for (size_t i = 0; i < skillShakes.size(); ++i) {
      if (skillShakes[i].skillId == skillId) return static_cast<int32_t>(i);
    }
    return -1;
  }
  const SkillShakeDef* FindSkillShake(std::string_view skillId) const {
    const int32_t i = SkillShakeIndex(skillId);
    return i >= 0 ? &skillShakes[static_cast<size_t>(i)] : nullptr;
  }
};

// elite_affixes.json (combat-feel.md 17). Dark remake K3 appends `unburied` (monsters.md 3: the Unburied rise as
// an affix): a type the roll pool holds only when elite_affixes.json defines it and lists it in `order`.
enum class EliteAffixType : uint8_t {
  FireEnhanced,
  Swift,
  Teleporting,
  ExtraStrong,
  CurseAura,
  Vampiric,
  Frozen,
  Unburied,
};
ABYSS_ENUM_STRINGS(EliteAffixType, "fire_enhanced", "swift", "teleporting", "extra_strong", "curse_aura", "vampiric",
                   "frozen", "unburied")

struct EliteAffixDef {
  EliteAffixType type = EliteAffixType::FireEnhanced;
  std::string name, nameEn;
  double damageMult = 1, speedMult = 1, hpMult = 1, defenseMult = 1;
  double extraFireDamage = 0;
  double teleportCooldownMs = 0;
  double curseAuraRadius = 0, curseAuraReduction = 0;
  double lifestealFraction = 0;
  double freezeChance = 0;
  uint32_t vfxColor = 0;
  double lootQualityBonus = 0;
  // Dark remake K3 (implementation-plan.md 3 K3, monsters.md 3; optional keys of a definition): what an elite with
  // this affix leaves where it dies (Scorched's burst, Gravecold's frost ring), its own rise (the Unburied affix), and
  // the monster families that may roll it (empty = every monster; MonsterDef::family).
  MonsterOnDeathDef onDeath;
  MonsterRiseAgainDef riseAgain;
  std::vector<std::string> families;
};

struct ZoneAffixCount {
  std::string zoneId;
  int32_t min = 1, max = 1;
};

struct ABYSS_API EliteAffixTable {
  std::vector<EliteAffixType> order;  // roll pool order
  std::array<EliteAffixDef, EnumCount<EliteAffixType>()> defs{};
  std::vector<ZoneAffixCount> zoneCounts;
  int32_t defaultCountMin = 1, defaultCountMax = 1;
  double freezeChanceCap = 0.5;
  double teleportWindowDistSqMin = 4, teleportWindowDistSqMax = 225;
  double teleportOffsetMin = 1, teleportOffsetMax = 2;
  double curseBuffDurationMs = 2000, curseLogIntervalMs = 2000;
  std::string curseTag = "curseAura";
  StatusType frozenOnHitStatus = StatusType::Slow;
  double frozenOnHitValue = 30, frozenOnHitDurationMs = 2500;

  const EliteAffixDef& Def(EliteAffixType t) const { return defs[static_cast<size_t>(t)]; }
  // K3: whether a monster of `family` may roll the affix (its `families`, empty = any).
  bool RollableFor(EliteAffixType t, std::string_view family) const;
  // [min, max] affix count for a zone (default when unknown).
  void CountFor(std::string_view zoneId, int32_t& outMin, int32_t& outMax) const;
};

// difficulty.json (combat-feel.md 14).
struct DifficultyDef {
  double hpMul = 1, damageMul = 1, defenseMul = 1, expMul = 1;
  int32_t lootLevelBonus = 0;
  double lootQualityBonus = 0;
  int32_t lootExtraAffixes = 0;
};

struct DifficultyTable {
  std::array<DifficultyDef, EnumCount<Difficulty>()> defs{};
  std::string unlockBossId = "demon_lord";
  std::string unlockZoneId = "abyss_rift";
  const DifficultyDef& Def(Difficulty d) const { return defs[static_cast<size_t>(d)]; }
};

// soul_echo.json (combat-feel.md 15).
struct SoulEchoDef {
  int32_t minLevel = 5;
  std::array<double, EnumCount<Difficulty>()> goldShare{};
  std::array<double, EnumCount<Difficulty>()> expShare{};
  double claimRangeTiles = 1.5;
};

// combat_3a.json (Wave 1 3A Action-RPG Combat & Buildcraft).
enum class WeaponArchetypeId : uint8_t { Unarmed, Sword, Axe, Mace, Dagger, Bow, Staff, Wand, Shield };
ABYSS_ENUM_STRINGS(WeaponArchetypeId, "unarmed", "sword", "axe", "mace", "dagger", "bow", "staff", "wand", "shield")

enum class WeaponFinisherKind : uint8_t { Cleave, Pierce, Splash };
ABYSS_ENUM_STRINGS(WeaponFinisherKind, "cleave", "pierce", "splash")

struct WeaponArchetypeDef {
  WeaponArchetypeId id = WeaponArchetypeId::Unarmed;
  bool ranged = false;
  bool offhand = false;
  double rangeTiles = 1.65;
  double arcDeg = 110.0;
  double attackSpeedMs = 760.0;
  PrimaryStat primaryStat = PrimaryStat::Str;
  double poiseRating = 1.0;
  std::array<double, 3> comboMultipliers{1.0, 1.15, 1.45};
  WeaponFinisherKind finisher = WeaponFinisherKind::Cleave;
  double finisherArcDeg = 160.0;
  double finisherRangeBonus = 0.35;
  double lungeTiles = 0.25;
  double projectileSpeedTilesPerSec = 0.0;
  double blockMitigation = 0.0;
  double blockArcDeg = 0.0;
};

struct Combat3AParryDef {
  double windowMs = 180.0;
  double cooldownMs = 750.0;
  double poiseDamage = 75.0;
  double spiritGain = 30.0;
  double riposteDurationMs = 2500.0;
  double riposteDamageBonus = 0.35;
  double reflectSpeedMul = 1.6;
  double reflectDamageMul = 2.5;
};

struct Combat3AHeavyDef {
  double maxChargeMs = 650.0;
  double minDamageMul = 1.25;
  double maxDamageMul = 2.40;
  double minPoiseMul = 2.0;
  double maxPoiseMul = 3.8;
  double shieldGuardMitigation = 0.70;
  double shieldGuardArcDeg = 120.0;
  double passiveShieldBlockChance = 0.25;
  double passiveShieldBlockMitigation = 0.40;
};

struct Combat3ADodgeRollDef {
  double durationMs = 280.0;
  double perfectWindowMs = 160.0;
  double slowMoDurationMs = 140.0;
  double slowMoTimeScale = 0.35;
  double perfectSpiritGain = 25.0;
  double perfectCdrMs = 1500.0;
};

struct Combat3APhysicsDef {
  double separationRadiusTiles = 0.38;
  double knockbackBaseTiles = 0.65;
  double heavyKnockbackTiles = 1.35;
  double wallSlamDamageBonus = 0.35;
  double wallSlamPoiseBonus = 0.40;
};

struct Combat3APoiseDef {
  double baseMonsterPoise = 45.0;
  double elitePoiseMul = 2.2;
  double bossPoiseMul = 4.5;
  double staggerDurationMs = 2600.0;
  double regenDelayMs = 3500.0;
  double regenPerSecPct = 0.20;
  double executionRangeTiles = 2.2;
  double executionDamageMul = 4.0;
  double executionBossDamageMul = 2.2;
  double executionHealPct = 0.15;
  double executionSpiritGain = 25.0;
};

struct Combat3AAwakeningDef {
  double durationMs = 7000.0;
  double aoeRadius = 3.6;
  double aoeDamageMul = 2.6;
  double warriorShockwaveRange = 4.2;
  double warriorShockwaveArcDeg = 140.0;
  double warriorLeechPct = 0.12;
  double mageCooldownRateMul = 2.0;
  int32_t mageSplitCount = 3;
  double mageSplitSpreadDeg = 26.0;
  double rogueSpeedBonus = 0.35;
  double rogueEchoDamageMul = 0.55;
};

struct Combat3AChemistryDef {
  double shatterDamageMul = 1.8;
  double shatterRadius = 2.2;
  double detonateDamageMul = 2.1;
  double detonateRadius = 2.8;
  double overloadDamageMul = 1.75;
  double overloadRadius = 2.5;
  double overloadStunMs = 1200.0;
  double barrelExplosionRadius = 3.0;
  double barrelDamageBase = 45.0;
  double barrelDamagePerLevel = 12.0;
};

struct Combat3AMorphDef {
  int32_t unlockRank = 5;
  double branchADamageMul = 1.25;
  double branchARadiusMul = 1.25;
  double branchAPoiseMul = 1.20;
  double branchBCooldownMul = 0.78;
  double branchBManaMul = 0.80;
  double branchBPoiseMul = 1.35;
};

struct Combat3ARespecDef {
  int32_t baseGoldCost = 100;
  int32_t goldPerLevel = 25;
};

struct Combat3ADef {
  bool loaded = false;
  double comboChainWindowMs = 1650.0;
  double meleeLungeTiles = 0.25;
  double bowFinisherHalfWidth = 0.45;
  double staffFinisherSplashRadius = 1.65;
  double basicProjectileRadius = 0.45;
  Combat3AParryDef parry;
  Combat3AHeavyDef heavy;
  Combat3ADodgeRollDef dodgeRoll;
  Combat3APhysicsDef physics;
  Combat3APoiseDef poise;
  Combat3AAwakeningDef awakening;
  Combat3AChemistryDef chemistry;
  Combat3AMorphDef morph;
  Combat3ARespecDef respec;
  std::array<WeaponArchetypeDef, EnumCount<WeaponArchetypeId>()> archetypes{};

  const WeaponArchetypeDef& Archetype(WeaponArchetypeId id) const { return archetypes[EnumIndex(id)]; }
  static WeaponArchetypeId ArchetypeForWeaponType(WeaponType wt) {
    switch (wt) {
      case WeaponType::Sword: return WeaponArchetypeId::Sword;
      case WeaponType::Axe: return WeaponArchetypeId::Axe;
      case WeaponType::Mace: return WeaponArchetypeId::Mace;
      case WeaponType::Dagger: return WeaponArchetypeId::Dagger;
      case WeaponType::Bow: return WeaponArchetypeId::Bow;
      case WeaponType::Staff: return WeaponArchetypeId::Staff;
      case WeaponType::Wand: return WeaponArchetypeId::Wand;
      case WeaponType::Shield: return WeaponArchetypeId::Shield;
    }
    return WeaponArchetypeId::Unarmed;
  }
};

struct CombatTables {
  CombatInputDef input;
  ProjectileTimingTable projectiles;
  AnimTimingTable anim;
  HitFeedbackTable hitFeedback;
  EliteAffixTable eliteAffixes;
  DifficultyTable difficulty;
  SoulEchoDef soulEcho;
  Combat3ADef action3a;
};

}  // namespace abyss
