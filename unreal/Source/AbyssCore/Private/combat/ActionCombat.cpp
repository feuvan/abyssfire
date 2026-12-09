// 3A Action-RPG spatial combat primitives, poise, knockback, and elemental chemistry (Wave 1).
#include "abyss/base/Platform.h"

#include "abyss/combat/ActionCombat.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "abyss/base/Math.h"

namespace abyss {

namespace {

Vec2 SafeUnit(Vec2 v, Vec2 fallback = Vec2(1.0, 0.0)) {
  const double len = v.Length();
  return len > 1e-9 ? v / len : fallback;
}

}  // namespace

std::vector<EntityId> SweepArc(Vec2 origin, Vec2 aimDir, double range, double arcDeg,
                               std::span<const SpatialTarget> candidates) {
  std::vector<std::pair<double, size_t>> hits;
  if (!(range > 0.0) || candidates.empty()) return {};
  const Vec2 dir = SafeUnit(aimDir);
  const double halfRad = Clamp(arcDeg, 0.0, 360.0) * 0.5 * kPi / 180.0;
  const double cosHalf = arcDeg >= 359.5 ? -1.0 : std::cos(halfRad);
  for (size_t i = 0; i < candidates.size(); ++i) {
    const SpatialTarget& t = candidates[i];
    const Vec2 rel = t.pos - origin;
    const double d = rel.Length();
    const double maxDist = range + (std::max)(0.0, t.radius);
    if (d > maxDist + 1e-9) continue;
    if (d <= (std::max)(0.25, t.radius)) {
      hits.emplace_back(d, i);
      continue;
    }
    const double dot = (rel.x * dir.x + rel.y * dir.y) / d;
    if (dot + 1e-9 >= cosHalf) {
      hits.emplace_back(d, i);
    }
  }
  std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) {
    if (std::fabs(a.first - b.first) > 1e-9) return a.first < b.first;
    return a.second < b.second;
  });
  std::vector<EntityId> out;
  out.reserve(hits.size());
  for (const auto& [dist, idx] : hits) out.push_back(candidates[idx].id);
  return out;
}

std::vector<EntityId> SweepCapsule(Vec2 start, Vec2 end, double halfWidth,
                                   std::span<const SpatialTarget> candidates) {
  std::vector<std::pair<double, size_t>> hits;
  if (candidates.empty()) return {};
  const Vec2 seg = end - start;
  const double segLenSq = seg.LengthSq();
  const double segLen = std::sqrt(segLenSq);
  const double hw = (std::max)(0.0, halfWidth);
  for (size_t i = 0; i < candidates.size(); ++i) {
    const SpatialTarget& t = candidates[i];
    double proj = 0.0;
    Vec2 closest = start;
    if (segLenSq > 1e-12) {
      const Vec2 rel = t.pos - start;
      const double u = Clamp((rel.x * seg.x + rel.y * seg.y) / segLenSq, 0.0, 1.0);
      closest = start + seg * u;
      proj = u * segLen;
    }
    const double limit = hw + (std::max)(0.0, t.radius);
    if (DistSq(t.pos, closest) <= limit * limit + 1e-9) {
      hits.emplace_back(proj, i);
    }
  }
  std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b) {
    if (std::fabs(a.first - b.first) > 1e-9) return a.first < b.first;
    return a.second < b.second;
  });
  std::vector<EntityId> out;
  out.reserve(hits.size());
  for (const auto& [proj, idx] : hits) out.push_back(candidates[idx].id);
  return out;
}

Vec2 CircleSeparationDelta(Vec2 selfPos, Vec2 otherPos, double minDist) {
  if (!(minDist > 0.0)) return Vec2{};
  const Vec2 diff = selfPos - otherPos;
  const double dSq = diff.LengthSq();
  if (dSq >= minDist * minDist) return Vec2{};
  if (dSq < 1e-12) return Vec2(minDist * 0.5, 0.0);
  const double d = std::sqrt(dSq);
  const double push = (minDist - d) * 0.5;
  return (diff / d) * push;
}

