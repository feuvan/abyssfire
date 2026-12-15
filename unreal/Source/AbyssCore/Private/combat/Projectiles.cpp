// Projectiles and persistent ground effects (combat-feel.md 5.2, 6.4-6.5; C4; S4; D13 T2/T4, F2).
#include "abyss/base/Platform.h"

#include "abyss/combat/Projectiles.h"

#include <algorithm>

#include "abyss/base/Math.h"
#include "abyss/base/Units.h"
#include "abyss/combat/ActionCombat.h"
#include "abyss/combat/Combat.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/pets/PetCompanion.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/world/Zone.h"

namespace abyss {

double Projectile::Progress(double nowMs) const {
  if (spec.travelMs <= 0) return 1.0;
  return std::clamp((nowMs - launchMs) / spec.travelMs, 0.0, 1.0);
}

double MonsterBoltTravelMs(const ProjectileTimingTable& t, Vec2 from, Vec2 to) {
  const double px = TilesToProjectilePx(Dist(from, to));
  return Clamp(px * t.monsterProjectileMsPerPx, t.monsterProjectileMinMs, t.monsterProjectileMaxMs);
}

double SkillTravelMs(const SkillDef& s, Vec2 from, Vec2 to) {
  if (!s.hasProjectile) return 0;
  const double px = TilesToProjectilePx(Dist(from, to));
  return Clamp(px * s.projectile.msPerPx, s.projectile.minMs, s.projectile.maxMs);
}

double SkillArrowDelayMs(const SkillDef& s, Vec2 from, Vec2 to) {
  if (!s.hasArrowDelay) return 0;
  const double px = TilesToProjectilePx(Dist(from, to));
  return (std::min)(s.arrowDelay.maxMs, px * s.arrowDelay.msPerPx);
}

int32_t GroundTickShare(int32_t total, int32_t tickIndex, int32_t ticks) {
  if (total <= 0 || ticks < 1 || tickIndex < 0 || tickIndex >= ticks) return 0;
  const int64_t t = total;
  const int64_t hi = t * (tickIndex + 1) / ticks;  // non-negative operands: integer division = floor
  const int64_t lo = t * tickIndex / ticks;
  return static_cast<int32_t>(hi - lo);
}

uint32_t MonsterBoltColor(std::string_view spriteKey) {
  if (spriteKey.find("fire") != std::string_view::npos || spriteKey.find("phoenix") != std::string_view::npos) {
    return 0xff6600;
  }
  if (spriteKey.find("ice") != std::string_view::npos) return 0x4488ff;
  return 0xcc44cc;
}

ProjectileSystem::ProjectileSystem(SimContext& ctx) : ctx_(ctx) {}

EntityId ProjectileSystem::Launch(const ProjectileSpec& spec) {
  Projectile p;
  p.id = ctx_.ids.Next();
  p.spec = spec;
  p.spec.travelMs = (std::max)(0.0, spec.travelMs);
  p.launchMs = ctx_.Now();
  p.lastPos = spec.from;
  p.timer = ctx_.timers.Schedule(p.launchMs + p.spec.travelMs, TimerOwner::Projectiles,
                                 static_cast<uint16_t>(ProjectileTimerKind::Arrive), p.id);
  ctx_.events.Emit(EvProjectileLaunched{p.id, spec.kind, spec.source, spec.target, spec.from, spec.to, p.launchMs,
                                        p.spec.travelMs, spec.vfxId, spec.color});
  projectiles_.push_back(std::move(p));
  return projectiles_.back().id;
}

void ProjectileSystem::Destroy(EntityId projectile) {
  for (size_t i = 0; i < projectiles_.size(); ++i) {
    if (projectiles_[i].id != projectile) continue;
    ctx_.timers.Cancel(projectiles_[i].timer);
    projectiles_.erase(projectiles_.begin() + static_cast<std::ptrdiff_t>(i));
    ctx_.events.Emit(EvProjectileEnded{projectile, false});
    return;
  }
}

bool ProjectileSystem::ReflectMonsterBoltsNear(Vec2 heroPos, double radius, double speedMul, double damageMul,
                                               std::vector<EntityId>& outReflectedSources) {
  const double now = ctx_.Now();
  const double rSq = radius * radius;
  std::vector<Projectile> toReflect;
  for (size_t i = 0; i < projectiles_.size();) {
    const Projectile& p = projectiles_[i];
    if (p.spec.kind != ProjectileKind::MonsterBolt || p.spec.target != kHeroEntityId) {
      ++i;
      continue;
    }
    const double t = p.Progress(now);
    const Vec2 pos(Lerp(p.spec.from.x, p.spec.to.x, t), Lerp(p.spec.from.y, p.spec.to.y, t));
    // Require the bolt aimed at the hero to actually be within the parry deflection radius!
    if (DistSq(pos, heroPos) > rSq) {
      ++i;
      continue;
    }
    ctx_.timers.Cancel(p.timer);
    toReflect.push_back(p);
    ctx_.events.Emit(EvProjectileEnded{p.id, false});
    projectiles_.erase(projectiles_.begin() + static_cast<std::ptrdiff_t>(i));
  }
  if (toReflect.empty()) return false;
  for (const Projectile& orig : toReflect) {
    outReflectedSources.push_back(orig.spec.source);
    Vec2 targetPos = orig.spec.from;
    double baseDmg = 20.0;
    if (ctx_.sys.monsters != nullptr) {
      if (const MonsterInstance* m = ctx_.sys.monsters->Find(orig.spec.source); m != nullptr && m->IsAlive()) {
        targetPos = m->pos;
        baseDmg = m->def.damage;
      }
    }
    ProjectileSpec ref;
    ref.kind = ProjectileKind::ReflectedBolt;
    ref.source = kHeroEntityId;
    ref.target = orig.spec.source;
    ref.from = heroPos;
    ref.to = targetPos;
    const double origTravel = orig.spec.travelMs > 0.0 ? orig.spec.travelMs : 250.0;
    ref.travelMs = (std::max)(80.0, origTravel / (std::max)(0.25, speedMul));
    ref.vfxId = "reflected_bolt";
    ref.color = 0xffe066;
    ref.dir = (targetPos - heroPos).Normalized();
    ref.radius = 0.55;
    ref.reflectedDamage = baseDmg * damageMul;
    Launch(ref);
  }
  return true;
}

void ProjectileSystem::TickSpatialProjectiles() {
  if (projectiles_.empty()) return;
  const double now = ctx_.Now();
  const MonsterSystem* ms = ctx_.sys.monsters;
  const ZoneRuntime* zone = ctx_.sys.zone;
  std::vector<EntityId> nearby;
  std::vector<SpatialTarget> candidates;
  auto alreadyHit = [](const std::vector<EntityId>& list, EntityId id) {
    return std::find(list.begin(), list.end(), id) != list.end();
  };
  for (size_t i = 0; i < projectiles_.size();) {
    const ProjectileKind kind = projectiles_[i].spec.kind;
    const bool bFreeAimSkill =
        ctx_.config.cursorPriorityCasting && kind == ProjectileKind::HeroSkill && projectiles_[i].spec.target == kNoEntity;
    if (kind != ProjectileKind::HeroBasic && kind != ProjectileKind::ReflectedBolt && !bFreeAimSkill) {
      ++i;
      continue;
    }
    const double t = projectiles_[i].Progress(now);
    const Vec2 prevPos = projectiles_[i].lastPos;
    const Vec2 pos(Lerp(projectiles_[i].spec.from.x, projectiles_[i].spec.to.x, t),
                   Lerp(projectiles_[i].spec.from.y, projectiles_[i].spec.to.y, t));
    projectiles_[i].lastPos = pos;
    const double hitR = (std::max)(bFreeAimSkill ? 0.55 : 0.3, projectiles_[i].spec.radius);
    const Vec2 segMid = (prevPos + pos) * 0.5;
    const double segHalf = Dist(prevPos, pos) * 0.5;
    bool consumed = false;
    if (ms != nullptr) {
      nearby.clear();
      candidates.clear();
      ms->QueryAlive(segMid, segHalf + hitR + 0.6, nearby);
      for (EntityId mid : nearby) {
        if (alreadyHit(projectiles_[i].hitIds, mid)) continue;
        const MonsterInstance* m = ms->Find(mid);
        if (m == nullptr || !m->IsAlive()) continue;
        candidates.push_back(SpatialTarget{mid, m->pos, 0.35});
      }
      const std::vector<EntityId> hits = SweepCapsule(prevPos, pos, hitR, candidates);
      for (EntityId mid : hits) {
        projectiles_[i].hitIds.push_back(mid);
        Projectile copy = projectiles_[i];
        if (bFreeAimSkill || !copy.spec.piercing) {
          ctx_.timers.Cancel(projectiles_[i].timer);
          projectiles_.erase(projectiles_.begin() + static_cast<std::ptrdiff_t>(i));
          ctx_.events.Emit(EvProjectileEnded{copy.id, true});
          consumed = true;
        }
        if (ctx_.sys.combat != nullptr) {
          if (bFreeAimSkill) {
            copy.spec.target = mid;
            ctx_.sys.combat->OnSkillProjectileArrived(copy);
          } else if (copy.spec.kind == ProjectileKind::HeroBasic) {
            ctx_.sys.combat->OnHeroBasicProjectileHit(copy, mid, false);
          } else {
            ctx_.sys.combat->OnReflectedBoltHit(copy, mid);
          }
        }
        if (consumed) break;
      }
    }
    if (consumed) continue;
    if (zone != nullptr && (kind == ProjectileKind::HeroBasic || kind == ProjectileKind::HeroSkill)) {
      candidates.clear();
      for (const DestructibleProp& prop : zone->Props()) {
        if (prop.destroyed || alreadyHit(projectiles_[i].hitIds, prop.id)) continue;
        candidates.push_back(SpatialTarget{prop.id, prop.pos, prop.radius});
      }
      const std::vector<EntityId> propHits = SweepCapsule(prevPos, pos, hitR, candidates);
      for (EntityId pid : propHits) {
        projectiles_[i].hitIds.push_back(pid);
        const Projectile copy = projectiles_[i];
        if (!copy.spec.piercing) {
          ctx_.timers.Cancel(projectiles_[i].timer);
          projectiles_.erase(projectiles_.begin() + static_cast<std::ptrdiff_t>(i));
          ctx_.events.Emit(EvProjectileEnded{copy.id, true});
          consumed = true;
        }
        if (ctx_.sys.combat != nullptr) ctx_.sys.combat->OnHeroBasicProjectileHit(copy, pid, true);
        if (consumed) break;
      }
    }
    if (!consumed) ++i;
  }
}

EntityId ProjectileSystem::StartGroundEffect(const GroundEffectSpec& spec) {
  GroundEffect g;
  g.id = ctx_.ids.Next();
  g.spec = spec;
  g.spec.ticks = (std::max)(1, spec.ticks);
  g.startMs = ctx_.Now();
  const EntityId id = g.id;
  const double duration = (std::max)(0.0, g.spec.durationMs);
  g.endTimer = ctx_.timers.Schedule(g.startMs + duration, TimerOwner::Projectiles,
                                    static_cast<uint16_t>(ProjectileTimerKind::GroundEnd), id);
  ctx_.events.Emit(EvGroundEffectStarted{id, g.spec.skillId, g.spec.vfxId, g.spec.center, g.spec.radius, g.startMs,
                                         duration, g.spec.trigger, g.spec.ticks});
  const bool periodic = g.spec.trigger == GroundTrigger::Periodic;
  if (periodic) {
    g.triggered = true;
    g.triggerMs = g.startMs;
  }
  ground_.push_back(std::move(g));
  if (periodic) FireGroundTick(id, 0);  // C4: the cast still hits at once
  return id;
}

void ProjectileSystem::EndGroundEffect(EntityId effect) {
  for (size_t i = 0; i < ground_.size(); ++i) {
    if (ground_[i].id != effect) continue;
    const bool triggered = ground_[i].triggered;
    ctx_.timers.Cancel(ground_[i].timer);
    ctx_.timers.Cancel(ground_[i].endTimer);
    ground_.erase(ground_.begin() + static_cast<std::ptrdiff_t>(i));
    ctx_.events.Emit(EvGroundEffectEnded{effect, triggered});
    return;
  }
}

GroundEffect* ProjectileSystem::FindGround(EntityId id) {
  for (GroundEffect& g : ground_) {
    if (g.id == id) return &g;
  }
  return nullptr;
}

const GroundEffect* ProjectileSystem::FindGroundEffect(EntityId id) const {
  for (const GroundEffect& g : ground_) {
    if (g.id == id) return &g;
  }
  return nullptr;
}

void ProjectileSystem::FireGroundTick(EntityId id, int32_t index) {
  GroundEffect* g = FindGround(id);
  if (g == nullptr) return;
  g->timer = kNoTimer;
  g->ticksDone = index + 1;
  const GroundEffect copy = *g;  // the callback may start / end effects (vector growth)
  if (ctx_.sys.combat != nullptr) ctx_.sys.combat->OnGroundEffectTick(copy, index);
  g = FindGround(id);
  if (g == nullptr) return;
  if (index + 1 < g->spec.ticks) {
    const double due = g->triggerMs + (index + 1) * g->TickIntervalMs();
    g->timer = ctx_.timers.Schedule(due, TimerOwner::Projectiles,
                                    static_cast<uint16_t>(ProjectileTimerKind::GroundTick), id, kNoEntity, index + 1);
  } else if (g->spec.trigger == GroundTrigger::Armed) {
    EndGroundEffect(id);  // a sprung trap ends after its last hit
  }
}

void ProjectileSystem::TickArmedTraps() {
  if (ctx_.sys.monsters == nullptr) return;
  std::vector<EntityId> fire;
  std::vector<EntityId> inside;
  for (const GroundEffect& g : ground_) {
    if (g.spec.trigger != GroundTrigger::Armed || g.triggered) continue;
    inside.clear();
    ctx_.sys.monsters->QueryAlive(g.spec.center, g.spec.radius, inside);
    if (!inside.empty()) fire.push_back(g.id);
  }
  for (EntityId id : fire) {
    GroundEffect* g = FindGround(id);
    if (g == nullptr || g->triggered) continue;
    g->triggered = true;
    g->triggerMs = ctx_.Now();
    ctx_.timers.Cancel(g->endTimer);
    g->endTimer = kNoTimer;
    ctx_.events.Emit(EvGroundEffectTriggered{id, g->triggerMs});
    FireGroundTick(id, 0);
  }
}

void ProjectileSystem::OnTimer(const Timer& t) {
  switch (static_cast<ProjectileTimerKind>(t.kind)) {
    case ProjectileTimerKind::Arrive: {
      for (size_t i = 0; i < projectiles_.size(); ++i) {
        if (projectiles_[i].id != t.entity) continue;
        const Projectile p = projectiles_[i];
        projectiles_.erase(projectiles_.begin() + static_cast<std::ptrdiff_t>(i));
        // A projectile launched without a target (C14 no-target shot) ends at `to` without a hit.
        ctx_.events.Emit(EvProjectileEnded{p.id, p.spec.target != kNoEntity});
        switch (p.spec.kind) {
          case ProjectileKind::HeroSkill:
            if (ctx_.sys.combat != nullptr) ctx_.sys.combat->OnSkillProjectileArrived(p);
            break;
          case ProjectileKind::MonsterBolt:
            if (ctx_.sys.combat != nullptr) ctx_.sys.combat->OnMonsterBoltArrived(p);
            break;
          case ProjectileKind::PetBolt:
            if (ctx_.sys.petCompanion != nullptr) ctx_.sys.petCompanion->OnBoltArrived(p);
            break;
          case ProjectileKind::HeroBasic:
            if (p.spec.target != kNoEntity &&
                std::find(p.hitIds.begin(), p.hitIds.end(), p.spec.target) == p.hitIds.end() &&
                ctx_.sys.combat != nullptr) {
              ctx_.sys.combat->OnHeroBasicProjectileHit(p, p.spec.target, false);
            }
            break;
          case ProjectileKind::ReflectedBolt:
            if (p.spec.target != kNoEntity &&
                std::find(p.hitIds.begin(), p.hitIds.end(), p.spec.target) == p.hitIds.end() &&
                ctx_.sys.combat != nullptr) {
              ctx_.sys.combat->OnReflectedBoltHit(p, p.spec.target);
            }
            break;
        }
        return;
      }
      return;
    }
    case ProjectileTimerKind::GroundTick:
      FireGroundTick(t.entity, t.param);
      return;
    case ProjectileTimerKind::GroundEnd: {
      GroundEffect* g = FindGround(t.entity);
      if (g == nullptr) return;
      g->endTimer = kNoTimer;
      EndGroundEffect(t.entity);
      return;
    }
  }
}

void ProjectileSystem::OnFreezeBegin(bool cinematic) {
  if (!cinematic) return;  // F3: a modal freeze keeps everything
  // F2: every in-flight monster bolt is destroyed (the web landed them during the cutscene - FIX).
  for (size_t i = 0; i < projectiles_.size();) {
    const Projectile& p = projectiles_[i];
    if (p.spec.kind != ProjectileKind::MonsterBolt) {
      ++i;
      continue;
    }
    ctx_.timers.Cancel(p.timer);
    const EntityId id = p.id;
    const EntityId monster = p.spec.source;
    projectiles_.erase(projectiles_.begin() + static_cast<std::ptrdiff_t>(i));
    ctx_.events.Emit(EvMonsterAttackCancelled{monster, true});
    ctx_.events.Emit(EvProjectileEnded{id, false});
  }
}

void ProjectileSystem::ClearZone() {
  for (const Projectile& p : projectiles_) ctx_.timers.Cancel(p.timer);
  for (const GroundEffect& g : ground_) {
    ctx_.timers.Cancel(g.timer);
    ctx_.timers.Cancel(g.endTimer);
  }
  projectiles_.clear();
  ground_.clear();
}

const Projectile* ProjectileSystem::Find(EntityId id) const {
  for (const Projectile& p : projectiles_) {
    if (p.id == id) return &p;
  }
  return nullptr;
}

void ProjectileSystem::FillSnapshot(Snapshot& out) const {
  const double now = ctx_.Now();
  for (const Projectile& p : projectiles_) {
    ProjectileView v;
    v.id = p.id;
    v.kind = p.spec.kind;
    v.target = p.spec.target;
    v.from = p.spec.from;
    v.to = p.spec.to;
    v.progress = p.Progress(now);
    v.vfxId = p.spec.vfxId;
    v.color = p.spec.color;
    out.projectiles.push_back(std::move(v));
  }
  for (const GroundEffect& g : ground_) {
    GroundEffectView v;
    v.id = g.id;
    v.skillId = g.spec.skillId;
    v.vfxId = g.spec.vfxId;
    v.center = g.spec.center;
    v.radius = g.spec.radius;
    v.progress = g.spec.durationMs > 0 ? std::clamp((now - g.startMs) / g.spec.durationMs, 0.0, 1.0) : 1.0;
    out.groundEffects.push_back(std::move(v));
  }
}

}  // namespace abyss
