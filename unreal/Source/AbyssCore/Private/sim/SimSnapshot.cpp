// Snapshot assembly (ARCHITECTURE 3.1). Owner: lead; each system fills its own views in FillSnapshot.
#include "abyss/base/Platform.h"

#include "SimImpl.h"

namespace abyss {

void Snapshot::ClearDynamic() {
  // `monsters` / `npcs` are NOT cleared: MonsterSystem / ZoneRuntime::FillSnapshot resize them and reuse the views.
  groundItems.clear();
  potions.clear();
  projectiles.clear();
  groundEffects.clear();
  telegraphs.clear();
  hazards.clear();
  corpses.clear();
  arenas.clear();
  markers.clear();
  props.clear();
  bossBar = BossBarView{};
  prompt = InteractPromptView{};
  pet = PetView{};
  eclipse = EclipseSnapshot{};
}

void SimImpl::BuildSnapshot() {
  Snapshot& s = snapshot;
  s.ClearDynamic();
  s.simNowMs = clock.NowMs();
  s.steps = clock.Steps();
  s.interpolationAlpha = clock.Accumulator() / kSimStepMs;
  s.frozen = clock.IsFrozen();
  s.freezeMask = clock.FreezeMask();
  s.difficulty = session.difficulty;
  s.playTimeMs = session.playTimeMs;
  s.canSave = CanSave();
  s.worldFlags = &session.worldFlags;  // K6
  s.permanentRewards = &session.permanentRewards;
  if (hero == nullptr) {
    s.monsters.clear();
    s.npcs.clear();
    return;
  }
  s.inputBlocked = InputBlocked();
  s.modals.clear();
  const uint32_t modalMask = CoreModalMask();
  for (size_t i = 0; i < EnumCount<PanelId>(); ++i) {
    if ((modalMask & (1u << i)) != 0) s.modals.push_back(static_cast<PanelId>(i));
  }

  // Hero core view (hero area data, read directly).
  HeroView& h = s.hero;
  h.cls = hero->Class();
  h.pos = hero->Position();
  h.prevPos = hasSession ? hero->PrevPosition() : h.pos;
  h.facing = hero->Facing();
  h.level = hero->Level();
  h.exp = hero->Exp();
  h.expToNext = hero->ExpToNext();
  h.gold = hero->Gold();
  h.hp = hero->Hp();
  h.maxHp = hero->MaxHp();
  h.mana = hero->Mana();
  h.maxMana = hero->MaxMana();
  h.derived = hero->Derived();
  h.baseStats = hero->BaseStats();
  h.freeStatPoints = hero->FreeStatPoints();
  h.freeSkillPoints = hero->FreeSkillPoints();
  h.life = hero->Life();
  const Spirit& sp = hero->GetSpirit();
  h.spirit = sp.Value();
  h.spiritMax = sp.MaxValue();
  h.resonating = sp.IsResonating();
  h.resonanceRemainingMs = sp.ResonanceRemainingMs();
  h.statusMask = status->StatusMask(kHeroEntityId);
  h.ashnumbStacks = status->Stacks(kHeroEntityId, StatusType::Ashnumb);  // K6
  h.healingReceivedMul = status->HealingReceivedMul(kHeroEntityId);
  h.autoCombat = hero->autoCombat;
  h.autoLoot = hero->autoLoot;
  h.armorVisualTier = hero->ArmorVisualTier();
  h.armorUnlockedTier = hero->ArmorUnlockedTier();
  h.armorCosmeticTier = hero->ArmorCosmeticTier();
  h.breachShards = session.breachShards;
  h.comboPoints = hero->ComboPoints();
  h.maxComboPoints = Hero::kMaxComboPoints;
  h.lowHp = h.maxHp > 0 && h.hp > 0 && h.hp / h.maxHp < data.Combat().hitFeedback.lowHpBelowRatio;
  const SkillBook& book = hero->Skills();
  auto fillSlot = [&](SkillSlotView& v, int32_t idx) {
    v = SkillSlotView{};
    if (idx < 0) return;
    v.skillIndex = idx;
    v.skillId = book.Skill(idx).id;
    v.level = book.Level(idx);
    const double ready = book.ReadyAtMs(idx);
    v.cooldownRemainingMs = ready > s.simNowMs ? ready - s.simNowMs : 0.0;
  };
  for (int32_t i = 0; i < SkillBook::kHotbarSlots; ++i) {
    fillSlot(h.hotbar[static_cast<size_t>(i)], book.HotbarSkill(i));
  }
  fillSlot(h.rmbSkill, book.RmbSkill());
  s.skills = &book;
  s.heroBuffs = &hero->Buffs();

  // Area views.
  zone->FillSnapshot(s);
  locomotion->FillSnapshot(s);
  exploration->FillSnapshot(s);
  monsters->FillSnapshot(s);
  projectiles->FillSnapshot(s);
  combat->FillSnapshot(s);
  soulEcho->FillSnapshot(s);
  inventory->FillSnapshot(s);
  groundLoot->FillSnapshot(s);
  shop->FillSnapshot(s);
  questWorld->FillSnapshot(s);
  dialogue->FillSnapshot(s);
  achievements->FillSnapshot(s);
  lore->FillSnapshot(s);
  story->FillSnapshot(s);
  homestead->FillSnapshot(s);
  labyrinth->FillSnapshot(s);
  breach->FillSnapshot(s);
  petCompanion->FillSnapshot(s);
  randomEvents->FillSnapshot(s);
  s.quests = quests.get();
  s.pets = pets.get();
}

}  // namespace abyss
