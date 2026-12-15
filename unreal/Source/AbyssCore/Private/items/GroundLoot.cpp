// Ground items and potion pickups (loot-items-inventory.md 5.1, 6; I1, I10, C12; D13 T10). Owner area: items.
#include "abyss/base/Platform.h"

#include "abyss/items/GroundLoot.h"

#include <cmath>

#include "abyss/base/Math.h"
#include "abyss/base/StrUtil.h"
#include "abyss/base/Units.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/hero/Rewards.h"
#include "abyss/items/Inventory.h"
#include "abyss/items/LootGen.h"
#include "abyss/pets/Homestead.h"
#include "abyss/pets/PetSystem.h"
#include "abyss/sim/SimContext.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/world/Labyrinth.h"

namespace abyss {

namespace {

// Auto-loot ranks (6.4): item normal 0, magic 1, rare 2, legendary / set 3; mode all 0, magic 1, rare 2, legendary 3.
int32_t GlItemRank(ItemQuality q) {
  switch (q) {
    case ItemQuality::Normal: return 0;
    case ItemQuality::Magic: return 1;
    case ItemQuality::Rare: return 2;
    case ItemQuality::Legendary:
    case ItemQuality::Set: return 3;
  }
  return 0;
}

int32_t GlModeRank(AutoLootMode m) {
  switch (m) {
    case AutoLootMode::Off:
    case AutoLootMode::All: return 0;
    case AutoLootMode::Magic: return 1;
    case AutoLootMode::Rare: return 2;
    case AutoLootMode::Legendary: return 3;
  }
  return 0;
}

}  // namespace

GroundLootSystem::GroundLootSystem(SimContext& ctx) : ctx_(ctx) {}

EntityId GroundLootSystem::Drop(ItemInstance item, Vec2 pos, bool despawns) {
  const LootRulesDef& l = ctx_.data.Items().loot;
  Rng& rng = ctx_.Rand(RngStream::Loot);
  GroundItem g;
  g.id = ctx_.ids.Next();
  g.pos = pos;
  g.cacheDrop = !despawns;
  const double u = rng.Float01();
  const double v = rng.Float01();
  if (g.cacheDrop) {
    // dropLootAtPosition: screen jitter (U - 0.5) x 20 px, (U - 0.5) x 10 px -> tiles through the inverse iso projection
    // (x = (c - r) * W / 2, y = (c + r) * H / 2).
    const double sx = (u - 0.5) * l.cacheDropJitterXPx;
    const double sy = (v - 0.5) * l.cacheDropJitterYPx;
    const double a = sx / (kIsoTileWidthPx / 2.0);   // c - r
    const double b = sy / (kIsoTileHeightPx / 2.0);  // c + r
    g.visualOffset = Vec2((a + b) / 2.0, (b - a) / 2.0);
  } else {
    g.visualOffset = Vec2(u * 0.5, v * 0.5);  // dropLoot: col + U*0.5, row + U*0.5
  }
  g.droppedAtMs = ctx_.Now();
  g.despawns = despawns;
  const double expires = despawns ? ctx_.Now() + l.groundItemLifetimeMs : 0.0;
  if (despawns) {
    g.timer = ctx_.timers.Schedule(expires, TimerOwner::Items, static_cast<uint16_t>(GroundLootTimerKind::ItemDespawn),
                                   g.id);
  }
  g.item = std::move(item);
  EvLootDropped ev;
  ev.drop = g.id;
  ev.itemUid = g.item.uid;
  ev.baseId = g.item.baseId;
  ev.quality = g.item.quality;
  ev.quantity = g.item.quantity;
  ev.pos = pos;
  ev.expiresAtMs = expires;
  ev.item = g.item;
  ev.visualOffset = g.visualOffset;
  ev.cacheDrop = g.cacheDrop;
  ev.fallInMs = g.cacheDrop ? l.cacheDropFallInMs : 0.0;
  ctx_.events.Emit(std::move(ev));
  // M3: Drop-moment tiered loot audio -- distinct chimes for Magic, Rare & Legendary/Set drops!
  if (g.item.quality == ItemQuality::Legendary || g.item.quality == ItemQuality::Set) {
    ctx_.events.Sfx(SfxId::LootLegendary, true, pos, g.id);
  } else if (g.item.quality == ItemQuality::Rare) {
    ctx_.events.Sfx(SfxId::LootRare, true, pos, g.id);
  } else if (g.item.quality == ItemQuality::Magic) {
    ctx_.events.Sfx(SfxId::LootMagic, true, pos, g.id);
  }
  const EntityId id = g.id;
  items_.push_back(std::move(g));
  return id;
}

EntityId GroundLootSystem::DropPotion(PotionKind kind, int32_t amount, Vec2 pos) {
  const LootRulesDef& l = ctx_.data.Items().loot;
  PotionDrop p;
  p.id = ctx_.ids.Next();
  p.kind = kind;
  p.amount = amount;
  p.pos = pos;
  p.timer = ctx_.timers.Schedule(ctx_.Now() + l.potionPickupLifetimeMs, TimerOwner::Items,
                                 static_cast<uint16_t>(GroundLootTimerKind::PotionDespawn), p.id);
  ctx_.events.Emit(EvPotionDropped{p.id, kind, amount, pos});
  potions_.push_back(p);
  return p.id;
}

double GroundLootSystem::HeroAndGearLuck() const {
  double luck = 0;
  if (ctx_.sys.hero != nullptr) luck += ctx_.sys.hero->BaseStats().lck;  // raw: class base + allocated points
  if (ctx_.sys.inventory != nullptr) {
    // I1: gear lck (incl. diamond allStats) and gear magicFind count, through the same x0.5 / x0.3 coefficients.
    const EquipStats gear = ctx_.sys.inventory->Items().GearStats();
    luck += gear.Get(Stat::Lck) + gear.Get(Stat::MagicFind);
  }
  return luck;
}

double GroundLootSystem::TreasureCacheLuck() const { return HeroAndGearLuck(); }

double GroundLootSystem::LootLuck() const {
  double luck = HeroAndGearLuck();
  if (ctx_.sys.homestead != nullptr) {
    // M1: Include Altar Blessing MagicFind (e.g. ley_fortune +30% MF) in loot quality rolls.
    luck += ctx_.sys.homestead->TotalBonuses().Get(Stat::MagicFind);
  }
  if (ctx_.sys.pets != nullptr) luck += ctx_.sys.pets->Bonuses().Get(Stat::MagicFind);
  if (ctx_.sys.labyrinth != nullptr) luck += ctx_.sys.labyrinth->MagicFindBonus();
  return luck;
}

void GroundLootSystem::OnMonsterKilled(const MonsterKilledMsg& m) {
  if (ctx_.sys.inventory == nullptr) return;
  const LootRulesDef& l = ctx_.data.Items().loot;
  const bool inLabyrinth = ctx_.sys.labyrinth != nullptr && ctx_.sys.labyrinth->InLabyrinthZone();
  const LootContext lc{&ctx_.data, &ctx_.Rand(RngStream::Loot), &ctx_.sys.inventory->Uids(), inLabyrinth};
  // Ley fruit (pets 18): rand < (elite ? 0.12 : 0.015) -> createItem(c_ley_fruit, hero level, normal) on the ground.
  if (lc.rng->Roll(m.elite ? l.leyFruitChanceElite : l.leyFruitChanceOther)) {
    const int32_t heroLevel = ctx_.sys.hero != nullptr ? ctx_.sys.hero->Level() : 1;
    std::optional<ItemInstance> fruit = CreateItem(lc, l.leyFruitItemId, heroLevel, ItemQuality::Normal);
    if (fruit.has_value()) Drop(std::move(*fruit), m.pos);
  }
  LootRollInput in;
  in.monsterLevel = m.level;
  in.elite = m.elite;
  in.isMiniBoss = m.isMiniBoss;
  in.isSubDungeonMiniBoss = m.isSubDungeonMiniBoss;
  in.luck = LootLuck();
  in.affixLootBonus = m.affixLootBonus;
  in.difficulty = ctx_.session.difficulty;
  std::vector<ItemInstance> loot = GenerateLoot(lc, in);
  for (ItemInstance& item : loot) {
    PotionKind kind = PotionKind::Hp;
    int32_t amount = 0;
    if (IsGroundPotion(ctx_.data, item.baseId, kind, amount)) {
      DropPotion(kind, amount, m.pos);  // stack quantity ignored (web)
    } else {
      Drop(std::move(item), m.pos);
    }
  }
  // Dark remake K6: a champion leader's guaranteed drop (AmbushChampionDef::leaderLoot), after its regular loot; no draw
  // without one.
  if (m.guaranteedLoot != ItemQuality::Normal) {
    std::optional<ItemInstance> item = GenerateEquipment(lc, m.level, m.guaranteedLoot);
    if (item.has_value()) Drop(std::move(*item), m.pos);
  }
  // Wave 2: Bespoke Boss Unique lootTable drops (first-kill guaranteed on Valdras/Corpseherd/Pitwarden, repeatable
  // rolls on Labyrinth Wardens with Cursed uniqueDropBonus).
  const LabyrinthSystem* lab = ctx_.sys.labyrinth;
  const double cursedBonus = lab != nullptr ? lab->UniqueDropChanceBonus() : 0.0;
  for (const BossUniqueDropDef& u : ctx_.data.Items().uniqueDrops) {
    bool matches = (u.bossId == m.defId);
    if (!matches && m.isLabyrinthWarden && lab != nullptr && lab->IsActive()) {
      if (u.bossId == "labyrinth_warden" && lab->CurrentFloor() >= u.minFloor) {
        matches = true;
      } else if (u.bossId == "labyrinth_cursed_warden" && lab->IsCursed() && lab->CurrentFloor() >= u.minFloor) {
        matches = true;
      }
    }
    if (!matches) continue;
    if (u.requiresCursed && !(lab != nullptr && lab->IsActive() && lab->IsCursed())) continue;
    const std::string fkKey = StrCat(u.bossId, ":", u.legendaryId);
    bool shouldDrop = false;
    if (u.guaranteedFirstKill && !ctx_.session.HasBossFirstKilled(fkKey)) {
      ctx_.session.MarkBossFirstKilled(fkKey);
      shouldDrop = true;
    } else {
      const double chance = Clamp(u.dropChance + cursedBonus, 0.0, 1.0);
      shouldDrop = lc.rng->Roll(chance);
    }
    if (shouldDrop) {
      std::optional<ItemInstance> uniq = CreateLegendaryItem(lc, u.legendaryId, m.level);
      if (uniq.has_value()) Drop(std::move(*uniq), m.pos);
    }
  }
}

void GroundLootSystem::Tick() {
  Hero* hero = ctx_.sys.hero;
  if (hero == nullptr || hero->Life() != HeroLife::Alive || hero->Hp() <= 0) return;  // C12: pickups pause
  const LootRulesDef& l = ctx_.data.Items().loot;
  const Vec2 pos = hero->Position();
  // Potions: every step, last to first, collected even at full HP / MP.
  for (size_t i = potions_.size(); i-- > 0;) {
    const PotionDrop p = potions_[i];
    if (DistSq(pos, p.pos) > l.pickupRadiusSq) continue;
    if (p.kind == PotionKind::Hp) {
      const double healMul = ctx_.sys.labyrinth != nullptr ? ctx_.sys.labyrinth->PotionHealMultiplier() : 1.0;
      const int32_t eff = (std::max)(1, static_cast<int32_t>(std::floor(static_cast<double>(p.amount) * healMul)));
      hero->Heal(eff);
      ctx_.events.Log(MakeLoc("zone.combat.restoreHp", {{"amount", ToStr(eff)}}), LogType::Combat);
    } else {
      hero->RestoreMana(p.amount);
      ctx_.events.Log(MakeLoc("zone.combat.restoreMana", {{"amount", ToStr(p.amount)}}), LogType::Info);
    }
    ctx_.events.Emit(EvPotionPicked{p.kind, p.amount});
    RemovePotionAt(i, DespawnReason::Collected);
  }
  // Auto-loot (6.4).
  if (hero->autoLoot != AutoLootMode::Off && ctx_.Now() - lastAutoLootMs_ > l.autoLootIntervalMs) {
    lastAutoLootMs_ = ctx_.Now();
    AutoLoot();
  }
}

void GroundLootSystem::AutoLoot() {
  Hero* hero = ctx_.sys.hero;
  const LootRulesDef& l = ctx_.data.Items().loot;
  const int32_t minRank = GlModeRank(hero->autoLoot);
  const Vec2 pos = hero->Position();
  bool blocked = false;
  for (size_t i = items_.size(); i-- > 0;) {
    // M3: Smart Auto-Vacuum -- when Auto-Loot is enabled (any mode != Off), always vacuum stackable consumables,
    // gems & crafting materials regardless of the gear quality filter!
    const ItemBaseDef* base = ctx_.data.Items().FindBase(items_[i].item.baseId);
    const bool isUtilityStack = base != nullptr &&
                                (base->type == ItemType::Consumable || base->type == ItemType::Gem ||
                                 base->type == ItemType::Material);
    if (!isUtilityStack && GlItemRank(items_[i].item.quality) < minRank) continue;
    if (DistSq(pos, items_[i].pos) > l.pickupRadiusSq) continue;
    if (GrantPickupAt(i)) {
      RemoveItemAt(i, DespawnReason::PickedUp);
    } else {
      blocked = true;
      break;  // inventory full: stop scanning this tick
    }
  }
  if (blocked && !autoLootBlocked_) ctx_.events.Log(MakeLoc("sys.inventory.bagFull"), LogType::System);
  autoLootBlocked_ = blocked;
}

bool GroundLootSystem::GrantPickupAt(size_t index) {
  ItemInstance copy = items_[index].item;
  ItemGrantOutcome out = ItemGrantOutcome::Refused;
  if (ctx_.sys.rewards != nullptr) {
    out = ctx_.sys.rewards->GrantItem(copy, OverflowPolicy::Refuse, ItemSource::Pickup);
  } else if (ctx_.sys.inventory != nullptr) {
    out = ctx_.sys.inventory->Grant(copy, OverflowPolicy::Refuse, ItemSource::Pickup);
  }
  if (out == ItemGrantOutcome::Bag) return true;
  // Refused: the bag may have taken part of a stack (7.2 / 20.8); the rest stays on the ground.
  if (copy.quantity > 0 && copy.quantity < items_[index].item.quantity) items_[index].item.quantity = copy.quantity;
  return false;
}

void GroundLootSystem::RemoveItemAt(size_t index, DespawnReason reason) {
  const GroundItem& g = items_[index];
  if (g.timer != kNoTimer) ctx_.timers.Cancel(g.timer);
  ctx_.events.Emit(EvEntityDespawned{g.id, EntityKind::GroundItem, reason});
  items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(index));
}

