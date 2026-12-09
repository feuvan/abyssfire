// Per-tick monster AI (monsters-ai.md 3.1-3.7; DECISIONS M1, M2, M6, M10). Owner area: monsters.
//
// UpdateMonsterAI follows the web's Monster.update exactly (distances measured once at the top of the tick, the
// transition order of 3.3, no same-tick move on a transition into chase / attack, the patrol RNG draws col then row)
// with the port decisions layered on:
//   M1  leash -> Returning (walk home with the normal ramp, heal leashHealFractionPerSecond * maxHp / s, ignore the
//       hero, idle on arrival or within returnHomeRadius). ai.leashMode == WebParity keeps the one-tick web leash (Q1).
//       2F review: a bound fight (an arena or a tether in its phase table) is leashed to its authored home over its
//       whole fight's reach (MonsterLeashCentre / MonsterLeashRange).
//   M2  a provoked chase ignores the chaseDropMul drop until provokedUntilMs (ProvokeMonster).
//   M6  chase / return use A* waypoints while the straight line is blocked, a blocked step slides along the free axis,
//       and nearby monsters push apart (separation; attackers never leave their attack range).
//   M10 a patrol that has not arrived after patrolTimeoutMs gives up (Q13).
#include "abyss/base/Platform.h"

#include "abyss/monsters/MonsterAI.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "abyss/base/Math.h"
#include "abyss/monsters/Phases.h"

