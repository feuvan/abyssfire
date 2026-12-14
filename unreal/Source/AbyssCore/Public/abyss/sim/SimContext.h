// The shared services and subsystem registry every runtime system receives at construction (ARCHITECTURE 3.2).
//
// Dependency rules (binding for all areas):
// * GameSim owns everything below. It builds one SimContext, then constructs the subsystems in the order of
//   SimSystems, passing `SimContext&`, and finally fills SimSystems. A constructor may store the reference but must not
//   call other subsystems (their pointers are not set yet); cross-system calls happen from Tick/OnTimer/handlers only.
// * Pure building blocks (Damage, Skills scaling, StatusEffectSystem, MapGen, Pathfinder, QuestSystem, LootGen,
//   Crafting, MonsterAI, SpatialGrid, PetSystem rules...) take narrow references and never see SimContext, so they are
//   unit-testable alone. Runtime systems (the ones listed in SimSystems) glue them to the sim.
// * Cross-area notifications go through `bus` (GameplayBus); GameSim subscribes the handlers in a fixed order in one
//   place (Private/sim/SimWiring.cpp) so hook order never depends on construction order. Presentation goes to
//   `events` (EventSink). Nothing else is global.
// * Exp, gold and item rewards always go through `sys.rewards` (RewardService), never Hero::AddExp / AddGold directly.
// * Modal panels: an area that opens a modal (dialogue, quest card, shop, stash, mini-boss, lore text, puzzle) only sets
//   its own state; GameSim derives the freeze, the input block and EvPanelRequest from it (SimTypes.h PanelId).
// * Time: every absolute time is SimClock ms (`clock.NowMs()`), durations are ms (double). Delayed actions are timers
//   in `timers` (TimerQueue) owned by a TimerOwner; GameSim routes a due timer to `<owner system>->OnTimer(t)`.
// * RNG (S3): each area draws only from its stream(s). This table follows the code (the seeded goldens and save streams
//   depend on it); moving a draw to another stream changes them, so a new draw goes where its kind is listed:
//     Combat - damage rolls (dodge/crit), procs, status-rule chances, skill effects, free cast, elite on-hit rolls
//     Loot   - loot generation, potion drops, ley-fruit drops, quest reward items and pick-one gear, dialogue reward
//              items, random-event cache items, shop stock, crafting rolls, kill gold
//     Ai     - monster AI (patrol, leash), zone-entry spawn jitter / placement, elite affix rolls, respawn jitter,
//              mini-boss / hunt placement, defend waves
//     World  - hidden-area chest items (Lore)
//     Events - random events (trigger rolls, type, event contents, ambush / rescue placement)
//     Quests - quest drops only
//     Pets   - pet companion (crits, stray swings, take-hit jitter), garden yields, expeditions, homestead workshop
//              items (gem combine, expedition / garden rewards)
//   Map generation uses its own Park-Miller generator seeded from map data (W10), never an RngSet stream.
#pragma once

#include <cstdint>

#include "abyss/base/Enums.h"
#include "abyss/base/Platform.h"
#include "abyss/base/Rng.h"
#include "abyss/base/SimClock.h"
#include "abyss/base/Stats.h"
#include "abyss/base/Timers.h"
#include "abyss/base/Types.h"
#include "abyss/sim/Events.h"
#include "abyss/sim/GameplayBus.h"
#include "abyss/sim/Session.h"

