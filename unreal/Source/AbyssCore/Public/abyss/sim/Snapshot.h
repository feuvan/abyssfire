// Read-only state for rendering and UI (ARCHITECTURE 3.1 "Snapshot").
//
// * Rebuilt by GameSim at the end of every Step / Frame / command batch (each runtime system fills its part through
//   FillSnapshot). Small per-entity views are copies; large containers (bag, quests, achievements, exploration grid)
//   are const pointers into the live systems, valid until the next call into GameSim.
// * Interpolation (S1): views carry prevPos (position before the last step) and Snapshot::interpolationAlpha =
//   accumulator / kSimStepMs, so UE renders Lerp(prevPos, pos, alpha).
// * Coordinates are tile space (UE maps col/row to X/Y with Units.h TileToWorld, S4).
//
// Owner: lead (shared contract). Each area fills its own views; adding a field = coordinate in review.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Platform.h"
#include "abyss/base/Types.h"
#include "abyss/combat/CombatInput.h"
#include "abyss/data/CombatData.h"
#include "abyss/data/ItemData.h"
#include "abyss/data/MapData.h"
#include "abyss/data/UiData.h"
#include "abyss/hero/Hero.h"
#include "abyss/items/Inventory.h"
#include "abyss/monsters/Monster.h"
#include "abyss/quests/QuestGuide.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/sim/SimTypes.h"