namespace abyss {

namespace {

// Tile walkability through the world service; out of bounds is blocked when the bounds are known, a world without a
// walkability callback is open ground (pure tests).
bool MonsterAiWalkable(const MonsterWorld& w, int32_t col, int32_t row) {
  if (w.cols > 0 && w.rows > 0 && (col < 0 || row < 0 || col >= w.cols || row >= w.rows)) return false;
  if (!w.walkable) return true;
  return w.walkable(col, row);
}

// K5: `p` lies in a camp's safe zone (MonsterWorld::safeZone; none when the world has no such service).
bool MonsterAiInSafeZone(const MonsterWorld& w, Vec2 p) { return w.safeZone && w.safeZone(p); }

// M6 line-of-walk: every sample along the segment (step ai.lineOfWalkStep) lies on a walkable tile. K5 `avoidSafe` (the
// flee and kite steps): and outside every camp's safe zone.
bool MonsterAiLineOfWalk(Vec2 from, Vec2 to, const MonsterWorld& w, double step, bool avoidSafe = false) {
  const Vec2 d = to - from;
  const double len = d.Length();
  if (!(len > 0)) return true;
  const int32_t n = (std::max)(1, CeilInt(len / (step > 0 ? step : 0.25)));
  for (int32_t i = 1; i <= n; ++i) {
    const Vec2 p = from + d * (static_cast<double>(i) / static_cast<double>(n));
    if (!MonsterAiWalkable(w, JsRoundInt(p.x), JsRoundInt(p.y))) return false;
    if (avoidSafe && MonsterAiInSafeZone(w, p)) return false;
  }
  return true;
}

// K5: a flee / kite point: a walkable tile outside every camp's safe zone.
bool MonsterAiOpen(const MonsterWorld& w, Vec2 p) {
  return MonsterAiWalkable(w, JsRoundInt(p.x), JsRoundInt(p.y)) && !MonsterAiInSafeZone(w, p);
}

// K4 tether (MonsterInstance::hasTether, a phase's `leash`): a chase / patrol goal outside the circle becomes the
// circle's point nearest it, so the monster waits at the edge (and walks back in when it stands outside).
Vec2 MonsterAiGoal(const MonsterInstance& m, Vec2 goal) {
  return m.hasTether ? TetherGoal(m.tetherCentre, m.tetherRadius, goal) : goal;
}

// K4: a tethered monster attacks only from inside its circle (with kTetherSlackTiles of slack, Phases.h); one standing
// outside walks back in first.
bool MonsterAiInTether(const MonsterInstance& m) {
  if (!m.hasTether) return true;
  const double r = m.tetherRadius + kTetherSlackTiles;
  return DistSq(m.pos, m.tetherCentre) <= r * r;
}

// K5: `v` turned by the angle whose cosine / sine are c / s (exact literals below: no trig on the AI path).
Vec2 MonsterAiTurn(Vec2 v, double c, double s) { return Vec2(v.x * c - v.y * s, v.x * s + v.y * c); }

// K5: unit `v`, else the reverse heading, else +col.
Vec2 MonsterAiAwayOr(Vec2 v, Vec2 heading) {
  const double l2 = v.LengthSq();
  if (l2 > 1e-18) return v / std::sqrt(l2);
  const double h2 = heading.LengthSq();
  if (h2 > 1e-18) return heading * (-1.0 / std::sqrt(h2));
  return Vec2(1, 0);
}

// K5: `p` lies within the M1 leash range of the leash centre and inside the K4 tether (when one holds).
bool MonsterAiInBounds(const MonsterInstance& m, const MonsterAiDef& ai, Vec2 p) {
  const double range = MonsterLeashRange(m, ai);
  if (DistSq(p, MonsterLeashCentre(m)) > range * range) return false;
  return !m.hasTether || DistSq(p, m.tetherCentre) <= m.tetherRadius * m.tetherRadius;
}

// K5: ends a kite step (the next one waits for a swing).
void MonsterAiEndKite(MonsterInstance& m, double nowMs) {
  m.kiting = false;
  m.kiteNeedsSwing = true;
  m.kiteEndedMs = nowMs;
  m.path.clear();
}

void MonsterAiSetIdle(MonsterInstance& m) {
  m.state = MonsterState::Idle;
  m.moveSpeed = 0;
  m.hasPatrolTarget = false;
  m.path.clear();
}

// Chase / return movement (M6): straight moveToward while the line is clear, else follow A* waypoints (tile centres)
// re-planned every repathIntervalMs. Returns moveToward's "arrived" for the final target.
bool MonsterAiNavigate(MonsterInstance& m, const MonsterAiDef& ai, Vec2 target, const MonsterAiInput& in,
                       const MonsterWorld& w) {
  if (w.findPath && !MonsterAiLineOfWalk(m.pos, target, w, ai.lineOfWalkStep)) {
    if (m.path.empty() || in.nowMs >= m.repathAtMs) {
      m.repathAtMs = in.nowMs + ai.repathIntervalMs;
      std::vector<TilePos> p;
      if (w.findPath(m.pos, target, p)) {
        m.path = std::move(p);
      } else {
        m.path.clear();
      }
    }
    while (!m.path.empty() && Dist(m.pos, m.path.front().Center()) < ai.arriveEpsilon) m.path.erase(m.path.begin());
    if (!m.path.empty()) {
      MonsterMoveToward(m, ai, m.path.front().Center(), in.dtMs, in.speedMul, w);
      return false;
    }
  } else {
    m.path.clear();
  }
  return MonsterMoveToward(m, ai, target, in.dtMs, in.speedMul, w);
}

// M6 separation steering: neighbours closer than separationRadius push this monster away (linear falloff), at most
// separationMaxSpeed tiles/s. Coincident monsters split along a per-id golden-angle direction (deterministic).
void MonsterAiSeparate(MonsterInstance& m, const MonsterAiDef& ai, const MonsterAiInput& in, const MonsterWorld& w) {
  const double radius = ai.separationRadius;
  if (in.neighbours.empty() || !(radius > 0) || !(ai.separationMaxSpeed > 0)) return;
  Vec2 push;
  for (const Vec2& n : in.neighbours) {
    const Vec2 d = m.pos - n;
    const double dist = d.Length();
    if (dist >= radius) continue;
    Vec2 dir;
    if (dist > 1e-9) {
      dir = d / dist;
    } else {
      const double angle = static_cast<double>(m.id) * 2.39996322972865332;
      dir = Vec2(DetCos(angle), DetSin(angle));
    }
    push += dir * ((radius - dist) / radius);
  }
  const double len = push.Length();
  if (!(len > 0)) return;
  const double maxStep = ai.separationMaxSpeed * in.dtMs / 1000.0;
  const Vec2 step = len > 1 ? push * (maxStep / len) : push * maxStep;
  const Vec2 next = m.pos + step;
  if (m.state == MonsterState::Attack && in.heroVisible && Dist(next, in.heroPos) > m.def.attackRange) return;
  if (!MonsterAiWalkable(w, JsRoundInt(next.x), JsRoundInt(next.y))) return;
  m.pos = next;
}

}  // namespace

MonsterAiResult UpdateMonsterAI(MonsterInstance& m, const MonsterAiDef& ai, const MonsterAiInput& in,
                                const MonsterWorld& world, Rng& rng) {
  MonsterAiResult r;
  r.previous = m.state;
  if (m.state == MonsterState::Dead) return r;
  const Vec2 start = m.pos;
  const Vec2 hero = in.heroVisible ? in.heroPos : Vec2(ai.hiddenHeroCoord, ai.hiddenHeroCoord);
  const Vec2 home = MonsterLeashCentre(m);  // the spawn anchor; a bound fight's authored home (2F review)
  // Distances are measured once, before any movement this tick (3.2).
  const double dP = Dist(m.pos, hero);
  const double dS = Dist(m.pos, home);

  bool webLeashTick = false;
  if (dS > MonsterLeashRange(m, ai) && m.state != MonsterState::Idle && m.state != MonsterState::Returning) {
    r.leashed = true;
    m.provokedUntilMs = 0;
    m.hasPatrolTarget = false;
    m.path.clear();
    if (m.kiting) MonsterAiEndKite(m, in.nowMs);  // K5
    if (m.state == MonsterState::Flee) {          // K5: the leash takes it out of the flee
      r.fleeEnded = true;
      r.fleeEndReason = FleeEnd::Interrupted;
    }
    if (ai.leashMode == LeashMode::WebParity) {
      // Q1 parity: idle, one smoothed step home from rest, heal 1 % maxHp, tick ends.
      m.state = MonsterState::Idle;
      m.moveSpeed = 0;
      MonsterMoveToward(m, ai, home, in.dtMs, in.speedMul, world);
      m.hp = (std::min)(m.maxHp, m.hp + m.maxHp * ai.leashHealFractionPerTick);
      webLeashTick = true;
    } else {
      m.state = MonsterState::Returning;  // M1: handled below in the same tick
    }
  }

  // K5 kite (header): a step under way, or one that starts now, replaces the Chase / Attack rules this tick.
  bool kiteTick = false;
  if (!webLeashTick && m.def.kite.present && (m.state == MonsterState::Chase || m.state == MonsterState::Attack)) {
    if (m.kiting) {
      kiteTick = true;
      bool end = in.nowMs >= m.kiteUntilMs;
      if (!end) {
        const Vec2 before = m.pos;
        end = MonsterMoveToward(m, ai, m.kiteTarget, in.dtMs, in.speedMul, world) || m.pos == before;
      }
      if (end) {
        MonsterAiEndKite(m, in.nowMs);
        m.state = dP <= m.def.attackRange && MonsterAiInTether(m) ? MonsterState::Attack : MonsterState::Chase;
        r.kiteEnded = true;
      }
    } else if (in.heroVisible && !in.strikePending && dP < m.def.kite.min &&
               !(m.kiteNeedsSwing && m.lastStrikeMs < m.kiteEndedMs)) {
      Vec2 target;
      if (MonsterKiteTarget(m, ai, hero, dP, world, target)) {
        kiteTick = true;  // no movement on the tick it starts (a transition, 3.2)
        m.kiting = true;
        m.kiteTarget = target;
        // It gives up at the later of kiteTimeoutMs and twice its straight walk at top speed (walls, pushes).
        const double top = MonsterTopSpeed(m.def, ai) * in.speedMul * m.phaseSpeedMul * m.buffMoveSpeedMul;
        const double walkMs = top > 0 ? 2000.0 * Dist(m.pos, target) / top : 0.0;
        m.kiteUntilMs = in.nowMs + (std::max)(ai.kiteTimeoutMs, walkMs);
        m.kiteNeedsSwing = false;
        m.state = MonsterState::Chase;
        m.hasPatrolTarget = false;
        m.path.clear();
        r.kiteStarted = true;
      }
    }
  }

  if (!webLeashTick) {
    if (!kiteTick) switch (m.state) {
      case MonsterState::Idle: {
        if (m.dormant) {
          // K7 (MapData.h MapSpawnDormantDef): it stands where it spawned - no patrol, no draw - and notices the hero
          // only inside its wake range; MonsterSystem wakes it (WakeDormant) once it leaves Idle.
          if (dP <= m.dormantWakeRange) m.state = MonsterState::Chase;  // no movement this tick
          break;
        }
        m.patrolTimerMs += in.dtMs;
        if (dP <= m.def.aggroRange) {
          m.state = MonsterState::Chase;  // no movement this tick
        } else if (m.patrolTimerMs > ai.patrolIntervalMs) {
          m.patrolTimerMs = 0;
          const int32_t pc = m.spawnAnchor.col + rng.RandomInt(-ai.patrolRadius, ai.patrolRadius);  // col first
          const int32_t pr = m.spawnAnchor.row + rng.RandomInt(-ai.patrolRadius, ai.patrolRadius);
          if (MonsterPatrolTargetAllowed(m, ai, TilePos{pc, pr}, world)) {
            m.state = MonsterState::Patrol;
            m.hasPatrolTarget = true;
            m.patrolTarget = TilePos{pc, pr};
            m.patrolStartedMs = in.nowMs;
          }
        }
        break;
      }
      case MonsterState::Patrol: {
        if (dP <= m.def.aggroRange) {
          m.state = MonsterState::Chase;
          m.hasPatrolTarget = false;
        } else if (m.hasPatrolTarget) {
          if (ai.patrolTimeoutMs > 0 && in.nowMs - m.patrolStartedMs >= ai.patrolTimeoutMs) {
            MonsterAiSetIdle(m);  // M10: a blocked patrol target gives up (Q13)
          } else if (MonsterMoveToward(m, ai, MonsterAiGoal(m, m.patrolTarget.Center()), in.dtMs, in.speedMul, world)) {
            MonsterAiSetIdle(m);
          }
        } else {
          MonsterAiSetIdle(m);
        }
        break;
      }
      case MonsterState::Chase: {
        const bool provoked = in.nowMs < m.provokedUntilMs;  // M2
        if (!provoked && dP > m.def.aggroRange * ai.chaseDropMul) {
          MonsterAiSetIdle(m);
        } else if (dP <= m.def.attackRange && MonsterAiInTether(m)) {
          m.state = MonsterState::Attack;  // no movement this tick
          m.path.clear();
        } else {
          MonsterAiNavigate(m, ai, MonsterAiGoal(m, hero), in, world);  // K4: a tether holds the goal inside its circle
        }
        break;
      }
      case MonsterState::Attack: {
        if (dP > m.def.attackRange * ai.attackExitMul || !MonsterAiInTether(m)) {
          m.state = MonsterState::Chase;  // no movement this tick (K4: a tether outside the circle walks it back)
        }
        const Vec2 d = hero - m.pos;  // squared up to the hero every tick, even on the exit tick
        if (d.LengthSq() > 0) m.heading = d.Normalized();
        break;
      }
      case MonsterState::Returning: {
        // M1: heal over time, ignore the hero, walk home; idle on arrival or once within returnHomeRadius.
        m.hp = (std::min)(m.maxHp, m.hp + m.maxHp * ai.leashHealFractionPerSecond * (in.dtMs / 1000.0));
        if (dS <= ai.returnHomeRadius || MonsterAiNavigate(m, ai, home, in, world)) {
          MonsterAiSetIdle(m);
          r.arrivedHome = true;
        }
        break;
      }
      case MonsterState::Flee: {
        // K5 morale (header "Flee"): away from the leader's body until the time runs out; blocked -> it fights.
        if (in.nowMs >= m.fleeUntilMs) {
          m.state = MonsterState::Chase;  // no movement this tick
          m.path.clear();
          r.fleeEnded = true;
          r.fleeEndReason = FleeEnd::Expired;
          break;
        }
        Vec2 dir;
        const Vec2 before = m.pos;
        if (MonsterFleeStep(m, ai, hero, in.heroVisible, world, dir) &&
            (MonsterMoveToward(m, ai, m.pos + dir, in.dtMs, in.speedMul, world) || m.pos != before)) {
          m.fleeDir = dir;  // stepped away
        } else {
          m.state = MonsterState::Chase;  // no step leads away: a blocked monster fights instead
          m.moveSpeed = 0;
          m.path.clear();
          r.fleeEnded = true;
          r.fleeEndReason = FleeEnd::Blocked;
        }
        break;
      }
      case MonsterState::Staggered:
        m.moveSpeed = 0;
        m.path.clear();
        break;
      case MonsterState::Dead:
        break;
    }
    if (!m.dormant) MonsterAiSeparate(m, ai, in, world);  // K7: a dormant monster holds its tile
  }

  r.stateChanged = m.state != r.previous;
  r.moved = m.pos != start;
  return r;
}

bool MonsterMoveToward(MonsterInstance& m, const MonsterAiDef& ai, Vec2 target, double dtMs, double speedMul,
                       const MonsterWorld& world) {
  const double dx = target.x - m.pos.x;
  const double dy = target.y - m.pos.y;
  const double d = std::sqrt(dx * dx + dy * dy);
  if (d < ai.arriveEpsilon) return true;  // arrived: no snap, no move
  const double dtS = dtMs / 1000.0;
  // K4: x the phase's speedMul, but the M1 walk home is at normal speed (the reset on arrival restores phase 0).
  const double phaseMul = m.state == MonsterState::Returning ? 1.0 : m.phaseSpeedMul;
  const double top = m.def.speed * ai.moveSpeedScale * speedMul * phaseMul * m.buffMoveSpeedMul;  // K5 buff / aura
  m.moveSpeed += (top - m.moveSpeed) * ai.moveAccel * dtS;
  const double nx = dx / d;
  const double ny = dy / d;
  const double step = m.moveSpeed * dtS;
  const double newCol = m.pos.x + nx * step;
  const double newRow = m.pos.y + ny * step;
  if (MonsterAiWalkable(world, JsRoundInt(newCol), JsRoundInt(newRow))) {
    m.pos = Vec2(newCol, newRow);
  } else {
    // M6 wall sliding: keep the component along the free axis (dominant axis first) instead of cancelling both.
    const bool colFirst = std::fabs(nx) >= std::fabs(ny);
    const Vec2 alongCol(newCol, m.pos.y);
    const Vec2 alongRow(m.pos.x, newRow);
    const Vec2 first = colFirst ? alongCol : alongRow;
    const Vec2 second = colFirst ? alongRow : alongCol;
    if (first != m.pos && MonsterAiWalkable(world, JsRoundInt(first.x), JsRoundInt(first.y))) {
      m.pos = first;
    } else if (second != m.pos && MonsterAiWalkable(world, JsRoundInt(second.x), JsRoundInt(second.y))) {
      m.pos = second;
    }
  }
  m.heading = Vec2(nx, ny);  // the intended heading, even when blocked
  return false;
}

bool ProvokeMonster(MonsterInstance& m, const MonsterAiDef& ai, double nowMs, double heroDist) {
  const bool provokes = m.state == MonsterState::Idle || m.state == MonsterState::Patrol ||
                        (m.state == MonsterState::Chase && heroDist > m.def.aggroRange);
  if (!provokes || !m.IsAlive()) return false;  // Returning ignores provokes (M1); Attack / Dead unchanged
  m.state = MonsterState::Chase;
  m.hasPatrolTarget = false;
  m.provokedUntilMs = nowMs + ai.provokeDurationMs;
  return true;
}

double MonsterTopSpeed(const MonsterDef& def, const MonsterAiDef& ai) { return def.speed * ai.moveSpeedScale; }

Vec2 MonsterLeashCentre(const MonsterInstance& m) {
  return PhaseTableBindsFight(m.def) ? m.homeTile.Center() : m.spawnAnchor.Center();
}

double MonsterLeashRange(const MonsterInstance& m, const MonsterAiDef& ai) {
  if (!PhaseTableBindsFight(m.def)) return ai.leashRange;
  return (std::max)(ai.leashRange, PhaseFightReach(m.def, m.homeTile, ai.attackExitMul));
}

// cos / sin of 30, 45 and 60 degrees as exact double literals (the nearest doubles to the true values).
namespace {
constexpr double kCos30 = 0.8660254037844386, kSin30 = 0.5;
constexpr double kCos45 = 0.7071067811865476;
constexpr double kCos60 = 0.5, kSin60 = 0.8660254037844386;
}  // namespace

bool MonsterPatrolTargetAllowed(const MonsterInstance& m, const MonsterAiDef& ai, TilePos target,
                                const MonsterWorld& world) {
  if (!MonsterAiWalkable(world, target.col, target.row)) return false;
  if (ai.patrolCampAggroMul >= 0 && world.nearSafeZone) {
    const double margin = ai.patrolCampAggroMul * (std::max)(0.0, m.def.aggroRange);
    if (world.nearSafeZone(target.Center(), margin)) return false;
  }
  return true;
}

bool MonsterKiteTarget(const MonsterInstance& m, const MonsterAiDef& ai, Vec2 heroPos, double heroDist,
                       const MonsterWorld& world, Vec2& out) {
  if (!m.def.kite.present || !(ai.kiteSampleTiles > 0)) return false;
  const double step = ai.kiteSampleTiles;
  const double nearest = heroDist + step;  // the point must gain at least one sample of distance
  if (m.def.kite.max + 1e-9 < nearest) return false;
  const int32_t samples = FloorInt((m.def.kite.max - nearest) / step + 1e-9);
  const Vec2 away = MonsterAiAwayOr(m.pos - heroPos, m.heading);
  const std::array<std::pair<double, double>, 5> turns{
      {{1.0, 0.0}, {kCos30, kSin30}, {kCos30, -kSin30}, {kCos60, kSin60}, {kCos60, -kSin60}}};
  for (int32_t k = 0; k <= samples; ++k) {  // the farthest distance first, then the turns at it
    const double dist = m.def.kite.max - step * static_cast<double>(k);
    for (const auto& [c, sn] : turns) {
      const Vec2 p = heroPos + MonsterAiTurn(away, c, sn) * dist;
      if (!MonsterAiOpen(world, p)) continue;
      if (!MonsterAiInBounds(m, ai, p)) continue;
      if (!MonsterAiLineOfWalk(m.pos, p, world, ai.lineOfWalkStep, /*avoidSafe=*/true)) continue;
      out = p;
      return true;
    }
  }
  return false;
}

bool MonsterFleeStep(const MonsterInstance& m, const MonsterAiDef& ai, Vec2 heroPos, bool heroVisible,
                     const MonsterWorld& world, Vec2& dir) {
  const Vec2 fromBody = m.pos - m.fleeFrom;
  const Vec2 away = fromBody.LengthSq() > 1e-18 || !heroVisible ? MonsterAiAwayOr(fromBody, m.heading)
                                                                : MonsterAiAwayOr(m.pos - heroPos, m.heading);
  const double probe = ai.fleeProbeTiles > 0 ? ai.fleeProbeTiles : 1.0;
  const double now = Dist(m.pos, m.fleeFrom);
  const std::array<std::pair<double, double>, 5> turns{
      {{1.0, 0.0}, {kCos45, kCos45}, {kCos45, -kCos45}, {0.0, 1.0}, {0.0, -1.0}}};
  for (const auto& [c, sn] : turns) {
    const Vec2 d = MonsterAiTurn(away, c, sn);
    // Never back on its last step (turned more than 120 degrees from it): at a curved edge (a tether, a camp, the leash)
    // the two 90-degree sidesteps can take turns being open and would cancel out, the monster dithering on the spot.
    if (d.x * m.fleeDir.x + d.y * m.fleeDir.y < -0.5) continue;
    const Vec2 p = m.pos + d * probe;
    if (!MonsterAiOpen(world, p)) continue;
    if (!MonsterAiInBounds(m, ai, p)) continue;
    if (!(Dist(p, m.fleeFrom) >= now + ai.fleeMinGainTiles)) continue;  // a real gain, not an orbit
    if (!MonsterAiLineOfWalk(m.pos, p, world, ai.lineOfWalkStep, /*avoidSafe=*/true)) continue;
    dir = d;
    return true;
  }
  return false;
}

}  // namespace abyss
