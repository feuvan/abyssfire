// Zone entry / exit sequences (world-map-nav.md 9.1-9.3; monsters-ai.md 6.1 spawn order; save-ui-input.md 1.4) and
// the merged EquipStats (loot-items-inventory.md 8.3; quests-story-ch1.md 18.4). Owner: lead (flow) with the world
// area; the per-system work lives in each system's OnZoneEnter / OnZoneExit.
#include "abyss/base/Platform.h"

#include "SimImpl.h"

#include <algorithm>

#include "abyss/base/I18n.h"
#include "abyss/base/StrUtil.h"

namespace abyss {

bool SimImpl::EnterZone(std::string_view mapId, bool hasTarget, Vec2 target) {
  session.transitioning = false;
  // ZoneScene.create runs EmberTower.retroGrantPets on every zone entry. Before the zone loads, so a pet that turns
  // active spawns once with the companion's zone entry below (no zone yet: PetCompanion::OnPetChanged does nothing).
  RetroGrantStoryPets();
  if (!zone->EnterZone(mapId, hasTarget, target)) return false;
  hero->CapturePrevPos();
  const std::string& id = zone->MapId();
  session.currentMap = id;
  const bool firstVisit = !session.HasVisited(id);
  if (firstVisit) session.visitedZones.push_back(id);
  // Dark remake K7: the sub-dungeon visit (SessionState::subDungeon). ZoneRuntime::EnterSubDungeon noted the entrance;
  // an entry by any other way (a test, a debug jump) names the parent's first entrance that leads here. Every other
  // zone ends the visit.
  if (const SubDungeonDef* sd = data.World().FindSubDungeon(id)) {
    SubDungeonVisit& visit = session.subDungeon;
    if (visit.subDungeonId != id) {
      visit = SubDungeonVisit{};
      visit.subDungeonId = id;
      visit.entrancePos = sd->returnPos;
      if (const MapDef* parent = data.World().FindMapProper(sd->parentZone)) {
        for (const SubDungeonEntranceDef& e : parent->subDungeonEntrances) {
          if (e.targetSubDungeon != id) continue;
          visit.entranceId = e.id;
          visit.entrancePos = e.pos;
          break;
        }
      }
    }
    visit.active = true;
    visit.parentZone = sd->parentZone;
    visit.returnPos = sd->returnPos;
  } else {
    session.subDungeon = SubDungeonVisit{};
  }

  // Per-zone runtime (world 9.1 steps 2-6, monsters 6.1 order). Hero state carries over (9.3).
  status->ClearAll();
  exploration->OnZoneEnter();
  locomotion->OnZoneEnter();
  combat->OnZoneEnter();
  events.Emit(EvEntitySpawned{kHeroEntityId, EntityKind::Hero, std::string(EnumName(hero->Class())),
                              std::string(EnumName(hero->Class())), hero->Position(), hero->Facing(), 1.0});
  for (const NpcPlacement& n : zone->Npcs()) {
    if (!n.visible) continue;  // K6: an NPC its visibleWhen hides appears when it holds (ZoneRuntime::Tick)
    events.Emit(EvEntitySpawned{n.id, EntityKind::Npc, n.npcId, n.npcId, n.pos, n.facing, 1.0});
  }
  monsters->SpawnZonePopulation();
  monsters->SpawnMiniBoss();
  lore->OnZoneEnter();
  questWorld->OnZoneEnter();
  petCompanion->OnZoneEnter();
  monsters->SpawnDueHunts(false);
  soulEcho->OnZoneEnter();
  randomEvents->OnZoneEnter();
  breach->OnZoneEnter();
  if (id == data.Labyrinth2().zoneId) labyrinth->OnZoneEnter();
  if (id == data.Homestead().towerZoneId) homestead->OnEnterTower();

  // Step 8-9: ZONE_ENTERED, log, story start (chapter card or the plain banner), autosave.
  const ZoneEnteredMsg msg{id, firstVisit};
  bus.Publish(msg);
  events.Emit(EvZone{EvZone::Phase::Entered, id, RoundToTile(hero->Position())});
  const MapDef& map = zone->Map();
  events.Log(MakeLoc("zone.enterZone", {KeyArg("zoneName", map.nameKey), {"min", ToStr(map.levelMin)},
                                         {"max", ToStr(map.levelMax)}}),
             LogType::System);
  const bool chapterCard = story->OnZoneEntered(msg);
  if (!chapterCard) events.Emit(EvBanner{BannerKind::Zone, MakeLoc(map.nameKey), LocText{}});
  RebuildEquipStats();
  RequestSave(SaveReason::ZoneEntered);
  return true;
}

void SimImpl::ExitZone() {
  if (!zone->HasZone()) return;
  const std::string id = zone->MapId();
  RequestSave(SaveReason::ZoneChange);
  // K7: the next zone entry is an arrival from a sub-dungeon (ZoneRuntime::EnterZone keeps the hero off an unwalkable
  // return tile).
  session.arrivingFromSubDungeon = data.World().FindSubDungeon(id) != nullptr;
  // Every core-owned modal (dialogue, quest card, shop / forge, stash, mini-boss, lore text, puzzle) closes through its
  // owner before the systems drop their zone state; the modal diff emits EvPanelRequest{close}.
  CloseCoreModals();
  SyncCoreModals();
  story->OnZoneExit();
  questWorld->OnZoneExit();
  lore->OnZoneExit();
  randomEvents->OnZoneExit();
  breach->OnZoneExit();
  labyrinth->OnZoneExit();
  petCompanion->OnZoneExit();
  groundLoot->OnZoneExit();
  projectiles->ClearZone();
  combat->OnZoneExit();
  monsters->OnZoneExit();
  status->ClearAll();
  // combat 11.6: the elite-kill slow motion (S6 dilation) ends with the zone (UE restores its visuals on the event).
  const bool slowMotion = clock.Dilation() != 1.0;
  clock.CancelDilation();
  if (slowMotion) events.Emit(EvSlowMotion{1.0, 0.0});
  // Safety net: nothing zone-bound survives (Sim-owned timers are session level).
  timers.CancelIf([](const Timer& t) { return t.owner != TimerOwner::Sim; });
  bus.Publish(ZoneExitedMsg{id});
  events.Emit(EvZone{EvZone::Phase::Exited, id, TilePos{}});  // W12: emitted (the web never did)
  zone->ExitZone();
}

// EmberTower.retroGrantPets (homestead.json storyPets): every turned-in quest whose story beat grants a ley-beast that is
// not owned grants it now. A monster_killed beat (cs_tf_moonfang) is never replayed and a turn-in beat discarded by a
// zone exit may not be either, so a save landing before the beat finished would otherwise lose the pet for good.
void SimImpl::RetroGrantStoryPets() {
  if (quests == nullptr || pets == nullptr) return;
  for (const StoryPetDef& sp : data.Homestead().storyPets) {
    const QuestProgress* p = quests->Progress(sp.quest);
    if (p != nullptr && p->status == QuestStatus::TurnedIn && !pets->Has(sp.petId)) pets->AddPet(sp.petId);
  }
}

void SimImpl::RebuildEquipStats() {
  EquipStats e = inventory->Items().GearStats();
  e.AddAll(achievements->State().Bonuses());
  // Active pet passive, except expBonus / magicFind which apply at the kill (quests 18.4). Read directly (no StatBag):
  // this runs every unfrozen step.
  Stat petStat{};
  double petValue = 0;
  if (pets->ActivePassive(petStat, petValue) && petStat != Stat::ExpBonus && petStat != Stat::MagicFind) {
    e.Add(petStat, petValue);
  }
  homestead->BlessingStats().AddTo(e);
  // Dark remake K6: the quests' permanent max life (a flat MaxHp; added only when granted, so the merge is unchanged
  // without it).
  if (session.permanentRewards.maxLife > 0) e.Add(Stat::MaxHp, static_cast<double>(session.permanentRewards.maxLife));
  // Wave 2: Labyrinth Cursed Floor + breach_cursed_greed Magic Find bonus.
  if (labyrinth != nullptr) {
    const double labMf = labyrinth->MagicFindBonus();
    if (labMf > 0.0) e.Add(Stat::MagicFind, labMf);
  }
  ctx.equip = e;
}

bool SimImpl::EnterEmberTower() {
  if (homestead == nullptr || homestead->TowerHidden() || !homestead->Tower().TowerUnlocked()) return false;
  if (homestead->InTower()) return false;
  const std::string& towerId = data.Homestead().towerZoneId;
  if (data.FindMap(towerId) == nullptr) return false;
  if (zone->HasZone() && session.currentMap != towerId && session.currentMap != data.Labyrinth2().zoneId &&
      data.World().FindSubDungeon(session.currentMap) == nullptr) {
    const Vec2 p = hero->Position();
    homestead->MutableTower().Return() = TowerReturn{session.currentMap, p.x, p.y};
  }
  if (labyrinth != nullptr && labyrinth->IsActive()) labyrinth->AbortRun();
  ExitZone();
  return EnterZone(towerId, false, Vec2());
}

bool SimImpl::LeaveEmberTower() {
  if (homestead == nullptr || !homestead->InTower()) return false;
  std::string dest = data.World().defaultMap;
  bool hasPos = false;
  Vec2 pos;
  if (const std::optional<TowerReturn>& ret = homestead->Tower().Return();
      ret.has_value() && data.FindMap(ret->mapId) != nullptr && ret->mapId != data.Homestead().towerZoneId) {
    dest = ret->mapId;
    hasPos = true;
    pos = Vec2(ret->col, ret->row);
  }
  ExitZone();
  return EnterZone(dest, hasPos, pos);
}

bool SimImpl::EnterLabyrinth(bool cursed) {
  if (labyrinth == nullptr || !labyrinth->IsUnlocked()) return false;
  if (!labyrinth->BeginRun(cursed)) return false;
  if (zone->HasZone() && session.currentMap != data.Homestead().towerZoneId &&
      session.currentMap != data.Labyrinth2().zoneId && data.World().FindSubDungeon(session.currentMap) == nullptr) {
    const Vec2 p = hero->Position();
    homestead->MutableTower().Return() = TowerReturn{session.currentMap, p.x, p.y};
  }
  ExitZone();
  return EnterZone(data.Labyrinth2().zoneId, false, Vec2());
}

bool SimImpl::DescendLabyrinth(bool cursed) {
  if (labyrinth == nullptr || !labyrinth->PrepareDescent(cursed)) return false;
  ExitZone();
  return EnterZone(data.Labyrinth2().zoneId, false, Vec2());
}

bool SimImpl::ExtractLabyrinth() {
  if (labyrinth == nullptr || !labyrinth->Extract()) return false;
  std::string dest = data.World().defaultMap;
  if (homestead != nullptr && !homestead->TowerHidden() && homestead->Tower().TowerUnlocked() &&
      data.FindMap(data.Homestead().towerZoneId) != nullptr) {
    dest = data.Homestead().towerZoneId;
  } else if (homestead != nullptr && homestead->Tower().Return().has_value() &&
             data.FindMap(homestead->Tower().Return()->mapId) != nullptr) {
    dest = homestead->Tower().Return()->mapId;
  }
  ExitZone();
  return EnterZone(dest, false, Vec2());
}

void SimImpl::RecalcHeroDerived() {
  const ItemBaseDef* weaponBase = nullptr;
  const ItemBaseDef* offhandBase = nullptr;
  if (inventory != nullptr) {
    if (const ItemInstance* w = inventory->Items().Equipped(EquipSlot::Weapon)) {
      weaponBase = data.Items().FindBase(w->baseId);
    }
    if (const ItemInstance* o = inventory->Items().Equipped(EquipSlot::Offhand)) {
      offhandBase = data.Items().FindBase(o->baseId);
    }
  }
  hero->RecalcDerived(ctx.equip, weaponBase, offhandBase);
}

}  // namespace abyss
