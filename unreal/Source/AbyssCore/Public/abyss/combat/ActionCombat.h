// 3A Action-RPG spatial combat primitives, poise, knockback, elemental chemistry, and per-hero action state (Wave 1).
//
// Pure geometry / math helpers (SweepArc, SweepCapsule, CircleSeparationDelta, ComputeKnockbackDestination,
// ComputeMonsterMaxPoise, ResolveWeaponArchetype, ComputePrimaryStatBonus, EvaluateSurfaceReaction) are unit-testable
// without a SimContext; ActionCombatState holds the hero's live combo, parry, heavy charge, shield guard, and awakening
// state inside CombatSystem.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Platform.h"
#include "abyss/base/Stats.h"
#include "abyss/base/Timers.h"
#include "abyss/base/Types.h"
#include "abyss/data/CombatData.h"
#include "abyss/data/ItemData.h"
#include "abyss/data/SkillData.h"
#include "abyss/monsters/Monster.h"
#include "abyss/sim/SimTypes.h"

namespace abyss {

// Candidate target for spatial sweeps (monsters or destructible props).
struct SpatialTarget {
  EntityId id = kNoEntity;
  Vec2 pos;
  double radius = 0.35;
};

// Arc sweep centered at `origin` facing unit vector `aimDir` with total cone angle `arcDeg` and reach `range`.
// Returns matching ids in deterministic ascending distance (then candidate order).
ABYSS_API std::vector<EntityId> SweepArc(Vec2 origin, Vec2 aimDir, double range, double arcDeg,
                                         std::span<const SpatialTarget> candidates);

// Capsule (swept segment) query from `start` to `end` with half-width `halfWidth`.
// Returns matching ids in deterministic projection order along the segment (then candidate order).
ABYSS_API std::vector<EntityId> SweepCapsule(Vec2 start, Vec2 end, double halfWidth,
                                             std::span<const SpatialTarget> candidates);

// Soft-body circle separation: computes the push delta applied to `selfPos` to separate from overlapping `otherPos`
// within `minDist` (default 0.38 tiles). Returns zero when separated.
ABYSS_API Vec2 CircleSeparationDelta(Vec2 selfPos, Vec2 otherPos, double minDist);

// Directional knockback with wall-slam detection and optional leash clamp (M1).
struct KnockbackResult {
  Vec2 destination;
  bool moved = false;
  bool wallSlam = false;
};
ABYSS_API KnockbackResult ComputeKnockbackDestination(Vec2 origin, Vec2 dir, double distanceTiles,
                                                      const std::function<bool(int32_t, int32_t)>& walkable,
                                                      bool hasLeash = false, Vec2 leashCentre = {},
                                                      double leashRange = 0.0);

// Enemy maximum poise from MonsterInstance role / elite flags and Combat3ADef tuning.
ABYSS_API double ComputeMonsterMaxPoise(const Combat3ADef& cfg, const MonsterInstance& m);

// Resolves weapon archetype from an optional equipped weapon base (nullptr -> Unarmed).
ABYSS_API const WeaponArchetypeDef& ResolveWeaponArchetype(const Combat3ADef& cfg, const ItemBaseDef* weaponBase);

// Primary stat scaling for 3A combat:
//   - Weapon basic attacks use the weapon archetype's primaryStat (STR Sword/Axe/Mace, DEX Dagger/Bow, INT Staff/Wand).
//   - Skills use DEX for Rogue physical/poison skills, INT for Fire/Ice/Lightning/Arcane skills, STR for Warrior physical.
ABYSS_API PrimaryStat SkillScalingStat(ClassId cls, DamageType damageType);
ABYSS_API double PrimaryStatValue(const PrimaryStats& stats, PrimaryStat stat);

// Elemental surface chemistry lookup: returns true and fills `outReaction` when incoming `hitType` triggers a reaction
// on an existing `surface`.
//   - Ice / Freeze + Physical/Heavy/Fire -> Shatter
//   - Oil / PoisonMiasma + Fire -> Detonate
//   - Oil / PoisonMiasma / Ice + Lightning (or Electrified + Fire/Ice) -> Overload
ABYSS_API bool EvaluateSurfaceReaction(SurfaceKind surface, DamageType hitType, ElementalReactionKind& outReaction);

// Maps a damage type / status to the surface it leaves behind (if any).
ABYSS_API SurfaceKind SurfaceForDamageType(DamageType type);

// Live per-hero 3A action combat state owned by CombatSystem.
struct ActionCombatState {
  // 3-hit primary combo chain (Attack01 -> Attack02 -> Attack03)
  int32_t comboStep = 0;  // 0, 1, 2
  double comboResetAtMs = 0;
  // Pending spatial primary/heavy strike timer bookkeeping
  TimerId pendingAttackTimer = kNoTimer;
  Vec2 pendingAimDir{1, 0};
  int32_t pendingComboStep = 0;
  bool pendingHeavy = false;
  double pendingHeavyChargeMs = 0;
  EntityId pendingLockedTarget = kNoEntity;
  // Timed Parry / Deflect (RMB tap)
  double parryActiveUntilMs = 0;
  double parryCooldownUntilMs = 0;
  Vec2 parryAimDir{1, 0};
  // Heavy Charge / Shield Guard (RMB hold)
  bool heavyCharging = false;
  double heavyChargeStartMs = 0;
  Vec2 heavyAimDir{1, 0};
  bool shieldGuarding = false;
  Vec2 guardAimDir{1, 0};
  // Perfect-Dodge window
  double rollStartMs = -1e300;
  bool perfectDodgeClaimed = false;
  // Active Class Awakening (R at 100 Spirit)
  bool awakened = false;
  double awakenedUntilMs = 0;
  // 200 ms primary combo input buffer (so early LMB presses during swing recovery chain cleanly)
  bool bufferedPrimary = false;
  double bufferedPrimaryUntilMs = 0;
  Vec2 bufferedPrimaryAimDir{1, 0};
  bool bufferedPrimaryHasPoint = false;
  Vec2 bufferedPrimaryPoint;
  EntityId bufferedPrimaryHover = kNoEntity;
  // Wave 2: Frost Shatter Echo barrier & Ash-Phoenix Ring defiance ICD.
  double frostBarrier = 0;
  double frostBarrierUntilMs = 0;
  double ashPhoenixReadyAtMs = 0;
  bool procGuard = false;

  void ClearPrimaryBuffer() {
    bufferedPrimary = false;
    bufferedPrimaryUntilMs = 0;
    bufferedPrimaryHasPoint = false;
    bufferedPrimaryHover = kNoEntity;
  }

  void ResetForZone() {
    comboStep = 0;
    comboResetAtMs = 0;
    pendingAttackTimer = kNoTimer;
    pendingComboStep = 0;
    pendingHeavy = false;
    pendingHeavyChargeMs = 0;
    pendingLockedTarget = kNoEntity;
    parryActiveUntilMs = 0;
    parryCooldownUntilMs = 0;
    heavyCharging = false;
    heavyChargeStartMs = 0;
    shieldGuarding = false;
    rollStartMs = -1e300;
    perfectDodgeClaimed = false;
    awakened = false;
    awakenedUntilMs = 0;
    frostBarrier = 0;
    frostBarrierUntilMs = 0;
    procGuard = false;
    ClearPrimaryBuffer();
  }
};

}  // namespace abyss