void GroundLootSystem::RemovePotionAt(size_t index, DespawnReason reason) {
  const PotionDrop& p = potions_[index];
  if (p.timer != kNoTimer) ctx_.timers.Cancel(p.timer);
  ctx_.events.Emit(EvEntityDespawned{p.id, EntityKind::PotionDrop, reason});
  potions_.erase(potions_.begin() + static_cast<std::ptrdiff_t>(index));
}

void GroundLootSystem::OnTimer(const Timer& t) {
  if (t.owner != TimerOwner::Items) return;
  if (t.kind == static_cast<uint16_t>(GroundLootTimerKind::ItemDespawn)) {
    for (size_t i = 0; i < items_.size(); ++i) {
      if (items_[i].id != t.entity) continue;
      items_[i].timer = kNoTimer;  // already popped
      RemoveItemAt(i, DespawnReason::Expired);
      return;
    }
  } else if (t.kind == static_cast<uint16_t>(GroundLootTimerKind::PotionDespawn)) {
    for (size_t i = 0; i < potions_.size(); ++i) {
      if (potions_[i].id != t.entity) continue;
      potions_[i].timer = kNoTimer;
      RemovePotionAt(i, DespawnReason::Expired);
      return;
    }
  }
}

void GroundLootSystem::OnZoneExit() {
  for (const GroundItem& g : items_) ctx_.events.Emit(EvEntityDespawned{g.id, EntityKind::GroundItem, DespawnReason::ZoneUnload});
  for (const PotionDrop& p : potions_) ctx_.events.Emit(EvEntityDespawned{p.id, EntityKind::PotionDrop, DespawnReason::ZoneUnload});
  items_.clear();
  potions_.clear();
  autoLootBlocked_ = false;
  ctx_.timers.CancelIf([](const Timer& t) { return t.owner == TimerOwner::Items; });
}