namespace abyss {

class Inventory;
class QuestSystem;
class PetSystem;
class AchievementState;
class ExplorationGrid;
class SoulEchoState;
class HomesteadTower;
class ZoneGrid;
class LoreSystem;
struct ShopState;
struct QuestCardState;
struct DialogueView;
struct StoryPlayback;
struct EscortState;
struct DefendState;
struct PetCompanionState;
struct ActiveRandomEvent;
struct PuzzlePromptState;
struct LoreTextState;
struct PermanentRewardsState;

struct SkillSlotView {
  int32_t skillIndex = -1;  // -1 = empty slot
  std::string skillId;
  int32_t level = 0;
  double cooldownRemainingMs = 0;
  double cooldownTotalMs = 0;
  int32_t manaCost = 0;
  bool affordable = false;
  bool usable = false;  // CanExecuteSkill now
};

struct HeroView {
  ClassId cls = ClassId::Warrior;
  Vec2 pos, prevPos;
  Vec2 facing{1, 0};
  bool moving = false;
  double speedTilesPerSec = 0;
  int32_t level = 1;
  int64_t exp = 0, expToNext = 0, gold = 0;
  double hp = 0, maxHp = 0, mana = 0, maxMana = 0;
  HeroDerived derived;
  PrimaryStats baseStats;
  int32_t freeStatPoints = 0, freeSkillPoints = 0;
  HeroLife life = HeroLife::Alive;
  double spirit = 0, spiritMax = 100;
  bool resonating = false;
  double resonanceRemainingMs = 0;
  uint32_t statusMask = 0;
  std::array<SkillSlotView, 6> hotbar{};
  SkillSlotView rmbSkill{};  // ARPG Right-Click core skill slot (SkillBook::kRmbSlot)
  double dodgeCooldownRemainingMs = 0, dodgeCooldownMs = 0;
  bool invulnerable = false;
  bool autoCombat = false;
  AutoLootMode autoLoot = AutoLootMode::Off;
  EntityId target = kNoEntity;     // attack lock
  EntityId indicator = kNoEntity;  // ring under (lock, else the C14 auto-pick: nearest alive within 8) (combat 9.5)
  bool inCombat = false;
  bool portaling = false;
  double portalProgress = 0;       // 0..1 of the 1.5 s channel
  PortalRefusal portalRefusal = PortalRefusal::None;  // CanUseTownPortal now (touch button dim rule, world 7.4)
  bool dashing = false;            // C4 Charge dash in progress (HeroLocomotion::IsDashing)
  bool lowHp = false;              // danger vignette (combat 11.7)
  // Dark remake K6: the Ashnumb stacks on the hero (UE's AshnumbTint band; slowed at the row's maxStacks) and the share
  // of healing the hero receives now (StatusEffectSystem::HealingReceivedMul; 1 = none taken).
  int32_t ashnumbStacks = 0;
  double healingReceivedMul = 1;
  // 3A Action-RPG combat & buildcraft state (Wave 1, appended).
  int32_t comboStep = 0;
  int32_t activeWeaponSet = 0;
  WeaponArchetypeId weaponArchetype = WeaponArchetypeId::Unarmed;
  bool parrying = false;
  bool shieldGuarding = false;
  bool heavyCharging = false;
  double heavyChargeRatio = 0;
  bool riposteReady = false;
  bool awakened = false;
  double awakenedRemainingMs = 0;
  bool dodgeRolling = false;
  EntityId executableTarget = kNoEntity;
  // Wave 3: Visual Armor Tier Progression (Tier 1..3) & Breach Shards (appended).
  int32_t armorVisualTier = 1;
  int32_t armorUnlockedTier = 1;
  int32_t armorCosmeticTier = 0;
  int32_t breachShards = 0;
  // M2 (2.A): Rogue Combo Points (0..5) for distinct 3-class resource loop.
  int32_t comboPoints = 0;
  int32_t maxComboPoints = 5;
};

struct MonsterView {
  EntityId id = kNoEntity;
  std::string defId;
  std::string artId;    // spriteKey (asset game id)
  std::string nameKey;  // data.monster.<id> or the story boss name once renamed
  bool storyNamed = false;
  Vec2 pos, prevPos;
  Vec2 heading{1, 0};
  double speedTilesPerSec = 0;
  MonsterState state = MonsterState::Idle;
  MonsterRole role = MonsterRole::Regular;
  bool alive = true;
  double hp = 0, maxHp = 0;
  bool elite = false;
  bool miniBoss = false;
  std::vector<EliteAffixType> affixes;
  uint32_t statusMask = 0;
  double visualScale = 1;
  bool windingUp = false;  // telegraph tint (combat 10.3)
  // A pose the core holds the monster in (K1): Taunt while the mini-boss's pre-fight dialogue holds it (looped until
  // the dialogue is dismissed; EvPlayAnim{Taunt} marks the start); Idle = none.
  AnimAction holdAction = AnimAction::Idle;
  // K3: a Raised body's raiser (kNoEntity: none, or not Raised); the corpse a consume channel eats (0 = none).
  EntityId raiser = kNoEntity;
  uint32_t consumingCorpse = 0;
  // K4: the phase rows entered (0 = none; EvMonsterPhase marks each entry).
  int32_t phase = 0;
  // K5: its pack (0 = none) and whether it leads it (the champion marker); while fleeing (state Flee) the time it stops;
  // a kite step under way (state Chase: it backs off); the stats its buffs and the auras around it raise now (bit per
  // MonsterBuffStat); its own aura's radius (0 = none: the ground halo UE draws) and stat; its block arc (0 = none: its
  // guard faces `heading`, which a shield wall shares).
  uint32_t packId = 0;
  bool packLeader = false;
  double fleeUntilMs = 0;
  bool kiting = false;
  uint32_t buffMask = 0;
  double auraRadius = 0;
  MonsterBuffStat auraStat = MonsterBuffStat::Damage;
  double blockArcDeg = 0;
  // 2F review: its M1 leash (MonsterAI.h MonsterLeashCentre / MonsterLeashRange): past `leashRange` tiles of
  // `leashCentre` it walks home (and a phase-table monster resets there). A bound fight's centre is its authored home.
  Vec2 leashCentre;
  double leashRange = 0;
  // K7: it stands dormant (a spawn entry's `dormant`: no patrol, it notices the hero only within its wake range) until
  // it first leaves Idle; with the entry's `rise` its wake is an EvPlayAnim{Rise} that roots it while the clip plays.
  bool dormant = false;
  // K7 (3B review): a sub-dungeon guardian that has paid on this save (MonsterInstance::spent): its kill gives nothing.
  bool spent = false;
  // Phase 4 [R6] (DECISIONS DR18; appended): the tether in force now (MonsterInstance::hasTether: phase 0's base tether,
  // else the current row's leash): its chase goals stay within tetherRadius of tetherCentre (UE: the chain drawn as a
  // cable from the monster to the centre; a tether that drops with a phase change is the chain snapping, EvMonsterPhase).
  bool hasTether = false;
  Vec2 tetherCentre;
  double tetherRadius = 0;
  // Phase 4 [R4] (DECISIONS DR18; appended): it belongs to a dormant spawn entry (MapSpawnDormantDef without an active
  // variant) - its kill does not respawn it alone: the whole entry comes back dormant out of the hero's sight.
  bool dormantEntry = false;
  // 3A Action-RPG poise / stagger state (Wave 1, appended).
  double poise = 0;
  double maxPoise = 0;
  bool staggered = false;
  double staggerRemainingMs = 0;
};

struct NpcView {
  EntityId id = kNoEntity;
  std::string npcId;
  std::string artId;
  Vec2 pos;
  Vec2 facing{0, 1};
  NpcMarker marker = NpcMarker::None;
  bool heroNear = false;  // within 3 tiles: alert / face the hero (quests 6.4)
  bool talking = false;
};

struct PetView {
  bool present = false;
  EntityId id = kNoEntity;
  std::string petId;
  int32_t stage = 0;
  Vec2 pos, prevPos;
  Vec2 facing{1, 0};
  double hp = 0, maxHp = 0;
  bool exhausted = false;
  EntityId target = kNoEntity;
};

struct GroundItemView {
  EntityId id = kNoEntity;
  std::string uid;
  std::string baseId;
  ItemQuality quality = ItemQuality::Normal;
  int32_t quantity = 1;
  Vec2 pos;
  Vec2 visualOffset;
  // Live view of the dropped item (valid until the next GameSim call): the localised world nameplate (ItemDisplayName:
  // affixes, legendaryId, setId - loot 18 / FIX Q16) and the ground tooltip.
  const ItemInstance* item = nullptr;
  bool cacheDrop = false;  // treasure-cache drop (no despawn, no legendary / set flash; loot 6.1 / 6.5)
};

struct PotionDropView {
  EntityId id = kNoEntity;
  PotionKind kind = PotionKind::Hp;
  int32_t amount = 0;
  Vec2 pos;
};

struct ProjectileView {
  EntityId id = kNoEntity;
  ProjectileKind kind = ProjectileKind::HeroSkill;
  EntityId target = kNoEntity;
  Vec2 from, to;
  double progress = 0;  // 0..1
  std::string vfxId;
  uint32_t color = 0;
};

struct GroundEffectView {
  EntityId id = kNoEntity;
  std::string skillId, vfxId;
  Vec2 center;
  double radius = 0;
  double progress = 0;
};

// A monster ability winding up with a ground shape (dark remake K2; EvTelegraph is its start): continuous state for a late
// view (UE after a load / zone build, the bot's step-out rule). `progress` = the fill, 0..1 at contact.
struct TelegraphView {
  EntityId entity = kNoEntity;
  std::string abilityId;
  AbilityShapeDef shape;
  Vec2 origin;
  Vec2 dir{1, 0};
  double startMs = 0, contactMs = 0;  // absolute sim ms
  double progress = 0;
  TelegraphStyle style = TelegraphStyle::Normal;
  // K3: what draws it (EvTelegraph): a K2 strike (kind = the ability's), a raise / summon marker (kind Raise / Summon:
  // one view per corpse / spot), or an on-death fuse (source OnDeath; kind = its shape's).
  AbilityKind kind = AbilityKind::Circle;
  TelegraphSource source = TelegraphSource::Ability;
  bool hasDash = false;  // 2F review: the caster dashes to dashTo at contact (EvTelegraph)
  Vec2 dashTo;
};

// A body in the zone's corpse registry (dark remake K3; EvCorpseAdded is its start): continuous state for a late view (UE
// after a load / zone build). `holder`: a raise winding up, a consume channel or a pending Unburied rise holding it.
struct CorpseView {
  uint32_t id = 0;
  std::string defId;
  std::string artId;
  std::string family;
  CorpseKind kind = CorpseKind::Corpse;
  Vec2 pos;
  double deathMs = 0;
  double expiresMs = 0;  // 0 = never (a seed)
  bool seeded = false;
  bool spent = false;
  EntityId holder = kNoEntity;
};

// A live ground hazard (dark remake K2; EvHazard is its start).
struct HazardView {
  uint32_t id = 0;
  EntityId source = kNoEntity;
  std::string abilityId;
  AbilityShapeDef shape;
  Vec2 origin;
  Vec2 dir{1, 0};
  DamageType damageType = DamageType::Physical;
  double startMs = 0, untilMs = 0;  // absolute sim ms
  // 3A Action-RPG elemental surface chemistry (Wave 1, appended).
  SurfaceKind surface = SurfaceKind::None;
  Faction sourceFaction = Faction::Monster;
};

// 3A Action-RPG destructible battlefield prop (barrels, tar barrels, crates, urns, bone cairns, barricades).
// Lifecycle contract: zone-placed props are non-blocking dynamic combat props rendered directly from Snapshot::props
// (dedicated EntityId range 0x40000000u+ so monster/NPC entity IDs and existing map pathing stay deterministic);
// spatial sweeps and projectiles collide with `radius`, and destruction emits EvPropDestroyed for UE debris spawning.
// Explicitly created barricades with `blocksWalk == true` block ZoneRuntime::Walkable until destroyed.
struct DestructiblePropView {
  EntityId id = kNoEntity;
  DestructiblePropKind kind = DestructiblePropKind::Crate;
  Vec2 pos;
  double hp = 0, maxHp = 0;
  double radius = 0.5;
  bool destroyed = false;
  bool blocksWalk = false;
};

// A soft-enrage arena a monster's phase lit (dark remake K4; EvArena is its start): `radius` now (Phases.h ArenaRadiusAt),
// going from fromRadius at startMs to targetRadius at endMs.
struct ArenaView {
  EntityId entity = kNoEntity;
  ArenaKind kind = ArenaKind::RingShrink;
  Vec2 centre;
  double radius = 0;
  double fromRadius = 0, targetRadius = 0;
  double startMs = 0, endMs = 0;  // absolute sim ms
  double dpsPctMaxHp = 0;
  DamageType damageType = DamageType::Physical;
};

// Static or quest-driven world props the UE layer spawns actors for.
enum class MarkerKind : uint8_t {
  GatherNode,
  Clue,
  QuestItemPickup,
  LorePickup,
  HiddenReward,
  SoulEcho,
  EscortNpc,
  DefendTarget,
  EventProp,
  StoryDecoration,
  Exit,
  Camp,
  // K7 (appended): a sub-dungeon entrance of the zone (static: no entity). key = the entrance id, `sealed` = it only
  // shows its sealed line (K1), `target` = its sub-dungeon, `enterable` = the interact action goes in, `cleansed` =
  // that sub-dungeon's cleansed flag is set.
  SubDungeonEntrance,
  // Wave 3 (appended): a Breach Fissure world marker (`id` = dedicated fissure entity id, `key` = fissureId string,
  // `armed` = dormant & interactable, `sealed` = already sealed).
  BreachFissure,
  // M4.2 (appended): an interactive World Shrine (`id` = dedicated 0x60000000+ id, `key` = "shrine_fury" etc.).
  WorldShrine,
};
ABYSS_ENUM_STRINGS(MarkerKind, "gatherNode", "clue", "questItemPickup", "lorePickup", "hiddenReward", "soulEcho",
                   "escortNpc", "defendTarget", "eventProp", "storyDecoration", "exit", "camp", "subDungeonEntrance",
                   "breachFissure", "worldShrine")

struct WorldMarkerView {
  EntityId id = kNoEntity;  // kNoEntity for static markers (exits, camps, story decor, sub-dungeon entrances)
  MarkerKind kind = MarkerKind::GatherNode;
  Vec2 pos;
  std::string key;          // item kind / lore id / area id / exit target map / decor id / entrance id
  bool sealed = false;      // exits (W7), sub-dungeon entrances (K1)
  bool armed = true;        // exits (W8)
  double hp = 0, maxHp = 0; // escort / defend
  // K7 sub-dungeon entrances.
  std::string target;       // the entrance's sub-dungeon id
  bool enterable = false;
  bool cleansed = false;
};

// K7: the sub-dungeon the hero is in (ZoneView::subDungeon; `inside` false in every other zone). The exit tile is also
// a MarkerKind::Exit marker (key = the parent zone).
struct SubDungeonView {
  bool inside = false;
  std::string id;            // == ZoneView::mapId
  std::string parentZone;
  std::string parentNameKey; // the parent zone's name key (the exit's label)
  std::string entranceId;    // the parent's entrance the hero came through ("" = entered some other way)
  Vec2 entrancePos;          // that entrance's tile in the parent zone
  Vec2 returnPos;            // where the exit puts the hero in the parent zone
  Vec2 exitPos;              // the exit tile here
  std::string miniBossId;    // the guardian's monster id
  bool guardianAlive = false;  // its sub-dungeon mini-boss stands (alive) in the zone
  int32_t hostiles = 0;      // monsters alive in the zone (what a clear_area counts)
  std::string cleansedFlag;  // "" = it cannot be cleansed
  bool cleansed = false;     // the flag is set (EvAreaCleansed marks the moment)
};

struct ZoneView {
  std::string mapId;
  std::string nameKey;
  int32_t cols = 0, rows = 0;
  MapTheme theme = MapTheme::Plains;
  int32_t levelMin = 1, levelMax = 1;
  double safeZoneRadius = 9;
  std::vector<Vec2> camps;
  const ZoneGrid* grid = nullptr;  // tiles + walkability + decorations (render data)
  // K7: the sub-dungeon the hero is in (`inside` false elsewhere). Its MapDef (presentation theme, regions, tiles) is
  // DataStore::FindMap(mapId), like any zone's.
  SubDungeonView subDungeon;
};

struct BossBarView {
  bool show = false;
  EntityId monster = kNoEntity;
  std::string nameKey, epithetKey;
  double hp = 0, maxHp = 0;
  // K4: the phase rows entered and the thresholds of the monster's phase table (percent of max life, row order): the
  // bar's ticks.
  int32_t phase = 0;
  std::vector<double> phaseThresholdsPct;
};

struct InteractPromptView {
  InteractKind kind = InteractKind::None;
  EntityId id = kNoEntity;
  Vec2 pos;
};

// Wave 2: Abyss Labyrinth 2.0 & Ember Tower Meta-Hub snapshots.
struct LabyrinthActiveBoonView {
  std::string boonId;
  LabyrinthPatron patron = LabyrinthPatron::Ember;
  LabyrinthBoonRarity rarity = LabyrinthBoonRarity::Common;
  int32_t rank = 1;
  int32_t maxRank = 3;
  std::string icon;
  std::string nameKey;
  std::string descKey;
};

struct LabyrinthBoonOfferView {
  std::string boonId;
  LabyrinthPatron patron = LabyrinthPatron::Ember;
  LabyrinthBoonRarity rarity = LabyrinthBoonRarity::Common;
  int32_t nextRank = 1;
  int32_t maxRank = 3;
  std::string icon;
  std::string nameKey;
  std::string descKey;
};

struct LabyrinthSnapshot {
  bool unlocked = false;
  bool active = false;
  int32_t floor = 0;
  int32_t floorsCleared = 0;
  bool cursed = false;
  bool wardenFloor = false;
  std::string curseId;
  std::string curseNameKey;
  std::string curseDescKey;
  int32_t enemiesRemaining = 0;
  int32_t enemiesTotal = 0;
  bool floorCleared = false;
  bool boonDraftOpen = false;
  bool canDescend = false;
  bool canExtract = false;
  int32_t bankedRunEmbers = 0;
  int32_t deepestFloor = 0;
  int32_t totalRuns = 0;
  int32_t bestStreak = 0;
  std::vector<LabyrinthActiveBoonView> activeBoons;
  std::vector<LabyrinthBoonOfferView> boonOffers;
};

struct HomesteadWingView {
  std::string id;
  std::string nameKey;
  bool unlocked = false;
  int32_t level = 0;
  int32_t maxLevel = 0;
  int32_t upgradeGoldCost = 0;
  int32_t upgradeEmberCost = 0;
  bool canUpgrade = false;
};

struct HomesteadSnapshot {
  bool towerUnlocked = false;
  bool inTower = false;
  int32_t embers = 0;
  std::vector<HomesteadWingView> wings;
  int32_t gardenStock = 0;
  int32_t gardenMaxStock = 0;
  bool expeditionActive = false;
  bool expeditionComplete = false;
  std::string expeditionPetId;
  std::string expeditionOptionId;
  double expeditionRemainingMs = 0;
  bool blessingActive = false;
  std::string blessingId;
  double blessingRemainingMs = 0;
};

// Wave 3: Dynamic Breach Fissure Incursion snapshot.
struct BreachSnapshot {
  bool active = false;
  int32_t fissureId = 0;
  Vec2 pos;
  double radius = 0.0;
  int32_t wave = 0;
  int32_t maxWaves = 3;
  int32_t monstersRemaining = 0;
  double timeRemainingMs = 0.0;
  double totalDurationMs = 0.0;
  int32_t instabilityTier = 1;
  int32_t totalSealed = 0;
  int32_t breachShards = 0;
};

// Wave 4: Chapter 2 Volgan Act-3 Eclipse state (reconstructible after load/reconnect for UE 5.8 darkening).
struct EclipseSnapshot {
  bool active = false;
  EntityId volganEntity = kNoEntity;
  int32_t volganPhase = 0;
  Vec2 center;
  double radius = 0.0;
  double fromRadius = 0.0;
  double targetRadius = 0.0;
};

struct ABYSS_API Snapshot {
  // ---- clock / flow ----
  double simNowMs = 0;
  uint64_t steps = 0;
  double interpolationAlpha = 0;
  bool frozen = false;
  uint32_t freezeMask = 0;
  bool cinematic = false;
  bool storyBusy = false;
  bool miniBossDialogue = false;
  bool inputBlocked = false;    // hero gameplay commands are rejected now (frozen or a modal is open, U7)
  std::vector<PanelId> modals;  // core-owned modal panels open now, PanelId order (SimTypes.h ownership rules)
  Difficulty difficulty = Difficulty::Normal;
  double playTimeMs = 0;
  bool canSave = false;
  // ---- entities ----
  HeroView hero;
  std::vector<MonsterView> monsters;
  std::vector<NpcView> npcs;
  PetView pet;
  std::vector<GroundItemView> groundItems;
  std::vector<PotionDropView> potions;
  std::vector<ProjectileView> projectiles;
  std::vector<GroundEffectView> groundEffects;
  std::vector<TelegraphView> telegraphs;  // K2 abilities winding up (caster order of the pending strikes)
  std::vector<HazardView> hazards;        // K2 ground hazards (placement order)
  std::vector<CorpseView> corpses;        // K3 corpse registry of the zone (registry order)
  std::vector<ArenaView> arenas;          // K4 phase arenas (monster list order)
  std::vector<WorldMarkerView> markers;
  // ---- zone / HUD ----
  ZoneView zone;
  BossBarView bossBar;
  InteractPromptView prompt;
  GuideTarget guide;
  // ---- inventory HUD ----
  int32_t stashCapacity = 0;                    // 80 + homestead stashSlots (InventorySystem::StashCapacity)
  std::array<PotionSlotView, 2> potionSlots{};  // I4 quick slots, PotionSlot order (Hp, Mp)
  // ---- live views (valid until the next GameSim call) ----
  const SkillBook* skills = nullptr;
  const BuffList* heroBuffs = nullptr;
  const Inventory* inventory = nullptr;  // bag, Equipment() (tooltip compare), stash items
  const StashSession* stash = nullptr;   // stash panel session (I7)
  const ShopState* shop = nullptr;
  const QuestSystem* quests = nullptr;
  const QuestCardState* questCard = nullptr;
  const DialogueView* dialogue = nullptr;
  const StoryPlayback* story = nullptr;
  const PetSystem* pets = nullptr;
  const AchievementState* achievements = nullptr;
  const ExplorationGrid* exploration = nullptr;
  const SoulEchoState* soulEcho = nullptr;
  const HomesteadTower* homestead = nullptr;
  const EscortState* escort = nullptr;
  const DefendState* defend = nullptr;
  const LoreSystem* lore = nullptr;  // collected lore ids (quest log lore tab, save 7.5), discovered areas, hidden rewards
  const LoreTextState* loreText = nullptr;
  const std::vector<ActiveRandomEvent>* randomEvents = nullptr;  // active world events of the zone
  const PuzzlePromptState* puzzle = nullptr;
  // Dark remake K6 (world/WorldState.h): the world flags set so far (sorted ids: UE moods, audio emitters) and the
  // quests' permanent rewards granted (claims and totals).
  const std::vector<std::string>* worldFlags = nullptr;
  const PermanentRewardsState* permanentRewards = nullptr;
  // 3A Action-RPG destructible battlefield props in the current zone (Wave 1, appended).
  std::vector<DestructiblePropView> props;
  // Wave 2: Abyss Labyrinth 2.0 & Ember Tower Meta-Hub views (appended).
  LabyrinthSnapshot labyrinth;
  HomesteadSnapshot homesteadView;
  // Wave 3: Dynamic Breach Fissure Incursion view (appended).
  BreachSnapshot breach;
  // Wave 4: Chapter 2 Volgan Eclipse state (appended).
  EclipseSnapshot eclipse;

  // Clears the per-step vectors (keeps capacity). `monsters` / `npcs` are not cleared: MonsterSystem / ZoneRuntime
  // FillSnapshot resize them and assign EVERY field of each reused view (a new MonsterView / NpcView field must be set
  // there too), so a steady population costs no string / vector allocations per frame.
  void ClearDynamic();
};

}  // namespace abyss
