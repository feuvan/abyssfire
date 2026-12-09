// Session helpers and the difficulty ladder (save-ui-input.md 1.2, 2; combat-feel.md 14). Implemented.
#include "abyss/base/Platform.h"

#include "abyss/sim/Session.h"

#include <algorithm>
#include <functional>

namespace abyss {

namespace {
bool Has(std::span<const Difficulty> list, Difficulty d) { return std::find(list.begin(), list.end(), d) != list.end(); }
}  // namespace

DifficultyStates GetDifficultyStates(std::span<const Difficulty> completed) {
  DifficultyStates out;
  for (size_t i = 0; i < EnumCount<Difficulty>(); ++i) {
    const Difficulty d = static_cast<Difficulty>(i);
    if (Has(completed, d)) {
      out.states[i] = DifficultyState::Completed;
    } else if (d == Difficulty::Normal || Has(completed, static_cast<Difficulty>(i - 1))) {
      out.states[i] = DifficultyState::Available;
    } else {
      out.states[i] = DifficultyState::Locked;
    }
  }
  if (Has(completed, Difficulty::Normal) && !Has(completed, Difficulty::Nightmare)) {
    out.hasNextUnlocked = true;
    out.nextUnlocked = Difficulty::Nightmare;
  } else if (Has(completed, Difficulty::Nightmare) && !Has(completed, Difficulty::Hell)) {
    out.hasNextUnlocked = true;
    out.nextUnlocked = Difficulty::Hell;
  }
  return out;
}

std::vector<Difficulty> DeriveCompletedDifficulties(Difficulty current, std::span<const Difficulty> completed) {
  if (!completed.empty()) return std::vector<Difficulty>(completed.begin(), completed.end());
  if (current == Difficulty::Nightmare) return {Difficulty::Normal};
  if (current == Difficulty::Hell) return {Difficulty::Normal, Difficulty::Nightmare};
  return {};
}

bool ShouldShowDifficultySelector(Difficulty current, std::span<const Difficulty> completed) {
  return current != Difficulty::Normal || !completed.empty();
}

bool PanelState::IsOpen(PanelId p) const { return std::find(open.begin(), open.end(), p) != open.end(); }

bool PanelState::AnyModalOpen() const {
  return std::any_of(open.begin(), open.end(), [](PanelId p) { return IsModalPanel(p) || p == PanelId::SystemMenu; });
}

bool PanelState::AnyHudPanelOpen() const {
  return std::any_of(open.begin(), open.end(), [](PanelId p) { return !IsModalPanel(p) && p != PanelId::SystemMenu; });
}

bool SessionState::HasVisited(std::string_view mapId) const {
  return std::find(visitedZones.begin(), visitedZones.end(), mapId) != visitedZones.end();
}

bool SessionState::HasFlag(std::string_view flag) const {
  return std::binary_search(worldFlags.begin(), worldFlags.end(), flag, std::less<>());
}

bool SessionState::SetFlag(std::string_view flag) {
  if (flag.empty()) return false;
  const auto it = std::lower_bound(worldFlags.begin(), worldFlags.end(), flag, std::less<>());
  if (it != worldFlags.end() && *it == flag) return false;
  worldFlags.insert(it, std::string(flag));
  return true;
}

bool SessionState::GuardianSlain(std::string_view subDungeonId) const {
  return std::binary_search(slainGuardians.begin(), slainGuardians.end(), subDungeonId, std::less<>());
}

bool SessionState::SetGuardianSlain(std::string_view subDungeonId) {
  if (subDungeonId.empty()) return false;
  const auto it = std::lower_bound(slainGuardians.begin(), slainGuardians.end(), subDungeonId, std::less<>());
  if (it != slainGuardians.end() && *it == subDungeonId) return false;
  slainGuardians.insert(it, std::string(subDungeonId));
  return true;
}

bool SessionState::HasBossFirstKilled(std::string_view key) const {
  return std::binary_search(labyrinth.bossesFirstKilled.begin(), labyrinth.bossesFirstKilled.end(), key, std::less<>());
}

bool SessionState::MarkBossFirstKilled(std::string_view key) {
  if (key.empty()) return false;
  auto& list = labyrinth.bossesFirstKilled;
  const auto it = std::lower_bound(list.begin(), list.end(), key, std::less<>());
  if (it != list.end() && *it == key) return false;
  list.insert(it, std::string(key));
  return true;
}

bool PermanentRewardsState::Claimed(std::string_view questId, Difficulty d) const {
  return std::any_of(claimed.begin(), claimed.end(),
                     [&](const PermanentRewardClaim& c) { return c.questId == questId && c.difficulty == d; });
}

void PermanentRewardsState::Normalize() {
  std::vector<PermanentRewardClaim> kept;
  for (PermanentRewardClaim& c : claimed) {
    if (c.questId.empty() || static_cast<size_t>(c.difficulty) >= EnumCount<Difficulty>()) continue;
    const bool repeated = std::any_of(kept.begin(), kept.end(), [&](const PermanentRewardClaim& k) { return k == c; });
    if (!repeated) kept.push_back(std::move(c));
  }
  claimed = std::move(kept);
  for (int32_t* total : {&maxLife, &statPoints, &skillPoints, &respecTokens}) *total = (std::max)(0, *total);
}

void NormalizeWorldFlags(std::vector<std::string>& flags) {
  flags.erase(std::remove_if(flags.begin(), flags.end(), [](const std::string& f) { return f.empty(); }), flags.end());
  std::sort(flags.begin(), flags.end());
  flags.erase(std::unique(flags.begin(), flags.end()), flags.end());
}

}  // namespace abyss