namespace abyss {

class DataStore;
class I18n;

// hero + combat
class Hero;
class RewardService;
class StatusEffectSystem;
class CombatSystem;
class ProjectileSystem;
class SoulEchoSystem;
// monsters
class MonsterSystem;
// items
class InventorySystem;
class GroundLootSystem;
class ShopSystem;
// quests + story + pets
class QuestSystem;
class QuestWorld;
class DialogueSystem;
class AchievementSystem;
class LoreSystem;
class StoryDirector;
class PetSystem;
class PetCompanion;
class HomesteadSystem;
// world
class ZoneRuntime;
class HeroLocomotion;
class ExplorationSystem;
class RandomEventSystem;
class AudioDirector;
class LabyrinthSystem;
class BreachIncursionSystem;

struct SimConfig {
  uint64_t defaultSeed = 0x0AB5F17E5EEDull;  // NewGame(seed == 0) uses this
  bool touchMode = false;                     // U7: HUD panels pause the sim on touch
  // U6 / Q3: hide later-milestone features (Ember Tower UI, Labyrinth). Wave 2 unlocks Ember Tower & Labyrinth by
  // default (milestone1 = false); legacy milestone-1 tests set milestone1 = true explicitly.
  bool milestone1 = false;
  double autosaveIntervalMs = 60000;          // U1 / FIX Q4
  int32_t maxStepsPerFrame = 4;               // S1 spiral-of-death clamp
  double maxFrameMs = 250;                    // ue58-platform 13: resume from background
  bool enableDebugCommands = false;
  // 3A Action-RPG responsive WASD direct movement: 18 ms crisp micro-ramp, 0 ms instant stop (zero ice-skating),
  // dominant-axis wall sliding & perpendicular corner-nudge assist. Disabled by default so legacy S5 parity tests stay exact.
  bool responsiveDirectMove = false;
  // ARPG non-intrusive auto-combat: AUTO never calls Approach() to pull the hero toward out-of-range monsters,
  // manual movement suppresses auto basic-attack micro-lunge, and reachLock only re-approaches explicit clicks.
  bool autoCombatNeverChase = false;
  // ARPG desktop cursor-priority casting: cursor hover & ground point override stale hero.attackTarget so skills fire
  // where the player actually points, and untargeted HeroSkill projectiles collide spatially along their flight path.
  bool cursorPriorityCasting = false;
};

// Non-owning pointers to the runtime subsystems, in construction order. Never null once GameSim::Create returned.
struct SimSystems {
  Hero* hero = nullptr;
  StatusEffectSystem* status = nullptr;
  ZoneRuntime* zone = nullptr;
  HeroLocomotion* locomotion = nullptr;
  ExplorationSystem* exploration = nullptr;
  MonsterSystem* monsters = nullptr;
  ProjectileSystem* projectiles = nullptr;
  CombatSystem* combat = nullptr;
  SoulEchoSystem* soulEcho = nullptr;
  InventorySystem* inventory = nullptr;
  GroundLootSystem* groundLoot = nullptr;
  ShopSystem* shop = nullptr;
  RewardService* rewards = nullptr;  // the one exp / gold / item reward path (hero/Rewards.h)
  QuestSystem* quests = nullptr;
  QuestWorld* questWorld = nullptr;
  DialogueSystem* dialogue = nullptr;
  AchievementSystem* achievements = nullptr;
  LoreSystem* lore = nullptr;
  StoryDirector* story = nullptr;
  HomesteadSystem* homestead = nullptr;
  PetSystem* pets = nullptr;
  PetCompanion* petCompanion = nullptr;
  RandomEventSystem* randomEvents = nullptr;
  AudioDirector* audio = nullptr;
  LabyrinthSystem* labyrinth = nullptr;
  BreachIncursionSystem* breach = nullptr;
};

struct SimContext {
  const DataStore& data;
  const SimConfig& config;
  SimClock& clock;
  RngSet& rng;
  TimerQueue& timers;
  EventSink& events;
  GameplayBus& bus;
  EntityIdAllocator& ids;
  SessionState& session;
  SimSystems sys;
  // Merged EquipStats (loot 8.3 / classes 16 step 4): gear + achievement bonuses + active pet passive (minus
  // expBonus/magicFind) + altar blessing (+ labyrinth boons later). Rebuilt by GameSim at the start of every unfrozen
  // step and immediately on EquipStatsDirtyMsg. Read-only for every area.
  EquipStats equip;

  double Now() const { return clock.NowMs(); }
  Rng& Rand(RngStream s) { return rng.Get(s); }
};

}  // namespace abyss