KnockbackResult ComputeKnockbackDestination(Vec2 origin, Vec2 dir, double distanceTiles,
                                            const std::function<bool(int32_t, int32_t)>& walkable, bool hasLeash,
                                            Vec2 leashCentre, double leashRange) {
  KnockbackResult res;
  res.destination = origin;
  if (!(distanceTiles > 0.0)) return res;
  const Vec2 unit = SafeUnit(dir);
  constexpr double kStep = 0.2;
  const int32_t steps = (std::max)(1, static_cast<int32_t>(std::ceil(distanceTiles / kStep)));
  const double stepLen = distanceTiles / static_cast<double>(steps);
  Vec2 cur = origin;
  for (int32_t i = 0; i < steps; ++i) {
    const Vec2 cand = cur + unit * stepLen;
    if (hasLeash && leashRange > 0.0 && Dist(cand, leashCentre) > leashRange) {
      break;  // bounded by M1 leash; does not count as wall slam
    }
    const int32_t c = JsRoundInt(cand.x);
    const int32_t r = JsRoundInt(cand.y);
    if (walkable && !walkable(c, r)) {
      res.wallSlam = true;
      break;
    }
    cur = cand;
    res.moved = true;
  }
  res.destination = cur;
  return res;
}

double ComputeMonsterMaxPoise(const Combat3ADef& cfg, const MonsterInstance& m) {
  double base = cfg.poise.baseMonsterPoise + static_cast<double>(m.def.level) * 5.0;
  if (m.role == MonsterRole::StoryBoss || m.def.isMiniBoss || m.def.isSubDungeonMiniBoss) {
    base *= cfg.poise.bossPoiseMul;
  } else if (m.def.elite || !m.affixes.empty() || m.role == MonsterRole::HuntLeader) {
    base *= cfg.poise.elitePoiseMul;
  }
  return (std::max)(10.0, std::floor(base));
}

const WeaponArchetypeDef& ResolveWeaponArchetype(const Combat3ADef& cfg, const ItemBaseDef* weaponBase) {
  if (weaponBase == nullptr || !weaponBase->hasWeaponType) {
    return cfg.Archetype(WeaponArchetypeId::Unarmed);
  }
  return cfg.Archetype(Combat3ADef::ArchetypeForWeaponType(weaponBase->weaponType));
}

PrimaryStat SkillScalingStat(ClassId cls, DamageType damageType) {
  if (damageType == DamageType::Fire || damageType == DamageType::Ice || damageType == DamageType::Lightning ||
      damageType == DamageType::Arcane) {
    return PrimaryStat::Int;
  }
  if (cls == ClassId::Rogue && (damageType == DamageType::Physical || damageType == DamageType::Poison)) {
    return PrimaryStat::Dex;
  }
  if (damageType == DamageType::Poison) return PrimaryStat::Dex;
  return PrimaryStat::Str;
}

double PrimaryStatValue(const PrimaryStats& stats, PrimaryStat stat) {
  return static_cast<double>(stats.Get(stat));
}

bool EvaluateSurfaceReaction(SurfaceKind surface, DamageType hitType, ElementalReactionKind& outReaction) {
  switch (surface) {
    case SurfaceKind::Ice:
      if (hitType == DamageType::Physical || hitType == DamageType::Fire) {
        outReaction = ElementalReactionKind::Shatter;
        return true;
      }
      if (hitType == DamageType::Lightning) {
        outReaction = ElementalReactionKind::Overload;
        return true;
      }
      return false;
    case SurfaceKind::Oil:
    case SurfaceKind::PoisonMiasma:
      if (hitType == DamageType::Fire) {
        outReaction = ElementalReactionKind::Detonate;
        return true;
      }
      if (hitType == DamageType::Lightning) {
        outReaction = ElementalReactionKind::Overload;
        return true;
      }
      return false;
    case SurfaceKind::Electrified:
      if (hitType == DamageType::Fire || hitType == DamageType::Ice) {
        outReaction = ElementalReactionKind::Overload;
        return true;
      }
      return false;
    case SurfaceKind::Fire:
      if (hitType == DamageType::Ice) {
        outReaction = ElementalReactionKind::Shatter;
        return true;
      }
      if (hitType == DamageType::Lightning) {
        outReaction = ElementalReactionKind::Overload;
        return true;
      }
      return false;
    case SurfaceKind::None:
      return false;
  }
  return false;
}

SurfaceKind SurfaceForDamageType(DamageType type) {
  switch (type) {
    case DamageType::Fire: return SurfaceKind::Fire;
    case DamageType::Ice: return SurfaceKind::Ice;
    case DamageType::Poison: return SurfaceKind::PoisonMiasma;
    case DamageType::Lightning: return SurfaceKind::Electrified;
    case DamageType::Physical:
    case DamageType::Arcane:
      return SurfaceKind::None;
  }
  return SurfaceKind::None;
}

}  // namespace abyss
