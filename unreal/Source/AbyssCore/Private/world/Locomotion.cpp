// Hero locomotion (world-map-nav.md 6-7; S5, C4, C5, C7, W3, D13 F1): path following, direct (keyboard / stick /
// joystick) movement with the S5 ramp, hold-to-move (7.2), the C7 approach re-goal and the C4 dash. Owner area: world.
#include "abyss/base/Platform.h"

#include "abyss/world/Locomotion.h"

#include <cmath>

#include "abyss/base/Math.h"
#include "abyss/base/Units.h"
#include "abyss/combat/StatusEffects.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/world/Zone.h"

namespace abyss {

namespace locomotion_impl {

// cartToIso (world 1.2): tile -> world px of the 2:1 projection (IsoPixelParity metric).
Vec2 LocoCartToIso(Vec2 t) { return Vec2((t.x - t.y) * 32.0, (t.x + t.y) * 16.0); }

constexpr double kLocoFacePx = 1.5;  // 6.2: face the next node when that vector is > 1.5 px
constexpr double kLocoParityAccel = 8.0, kLocoParityDecel = 12.0, kLocoParityKeyboardFactor = 0.015;
constexpr double kLocoParityDirectGraceMs = 120.0;
constexpr double kLocoHoldStandStill = 0.6;    // 7.2: parity stand-still radius
constexpr double kLocoHoldStopRadius = 0.45;   // ARPG hysteresis stop radius (tiles)
constexpr double kLocoHoldResumeRadius = 0.72; // ARPG hysteresis resume radius (tiles)
constexpr double kLocoHoldRepathShiftSq = 0.85 * 0.85;
constexpr double kLocoHoldWallRepathMs = 180.0;
constexpr int32_t kLocoHoldNearRings = 3;      // 7.2: findWalkableNear(tile, 3)

bool HasLineOfWalk(const ZoneRuntime& zone, Vec2 from, Vec2 to) {
  auto clearFootprint = [&](Vec2 p) -> bool {
    constexpr double kPad = 0.28;
    return zone.Walkable(JsRoundInt(p.x), JsRoundInt(p.y)) &&
           zone.Walkable(JsRoundInt(p.x + kPad), JsRoundInt(p.y + kPad)) &&
           zone.Walkable(JsRoundInt(p.x - kPad), JsRoundInt(p.y + kPad)) &&
           zone.Walkable(JsRoundInt(p.x + kPad), JsRoundInt(p.y - kPad)) &&
           zone.Walkable(JsRoundInt(p.x - kPad), JsRoundInt(p.y - kPad));
  };
  const Vec2 delta = to - from;
  const double dist = delta.Length();
  if (dist < 1e-4) return clearFootprint(to);
  const int32_t steps = (std::max)(1, static_cast<int32_t>(std::ceil(dist / 0.25)));
  for (int32_t i = 1; i <= steps; ++i) {
    const Vec2 p = from + delta * (static_cast<double>(i) / static_cast<double>(steps));
    if (!clearFootprint(p)) return false;
  }
  return true;
}

void SimplifyPathLos(const ZoneRuntime& zone, Vec2 startPos, std::vector<TilePos>& path) {
  if (path.size() <= 1) return;
  std::vector<TilePos> out;
  out.reserve(path.size());
  Vec2 anchor = startPos;
  size_t idx = 0;
  while (idx < path.size()) {
    size_t best = idx;
    for (size_t j = path.size() - 1; j > idx; --j) {
      if (HasLineOfWalk(zone, anchor, path[j].Center())) {
        best = j;
        break;
      }
    }
    out.push_back(path[best]);
    anchor = path[best].Center();
    idx = best + 1;
  }
  path = std::move(out);
}

void SmoothHeroFacing(Hero& hero, Vec2 targetDir, double blend) {
  if (targetDir.LengthSq() <= 1e-9) return;
  const Vec2 cur = hero.Facing();
  if (cur.LengthSq() <= 1e-9 || cur.x * targetDir.x + cur.y * targetDir.y < -0.85) {
    hero.SetFacing(targetDir);
    return;
  }
  const Vec2 mixed(cur.x + (targetDir.x - cur.x) * blend, cur.y + (targetDir.y - cur.y) * blend);
  hero.SetFacing(mixed.LengthSq() > 1e-9 ? mixed.Normalized() : targetDir);
}

}  // namespace locomotion_impl

Vec2 ScreenDirToTile(Vec2 screen) { return {screen.x + screen.y, -screen.x + screen.y}; }

HeroLocomotion::HeroLocomotion(SimContext& ctx) : ctx_(ctx) {}

bool HeroLocomotion::MoveTo(Vec2 goal, double stopRange) {
  approach_ = ApproachState{};
  ++generation_;
  const bool ok = PathTo(goal, stopRange);
  if (ok) ctx_.bus.Publish(HeroMoveInputMsg{});  // W3: a click-move is movement input
  return ok;
}

bool HeroLocomotion::PathTo(Vec2 goal, double stopRange) {
  goal_ = goal;
  stopRange_ = stopRange;
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return false;
  const Vec2 hero = ctx_.sys.hero->Position();
  TilePos g = RoundToTile(goal);
  if (!zone->Walkable(g.col, g.row)) {
    TilePos nearTile;
    if (!zone->Paths().FindWalkableNear(g, locomotion_impl::kLocoHoldNearRings, nearTile)) return false;
    g = nearTile;
  }
  TilePos startTile(JsRoundInt(hero.x), JsRoundInt(hero.y));
  if (!zone->Walkable(startTile.col, startTile.row)) {
    TilePos nearStart;
    if (zone->Paths().FindWalkableNear(startTile, locomotion_impl::kLocoHoldNearRings, nearStart)) {
      startTile = nearStart;
    }
  }
  std::vector<TilePos> p;
  if (!zone->Paths().FindPath(startTile.col, startTile.row, g.col, g.row, p)) return false;
  if (model_ == HeroSpeedModel::UniformTiles && ctx_.config.responsiveDirectMove) {
    locomotion_impl::SimplifyPathLos(*zone, hero, p);
  }
  SetPath(std::move(p));
  return true;
}

bool HeroLocomotion::Approach(EntityId target, double stopRange) {
  const MonsterInstance* m = ctx_.sys.monsters != nullptr ? ctx_.sys.monsters->Find(target) : nullptr;
  if (m == nullptr || !m->IsAlive()) return false;
  ++generation_;
  approach_.active = true;
  approach_.target = target;
  approach_.stopRange = stopRange;
  approach_.repathAtMs = ctx_.Now();  // first re-goal this step
  TickApproach();
  return approach_.active;
}

void HeroLocomotion::CancelApproach() { approach_ = ApproachState{}; }

void HeroLocomotion::TickApproach() {
  if (!approach_.active) return;
  const MonsterInstance* m = ctx_.sys.monsters != nullptr ? ctx_.sys.monsters->Find(approach_.target) : nullptr;
  const Vec2 hero = ctx_.sys.hero->Position();
  if (m == nullptr || !m->IsAlive()) {  // target gone / dead: stop where we are
    approach_ = ApproachState{};
    path_.clear();
    moving_ = false;
    return;
  }
  if (DistSq(hero, m->pos) <= approach_.stopRange * approach_.stopRange) {  // in range: the attack takes over
    approach_ = ApproachState{};
    path_.clear();
    moving_ = false;
    return;
  }
  const double now = ctx_.Now();
  if (now >= approach_.repathAtMs) {
    approach_.repathAtMs = now + ctx_.data.World().constants.holdMoveRepathMs;
    PathTo(m->pos, approach_.stopRange);
  }
}

bool HeroLocomotion::StartDash(Vec2 to, double durationMs, std::string_view skillId) {
  if (!(durationMs > 0) || dash_.active) return false;
  Hero& hero = *ctx_.sys.hero;
  ++generation_;
  path_.clear();
  moving_ = false;
  approach_ = ApproachState{};
  hold_ = HoldMoveState{};
  input_ = Vec2();
  directSpeed_ = 0;
  dash_.active = true;
  dash_.from = hero.Position();
  dash_.to = to;
  dash_.startMs = ctx_.Now();
  dash_.durationMs = durationMs;
  dash_.skillId = std::string(skillId);
  const Vec2 dir = (to - dash_.from).Normalized();
  if (dir.LengthSq() > 0) {
    hero.SetFacing(dir);
    lastDir_ = dir;
  }
  ctx_.events.Emit(
      EvHeroDash{EvHeroDash::Phase::Started, dash_.from, dash_.to, dash_.startMs, dash_.durationMs, dash_.skillId});
  return true;
}

bool HeroLocomotion::TickDash() {
  if (!dash_.active) return false;
  Hero& hero = *ctx_.sys.hero;
  const bool immobilized = ctx_.sys.status != nullptr && ctx_.sys.status->IsImmobilized(kHeroEntityId);
  if (immobilized || hero.Life() != HeroLife::Alive) {  // C5: stun / freeze stop the dash where the hero stands
    const DashState d = dash_;
    dash_ = DashState{};
    speed_ = 0;
    ctx_.events.Emit(
        EvHeroDash{EvHeroDash::Phase::Interrupted, d.from, hero.Position(), d.startMs, d.durationMs, d.skillId});
    return true;
  }
  const double t = Clamp((ctx_.Now() - dash_.startMs) / dash_.durationMs, 0.0, 1.0);
  hero.SetPosition(Vec2(Lerp(dash_.from.x, dash_.to.x, t), Lerp(dash_.from.y, dash_.to.y, t)));
  speed_ = (dash_.to - dash_.from).Length() / (dash_.durationMs / 1000.0);
  if (t >= 1.0) {
    const DashState d = dash_;
    dash_ = DashState{};
    speed_ = 0;
    ctx_.events.Emit(EvHeroDash{EvHeroDash::Phase::Arrived, d.from, d.to, d.startMs, d.durationMs, d.skillId});
  }
  return true;
}

bool HeroLocomotion::StartRoll(Vec2 dir, double distanceTiles, double durationMs) {
  if (!(durationMs > 0.0) || !(distanceTiles > 0.0) || dash_.active || roll_.active) return false;
  Hero& hero = *ctx_.sys.hero;
  const Vec2 unit = dir.LengthSq() > 1e-12 ? dir.Normalized() : hero.Facing().Normalized();
  if (unit.LengthSq() <= 1e-12) return false;
  ++generation_;
  path_.clear();
  moving_ = true;
  approach_ = ApproachState{};
  hold_ = HoldMoveState{};
  directSpeed_ = 0;
  roll_.active = true;
  roll_.from = hero.Position();
  roll_.dir = unit;
  roll_.startMs = ctx_.Now();
  roll_.durationMs = durationMs;
  roll_.distanceTiles = distanceTiles;
  roll_.traveledTiles = 0.0;
  hero.SetFacing(unit);
  lastDir_ = unit;
  ctx_.bus.Publish(HeroMoveInputMsg{});
  return true;
}

bool HeroLocomotion::TickRoll(double dtMs) {
  if (!roll_.active) return false;
  Hero& hero = *ctx_.sys.hero;
  const bool immobilized = ctx_.sys.status != nullptr && ctx_.sys.status->IsImmobilized(kHeroEntityId);
  if (immobilized || hero.Life() != HeroLife::Alive) {
    roll_ = RollState{};
    moving_ = false;
    speed_ = 0.0;
    return true;
  }
  const double elapsed = (std::max)(0.0, ctx_.Now() - roll_.startMs);
  const double t = Clamp(elapsed / roll_.durationMs, 0.0, 1.0);
  // Smooth ease-out quadratic displacement: fast burst at start, settling into stance at end.
  const double eased = 1.0 - (1.0 - t) * (1.0 - t);
  const double targetDist = roll_.distanceTiles * eased;
  const double stepDist = (std::max)(0.0, targetDist - roll_.traveledTiles);
  const Vec2 before = hero.Position();
  if (stepDist > 1e-9) {
    if (TryDirectStep(roll_.dir * stepDist, true)) {
      roll_.traveledTiles += (hero.Position() - before).Length();
    }
  }
  const double dtSec = dtMs / 1000.0;
  speed_ = dtSec > 0.0 ? (hero.Position() - before).Length() / dtSec : 0.0;
  moving_ = true;
  if (t >= 1.0) {
    roll_ = RollState{};
    moving_ = false;
  }
  return true;
}

bool HeroLocomotion::ApplyMicroLunge(Vec2 dir, double distanceTiles) {
  if (!(distanceTiles > 0.0) || dash_.active || roll_.active) return false;
  if (dir.LengthSq() <= 1e-12) return false;
  return TryDirectStep(dir.Normalized() * distanceTiles, true);
}

void HeroLocomotion::ApplySoftSeparation(Vec2 delta) {
  if (dash_.active || roll_.active || delta.LengthSq() <= 1e-12) return;
  TryDirectStep(delta, true);
}

void HeroLocomotion::SetPath(std::vector<TilePos> path) {
  path_ = std::move(path);
  moving_ = !path_.empty();
  if (moving_) directSpeed_ = 0;  // a click path ends a keyboard coast
}

void HeroLocomotion::Stop() {
  ++generation_;
  path_.clear();
  hold_ = HoldMoveState{};
  approach_ = ApproachState{};
  input_ = Vec2();
  directSpeed_ = 0;
  directMoveMs_ = 0;
  moving_ = false;
}

void HeroLocomotion::SetMoveInput(Vec2 tileDir) {
  input_ = tileDir;
  if (tileDir.LengthSq() > 0) {
    ++generation_;
    lastDir_ = tileDir.Normalized();
    approach_ = ApproachState{};
    ctx_.bus.Publish(HeroMoveInputMsg{});
  }
}

void HeroLocomotion::BeginHold(int32_t pointerId, TilePos tile) {
  BeginHold(pointerId, tile, tile.Center());
}

void HeroLocomotion::BeginHold(int32_t pointerId, TilePos tile, Vec2 worldPos) {
  hold_.active = true;
  hold_.pointerId = pointerId;
  hold_.tile = tile;
  hold_.pointer = tile;
  hold_.pointerWorld = worldPos;
  hold_.repathGoal = worldPos;
  hold_.hasPointerWorld = true;
  hold_.standingStill = false;
  hold_.repathAtMs = ctx_.Now() + ctx_.data.World().constants.holdMoveRepathMs;
}

void HeroLocomotion::UpdateHold(int32_t pointerId, TilePos tile, bool down) {
  UpdateHold(pointerId, tile.Center(), down);
}

void HeroLocomotion::UpdateHold(int32_t pointerId, Vec2 worldPos, bool down) {
  if (!hold_.active || hold_.pointerId != pointerId) return;  // holds only begin on a world press (7.1 row 12)
  if (!down) {
    hold_ = HoldMoveState{};  // released: the hero finishes the current path
    return;
  }
  hold_.pointer = RoundToTile(worldPos);
  hold_.pointerWorld = worldPos;
  hold_.hasPointerWorld = true;
}

bool HeroLocomotion::TryDirectStep(Vec2 delta, bool slide) {
  const ZoneRuntime* zone = ctx_.sys.zone;
  Hero& hero = *ctx_.sys.hero;
  const Vec2 pos = hero.Position();
  auto walkable = [zone](Vec2 p) {
    if (zone == nullptr || !zone->HasZone()) return true;
    return zone->Grid().WalkableAt(p);
  };
  const Vec2 n = pos + delta;
  if (walkable(n)) {
    hero.SetPosition(n);
    return true;
  }
  if (!slide) return false;  // web parity: only the destination is checked, no sliding (W3)

  // Try dominant axis first so 45-degree isometric WASD movement does not bias unpredictably toward col over row.
  const bool xFirst = std::abs(delta.x) >= std::abs(delta.y);
  const Vec2 first(xFirst ? pos.x + delta.x : pos.x, xFirst ? pos.y : pos.y + delta.y);
  const double firstDelta = xFirst ? delta.x : delta.y;
  if (firstDelta != 0 && walkable(first)) {
    hero.SetPosition(first);
    return true;
  }
  const Vec2 second(xFirst ? pos.x : pos.x + delta.x, xFirst ? pos.y + delta.y : pos.y);
  const double secondDelta = xFirst ? delta.y : delta.x;
  if (secondDelta != 0 && walkable(second)) {
    hero.SetPosition(second);
    return true;
  }

  // 3A responsive corner-nudge assist: when brushing the edge of a tree/barrel/doorway head-on, glide around the open side.
  if (ctx_.config.responsiveDirectMove) {
    const double stepLen = delta.Length();
    if (stepLen > 1e-6) {
      const Vec2 dir = delta / stepLen;
      const Vec2 perp(-dir.y, dir.x);
      for (const double probe : {0.32, 0.56}) {
        const bool leftClear = walkable(n + perp * probe);
        const bool rightClear = walkable(n - perp * probe);
        if (leftClear != rightClear) {
          const Vec2 nudgeDir = leftClear ? perp : (perp * -1.0);
          const Vec2 nudged = pos + nudgeDir * (stepLen * 0.85);
          if (walkable(nudged)) {
            hero.SetPosition(nudged);
            return true;
          }
        }
      }
    }
  }
  return false;
}

bool HeroLocomotion::TickDirect(double dtMs, double speedMul) {
  using namespace locomotion_impl;
  Hero& hero = *ctx_.sys.hero;
  const WorldConstants& wc = ctx_.data.World().constants;
  const double dtSec = dtMs / 1000.0;
  const bool hasInput = input_.LengthSq() > 0;
  if (model_ == HeroSpeedModel::IsoPixelParity) {
    if (!hasInput) return false;
    hold_ = HoldMoveState{};
    path_.clear();
    const Vec2 dir = input_.Normalized();
    lastDir_ = dir;
    const double step = hero.Derived().moveSpeed * speedMul * dtSec * kLocoParityKeyboardFactor;
    if (TryDirectStep(dir * step, false)) {
      hero.SetFacing(dir);
      moving_ = true;
      directMoveMs_ = kLocoParityDirectGraceMs;
    }
    return true;
  }
  const double full = hero.GroundSpeedTilesPerSec() * speedMul;
  const double rampMs = ctx_.config.responsiveDirectMove ? 18.0 : wc.heroRampMs;
  const double stopMs = ctx_.config.responsiveDirectMove ? 0.0 : wc.heroStopMs;
  if (hasInput) {
    hold_ = HoldMoveState{};
    path_.clear();
    const Vec2 dir = input_.Normalized();
    lastDir_ = dir;
    directSpeed_ = rampMs > 0 ? (std::min)(full, directSpeed_ + full * dtMs / rampMs) : full;
    if (directSpeed_ > full) directSpeed_ = full;  // a slow applied mid-run caps the speed at once
  } else if (directSpeed_ > 0 && path_.empty()) {
    if (stopMs <= 0.0) {
      directSpeed_ = 0;
      return false;
    }
    // 60 ms stop: coast along the last direction while decelerating (S5).
    const double base = hero.GroundSpeedTilesPerSec();
    directSpeed_ = (std::max)(0.0, directSpeed_ - base * dtMs / stopMs);
    directSpeed_ = (std::min)(directSpeed_, full);
    if (directSpeed_ <= 0) return false;
  } else {
    directSpeed_ = 0;
    return false;
  }
  const Vec2 dir = hasInput ? input_.Normalized() : lastDir_;
  if (directSpeed_ > 0 && TryDirectStep(dir * (directSpeed_ * dtSec), true)) {
    hero.SetFacing(dir);
    moving_ = true;
  } else if (!hasInput) {
    directSpeed_ = 0;  // a wall ends the coast
  }
  return true;
}

bool HeroLocomotion::TickHold(double dtMs, double speedMul) {
  using namespace locomotion_impl;
  if (!hold_.active) return false;
  const ZoneRuntime* zone = ctx_.sys.zone;
  if (zone == nullptr || !zone->HasZone()) return false;
  Hero& heroObj = *ctx_.sys.hero;
  const Vec2 hero = heroObj.Position();
  const int32_t maxCol = (std::max)(0, zone->Grid().Cols() - 1);
  const int32_t maxRow = (std::max)(0, zone->Grid().Rows() - 1);

  if (model_ == HeroSpeedModel::IsoPixelParity || !ctx_.config.responsiveDirectMove) {
    const int32_t col = (std::max)(0, (std::min)(maxCol, hold_.pointer.col));
    const int32_t row = (std::max)(0, (std::min)(maxRow, hold_.pointer.row));
    if (JsHypot(col - hero.x, row - hero.y) < kLocoHoldStandStill) {
      path_.clear();
      return false;
    }
    const bool moved = col != hold_.tile.col || row != hold_.tile.row;
    const double now = ctx_.Now();
    if (!moved && now < hold_.repathAtMs && !path_.empty()) return false;
    hold_.tile = TilePos(col, row);
    hold_.repathAtMs = now + ctx_.data.World().constants.holdMoveRepathMs;
    TilePos goal(col, row);
    if (!zone->Walkable(col, row) && !zone->Paths().FindWalkableNear(TilePos(col, row), kLocoHoldNearRings, goal)) return false;
    std::vector<TilePos> p;
    if (zone->Paths().FindPath(JsRound(hero.x), JsRound(hero.y), goal.col, goal.row, p)) {
      ++generation_;
      SetPath(std::move(p));
      ctx_.bus.Publish(HeroMoveInputMsg{});
    }
    return false;
  }

  // UniformTiles ARPG silky hold-to-move: continuous cursor steering with stand-still hysteresis & A* LOS fallback.
  const Vec2 rawTarget = hold_.hasPointerWorld ? hold_.pointerWorld : hold_.pointer.Center();
  const Vec2 target((std::max)(0.0, (std::min)(static_cast<double>(maxCol), rawTarget.x)),
                    (std::max)(0.0, (std::min)(static_cast<double>(maxRow), rawTarget.y)));
  const Vec2 delta = target - hero;
  const double dist = delta.Length();

  if (hold_.standingStill) {
    if (dist < kLocoHoldResumeRadius) {
      path_.clear();
      moving_ = false;
      return true;
    }
    hold_.standingStill = false;
  } else if (dist < kLocoHoldStopRadius) {
    hold_.standingStill = true;
    path_.clear();
    moving_ = false;
    return true;
  }

  // Direct-steer fast path: when line-of-walk to the continuous cursor is clear, steer directly in 360 deg without grid stairs.
  const double dtSec = dtMs / 1000.0;
  const double stepLen = (std::min)(dist, heroObj.GroundSpeedTilesPerSec() * speedMul * dtSec);
  if (stepLen > 1e-6 && HasLineOfWalk(*zone, hero, target)) {
    const Vec2 dir = delta / dist;
    if (TryDirectStep(dir * stepLen, true)) {
      path_.clear();
      hold_.tile = RoundToTile(target);
      SmoothHeroFacing(heroObj, dir, 0.42);
      lastDir_ = dir;
      moving_ = true;
      return true;
    }
  }

  // Wall/cliff blocked: fall back to LOS-simplified A* with damped repath cadence to prevent tie-break oscillation.
  const int32_t col = (std::max)(0, (std::min)(maxCol, JsRoundInt(target.x)));
  const int32_t row = (std::max)(0, (std::min)(maxRow, JsRoundInt(target.y)));
  const double now = ctx_.Now();
  const bool shifted = DistSq(target, hold_.repathGoal) > kLocoHoldRepathShiftSq;
  if (!path_.empty() && !shifted && now < hold_.repathAtMs) return false;
  hold_.tile = TilePos(col, row);
  hold_.repathGoal = target;
  hold_.repathAtMs = now + kLocoHoldWallRepathMs;
  TilePos goal(col, row);
  if (!zone->Walkable(col, row) && !zone->Paths().FindWalkableNear(TilePos(col, row), kLocoHoldNearRings, goal)) return false;
  std::vector<TilePos> p;
  if (zone->Paths().FindPath(JsRound(hero.x), JsRound(hero.y), goal.col, goal.row, p)) {
    SimplifyPathLos(*zone, hero, p);
    ++generation_;
    SetPath(std::move(p));
    ctx_.bus.Publish(HeroMoveInputMsg{});
  }
  return false;
}

void HeroLocomotion::FaceAlongPath() {
  if (path_.empty()) return;
  Hero& hero = *ctx_.sys.hero;
  const Vec2 pos = hero.Position();
  const TilePos look = (model_ == HeroSpeedModel::IsoPixelParity && path_.size() > 1) ? path_[1] : path_[0];
  const Vec2 v = look.Center() - pos;
  // 6.2: face when the screen vector is > 1.5 px (iso metric), i.e. never flip on a sub-pixel remainder.
  const Vec2 iso = locomotion_impl::LocoCartToIso(v);
  if (iso.LengthSq() > locomotion_impl::kLocoFacePx * locomotion_impl::kLocoFacePx) {
    const Vec2 dir = v.Normalized();
    if (model_ == HeroSpeedModel::UniformTiles && ctx_.config.responsiveDirectMove) {
      locomotion_impl::SmoothHeroFacing(hero, dir, 0.35);
    } else {
      hero.SetFacing(dir);
    }
    lastDir_ = dir;
  }
}

void HeroLocomotion::TickPath(double dtMs, double speedMul) {
  using namespace locomotion_impl;
  Hero& hero = *ctx_.sys.hero;
  const double dtSec = dtMs / 1000.0;
  if (model_ == HeroSpeedModel::IsoPixelParity) {
    if (path_.empty()) {
      if (directMoveMs_ > 0) {
        directMoveMs_ -= dtMs;
        return;
      }
      pathSpeedPx_ *= 1.0 - kLocoParityDecel * dtSec;
      if (pathSpeedPx_ < 0.5) {
        pathSpeedPx_ = 0;
        moving_ = false;
      }
      return;
    }
    const double target = hero.Derived().moveSpeed * speedMul;
    pathSpeedPx_ += (target - pathSpeedPx_) * kLocoParityAccel * dtSec;
    FaceAlongPath();
    const TilePos node = path_.front();
    const Vec2 pos = hero.Position();
    const Vec2 t = LocoCartToIso(node.Center());
    const Vec2 p = LocoCartToIso(pos);
    const double dist = (t - p).Length();
    const double step = pathSpeedPx_ * dtSec;
    if (dist <= step) {
      hero.SetPosition(node.Center());
      path_.erase(path_.begin());
      if (path_.empty()) moving_ = false;
    } else {
      hero.SetPosition(Vec2(pos.x + (node.col - pos.x) * step / dist, pos.y + (node.row - pos.y) * step / dist));
    }
    return;
  }
  if (path_.empty()) return;
  // S5 UniformTiles: full ground speed at once (click-move starts instantly); the remaining step carries over a node so
  // the ground speed is exactly moveSpeed / 36 (R9: stride matches speed). Stops exactly on the last node.
  double remaining = hero.GroundSpeedTilesPerSec() * speedMul * dtSec;
  if (!(remaining > 0)) return;
  FaceAlongPath();
  while (remaining > 0 && !path_.empty()) {
    if (stopRange_ > 0 && DistSq(hero.Position(), goal_) <= stopRange_ * stopRange_) {
      path_.clear();  // C7 / walk-then-act: within range of the goal
      break;
    }
    const TilePos node = path_.front();
    const Vec2 pos = hero.Position();
    const Vec2 d = node.Center() - pos;
    const double dist = d.Length();
    if (dist <= remaining) {
      hero.SetPosition(node.Center());
      remaining -= dist;
      path_.erase(path_.begin());
      if (!path_.empty()) FaceAlongPath();
    } else {
      hero.SetPosition(pos + d * (remaining / dist));
      remaining = 0;
    }
  }
  if (path_.empty()) moving_ = false;
}

void HeroLocomotion::Tick(double dtMs) {
  Hero& hero = *ctx_.sys.hero;
  const Vec2 before = hero.Position();
  if (TickDash()) return;  // the dash owns the position (C4); input is suppressed meanwhile
  if (TickRoll(dtMs)) return;  // 3A continuous velocity dodge-roll owns position while active
  if (hero.Life() != HeroLife::Alive || hero.Hp() <= 0) {  // 6.2: a dead hero has no path and does not move
    path_.clear();
    hold_ = HoldMoveState{};
    approach_ = ApproachState{};
    directSpeed_ = 0;
    pathSpeedPx_ = 0;
    moving_ = false;
    speed_ = 0;
    return;
  }
  // C5: freeze / stun stop movement (the path is kept and resumes); slow scales the speed.
  const double speedMul = ctx_.sys.status != nullptr ? ctx_.sys.status->SpeedMultiplier(kHeroEntityId) : 1.0;
  // moving_ = a walk order is running: a path, or direct movement this step (set by TickDirect / the parity grace).
  moving_ = !path_.empty() || (model_ == HeroSpeedModel::IsoPixelParity && directMoveMs_ > 0);
  const bool direct = TickDirect(dtMs, speedMul);  // 6.3: keyboard / stick clears hold + path
  if (!direct) {
    const bool holdDirect = TickHold(dtMs, speedMul);
    if (!holdDirect) {
      TickApproach();
      TickPath(dtMs, speedMul);
    }
  }
  const double dtSec = dtMs / 1000.0;
  speed_ = dtSec > 0 ? (hero.Position() - before).Length() / dtSec : 0.0;
}

void HeroLocomotion::OnFreezeBegin(bool cinematic) {
  hold_ = HoldMoveState{};
  input_ = Vec2();
  directSpeed_ = 0;
  if (cinematic) {
    path_.clear();
    approach_ = ApproachState{};
    moving_ = false;
  }
}

void HeroLocomotion::OnZoneEnter() {
  Stop();
  dash_ = DashState{};
  roll_ = RollState{};
  speed_ = 0;
  pathSpeedPx_ = 0;
}

void HeroLocomotion::Teleport(Vec2 to, TeleportReason reason) {
  const Vec2 from = ctx_.sys.hero->Position();
  ++generation_;
  path_.clear();
  approach_ = ApproachState{};
  dash_ = DashState{};
  roll_ = RollState{};
  directSpeed_ = 0;
  moving_ = false;
  ctx_.sys.hero->SnapPosition(to);
  ctx_.events.Emit(EvEntityTeleported{kHeroEntityId, from, to, reason});
}

void HeroLocomotion::FillSnapshot(Snapshot& out) const {
  out.hero.moving = moving_ || dash_.active || roll_.active;
  out.hero.speedTilesPerSec = speed_;
  out.hero.dashing = dash_.active;
  out.hero.dodgeRolling = roll_.active;
}

}  // namespace abyss