bool GroundLootSystem::InPickupRange(EntityId drop) const {
  const GroundItem* g = Find(drop);
  if (g == nullptr || ctx_.sys.hero == nullptr) return false;
  return DistSq(ctx_.sys.hero->Position(), g->pos) <= ctx_.data.Items().loot.pickupRadiusSq;
}

bool GroundLootSystem::TryPickUp(EntityId drop) {
  Hero* hero = ctx_.sys.hero;
  if (hero == nullptr || hero->Life() != HeroLife::Alive) return false;
  for (size_t i = 0; i < items_.size(); ++i) {
    if (items_[i].id != drop) continue;
    if (!InPickupRange(drop)) return false;  // the caller walks there first (W8 / FIX Q22)
    if (!GrantPickupAt(i)) {
      ctx_.events.Log(MakeLoc("sys.inventory.bagFull"), LogType::System);
      return false;
    }
    RemoveItemAt(i, DespawnReason::PickedUp);
    return true;
  }
  return false;
}

EntityId GroundLootSystem::LootAt(Vec2 tile) const {
  const double box = ctx_.data.Items().loot.clickHitBoxTiles;
  for (const GroundItem& g : items_) {
    if (std::fabs(g.pos.x - tile.x) < box && std::fabs(g.pos.y - tile.y) < box) return g.id;
  }
  return kNoEntity;
}

const GroundItem* GroundLootSystem::Find(EntityId id) const {
  for (const GroundItem& g : items_) {
    if (g.id == id) return &g;
  }
  return nullptr;
}

void GroundLootSystem::FillSnapshot(Snapshot& out) const {
  for (const GroundItem& g : items_) {
    GroundItemView v;
    v.id = g.id;
    v.uid = g.item.uid;
    v.baseId = g.item.baseId;
    v.quality = g.item.quality;
    v.quantity = g.item.quantity;
    v.pos = g.pos;
    v.visualOffset = g.visualOffset;
    v.item = &g.item;
    v.cacheDrop = g.cacheDrop;
    out.groundItems.push_back(std::move(v));
  }
  for (const PotionDrop& p : potions_) out.potions.push_back({p.id, p.kind, p.amount, p.pos});
}

}  // namespace abyss
