#include "abyss/base/Platform.h"

#include "abyss/data/DataStore.h"

#include <algorithm>
#include <cmath>

#include "JsonReader.h"
#include "abyss/base/StrUtil.h"
#include "abyss/base/Units.h"
#include "abyss/combat/HitFeedback.h"
#include "abyss/monsters/MonsterAbilities.h"
#include "abyss/monsters/Phases.h"
#include "abyss/save/SaveData.h"
#include "abyss/world/CampLayout.h"
#include "abyss/world/WorldState.h"

namespace abyss {

using dataload::JNode;
using dataload::LoadCtx;

namespace {

constexpr std::string_view kRequired[] = {
    "abyss_run.json",      "achievements.json",   "affixes.json",         "anim_timing.json",
    "audio_cues.json",     "breach_incursions.json", "buff_caps.json", "classes.json", "combat_3a.json",
    "combat_input.json",
    "crafting.json",       "dialogue_trees.json", "difficulty.json",      "economy.json",
    "elite_affixes.json",  "hero_formulas.json",  "hit_feedback.json",    "homestead.json",
    "i18n_en.json",        "i18n_zh-CN.json",     "item_bases.json",      "labyrinth_2.json",
    "legendaries.json",
    "loot_rules.json",     "lore.json",           "map_gen.json",         "maps.json",
    "minibosses.json",     "monster_ai.json",     "monsters.json",        "music.json",
    "npcs.json",           "pets.json",           "projectile_timing.json", "quest_hunts.json",
    "quest_tuning.json",   "quests.json",         "random_events.json",   "render_quality.json",
    "sets.json",           "shops.json",          "skill_rules.json",     "skill_trees.json",
    "soul_echo.json",      "spirit_profiles.json", "status_effects.json", "story.json",
    "terrain_styles.json", "ui_theme.json",       "world_constants.json", "zone_moods.json",
    "autopilot_routes.json",  // the bot's routes (tools/AutoPilot, implementation-plan.md 6)
};
// set_pieces.json: the UE set-piece layer (presentation only; implementation-plan.md 4 U4).
constexpr std::string_view kOptional[] = {"i18n_zh-TW.json", "assets.json", "index.json", "set_pieces.json"};

// Tables whose raw JSON stays available after loading (presentation / offline tables).
bool KeepRaw(std::string_view file) {
  return file == "terrain_styles.json" || file == "music.json" || file == "zone_moods.json" ||
         file == "ui_theme.json" || file == "index.json" || file == "map_gen.json";
}

}  // namespace

std::span<const std::string_view> RequiredDataFiles() { return kRequired; }
std::span<const std::string_view> OptionalDataFiles() { return kOptional; }

std::string DataLoadReport::Summary(size_t maxLines) const {
  std::string out = StrCat("data: ", loadedFiles.size(), " files, ", errors.size(), " errors, ", warnings.size(),
                           " warnings\n");
  size_t lines = 0;
  for (const DataIssue& e : errors) {
    if (lines++ >= maxLines) break;
    out += StrCat("  ERROR ", e.file, ": ", e.path, ": ", e.message, "\n");
  }
  for (const DataIssue& w : warnings) {
    if (lines++ >= maxLines) break;
    out += StrCat("  warn  ", w.file, ": ", w.path, ": ", w.message, "\n");
  }
  return out;
}

DataStore::DataStore() = default;
DataStore::~DataStore() = default;
DataStore::DataStore(DataStore&&) noexcept = default;
DataStore& DataStore::operator=(DataStore&&) noexcept = default;

void DataStore::Reset() {
  DataStore fresh;
  *this = std::move(fresh);
}

const JsonValue* DataStore::RawTable(std::string_view fileName) const {
  for (const auto& [name, v] : raw_) {
    if (name == fileName) return &v;
  }
  return nullptr;
}

const ChapterDef* DataStore::FindChapter(std::string_view zoneOrSubDungeon) const {
  if (const ChapterDef* c = monsters_.ai.ChapterOfZone(zoneOrSubDungeon)) return c;
  const SubDungeonDef* sd = world_.FindSubDungeon(zoneOrSubDungeon);
  return sd != nullptr ? monsters_.ai.ChapterOfZone(sd->parentZone) : nullptr;
}

bool DataStore::LoadAll(const DataFileReader& read, DataLoadReport& report) {
  Reset();
  report = DataLoadReport{};
  for (std::string_view f : kRequired) {
    std::string bytes;
    if (!read(f, bytes)) {
      report.errors.push_back(DataIssue{std::string(f), "", "required data file is missing"});
      continue;
    }
    LoadFile(f, bytes, report);
  }
  for (std::string_view f : kOptional) {
    std::string bytes;
    if (!read(f, bytes)) continue;
    LoadFile(f, bytes, report);
  }
  if (!report.Ok()) return false;
  return Finalize(report);
}

bool DataStore::LoadFile(std::string_view fileName, std::string_view bytes, DataLoadReport& report) {
  finalized_ = false;
  const size_t errorsBefore = report.errors.size();
  const std::string file(fileName);
  if (StartsWith(fileName, "i18n_")) {
    std::string err;
    if (!i18n_.LoadTable(bytes, &err)) report.errors.push_back(DataIssue{file, "", err});
  } else {
    JsonValue doc;
    JsonParseError perr;
    if (!ParseJson(bytes, doc, &perr)) {
      report.errors.push_back(DataIssue{file, "@" + std::to_string(perr.offset), "JSON parse error: " + perr.message});
      return false;
    }
    LoadCtx ctx(fileName, report);
    const JNode r = dataload::Root(doc, ctx);
    using namespace dataload;
    if (fileName == "classes.json") LoadClassesFile(r, classes_);
    else if (fileName == "skill_trees.json") LoadSkillTreesFile(r, classes_);
    else if (fileName == "skill_rules.json") LoadSkillRulesFile(r, classes_);
    else if (fileName == "hero_formulas.json") LoadHeroFormulasFile(r, classes_);
    else if (fileName == "buff_caps.json") LoadBuffCapsFile(r, classes_);
    else if (fileName == "spirit_profiles.json") LoadSpiritProfilesFile(r, classes_);
    else if (fileName == "status_effects.json") LoadStatusEffectsFile(r, classes_);
    else if (fileName == "combat_input.json") LoadCombatInputFile(r, combat_);
    else if (fileName == "combat_3a.json") LoadCombat3AFile(r, combat_);
    else if (fileName == "projectile_timing.json") LoadProjectileTimingFile(r, combat_);
    else if (fileName == "anim_timing.json") LoadAnimTimingFile(r, combat_);
    else if (fileName == "hit_feedback.json") LoadHitFeedbackFile(r, combat_);
    else if (fileName == "elite_affixes.json") LoadEliteAffixesFile(r, combat_);
    else if (fileName == "difficulty.json") LoadDifficultyFile(r, combat_);
    else if (fileName == "soul_echo.json") LoadSoulEchoFile(r, combat_);
    else if (fileName == "item_bases.json") LoadItemBasesFile(r, items_);
    else if (fileName == "affixes.json") LoadAffixesFile(r, items_);
    else if (fileName == "sets.json") LoadSetsFile(r, items_);
    else if (fileName == "legendaries.json") LoadLegendariesFile(r, items_);
    else if (fileName == "economy.json") LoadEconomyFile(r, items_);
    else if (fileName == "loot_rules.json") LoadLootRulesFile(r, items_);
    else if (fileName == "crafting.json") LoadCraftingFile(r, items_);
    else if (fileName == "shops.json") LoadShopsFile(r, items_);
    else if (fileName == "monsters.json") LoadMonstersFile(r, monsters_);
    else if (fileName == "minibosses.json") LoadMiniBossesFile(r, monsters_);
    else if (fileName == "quest_hunts.json") LoadQuestHuntsFile(r, monsters_);
    else if (fileName == "monster_ai.json") LoadMonsterAiFile(r, monsters_);
    else if (fileName == "maps.json") LoadMapsFile(r, world_);
    else if (fileName == "map_gen.json") LoadMapGenFile(r, world_);
    else if (fileName == "world_constants.json") LoadWorldConstantsFile(r, world_);
    else if (fileName == "random_events.json") LoadRandomEventsFile(r, world_);
    else if (fileName == "zone_moods.json") LoadZoneMoodsFile(r, world_);
    else if (fileName == "quests.json") LoadQuestsFile(r, quests_);
    else if (fileName == "quest_tuning.json") LoadQuestTuningFile(r, quests_);
    else if (fileName == "achievements.json") LoadAchievementsFile(r, quests_);
    else if (fileName == "npcs.json") LoadNpcsFile(r, npcs_);
    else if (fileName == "dialogue_trees.json") LoadDialogueTreesFile(r, dialogues_);
    else if (fileName == "story.json") LoadStoryFile(r, story_);
    else if (fileName == "lore.json") LoadLoreFile(r, lore_);
    else if (fileName == "pets.json") LoadPetsFile(r, pets_);
    else if (fileName == "homestead.json") LoadHomesteadFile(r, homestead_);
    else if (fileName == "audio_cues.json") LoadAudioCuesFile(r, audio_);
    else if (fileName == "music.json") LoadMusicFile(r, audio_);
    else if (fileName == "assets.json") LoadAssetsFile(r, assets_);
    else if (fileName == "ui_theme.json") LoadUiThemeFile(r, uiTheme_);
    else if (fileName == "render_quality.json") LoadRenderQualityFile(r, renderQuality_);
    else if (fileName == "abyss_run.json") LoadAbyssRunFile(r, abyssRun_);
    else if (fileName == "labyrinth_2.json") LoadLabyrinth2File(r, labyrinth2_);
    else if (fileName == "breach_incursions.json") LoadBreachIncursionsFile(r, breachIncursions_);
    else if (fileName == "autopilot_routes.json") LoadAutoPilotRoutesFile(r, autopilot_);
    else if (fileName == "set_pieces.json") LoadSetPiecesFile(r, setPieces_);
    else if (fileName == "terrain_styles.json" || fileName == "index.json") { /* raw only */ }
    else report.warnings.push_back(DataIssue{file, "", "unknown data file (ignored)"});
    if (KeepRaw(fileName)) {
      raw_.erase(std::remove_if(raw_.begin(), raw_.end(), [&](const auto& e) { return e.first == fileName; }),
                 raw_.end());
      raw_.emplace_back(file, std::move(doc));
    }
  }
  loadedFiles_.push_back(file);
  report.loadedFiles.push_back(file);
  return report.errors.size() == errorsBefore;
}

// =====================================================================================================================
// Finalize: defaults, port data fixes and cross-table validation
// =====================================================================================================================

namespace {

struct Checker {
  DataLoadReport& report;
  void Error(std::string_view file, std::string path, std::string msg) {
    report.errors.push_back(DataIssue{std::string(file), std::move(path), std::move(msg)});
  }
  void Warn(std::string_view file, std::string path, std::string msg) {
    report.warnings.push_back(DataIssue{std::string(file), std::move(path), std::move(msg)});
  }
};

bool Near(double a, double b) { return std::fabs(a - b) < 1e-9; }

}  // namespace

bool DataStore::Finalize(DataLoadReport& report) {
  Checker ck{report};
  const size_t errorsBefore = report.errors.size();

  // ---- classes & skills ----
  if (classes_.classes.size() != EnumCount<ClassId>()) {
    ck.Error("classes.json", "classes", "expected one definition per ClassId");
  }
  for (ClassDef& c : classes_.classes) {
    for (SkillDef& s : c.skills) {
      const std::string path = StrCat("classes.", c.id, ".skills.", s.id);
      // Fill absent scaling fields with skill_rules defaults (classes spec 1.2); presence bits come from ReadSkill.
      const SkillScaling& d = classes_.skillRules.scalingDefaults;
      SkillScaling& sc = s.scaling;
      if (!sc.Has(ScalingField::DamagePerLevel)) sc.damagePerLevel = d.damagePerLevel;
      if (!sc.Has(ScalingField::ManaCostPerLevel)) sc.manaCostPerLevel = d.manaCostPerLevel;
      if (!sc.Has(ScalingField::CooldownReductionPerLevel)) sc.cooldownReductionPerLevel = d.cooldownReductionPerLevel;
      if (!sc.Has(ScalingField::AoeRadiusPerLevel)) sc.aoeRadiusPerLevel = d.aoeRadiusPerLevel;
      if (!sc.Has(ScalingField::BuffValuePerLevel)) sc.buffValuePerLevel = d.buffValuePerLevel;
      if (!sc.Has(ScalingField::BuffDurationPerLevel)) sc.buffDurationPerLevel = d.buffDurationPerLevel;
      // C4 persistent ground effects carry their own lifetime and tick count (never a core constant).
      if (s.port.persistentGround) {
        if (s.port.groundTicks < 1) ck.Error("classes.json", path + ".derived.port.groundTicks", "persistentGround needs groundTicks >= 1");
        if (s.port.groundDurationMs <= 0) {
          ck.Error("classes.json", path + ".derived.port.groundDurationMs", "persistentGround needs groundDurationMs > 0");
        }
      } else if (s.port.groundTicks != 0 || s.port.groundDurationMs != 0) {
        ck.Error("classes.json", path + ".derived.port", "ground fields without persistentGround");
      }
      const SkillTreeDef* tree = classes_.FindTree(s.tree);
      if (!tree) {
        ck.Error("classes.json", path + ".tree", "unknown skill tree '" + s.tree + "'");
      } else if (tree->classId != c.cls) {
        ck.Error("classes.json", path + ".tree", "tree belongs to another class");
      }
      for (const SkillSynergy& syn : s.synergies) {
        if (!c.FindSkill(syn.skillId)) ck.Error("classes.json", path + ".synergies", "unknown skill '" + syn.skillId + "'");
      }
      if (s.tier < 1) ck.Error("classes.json", path + ".tier", "tier must be >= 1");
    }
  }
  for (const std::string& id : classes_.skillRules.groundAoeSkills) {
    const SkillDef* s = classes_.FindSkill(id);
    if (!s) ck.Error("skill_rules.json", "groundAoeSkills", "unknown skill '" + id + "'");
    else if (!s->groundAnchored) ck.Error("classes.json", "skills." + id, "groundAoeSkills lists it but derived.groundAnchored is false");
  }
  for (const std::string& id : classes_.skillRules.passiveSkills) {
    const SkillDef* s = classes_.FindSkill(id);
    if (!s) ck.Error("skill_rules.json", "passiveSkills", "unknown skill '" + id + "'");
    else if (!s->passive) ck.Error("classes.json", "skills." + id, "passiveSkills lists it but derived.passive is false");
  }
  for (size_t i = 0; i < EnumCount<ClassId>(); ++i) {
    if (classes_.spirit.profiles[i].classId != static_cast<ClassId>(i)) {
      ck.Error("spirit_profiles.json", "profiles", "missing profile for a class");
    }
  }
  for (const SkillShakeDef& sh : combat_.hitFeedback.skillShakes) {  // combat-feel 11.5 skill-authored shakes
    if (!classes_.FindSkill(sh.skillId)) {
      ck.Error("hit_feedback.json", "skillShakes.skills", "unknown skill '" + sh.skillId + "'");
    }
  }

  // ---- units / timing consistency (S4, S5) ----
  if (!Near(combat_.projectiles.pxPerTileProjectile, kProjectilePxPerTile) ||
      !Near(combat_.projectiles.pxPerTileVfx, kVfxPxPerTile)) {
    ck.Error("projectile_timing.json", "portPxPerTile", "differs from Units.h (S4)");
  }
  if (!Near(world_.constants.portUnitsPerTile, kTileSizeUU)) {
    ck.Error("world_constants.json", "tile.portUnitsPerTile", "differs from Units.h kTileSizeUU (S4)");
  }
  if (!Near(world_.constants.heroPxPerTile, kHeroSpeedPxPerTile)) {
    ck.Error("world_constants.json", "heroSpeed.pxPerTile", "differs from Units.h (S5)");
  }
  for (size_t i = 0; i < EnumCount<ClassId>(); ++i) {
    const AnimRig rig = static_cast<AnimRig>(static_cast<size_t>(AnimRig::Warrior) + i);
    const RigContactDef& rc = combat_.anim.Contact(rig);
    if (!Near(rc.contactMsAtSpeed1, combat_.projectiles.heroContactMsAtSpeed1[i])) {
      ck.Error("projectile_timing.json", "heroBeats", "contact differs from anim_timing.contact");
    }
    if (!rc.hasCastReleaseMs || !Near(rc.castReleaseMs, combat_.projectiles.heroCastReleaseMs[i])) {
      ck.Error("projectile_timing.json", "heroBeats", "cast release differs from anim_timing.contact");
    }
  }

  // ---- items ----
  const auto requireBase = [&](std::string_view file, const std::string& path, const std::string& id) {
    if (!items_.FindBase(id)) ck.Error(file, path, "unknown item base '" + id + "'");
  };
  for (const ShopDef& s : items_.shops) {
    for (const std::string& id : s.items) requireBase("shops.json", "shops." + s.npcId, id);
  }
  for (const WanderingMerchantDef& w : items_.wanderingMerchant) {  // FIX loot Q12
    for (const auto& [from, to] : w.idMap) requireBase("shops.json", "wanderingMerchant." + w.zoneId + ".idMap." + from, to);
  }
  for (const SetPieceBase& p : items_.setPieceBases) requireBase("sets.json", "pieceBases." + p.pieceId, p.baseId);
  for (const SetDef& s : items_.sets) {
    for (const std::string& piece : s.pieces) {
      if (!items_.FindSetPiece(piece)) ck.Error("sets.json", "sets." + s.id, "piece without a base: " + piece);
    }
  }
  for (const LegendaryDef& l : items_.legendaries) requireBase("legendaries.json", "legendaries." + l.id, l.baseId);
  for (const BossUniqueDropDef& u : items_.uniqueDrops) {
    if (!items_.FindLegendary(u.legendaryId)) {
      ck.Error("legendaries.json", "uniqueDrops." + u.legendaryId, "unknown legendary '" + u.legendaryId + "'");
    }
  }
  for (const std::string& m : items_.materialIds) requireBase("item_bases.json", "materialIds", m);
  for (const std::string& m : items_.crafting.materials) requireBase("crafting.json", "materials", m);
  requireBase("loot_rules.json", "drops.leyFruitChance.itemId", items_.loot.leyFruitItemId);
  for (const ItemBaseDef& b : items_.bases) {
    if (b.type == ItemType::Gem && !b.isGem) ck.Error("item_bases.json", "gemStats." + b.id, "gem without a stat row");
  }

  // ---- monsters ----
  for (const ZoneMonsterList& z : monsters_.byZone) {
    for (const std::string& id : z.monsterIds) {
      if (!monsters_.Find(id)) ck.Error("monsters.json", "byZone." + z.zoneId, "unknown monster '" + id + "'");
    }
  }
  for (const MiniBossEntry& m : monsters_.miniBosses) {
    if (!monsters_.Find(m.monsterId)) ck.Error("minibosses.json", "byZone." + m.zoneId, "unknown monster '" + m.monsterId + "'");
    if (!monsters_.MiniBossDialogue(m.monsterId)) ck.Warn("minibosses.json", "dialogues", "no dialogue for " + m.monsterId);
  }
  for (const MonsterOverride& o : monsters_.overrides) {
    const MonsterDef* m = monsters_.Find(o.id);
    if (!m) {
      ck.Error("monsters.json", "overrides", "unknown monster '" + o.id + "'");
    } else if (o.field == "attackRange" && !Near(m->attackRange, o.port)) {
      ck.Error("monsters.json", "defs." + o.id, "override " + o.decision + " not applied to attackRange");
    }
  }
  for (const HuntDef& h : monsters_.hunts) {
    if (!monsters_.Find(h.monsterId)) ck.Error("quest_hunts.json", "hunts." + h.huntId, "unknown base monster");
    if (h.hasMinions && !monsters_.Find(h.minionMonsterId)) ck.Error("quest_hunts.json", "hunts." + h.huntId, "unknown minion monster");
    if (!quests_.Find(h.questId)) ck.Error("quest_hunts.json", "hunts." + h.huntId, "unknown quest '" + h.questId + "'");
  }
  // K2 abilities (implementation-plan.md 3 K2; the loader checked each ability's own shape): summoned monsters exist,
  // bossSkills name abilities (M9: inert until the monster has any), a boss winds up >= 700 ms (monsters.md 1.3), and an
  // ability timed by its clip has that clip's Contact / Release in the manifest (else the 600 / 700 ms floor times it).
  // An ability is picked on a due swing (Attack state: the hero within attackRange x attackExitMul), so a rangeMin past
  // that reach never fires (warning: the data loads) unless the ability also casts between swings: K3 raise / summon and
  // K5 buff / call from Chase as well (CombatSystem::TryStartSupportCast), and (2F review) a ranged special, whose
  // rangeMax passes the reach (MonsterAbilities.h AbilityIsRangedSpecial).
  {
    const auto checkAbilities = [&](const MonsterDef& m, std::string_view file, const std::string& path, bool boss) {
      // The same product MonsterAI tests (1.5 x 1.2 = 1.7999999999999998), with a hair of slack so a range authored as
      // that reach (1.8) passes; shown rounded.
      const double swingReach = m.attackRange * monsters_.ai.attackExitMul;
      const double shownReach = std::round(swingReach * 1000) / 1000;
      for (const MonsterAbilityDef& a : m.abilities) {
        const std::string ap = path + ".abilities." + a.id;
        if (a.summon.present && !monsters_.Find(a.summon.monsterId)) {
          ck.Error(file, ap + ".summon.monsterId", "unknown monster '" + a.summon.monsterId + "'");
        }
        // Between swings: AbilityCastsBetweenSwings (the support kinds, a rangeMax past the reach).
        const bool cast = AbilityCastsBetweenSwings(a, swingReach);
        if (!cast && a.rangeMin > swingReach + 1e-9) {
          ck.Warn(file, ap + ".rangeMin",
                  StrCat("never picked: a due swing needs the hero within attackRange x attackExitMul (", shownReach,
                         " tiles); a rangeMax past it makes a ranged special"));
        }
        if (boss && a.hasWindupMs && a.windupMs < 700) ck.Error(file, ap + ".windupMs", "a boss special winds up >= 700 ms");
        if (!a.hasWindupMs && !a.clip.empty() && assets_.loaded) {
          const AssetEntryDef* art = assets_.FindByGameId(MonsterArtGameId(assets_, m.spriteKey, m.id));
          const AnimClipDef* clip = art != nullptr ? art->FindClip(a.clip) : nullptr;
          if (clip == nullptr || !(clip->hasContactMs || clip->hasReleaseMs)) {
            ck.Warn(file, ap + ".clip", "no Contact / Release for clip '" + a.clip + "' in assets.json: the windup floor times it");
          }
        }
      }
      if (m.abilities.empty()) {
        if (!m.bossSkills.empty()) {
          ck.Warn(file, path + ".bossSkills", "inert: the monster has no abilities yet (M9; the ids name abilities once it does)");
        }
      } else {
        for (const std::string& id : m.bossSkills) {
          bool found = false;
          for (const MonsterAbilityDef& a : m.abilities) found = found || a.id == id;
          if (!found) ck.Error(file, path + ".bossSkills", "'" + id + "' names no ability of the monster");
        }
      }
    };
    for (const MonsterDef& m : monsters_.defs) {
      const bool boss = m.isMiniBoss || m.isSubDungeonMiniBoss || monsters_.ai.IsAnyStoryBoss(m.id);  // DR18
      checkAbilities(m, "monsters.json", "defs." + m.id, boss);
    }
    for (const HuntDef& h : monsters_.hunts) checkAbilities(h.defNormal, "quest_hunts.json", "defsNormal." + h.huntId, false);
    // A hunt's definition carries its base's abilities, then its own (quest.huntAbilities). The runtime builds it from
    // those two (MakeHuntDefinition): a repeated id is refused; an exported definition that disagrees is only stale.
    for (const HuntDef& h : monsters_.hunts) {
      const MonsterDef* base = monsters_.FindForZone(h.zone, h.monsterId);
      if (base == nullptr) continue;
      std::vector<std::string> ids;
      for (const MonsterAbilityDef& a : base->abilities) ids.push_back(a.id);
      for (const MonsterAbilityDef& a : h.abilities) {
        if (std::find(ids.begin(), ids.end(), a.id) != ids.end()) {
          ck.Error("quest_hunts.json", "hunts." + h.huntId + ".abilities." + a.id, "repeats an ability id of its base");
        }
        ids.push_back(a.id);
      }
      std::vector<std::string> exported;
      for (const MonsterAbilityDef& a : h.defNormal.abilities) exported.push_back(a.id);
      if (ids != exported) {
        ck.Warn("quest_hunts.json", "defsNormal." + h.huntId + ".abilities",
                "differ from its base's abilities followed by the hunt's own (the runtime uses those)");
      }
    }
  }
  // K3 (implementation-plan.md 3 K3; the loader checked each block's own shape): an on-death spawn names a monster, and
  // so does an elite affix's; a rise that waits as long as a corpse lasts never happens (warning: the body fades first).
  {
    const auto checkOnDeath = [&](const MonsterOnDeathDef& d, std::string_view file, const std::string& path) {
      if (d.present && d.kind == OnDeathKind::Spawn && !monsters_.Find(d.spawn.monsterId)) {
        ck.Error(file, path + ".onDeath.spawn.monsterId", "unknown monster '" + d.spawn.monsterId + "'");
      }
    };
    const auto checkRise = [&](const MonsterRiseAgainDef& r, std::string_view file, const std::string& path) {
      if (r.present && r.delayMs >= monsters_.ai.corpseTtlMs) {
        ck.Warn(file, path + ".riseAgain.delayMs",
                StrCat("never rises: its corpse fades after ", monsters_.ai.corpseTtlMs, " ms (MonsterAiDef corpseTtlMs)"));
      }
    };
    for (const MonsterDef& m : monsters_.defs) {
      checkOnDeath(m.onDeath, "monsters.json", "defs." + m.id);
      checkRise(m.riseAgain, "monsters.json", "defs." + m.id);
    }
    for (const HuntDef& h : monsters_.hunts) {
      checkOnDeath(h.defNormal.onDeath, "quest_hunts.json", "defsNormal." + h.huntId);
      checkRise(h.defNormal.riseAgain, "quest_hunts.json", "defsNormal." + h.huntId);
    }
    for (const EliteAffixDef& a : combat_.eliteAffixes.defs) {
      checkOnDeath(a.onDeath, "elite_affixes.json", "definitions." + std::string(EnumName(a.type)));
      checkRise(a.riseAgain, "elite_affixes.json", "definitions." + std::string(EnumName(a.type)));
    }
  }
  // K4 (implementation-plan.md 3 K4; the loader checked each row's own shape): a phase summon names a monster; an
  // ability whose phases[] lists only phases the monster never reaches never fires (warning); an enter action whose clip
  // the monster's art lacks roots it for MonsterAiDef::phaseActionMsDefault (warning: UE keeps the current pose).
  {
    const auto checkPhases = [&](const MonsterDef& m, std::string_view file, const std::string& path) {
      for (size_t i = 0; i < m.phases.size(); ++i) {
        const MonsterPhaseDef& p = m.phases[i];
        const std::string pp = StrCat(path, ".phases[", i, "]");
        for (const PhaseSummonDef& s : p.summons) {
          if (!monsters_.Find(s.monsterId)) ck.Error(file, pp + ".summons", "unknown monster '" + s.monsterId + "'");
        }
        if (p.hasEnterAction && assets_.loaded) {
          const AssetEntryDef* art = assets_.FindByGameId(MonsterArtGameId(assets_, m.spriteKey, m.id));
          const std::string clip(PhaseActionClip(p.enterAction));
          if (art == nullptr || art->FindClip(clip) == nullptr) {
            ck.Warn(file, pp + ".enterAction",
                    StrCat("no clip '", clip, "' in assets.json: the action roots for ", monsters_.ai.phaseActionMsDefault,
                           " ms"));
          }
        }
      }
      const int32_t last = static_cast<int32_t>(m.phases.size());
      for (const MonsterAbilityDef& a : m.abilities) {
        bool reachable = a.phases.empty();
        for (int32_t ph : a.phases) reachable = reachable || ph <= last;
        if (!reachable) {
          ck.Warn(file, path + ".abilities." + a.id + ".phases",
                  StrCat("never usable: the monster reaches phases 0..", last, " (phases[] counts the rows entered)"));
        }
      }
    };
    for (const MonsterDef& m : monsters_.defs) checkPhases(m, "monsters.json", "defs." + m.id);
    for (const HuntDef& h : monsters_.hunts) checkPhases(h.defNormal, "quest_hunts.json", "defsNormal." + h.huntId);
    // No tether or arena check against the M1 leash: a monster whose phase table holds one is leashed to its authored
    // home over its whole fight's reach (2F review; MonsterAI.h MonsterLeashRange, Phases.h PhaseFightReach), so neither
    // can send it home from inside (the 2C review's warning measured from the jittered spawn anchor).
  }

  // K5 (implementation-plan.md 3 K5; the loader checked each block's own shape): a kite is a ranged monster's rule
  // (attackRange > rangedThreshold) and its band ends within its attack range: a kite runs in Chase and ends in Attack
  // only with the hero within attackRange (Chase's own entry rule; attackExitMul only keeps a monster already in
  // Attack), so a band edge past attackRange walks it back in before it shoots (warnings: the data loads; the exporter
  // fails on both).
  {
    const auto checkKite = [&](const MonsterDef& m, std::string_view file, const std::string& path) {
      if (!m.kite.present) return;
      if (!(m.attackRange > monsters_.ai.rangedThreshold)) {
        ck.Warn(file, path + ".kite",
                StrCat("a kite is a ranged monster's rule (attackRange ", m.attackRange, " <= ",
                       monsters_.ai.rangedThreshold, ")"));
      }
      if (m.kite.max > m.attackRange + 1e-9) {
        ck.Warn(file, path + ".kite.max",
                StrCat("past the attack range (attackRange ", m.attackRange,
                       " tiles): the kite ends in Chase and the monster walks back in before it shoots"));
      }
    };
    for (const MonsterDef& m : monsters_.defs) checkKite(m, "monsters.json", "defs." + m.id);
    for (const HuntDef& h : monsters_.hunts) checkKite(h.defNormal, "quest_hunts.json", "defsNormal." + h.huntId);
  }

  // ---- world ----
  // GameSim::NewGame enters it, and ZoneRuntime::EnterZone falls back to it for an unknown saved map.
  // K7: both name zones proper (FindMap also finds a hand-authored sub-dungeon's map, which is entered through its
  // parent's entrance only and is never on the world map).
  const auto notProper = [&](const std::string& id) {
    return world_.FindSubDungeon(id) != nullptr ? "'" + id + "' is a sub-dungeon, not a map" : "unknown map '" + id + "'";
  };
  if (!world_.FindMapProper(world_.defaultMap)) ck.Error("maps.json", "defaultMap", notProper(world_.defaultMap));
  for (const std::string& id : world_.mapOrder) {
    if (!world_.FindMapProper(id)) ck.Error("maps.json", "order", notProper(id));
  }
  // Geometry (finding: a generated map with cols/rows <= 0 or 60000 passed and made ZoneGrid allocate GBs). Every
  // authored position must lie on its grid; the ported MapGen / zone runtime index with these values.
  const auto inGrid = [](const MapDef& m, TilePos p) { return p.col >= 0 && p.row >= 0 && p.col < m.cols && p.row < m.rows; };
  const auto checkPos = [&](const MapDef& m, const std::string& where, TilePos p) {
    if (!inGrid(m, p)) {
      ck.Error("maps.json", where, StrCat("tile (", p.col, ",", p.row, ") outside the ", m.cols, "x", m.rows, " grid"));
    }
  };
  // Every zone: the maps and (K7) the hand-authored sub-dungeons' maps (SubDungeonDef::map, the same rules).
  std::vector<std::pair<const MapDef*, std::string>> zoneMaps;
  for (const MapDef& m : world_.maps) zoneMaps.emplace_back(&m, "maps." + m.id);
  for (const SubDungeonDef& sd : world_.subDungeons) {
    if (sd.hasMap) zoneMaps.emplace_back(&sd.map, "subDungeons." + sd.id);
  }
  for (const auto& [zoneMap, zonePath] : zoneMaps) {
    const MapDef& m = *zoneMap;
    const std::string& path = zonePath;
    const bool subDungeonMap = world_.FindSubDungeon(m.id) != nullptr && zoneMap != world_.FindMapProper(m.id);
    const ChapterDef* zoneChapter = FindChapter(m.id);  // DR18 [R1]: the story boss of this zone's chapter row
    const std::string zoneBoss = zoneChapter != nullptr ? zoneChapter->storyBossId : std::string();
    if (m.cols < 1 || m.rows < 1 || m.cols > kMaxMapDim || m.rows > kMaxMapDim) {
      ck.Error("maps.json", path, StrCat("map size ", m.cols, "x", m.rows, " outside 1..", kMaxMapDim));
      continue;  // positions cannot be checked against a bad grid
    }
    if (m.levelMin > m.levelMax) ck.Error("maps.json", path + ".levelRange", "levelMin > levelMax");
    checkPos(m, path + ".playerStart", m.playerStart);
    for (size_t i = 0; i < m.spawns.size(); ++i) {
      const MapSpawnDef& sp = m.spawns[i];
      const std::string spPath = StrCat(path, ".spawns[", i, "]");
      checkPos(m, sp.hasGeneratorAnchor ? spPath + ".at" : spPath, sp.pos);
      if (sp.hasGeneratorAnchor) checkPos(m, spPath, sp.generatorAnchor);  // map.spawnAt: col / row stay the generator's
      if (sp.hasGeneratorAnchor && !subDungeonMap) {
        // map.spawnAt (the exporter's rules): only a generated map has generator tiles to keep, and the pack does not
        // stand inside a camp's safe radius (ZoneRuntime::InSafeZone is strict: every placement try would be refused
        // and the whole pack would stand on `at` itself, inside the camp).
        if (!m.generated) {
          ck.Error("maps.json", spPath + ".at", "only a generated map's spawn has `at` (move the entry of a hand-built map)");
        }
        for (const MapCampDef& c : m.camps) {
          const double dc = static_cast<double>(sp.pos.col - c.pos.col);
          const double dr = static_cast<double>(sp.pos.row - c.pos.row);
          if (dc * dc + dr * dr < m.safeZoneRadiusEffective * m.safeZoneRadiusEffective) {
            ck.Error("maps.json", spPath + ".at",
                     StrCat("tile (", sp.pos.col, ",", sp.pos.row, ") inside the safe radius of the camp at (", c.pos.col, ",",
                            c.pos.row, ")"));
          }
        }
      }
      if (sp.count < 0) ck.Error("maps.json", spPath + ".count", "negative spawn count");
      // K5 packs (implementation-plan.md 3 K5): a mix's counts sum to the entry's count, its ids are monsters, the leader
      // is a member, and the story boss keeps an entry of its own (its once-per-visit spawn reads the entry's monsterId).
      int32_t sum = 0;
      for (size_t k = 0; k < sp.mix.size(); ++k) {
        const MapSpawnMixDef& e = sp.mix[k];
        sum += e.count;
        if (!monsters_.Find(e.monsterId)) {
          ck.Error("maps.json", StrCat(spPath, ".mix[", k, "].monsterId"), "unknown monster '" + e.monsterId + "'");
        }
        if (!zoneBoss.empty() && e.monsterId == zoneBoss) {
          ck.Error("maps.json", StrCat(spPath, ".mix[", k, "].monsterId"), "the story boss keeps a spawn entry of its own");
        }
      }
      if (!sp.mix.empty() && sum != sp.count) {
        ck.Error("maps.json", spPath + ".mix", StrCat("the mix sums to ", sum, ", the entry's count is ", sp.count));
      }
      // The entry's own monsterId stays one of its members: the story-boss spawn and the quest guide's spawn points read
      // it (a stale id would spawn a story boss from the entry or point the guide at a monster that never stands there).
      if (!sp.mix.empty()) {
        bool member = false;
        for (const MapSpawnMixDef& e : sp.mix) member = member || e.monsterId == sp.monsterId;
        if (!member) {
          ck.Error("maps.json", spPath + ".monsterId",
                   "'" + sp.monsterId + "' is not in the entry's mix (name one of its members)");
        }
      }
      if (sp.leader.present) {
        bool member = sp.mix.empty() && sp.leader.monsterId == sp.monsterId && sp.count > 0;
        for (const MapSpawnMixDef& e : sp.mix) member = member || e.monsterId == sp.leader.monsterId;
        if (!member) {
          ck.Error("maps.json", spPath + ".leader", "'" + sp.leader.monsterId + "' is not a member of the pack");
        }
        if (!zoneBoss.empty() && sp.mix.empty() && sp.monsterId == zoneBoss) {
          ck.Error("maps.json", spPath + ".leader", "the story boss keeps a spawn entry of its own");
        }
      }
      // K7 guard (MapData.h MapSpawnDef::guard): only a hand-authored sub-dungeon has a guardian to stand by.
      if (sp.guard && !subDungeonMap) {
        ck.Error("maps.json", spPath + ".guard", "only a spawn of a hand-authored sub-dungeon guards its guardian");
      }
      // K7 dormant (MapData.h MapSpawnDormantDef): a line's members stand on the grid, one tile each (the last of the
      // most members the entry ever spawns: its count or a variant's). A hand-authored grid is checked tile by tile
      // with the sub-dungeons below.
      if (sp.dormant.present && sp.dormant.hasLine) {
        if (sp.dormant.lineStep.col == 0 && sp.dormant.lineStep.row == 0) {
          ck.Error("maps.json", spPath + ".dormant.line", "a line needs a step (dCol / dRow not both 0)");
        }
        const TilePos last = DormantLineTile(sp, (std::max)(0, SpawnMaxMembers(sp) - 1));
        if (inGrid(m, sp.pos) && !inGrid(m, last)) {
          ck.Error("maps.json", spPath + ".dormant.line",
                   StrCat("the line's last member (", last.col, ",", last.row, ") stands outside the grid"));
        }
      }
    }
    for (size_t i = 0; i < m.camps.size(); ++i) checkPos(m, StrCat(path, ".camps[", i, "]"), m.camps[i].pos);
    for (size_t i = 0; i < m.exits.size(); ++i) {
      const MapExitDef& e = m.exits[i];
      checkPos(m, StrCat(path, ".exits[", i, "]"), e.pos);
      if (const MapDef* target = world_.FindMapProper(e.targetMap)) {
        if (target->cols >= 1 && target->rows >= 1 && !inGrid(*target, e.target)) {
          ck.Error("maps.json", StrCat(path, ".exits[", i, "].targetCol"),
                   StrCat("target tile (", e.target.col, ",", e.target.row, ") outside ", e.targetMap));
        }
      }
    }
    for (size_t i = 0; i < m.fieldNpcs.size(); ++i) checkPos(m, StrCat(path, ".fieldNpcs[", i, "]"), m.fieldNpcs[i].pos);
    for (size_t i = 0; i < m.petSpawns.size(); ++i) checkPos(m, StrCat(path, ".petSpawns[", i, "]"), m.petSpawns[i].pos);
    for (size_t i = 0; i < m.decorations.size(); ++i) checkPos(m, StrCat(path, ".decorations[", i, "]"), m.decorations[i].pos);
    for (size_t i = 0; i < m.storyDecorations.size(); ++i) {
      checkPos(m, StrCat(path, ".storyDecorations[", i, "]"), m.storyDecorations[i].pos);
    }
    for (size_t i = 0; i < m.subDungeonEntrances.size(); ++i) {
      checkPos(m, StrCat(path, ".subDungeonEntrances[", i, "]"), m.subDungeonEntrances[i].pos);
    }
    for (size_t i = 0; i < m.hiddenAreas.size(); ++i) {
      const HiddenAreaDef& h = m.hiddenAreas[i];
      const std::string hPath = StrCat(path, ".hiddenAreas[", i, "]");
      checkPos(m, hPath, h.center);
      if (!(h.radius >= 0)) ck.Error("maps.json", hPath + ".radius", "negative radius");
      if (h.hasBounds) {
        checkPos(m, hPath + ".start", h.boundsStart);
        checkPos(m, hPath + ".end", h.boundsEnd);
      }
      for (size_t r = 0; r < h.rewards.size(); ++r) checkPos(m, StrCat(hPath, ".rewards[", r, "]"), h.rewards[r].pos);
    }
    for (const MapSpawnDef& s : m.spawns) {
      if (!monsters_.FindForZone(m.id, s.monsterId)) ck.Error("maps.json", path + ".spawns", "unknown monster '" + s.monsterId + "'");
    }
    // K3 corpse seeds: on the grid, of a monster that leaves a body (corpse.leaves corpse or remains).
    for (size_t i = 0; i < m.corpseSeeds.size(); ++i) {
      const MapCorpseSeedDef& c = m.corpseSeeds[i];
      const std::string cPath = StrCat(path, ".corpseSeeds[", i, "]");
      checkPos(m, cPath, c.pos);
      const MonsterDef* d = monsters_.FindForZone(m.id, c.monsterId);
      if (d == nullptr) {
        ck.Error("maps.json", cPath + ".monsterId", "unknown monster '" + c.monsterId + "'");
      } else if (d->corpse.leaves == CorpseLeaves::None) {
        ck.Error("maps.json", cPath + ".monsterId", "'" + c.monsterId + "' leaves no corpse (corpse.leaves)");
      }
    }
    for (const MapCampDef& c : m.camps) {
      for (const std::string& n : c.npcs) {
        if (!npcs_.Find(n)) ck.Error("maps.json", path + ".camps", "unknown npc '" + n + "'");
      }
    }
    for (const FieldNpcDef& f : m.fieldNpcs) {
      if (!npcs_.Find(f.npcId)) ck.Error("maps.json", path + ".fieldNpcs", "unknown npc '" + f.npcId + "'");
    }
    for (const MapExitDef& e : m.exits) {
      // K7: an exit leads to a zone proper; a sub-dungeon is entered through an entrance of its parent (the visit, the
      // return tile and the save rules hang on it).
      if (!world_.FindMapProper(e.targetMap)) {
        ck.Error("maps.json", path + ".exits",
                 world_.FindSubDungeon(e.targetMap) != nullptr
                     ? "target '" + e.targetMap + "' is a sub-dungeon (it is entered through a subDungeonEntrance)"
                     : "unknown target map '" + e.targetMap + "'");
      }
    }
    for (const SubDungeonEntranceDef& s : m.subDungeonEntrances) {
      // K1: a sealed entrance may point at a sub-dungeon a later wave adds (the Pit before Wave 3).
      const SubDungeonDef* target = world_.FindSubDungeon(s.targetSubDungeon);
      if (!s.sealed && target == nullptr) {
        ck.Error("maps.json", path + ".subDungeonEntrances", "unknown sub-dungeon");
      }
      // K7: the way into a hand-authored sub-dungeon stands in its parent zone (its exit returns there).
      if (target != nullptr && target->hasMap && target->parentZone != m.id) {
        ck.Error("maps.json", path + ".subDungeonEntrances",
                 "'" + s.id + "' leads to '" + target->id + "', a sub-dungeon of '" + target->parentZone + "'");
      }
    }
    for (const PetSpawnDef& p : m.petSpawns) {
      if (!pets_.Find(p.petId)) ck.Error("maps.json", path + ".petSpawns", "unknown pet '" + p.petId + "'");
    }
    if (!m.generated) {
      if (m.tiles.size() != static_cast<size_t>(m.rows) || m.collisions.size() != static_cast<size_t>(m.rows)) {
        ck.Error("maps.json", path + ".tiles", "hand-built map rows differ from `rows`");
      }
      for (const std::string& row : m.tiles) {
        if (row.size() != static_cast<size_t>(m.cols)) ck.Error("maps.json", path + ".tiles", "row width differs from `cols`");
      }
      for (const std::string& row : m.collisions) {
        if (row.size() != static_cast<size_t>(m.cols)) {
          ck.Error("maps.json", path + ".collisions", "row width differs from `cols`");
        }
      }
    }
    MapTheme t{};
    if (!world_.moods.ThemeFor(m.id, t)) {
      // K7: a sub-dungeon without a themeByZone row shows its presentation theme's mood, else its generator theme's.
      if (!subDungeonMap) ck.Warn("zone_moods.json", "themeByZone", "no mood theme for " + m.id);
    } else if (!world_.moods.moods[EnumIndex(t)].defined) {
      ck.Error("zone_moods.json", "themeByZone." + m.id, "mood '" + std::string(EnumName(t)) + "' is not in `moods`");
    }
    // Dark remake presentation (render-only): the presentation theme and every mood region name a defined mood.
    if (m.hasPresentationTheme && !world_.moods.moods[EnumIndex(m.presentationTheme)].defined) {
      ck.Error("maps.json", path + ".presentationTheme", "no zone_moods.json mood '" + std::string(EnumName(m.presentationTheme)) + "'");
    }
    for (size_t i = 0; i < m.regions.size(); ++i) {
      const MapRegionDef& rg = m.regions[i];
      const std::string rPath = StrCat(path, ".regions[", i, "]");
      checkPos(m, rPath, rg.center);
      if (!world_.moods.moods[EnumIndex(rg.mood)].defined) {
        ck.Error("maps.json", rPath + ".mood", "no zone_moods.json mood '" + std::string(EnumName(rg.mood)) + "'");
      }
      for (size_t j = 0; j < i; ++j) {
        if (m.regions[j].id == rg.id) ck.Error("maps.json", rPath + ".id", "duplicate region id '" + rg.id + "'");
      }
    }
  }
  for (const SubDungeonDef& s : world_.subDungeons) {
    const std::string path = "subDungeons." + s.id;
    // The parent is a zone proper (K7: FindMap also finds sub-dungeon maps; a sub-dungeon has no sub-dungeon).
    if (!world_.FindMapProper(s.parentZone)) ck.Error("maps.json", path, "unknown parent zone");
    if (!monsters_.Find(s.miniBossId)) ck.Error("maps.json", path, "unknown mini-boss '" + s.miniBossId + "'");
    if (world_.FindMapProper(s.id) != nullptr) ck.Error("maps.json", path, "a map has the same id");
    if (s.cols < 1 || s.rows < 1 || s.cols > kMaxMapDim || s.rows > kMaxMapDim) {
      ck.Error("maps.json", path, StrCat("sub-dungeon size ", s.cols, "x", s.rows, " outside 1..", kMaxMapDim));
      continue;
    }
    if (s.levelMin > s.levelMax) ck.Error("maps.json", path + ".levelRange", "levelMin > levelMax");
    const auto inSub = [&](TilePos p) { return p.col >= 0 && p.row >= 0 && p.col < s.cols && p.row < s.rows; };
    for (const TilePos* p : {&s.playerStart, &s.miniBossPos, &s.exitPos}) {
      if (!inSub(*p)) ck.Error("maps.json", path, StrCat("tile (", p->col, ",", p->row, ") outside the sub-dungeon grid"));
    }
    for (size_t i = 0; i < s.spawns.size(); ++i) {
      if (!inSub(s.spawns[i].pos)) ck.Error("maps.json", StrCat(path, ".spawns[", i, "]"), "spawn outside the sub-dungeon grid");
      if (s.spawns[i].count < 0) ck.Error("maps.json", StrCat(path, ".spawns[", i, "].count"), "negative spawn count");
      if (s.spawns[i].hasGeneratorAnchor) {
        ck.Error("maps.json", StrCat(path, ".spawns[", i, "].at"),
                 "only a generated map's spawn has `at` (a hand-authored sub-dungeon has no generator: move the entry)");
      }
    }
    if (!s.hasMap) continue;
    // K7 hand-authored sub-dungeon (the zone map's own rules ran above with the maps): the tiles the hero, the exit, the
    // boss and every spawn anchor stand on are walkable in the authored grid (collisions rows, '1' = walkable).
    const auto walkable = [&](TilePos p) {
      if (!inSub(p) || static_cast<size_t>(p.row) >= s.map.collisions.size()) return false;
      const std::string& row = s.map.collisions[static_cast<size_t>(p.row)];
      return static_cast<size_t>(p.col) < row.size() && row[static_cast<size_t>(p.col)] == '1';
    };
    const std::pair<const char*, const TilePos*> anchors[] = {
        {"playerStart", &s.playerStart}, {"exit", &s.exitPos}, {"miniBoss", &s.miniBossPos}};
    for (const auto& [name, p] : anchors) {
      if (inSub(*p) && !walkable(*p)) {
        ck.Error("maps.json", StrCat(path, ".", name), StrCat("tile (", p->col, ",", p->row, ") is not walkable"));
      }
    }
    for (size_t i = 0; i < s.spawns.size(); ++i) {
      const MapSpawnDef& sp = s.spawns[i];
      const TilePos p = sp.pos;
      if (inSub(p) && !walkable(p)) {
        ck.Error("maps.json", StrCat(path, ".spawns[", i, "]"), StrCat("tile (", p.col, ",", p.row, ") is not walkable"));
      }
      // A dormant line stands as authored: every member's tile is walkable here (at runtime a member whose tile is not
      // would stand on the anchor, on top of member 0 - the fallback a generated zone needs, a mistake in this grid).
      if (!sp.dormant.present || !sp.dormant.hasLine) continue;
      for (int32_t k = 1; k < SpawnMaxMembers(sp); ++k) {
        const TilePos at = DormantLineTile(sp, k);
        if (inSub(at) && !walkable(at)) {
          ck.Error("maps.json", StrCat(path, ".spawns[", i, "].dormant.line"),
                   StrCat("member ", k, " stands on (", at.col, ",", at.row, "), which is not walkable"));
        }
      }
    }
    // One entry at most is the guardian's guard (he joins one pack).
    for (size_t i = 0, guards = 0; i < s.spawns.size(); ++i) {
      if (s.spawns[i].guard && ++guards > 1) {
        ck.Error("maps.json", StrCat(path, ".spawns[", i, "].guard"), "a second guard entry (the guardian joins one pack)");
      }
    }
    // The exit is a proximity trigger (world 9.2: within 1.5 tiles) armed only after the hero has been more than
    // exitArmDistance away (W8): a start inside the trigger is fine, but the two must not share a tile.
    if (s.playerStart == s.exitPos) ck.Error("maps.json", path + ".exit", "the exit stands on the player start");
    // An entrance of the parent leads in (a sealed one counts: it opens later).
    if (const MapDef* parent = world_.FindMapProper(s.parentZone)) {
      bool entrance = false;
      for (const SubDungeonEntranceDef& e : parent->subDungeonEntrances) entrance = entrance || e.targetSubDungeon == s.id;
      if (!entrance) ck.Warn("maps.json", path, "no entrance of '" + s.parentZone + "' leads to it");
    }
    // A cleansedFlag is this sub-dungeon's own: a second sub-dungeon or a quest's setsFlags setting it would cleanse it
    // from elsewhere.
    if (!s.cleansedFlag.empty()) {
      for (const SubDungeonDef& o : world_.subDungeons) {
        if (&o != &s && o.cleansedFlag == s.cleansedFlag) {
          ck.Error("maps.json", path + ".cleansedFlag", "'" + s.cleansedFlag + "' is also the flag of '" + o.id + "'");
          break;
        }
      }
      for (const QuestDef& q : quests_.quests) {
        if (std::find(q.setsFlags.begin(), q.setsFlags.end(), s.cleansedFlag) != q.setsFlags.end()) {
          ck.Error("maps.json", path + ".cleansedFlag",
                   "'" + s.cleansedFlag + "' is also set by quest '" + q.id + "' (setsFlags)");
        }
      }
    }
  }
  // Art manifest footprints (W5 blocking loops over them).
  for (const AssetEntryDef& a : assets_.assets) {
    if (a.hasFootprint && (a.footprintW < 1 || a.footprintH < 1 || a.footprintW > kMaxFootprintTiles ||
                           a.footprintH > kMaxFootprintTiles)) {
      ck.Error("assets.json", "manifest." + a.name + ".footprintTiles",
               StrCat("footprint ", a.footprintW, "x", a.footprintH, " outside 1..", kMaxFootprintTiles));
    }
  }
  // M7 story boss data and the chapter table (monster_ai.json port.chapters; DECISIONS DR18 [R1]): each row names a
  // zone proper, a monster of that zone, quests of that zone (the boss's quest kills it), a known finale cutscene (its
  // dawn flag is checked with the K6 flags below, once the cleanse flags are resolved).
  {
    const MonsterAiDef& ai = monsters_.ai;
    for (size_t i = 0; i < ai.chapters.size(); ++i) {
      const ChapterDef& c = ai.chapters[i];
      const std::string path = StrCat("port.chapters[", i, "]");
      if (!world_.FindMapProper(c.zone)) ck.Error("monster_ai.json", path + ".zone", notProper(c.zone));
      if (!c.storyBossId.empty()) {
        if (!monsters_.Find(c.storyBossId)) {
          ck.Error("monster_ai.json", path + ".storyBoss.monsterId", "unknown monster '" + c.storyBossId + "'");
        } else if (const MapDef* m = world_.FindMapProper(c.zone)) {
          bool spawned = false;
          for (const MapSpawnDef& sp : m->spawns) spawned = spawned || sp.monsterId == c.storyBossId;
          if (!spawned) {
            ck.Error("monster_ai.json", path + ".storyBoss.monsterId",
                     "'" + c.storyBossId + "' has no spawn entry of its own on '" + c.zone + "'");
          }
        }
      }
      for (const auto& [q, key] : {std::pair<const std::string*, const char*>{&c.storyBossNotAfterQuestTurnIn,
                                                                             ".storyBoss.notAfterQuestTurnIn"},
                                   {&c.chapterCompleteQuest, ".chapterCompleteQuest"}}) {
        if (q->empty()) continue;
        const QuestDef* qd = quests_.Find(*q);
        if (qd == nullptr) {
          ck.Error("monster_ai.json", path + key, "unknown quest '" + *q + "'");
        } else if (qd->zone != c.zone) {
          ck.Error("monster_ai.json", path + key, "'" + *q + "' is a quest of '" + qd->zone + "', not of '" + c.zone + "'");
        }
      }
      if (const QuestDef* qd = quests_.Find(c.storyBossNotAfterQuestTurnIn); qd != nullptr && !c.storyBossId.empty()) {
        bool kills = false;
        for (const QuestObjectiveDef& o : qd->objectives) {
          kills = kills || (o.type == ObjectiveType::Kill && o.targetId == c.storyBossId);
        }
        if (!kills) {
          ck.Error("monster_ai.json", path + ".storyBoss.notAfterQuestTurnIn",
                   "'" + qd->id + "' has no kill objective on '" + c.storyBossId + "'");
        }
      }
      if (!c.chapterFinaleCutscene.empty() && story_.FindCutscene(c.chapterFinaleCutscene) == nullptr) {
        ck.Error("monster_ai.json", path + ".chapterFinaleCutscene", "unknown cutscene '" + c.chapterFinaleCutscene + "'");
      }
    }
  }
  for (const ZoneEventDataDef& z : world_.randomEvents.zones) {
    // K7: a zone proper - no random event rolls inside a sub-dungeon (RandomEventSystem), so a row for one would never
    // be read.
    if (!world_.FindMapProper(z.zoneId)) {
      ck.Error("random_events.json", "zones." + z.zoneId,
               world_.FindSubDungeon(z.zoneId) != nullptr ? "a sub-dungeon rolls no random event (drop the row)"
                                                          : "unknown zone");
    }
    for (const std::string& id : z.ambushMonsters) {
      if (!monsters_.FindForZone(z.zoneId, id)) {
        ck.Warn("random_events.json", "zones." + z.zoneId + ".ambushMonsters", "unknown monster '" + id + "' (skipped at spawn)");
      }
    }
    for (const std::string& id : z.rescueMonsters) {  // remake-authored: an unknown guard is a content error
      if (!monsters_.FindForZone(z.zoneId, id)) {
        ck.Error("random_events.json", "zones." + z.zoneId + ".rescueMonsters", "unknown monster '" + id + "'");
      }
    }
  }

  // ---- NPCs, dialogue ----
  for (const NpcDef& n : npcs_.npcs) {
    const std::string path = "npcs." + n.id;
    for (const std::string& id : n.shopItems) requireBase("npcs.json", path + ".shopItems", id);
    for (const std::string& q : n.quests) {
      if (!quests_.Find(q)) ck.Error("npcs.json", path + ".quests", "unknown quest '" + q + "'");
    }
    if (!n.dialogueTreeId.empty() && !dialogues_.Find(n.dialogueTreeId)) {
      ck.Error("npcs.json", path + ".dialogueTreeId", "unknown tree '" + n.dialogueTreeId + "'");
    }
    if (!n.spriteId.empty() && !npcs_.Find(n.spriteId)) ck.Error("npcs.json", path + ".spriteId", "unknown npc");
  }
  for (const DialogueTree& t : dialogues_.trees) {
    const std::string path = "trees." + t.id;
    if (!t.FindNode(t.startNodeId)) ck.Error("dialogue_trees.json", path, "unknown startNodeId");
    for (const DialogueNode& n : t.nodes) {
      if (!n.nextNodeId.empty() && !t.FindNode(n.nextNodeId)) ck.Error("dialogue_trees.json", path + "." + n.id, "unknown nextNodeId");
      for (const DialogueChoice& c : n.choices) {
        if (!t.FindNode(c.nextNodeId)) ck.Error("dialogue_trees.json", path + "." + n.id, "choice to unknown node '" + c.nextNodeId + "'");
        if (!c.questTrigger.empty() && !quests_.Find(c.questTrigger)) ck.Error("dialogue_trees.json", path + "." + n.id, "unknown questTrigger");
        for (const std::string& id : c.reward.items) requireBase("dialogue_trees.json", path + "." + n.id + ".reward", id);
      }
    }
  }

  // ---- quests ----
  for (QuestDef& q : quests_.quests) {
    const std::string path = "quests." + q.id;
    // A quest's zone is a zone proper (its giver stands there); K7: a sub-dungeon is named on the objective.
    if (!world_.FindMapProper(q.zone)) {
      ck.Error("quests.json", path + ".zone",
               world_.FindSubDungeon(q.zone) != nullptr
                   ? "'" + q.zone + "' is a sub-dungeon (name it on the objective: `zone`)"
                   : "unknown zone '" + q.zone + "'");
    }
    for (const std::string& p : q.prereqQuests) {
      if (!quests_.Find(p)) ck.Error("quests.json", path + ".prereqQuests", "unknown quest '" + p + "'");
    }
    for (const std::string& id : q.rewards.items) requireBase("quests.json", path + ".rewards.items", id);
    if (!q.rewards.petReward.empty() && !pets_.Find(q.rewards.petReward)) ck.Error("quests.json", path, "unknown petReward");
    for (const QuestHuntRef& h : q.hunts) {
      if (!monsters_.FindHunt(h.huntId)) ck.Error("quests.json", path + ".hunts", "hunt missing in quest_hunts.json");
    }
    const NpcDef* giver = npcs_.GiverOf(q.id);
    if (!q.giverNpcId.empty() && (!giver || giver->id != q.giverNpcId)) {
      ck.Error("quests.json", path + ".derived.giverNpcId", "differs from the NPC that lists the quest");
    }
    for (const QuestObjectiveDef& o : q.objectives) {
      if (o.type == ObjectiveType::Kill && !monsters_.Find(o.targetId) && !monsters_.FindHunt(o.targetId)) {
        ck.Error("quests.json", path + ".objectives", "unknown kill target '" + o.targetId + "'");
      }
      if (o.type == ObjectiveType::Talk && !npcs_.Find(o.targetId)) {
        ck.Error("quests.json", path + ".objectives", "unknown talk target '" + o.targetId + "'");
      }
      for (const std::string& m : o.dropMonsters) {
        if (!monsters_.Find(m) && !monsters_.FindHunt(m)) ck.Error("quests.json", path + ".objectives.source", "unknown drop monster '" + m + "'");
      }
    }
    // K7 objective zones (QuestData.h): a hand-authored sub-dungeon of the quest's zone; a clear_area cleanses one that
    // has a cleansedFlag, after an earlier objective that is not a clear_area itself.
    for (size_t i = 0; i < q.objectives.size(); ++i) {
      QuestObjectiveDef& o = q.objectives[i];
      const std::string oPath = StrCat(path, ".objectives[", i, "]");
      o.cleansedFlag.clear();
      if (o.zone.empty()) continue;  // (a clear_area without one was refused by the loader)
      const SubDungeonDef* sd = world_.FindSubDungeon(o.zone);
      if (o.zone == q.zone) {
        ck.Error("quests.json", oPath + ".zone", "the quest's own zone (omit it)");
        continue;
      }
      if (sd == nullptr) {
        ck.Error("quests.json", oPath + ".zone", "unknown sub-dungeon '" + o.zone + "'");
        continue;
      }
      if (!sd->hasMap) {
        ck.Error("quests.json", oPath + ".zone", "'" + o.zone + "' is a generated sub-dungeon (nothing enters it)");
        continue;
      }
      if (sd->parentZone != q.zone) {
        ck.Error("quests.json", oPath + ".zone",
                 "'" + o.zone + "' is a sub-dungeon of '" + sd->parentZone + "', not of the quest's zone '" + q.zone + "'");
      }
      if (o.type == ObjectiveType::Escort || o.type == ObjectiveType::DefendWave) {
        // The escort / defend runtimes are the quest's (escortNpc / defendTarget tiles of its zone).
        ck.Error("quests.json", oPath + ".zone", "an escort / defend_wave objective is done in the quest's zone");
      }
      if (o.type != ObjectiveType::ClearArea) continue;
      if (sd->cleansedFlag.empty()) {
        ck.Error("quests.json", oPath + ".zone", "'" + o.zone + "' has no cleansedFlag (it cannot be cleansed)");
      }
      o.cleansedFlag = sd->cleansedFlag;
      if (o.after >= 0) {
        if (static_cast<size_t>(o.after) >= i) {
          ck.Error("quests.json", oPath + ".after", StrCat("objective ", o.after, " is not an earlier objective"));
        } else if (q.objectives[static_cast<size_t>(o.after)].type == ObjectiveType::ClearArea) {
          ck.Error("quests.json", oPath + ".after", "a clear_area cannot wait for another clear_area");
        }
      }
    }
  }
  // K7: one clear_area per sub-dungeon (once cleansed it spawns nothing: a second one could never be earned).
  {
    std::vector<std::pair<std::string, std::string>> cleansers;  // zone -> quest
    for (const QuestDef& q : quests_.quests) {
      for (const QuestObjectiveDef& o : q.objectives) {
        if (o.type != ObjectiveType::ClearArea || o.zone.empty()) continue;
        for (const auto& [zone, quest] : cleansers) {
          if (zone == o.zone) {
            ck.Error("quests.json", "quests." + q.id + ".objectives",
                     "a second clear_area of '" + o.zone + "' (quest '" + quest + "' cleanses it)");
          }
        }
        cleansers.emplace_back(o.zone, q.id);
      }
    }
    // K7 soft-lock guards. Once cleansed a sub-dungeon spawns nothing, so (a) the quest that cleanses it cannot be one
    // that fails and is taken again (its second try would find nothing to kill), and (b) a kill or a drop another
    // objective needs from that sub-dungeon has to be earned before the cleanse: in the cleansing quest it is the
    // objective the clear_area waits for (`after`); in another quest, that quest is a prerequisite of the cleansing one.
    const auto requiresQuest = [&](const QuestDef& quest, std::string_view prereq) {
      std::vector<const QuestDef*> open{&quest}, seen;
      while (!open.empty()) {
        const QuestDef* at = open.back();
        open.pop_back();
        if (std::find(seen.begin(), seen.end(), at) != seen.end()) continue;
        seen.push_back(at);
        for (const std::string& p : at->prereqQuests) {
          if (p == prereq) return true;
          if (const QuestDef* next = quests_.Find(p)) open.push_back(next);
        }
      }
      return false;
    };
    for (const auto& [zone, cleanserId] : cleansers) {
      const QuestDef* cleanser = quests_.Find(cleanserId);
      if (cleanser == nullptr) continue;
      if (cleanser->hasEscortNpc || cleanser->hasDefendTarget) {
        ck.Error("quests.json", "quests." + cleanser->id + ".objectives",
                 "a quest that can fail (an escort / a defend target) cannot cleanse '" + zone +
                     "': taken again, it would find the sub-dungeon empty");
      }
      int32_t after = -1;
      for (const QuestObjectiveDef& o : cleanser->objectives) {
        if (o.type == ObjectiveType::ClearArea && o.zone == zone) after = o.after;
      }
      for (const QuestDef& q : quests_.quests) {
        for (size_t i = 0; i < q.objectives.size(); ++i) {
          const QuestObjectiveDef& o = q.objectives[i];
          if (o.zone != zone) continue;
          const bool collect = o.type == ObjectiveType::Collect || o.type == ObjectiveType::CraftCollect;
          if (o.type != ObjectiveType::Kill && !(collect && o.sourceKind == ItemSourceKind::Drop)) continue;
          const std::string oPath = StrCat("quests.", q.id, ".objectives[", i, "].zone");
          if (&q == cleanser) {
            if (static_cast<int32_t>(i) != after) {
              ck.Error("quests.json", oPath,
                       "'" + zone + "' spawns nothing once this quest has cleansed it: its clear_area has to wait for " +
                           "this objective (`after`)");
            }
          } else if (!requiresQuest(*cleanser, q.id)) {
            ck.Error("quests.json", oPath,
                     "'" + zone + "' spawns nothing once quest '" + cleanser->id + "' has cleansed it: '" + q.id +
                         "' has to be a prerequisite of that quest");
          }
        }
      }
    }
  }
  // Q4 data fix: centre the story boss quest's questArea (q_find_goblin_chief) on the boss's spawn (DECISIONS Q4). The
  // quest and the boss come from the chapter row of the quest's zone (monster_ai.json port.chapters, M7 / DR18), not
  // from literals.
  for (QuestDef& q : quests_.quests) {
    const ChapterDef* ch = monsters_.ai.ChapterOfZone(q.zone);
    if (ch == nullptr || q.id != ch->storyBossNotAfterQuestTurnIn || !q.hasQuestArea) continue;
    if (const MapDef* m = world_.FindMap(q.zone)) {
      for (const MapSpawnDef& sp : m->spawns) {
        if (sp.monsterId == ch->storyBossId) {
          q.questArea.col = sp.pos.col;
          q.questArea.row = sp.pos.row;
          break;
        }
      }
    }
  }
  // W7 / DR18 [R1]: every sealed gate closes a zone proper with a line in zh-CN and en; its openWhen names known quests
  // (a flag no quest sets never opens it: a warning).
  for (size_t i = 0; i < world_.constants.sealedGates.size(); ++i) {
    const SealedGateDef& g = world_.constants.sealedGates[i];
    const std::string path = StrCat("sealedGates[", i, "]");
    if (!world_.FindMapProper(g.exitTo)) ck.Error("world_constants.json", path + ".exitTo", notProper(g.exitTo));
    if (!i18n_.Lookup(LocaleId::ZhCN, g.messageKey) || !i18n_.Lookup(LocaleId::En, g.messageKey)) {
      ck.Error("world_constants.json", path + ".messageKey", "i18n key missing in zh-CN or en: " + g.messageKey);
    }
    for (const std::vector<WorldConditionLeaf>* leaves : {&g.openWhen.all, &g.openWhen.any}) {
      for (const WorldConditionLeaf& l : *leaves) {
        if (l.kind == WorldLeafKind::Quest) {
          if (!quests_.Find(l.id)) ck.Error("world_constants.json", path + ".openWhen", "unknown quest '" + l.id + "'");
        } else if (QuestsSettingFlag(quests_, l.id).empty()) {
          ck.Warn("world_constants.json", path + ".openWhen", "no quest sets flag '" + l.id + "' (setsFlags)");
        }
      }
    }
  }
  for (const AchievementDef& a : quests_.achievements) {
    if (a.type == AchievementType::Kill && !a.targetId.empty() && !monsters_.Find(a.targetId)) {
      ck.Error("achievements.json", "achievements." + a.id, "unknown monster target");
    }
  }

  // ---- story ----
  const auto requireKey = [&](std::string_view file, const std::string& path, const std::string& key) {
    if (key.empty()) return;
    if (!i18n_.Lookup(LocaleId::ZhCN, key) || !i18n_.Lookup(LocaleId::En, key)) {
      ck.Error(file, path, "i18n key missing in zh-CN or en: " + key);
    }
  };
  for (const StorySequence* seq : {&story_.prologue, &story_.epilogue, &story_.credits}) {
    for (const StorySlide& s : seq->slides) {
      requireKey("story.json", seq->id, s.heading);
      requireKey("story.json", seq->id, s.title);
      requireKey("story.json", seq->id, s.text);
    }
  }
  for (const ChapterCard& c : story_.chapters) {
    if (!world_.FindMap(c.zoneId)) ck.Error("story.json", "chapters", "unknown zone '" + c.zoneId + "'");
    for (const std::string* k : {&c.number, &c.title, &c.subtitle, &c.text}) requireKey("story.json", "chapters." + c.zoneId, *k);
  }
  for (const Cutscene& c : story_.cutscenes) {
    for (const CutsceneStep& s : c.steps) {
      requireKey("story.json", "cutscenes." + c.id, s.text);
      requireKey("story.json", "cutscenes." + c.id, s.title);
      requireKey("story.json", "cutscenes." + c.id, s.subtitle);
      for (const StoryActor* a : {&s.speaker, &s.target}) {
        if (a->kind == StoryActorKind::Npc && !npcs_.Find(a->id)) ck.Error("story.json", "cutscenes." + c.id, "unknown npc '" + a->id + "'");
        if (a->kind == StoryActorKind::Monster && !monsters_.Find(a->id)) ck.Error("story.json", "cutscenes." + c.id, "unknown monster '" + a->id + "'");
      }
    }
  }
  // K1 content hooks (implementation-plan.md 3): their i18n keys exist in zh-CN and en; defend waves name known monsters.
  for (const QuestDef& q : quests_.quests) {
    const std::string path = "quests." + q.id;
    requireKey("quests.json", path + ".progressKey", q.progressKey);
    for (const std::string& k : q.rewards.choiceLabels) requireKey("quests.json", path + ".rewards.choiceLabels", k);
    for (size_t w = 0; w < q.defendTarget.waves.size(); ++w) {
      for (const DefendWaveEntry& e : q.defendTarget.waves[w]) {
        if (!monsters_.FindForZone(q.zone, e.monsterId)) {
          ck.Error("quests.json", StrCat(path, ".defendTarget.waves[", w, "]"), "unknown monster '" + e.monsterId + "'");
        }
      }
    }
  }
  for (const MapDef& m : world_.maps) {
    for (size_t i = 0; i < m.subDungeonEntrances.size(); ++i) {
      requireKey("maps.json", StrCat("maps.", m.id, ".subDungeonEntrances[", i, "].sealedTextKey"),
                 m.subDungeonEntrances[i].sealedTextKey);
    }
  }
  // K7: a hand-authored sub-dungeon is entered - its name shows on the zone banner and in the enter line.
  for (const SubDungeonDef& sd : world_.subDungeons) {
    if (sd.hasMap) requireKey("maps.json", "subDungeons." + sd.id + ".name", sd.nameKey);
  }
  // ---- dark remake K6 (implementation-plan.md 3 K6; world/WorldState.h) ----
  {
    // Statuses: a StackCount type (Ashnumb) lands only with its stacks row (StatusEffectRules::Lands); a landing one needs
    // its name key (the applied / expired log lines); a monster, affix or keyword rule naming one that never lands is an
    // error (the hit would roll it for nothing).
    const StatusEffectRules& sr = classes_.statusRules;
    for (size_t i = 0; i < EnumCount<StatusType>(); ++i) {
      const StatusType t = static_cast<StatusType>(i);
      if (sr.Stacking(t) == StatusStacking::StackCount && sr.Lands(t)) {
        requireKey("status_effects.json", StrCat("stacks.", EnumName(t)), StrCat("sys.statusEffect.name.", EnumName(t)));
      }
    }
    const auto checkLands = [&](std::string_view file, const std::string& path, StatusType t) {
      if (!sr.Lands(t)) {
        ck.Error(file, path,
                 StrCat("status '", EnumName(t), "' never lands: status_effects.json has no stacks row for it"));
      }
    };
    const auto checkMonsterStatuses = [&](const MonsterDef& m, std::string_view file, const std::string& path) {
      for (const StatusRule& r : m.onHitStatus) checkLands(file, path + ".onHitStatus", r.status);
      for (const MonsterAbilityDef& a : m.abilities) {
        if (a.status.present) checkLands(file, path + ".abilities." + a.id + ".status", a.status.type);
        if (a.hazard.status.present) {
          checkLands(file, path + ".abilities." + a.id + ".hazard.status", a.hazard.status.type);
        }
      }
      if (m.onDeath.status.present) checkLands(file, path + ".onDeath.status", m.onDeath.status.type);
    };
    for (const MonsterDef& m : monsters_.defs) checkMonsterStatuses(m, "monsters.json", "defs." + m.id);
    for (const HuntDef& h : monsters_.hunts) {
      checkMonsterStatuses(h.defNormal, "quest_hunts.json", "defsNormal." + h.huntId);
    }
    for (const EliteAffixDef& a : combat_.eliteAffixes.defs) {
      if (a.onDeath.status.present) {
        checkLands("elite_affixes.json", StrCat("definitions.", EnumName(a.type), ".onDeath.status"),
                   a.onDeath.status.type);
      }
    }
    for (const MonsterKeywordRule& k : sr.monsterKeywordRules) {
      checkLands("status_effects.json", "monsterKeywordRules", k.rule.status);
    }
    checkLands("status_effects.json", "eliteFrozenOnHit.status", sr.eliteFrozenStatus);

    // World flags: a flag a condition or a spawn variant reads that no quest sets never holds (a warning). A quest sets
    // a flag by its setsFlags on its turn-in or (K7) by a clear_area objective, whose zone's cleansedFlag it sets when
    // the area is cleansed (QuestsSettingFlag knows both).
    const auto flagSet = [&](const std::string& flag) { return !QuestsSettingFlag(quests_, flag).empty(); };
    // DR18 [R1]: a chapter's dawn flag no quest sets (setsFlags or a cleanse) never dawns.
    for (size_t i = 0; i < monsters_.ai.chapters.size(); ++i) {
      const std::string& flag = monsters_.ai.chapters[i].dawnFlag;
      if (!flag.empty() && !flagSet(flag)) {
        ck.Warn("monster_ai.json", StrCat("port.chapters[", i, "].dawnFlag"), "no quest sets flag '" + flag + "' (setsFlags)");
      }
    }
    const auto checkCondition = [&](const WorldCondition& c, const std::string& path) {
      for (const std::vector<WorldConditionLeaf>* leaves : {&c.all, &c.any}) {
        for (const WorldConditionLeaf& l : *leaves) {
          if (l.kind == WorldLeafKind::Quest) {
            if (!quests_.Find(l.id)) ck.Error("npcs.json", path, "unknown quest '" + l.id + "'");
          } else if (!flagSet(l.id)) {
            ck.Warn("npcs.json", path, "no quest sets flag '" + l.id + "' (setsFlags)");
          }
        }
      }
    };
    // NPC lines and visibility: line keys exist; conditions name known quests; an NPC never hides while an open quest
    // needs it, nor for sure whenever its quest is offered with no other route to it (CheckNpcVisibility: an error;
    // could hide only while the quest is offered: a warning, the quest waits for it).
    for (const NpcDef& n : npcs_.npcs) {
      const std::string path = "npcs." + n.id;
      for (size_t i = 0; i < n.lines.size(); ++i) {
        requireKey("npcs.json", StrCat(path, ".lines[", i, "].key"), n.lines[i].key);
        if (n.lines[i].hasWhen) checkCondition(n.lines[i].when, StrCat(path, ".lines[", i, "].when"));
      }
      if (n.hasVisibleWhen) checkCondition(n.visibleWhen, path + ".visibleWhen");
    }
    for (const NpcVisibilityIssue& issue : CheckNpcVisibility(npcs_, quests_, &dialogues_)) {
      if (issue.offerOnly) {
        ck.Warn("npcs.json", "npcs." + issue.npcId + ".visibleWhen",
                issue.message + " (the quest is not offered there meanwhile)");
      } else {
        ck.Error("npcs.json", "npcs." + issue.npcId + ".visibleWhen", issue.message);
      }
    }
    // Spawn variants: a known monster of the zone, never the story boss, never on the story boss's own entry (its
    // once-per-visit spawn reads the entry's monsterId); a flag no quest sets warns.
    for (const auto& [zoneMap, zonePath] : zoneMaps) {
      const MapDef& m = *zoneMap;
      const ChapterDef* chapter = FindChapter(m.id);  // DR18 [R1]: the zone's own story boss
      const std::string storyBoss = chapter != nullptr ? chapter->storyBossId : std::string();
      for (size_t i = 0; i < m.spawns.size(); ++i) {
        const MapSpawnDef& sp = m.spawns[i];
        if (sp.variants.empty()) continue;
        const std::string spPath = StrCat(zonePath, ".spawns[", i, "].variants");
        bool bossEntry = !storyBoss.empty() && sp.monsterId == storyBoss;
        for (const MapSpawnMixDef& e : sp.mix) bossEntry = bossEntry || (!storyBoss.empty() && e.monsterId == storyBoss);
        if (bossEntry) ck.Error("maps.json", spPath, "the story boss's entry has no variants (its spawn reads the entry)");
        for (size_t k = 0; k < sp.variants.size(); ++k) {
          const MapSpawnVariantDef& v = sp.variants[k];
          const std::string vPath = StrCat(spPath, "[", k, "]");
          if (!monsters_.FindForZone(m.id, v.monsterId)) {
            ck.Error("maps.json", vPath + ".monsterId", "unknown monster '" + v.monsterId + "'");
          } else if (!storyBoss.empty() && v.monsterId == storyBoss) {
            ck.Error("maps.json", vPath + ".monsterId", "the story boss keeps a spawn entry of its own");
          }
          if (!flagSet(v.whenFlag)) {
            ck.Warn("maps.json", vPath + ".whenFlag", "no quest sets flag '" + v.whenFlag + "' (setsFlags)");
          }
        }
      }
    }
    // Ambush variants (2F review): known monsters of the zone, never the story boss; a flag no quest sets warns, and so
    // does a champion pack's notFlag.
    for (const ZoneEventDataDef& z : world_.randomEvents.zones) {
      for (size_t k = 0; k < z.ambushVariants.size(); ++k) {
        const ZoneEventDataDef::AmbushVariantDef& v = z.ambushVariants[k];
        const std::string vPath = StrCat("zones.", z.zoneId, ".ambushVariants[", k, "]");
        const ChapterDef* chapter = monsters_.ai.ChapterOfZone(z.zoneId);  // DR18 [R1]: the zone's own story boss
        const std::string storyBoss = chapter != nullptr ? chapter->storyBossId : std::string();
        for (const std::string& id : v.monsters) {
          if (!monsters_.FindForZone(z.zoneId, id)) {
            ck.Error("random_events.json", vPath + ".monsters", "unknown monster '" + id + "'");
          } else if (!storyBoss.empty() && id == storyBoss) {
            ck.Error("random_events.json", vPath + ".monsters", "the story boss is never an ambush member");
          }
        }
        if (!flagSet(v.whenFlag)) {
          ck.Warn("random_events.json", vPath + ".whenFlag", "no quest sets flag '" + v.whenFlag + "' (setsFlags)");
        }
      }
      if (z.ambushChampion.present && !z.ambushChampion.notFlag.empty() && !flagSet(z.ambushChampion.notFlag)) {
        ck.Warn("random_events.json", "zones." + z.zoneId + ".ambushChampion.notFlag",
                "no quest sets flag '" + z.ambushChampion.notFlag + "' (setsFlags)");
      }
    }
    // Champion packs: known monsters of the zone, never the story boss.
    for (const ZoneEventDataDef& z : world_.randomEvents.zones) {
      if (!z.ambushChampion.present) continue;
      const std::string path = "zones." + z.zoneId + ".ambushChampion.mix";
      const ChapterDef* chapter = monsters_.ai.ChapterOfZone(z.zoneId);  // DR18 [R1]
      const std::string storyBoss = chapter != nullptr ? chapter->storyBossId : std::string();
      for (const MapSpawnMixDef& e : z.ambushChampion.mix) {
        if (!monsters_.FindForZone(z.zoneId, e.monsterId)) {
          ck.Error("random_events.json", path, "unknown monster '" + e.monsterId + "'");
        } else if (!storyBoss.empty() && e.monsterId == storyBoss) {
          ck.Error("random_events.json", path, "the story boss is never an ambush member");
        }
      }
    }
  }
  for (const BossIntroDef& b : story_.bossIntros) {
    if (!story_.FindCutscene(b.cutscene)) ck.Error("story.json", "bossIntros." + b.monsterId, "unknown cutscene");
    if (!monsters_.Find(b.monsterId)) ck.Error("story.json", "bossIntros." + b.monsterId, "unknown monster");
    requireKey("story.json", "bossIntros." + b.monsterId, b.name);
    requireKey("story.json", "bossIntros." + b.monsterId, b.epithet);
  }
  // contentUpgrade: a version this build writes into saves, and beats StoryProgress can record (StoryDirector ids).
  if (story_.contentUpgradeVersion > kCurrentContentVersion) {
    ck.Error("story.json", "contentUpgrade", "version is newer than the saves this build writes");
  }
  for (const std::string& b : story_.contentReplayBeats) {
    const std::string_view id = b;
    const bool known = id == "prologue" || id == "epilogue" || story_.FindCutscene(id) != nullptr ||
                       (id.substr(0, 8) == "chapter_" && story_.ChapterFor(id.substr(8)) != nullptr) ||
                       (id.substr(0, 5) == "boss_" && story_.BossIntroFor(id.substr(5)) != nullptr);
    if (!known) ck.Error("story.json", "contentUpgrade.replayBeats", "unknown beat '" + b + "'");
  }
  for (const StoryTriggerDef& t : story_.triggers) {
    if (!story_.FindCutscene(t.cutscene)) ck.Error("story.json", "triggers", "unknown cutscene '" + t.cutscene + "'");
    if (!t.grantPet.empty() && !pets_.Find(t.grantPet)) ck.Error("story.json", "triggers", "unknown pet '" + t.grantPet + "'");
    if (!t.whileQuest.empty() && !quests_.Find(t.whileQuest)) {
      ck.Error("story.json", "triggers", "unknown whileQuest '" + t.whileQuest + "'");
    }
    switch (t.on) {
      case StoryTriggerOn::QuestTurnedIn:
      case StoryTriggerOn::QuestAccepted:
        if (!quests_.Find(t.subjectId)) ck.Error("story.json", "triggers", "unknown quest '" + t.subjectId + "'");
        break;
      case StoryTriggerOn::MonsterKilled:
        if (!monsters_.Find(t.subjectId)) ck.Error("story.json", "triggers", "unknown monster '" + t.subjectId + "'");
        break;
      case StoryTriggerOn::ZoneEntered:
        if (!world_.FindMap(t.subjectId)) ck.Error("story.json", "triggers", "unknown zone '" + t.subjectId + "'");
        break;
    }
  }

  // ---- lore, pets, homestead, audio ----
  for (const LoreEntryDef& e : lore_.entries) {
    if (!world_.FindMap(e.zone)) ck.Error("lore.json", "byZone." + e.zone, "unknown zone");
  }
  for (const PetDef& p : pets_.pets) {
    bool found = p.primaryAbilityId.empty();
    for (const PetAbilityDef& a : p.abilities) found = found || a.id == p.primaryAbilityId;
    if (!found) ck.Error("pets.json", "pets." + p.id, "primaryAbilityId not among the abilities");
  }
  for (const std::string& id : pets_.chapter1Slice) {
    if (!pets_.Find(id)) ck.Error("pets.json", "port.chapter1Slice", "unknown pet '" + id + "'");
  }
  for (const BuildingDef& b : homestead_.buildings) {
    if (!b.unlockQuest.empty() && !quests_.Find(b.unlockQuest)) ck.Error("homestead.json", "buildings." + b.id, "unknown unlockQuest");
    if (!b.allyNpc.empty() && !npcs_.Find(b.allyNpc)) ck.Error("homestead.json", "buildings." + b.id, "unknown allyNpc");
    if (b.costPerLevel.size() != static_cast<size_t>(b.maxLevel)) ck.Error("homestead.json", "buildings." + b.id, "costPerLevel length != maxLevel");
  }
  if (!quests_.Find(homestead_.towerUnlockQuest)) ck.Error("homestead.json", "towerUnlockQuest", "unknown quest");
  // ---- Wave 2 Labyrinth 2.0 cross-checks ----
  if (!labyrinth2_.unlockQuest.empty() && !quests_.Find(labyrinth2_.unlockQuest)) {
    ck.Error("labyrinth_2.json", "unlockQuest", "unknown quest '" + labyrinth2_.unlockQuest + "'");
  }
  for (const std::vector<std::string>* pool :
       {&labyrinth2_.earlyPackPool, &labyrinth2_.midPackPool, &labyrinth2_.deepPackPool, &labyrinth2_.wardenBosses}) {
    for (const std::string& id : *pool) {
      if (!monsters_.Find(id)) ck.Error("labyrinth_2.json", "monsters", "unknown monster '" + id + "'");
    }
  }
  for (const Labyrinth2BoonDef& b : labyrinth2_.boons) {
    requireKey("labyrinth_2.json", "boons." + b.id + ".nameKey", b.nameKey);
    requireKey("labyrinth_2.json", "boons." + b.id + ".descKey", b.descKey);
  }
  for (const Labyrinth2CurseDef& c : labyrinth2_.curses) {
    requireKey("labyrinth_2.json", "curses." + c.id + ".nameKey", c.nameKey);
    requireKey("labyrinth_2.json", "curses." + c.id + ".descKey", c.descKey);
  }
  for (const StoryPetDef& sp : homestead_.storyPets) {
    if (!quests_.Find(sp.quest)) ck.Error("homestead.json", "storyPets", "unknown quest '" + sp.quest + "'");
    if (!pets_.Find(sp.petId)) ck.Error("homestead.json", "storyPets", "unknown pet '" + sp.petId + "'");
  }
  for (size_t i = 0; i < EnumCount<SfxId>(); ++i) {
    if (!audio_.Find(static_cast<SfxId>(i))) {
      ck.Error("audio_cues.json", "cues", "missing cue '" + std::string(EnumName(static_cast<SfxId>(i))) + "'");
    }
  }

  // ---- the bot's routes (tools/AutoPilot, implementation-plan.md 6): every id a step names exists ----
  for (const AutoPilotRoute& r : autopilot_.routes) {
    constexpr std::string_view kFile = "autopilot_routes.json";
    const std::string rp = "routes." + r.id;
    if (!world_.FindMap(r.zone)) ck.Error(kFile, rp + ".zone", "unknown zone '" + r.zone + "'");
    for (size_t i = 0; i < r.steps.size(); ++i) {
      const AutoPilotStep& s = r.steps[i];
      const std::string sp = StrCat(rp, ".steps[", i, "]");
      const NpcDef* npc = s.npc.empty() ? nullptr : npcs_.Find(s.npc);
      if (!s.npc.empty() && npc == nullptr) ck.Error(kFile, sp + ".npc", "unknown npc '" + s.npc + "'");
      const auto quest = [&](const std::string& id, const std::string& path) -> const QuestDef* {
        const QuestDef* q = quests_.Find(id);
        if (q == nullptr) ck.Error(kFile, path, "unknown quest '" + id + "'");
        return q;
      };
      const auto objective = [&](const QuestDef* q, int32_t obj, const std::string& path) {
        if (q != nullptr && (obj < 0 || static_cast<size_t>(obj) >= q->objectives.size())) {
          ck.Error(kFile, path, StrCat(q->id, " has no objective ", obj));
        }
      };
      const QuestDef* q = s.quest.empty() ? nullptr : quest(s.quest, sp + ".quest");
      switch (s.kind) {
        case AutoPilotStepKind::Tree: {
          const DialogueTree* tree = npc != nullptr ? dialogues_.Find(npc->dialogueTreeId) : nullptr;
          if (npc != nullptr && tree == nullptr) ck.Error(kFile, sp + ".npc", "npc '" + s.npc + "' has no dialogue tree");
          const DialogueNode* node = tree != nullptr ? tree->FindNode(tree->startNodeId) : nullptr;
          for (const std::string& next : s.ids) {
            if (tree == nullptr) break;
            bool leads = false;
            if (node != nullptr) {
              for (const DialogueChoice& c : node->choices) leads = leads || c.nextNodeId == next;
            }
            if (!leads) {
              ck.Error(kFile, sp + ".path", "no choice leads to '" + next + "'");
              break;
            }
            node = tree->FindNode(next);
          }
          break;
        }
        case AutoPilotStepKind::Visit:
          for (const std::string& id : s.ids) {
            if (quest(id, sp + ".accept") == nullptr || npc == nullptr) continue;
            if (std::find(npc->quests.begin(), npc->quests.end(), id) == npc->quests.end()) {
              ck.Error(kFile, sp + ".accept", "'" + s.npc + "' does not give '" + id + "'");
            }
          }
          break;
        case AutoPilotStepKind::Gather:
        case AutoPilotStepKind::Explore: objective(q, s.obj, sp + ".obj"); break;
        case AutoPilotStepKind::Hunt:
          for (const std::string& m : s.ids) {
            if (!monsters_.Find(m) && !monsters_.FindHunt(m)) ck.Error(kFile, sp + ".monsters", "unknown monster '" + m + "'");
          }
          break;
        case AutoPilotStepKind::Escort:
          if (q != nullptr && !q->hasEscortNpc) ck.Error(kFile, sp + ".quest", s.quest + " has no escort NPC");
          break;
        case AutoPilotStepKind::Defend:
          if (q != nullptr && !q->hasDefendTarget) ck.Error(kFile, sp + ".quest", s.quest + " has no defend target");
          break;
        case AutoPilotStepKind::Dungeon: {
          // K7: an open entrance of the route's zone into a hand-authored sub-dungeon; every room centre and visit
          // tile stands on a walkable tile of its authored grid.
          const MapDef* zone = world_.FindMapProper(r.zone);
          const SubDungeonEntranceDef* entrance = nullptr;
          if (zone != nullptr) {
            for (const SubDungeonEntranceDef& e : zone->subDungeonEntrances) {
              if (e.id == s.entrance) entrance = &e;
            }
          }
          if (entrance == nullptr) {
            ck.Error(kFile, sp + ".entrance", "no entrance '" + s.entrance + "' in " + r.zone);
            break;
          }
          const SubDungeonDef* sd = world_.FindEnterableSubDungeon(entrance->targetSubDungeon);
          if (entrance->sealed || sd == nullptr) {
            ck.Error(kFile, sp + ".entrance", "'" + s.entrance + "' is sealed or leads to no hand-authored sub-dungeon");
            break;
          }
          const auto walkable = [sd](TilePos t) {
            const MapDef& m = sd->map;
            return t.row >= 0 && t.col >= 0 && static_cast<size_t>(t.row) < m.collisions.size() &&
                   static_cast<size_t>(t.col) < m.collisions[static_cast<size_t>(t.row)].size() &&
                   m.collisions[static_cast<size_t>(t.row)][static_cast<size_t>(t.col)] == '1';
          };
          for (const TilePos& t : s.tiles) {
            if (!walkable(t)) ck.Error(kFile, sp + ".rooms", StrCat("(", t.col, ",", t.row, ") is no walkable tile of ", sd->id));
          }
          for (const TilePos& t : s.visit) {
            if (!walkable(t)) ck.Error(kFile, sp + ".visit", StrCat("(", t.col, ",", t.row, ") is no walkable tile of ", sd->id));
          }
          break;
        }
        default: break;
      }
      for (const AutoPilotCondition& c : s.until) {
        const QuestDef* cq = quest(c.quest, sp + ".until");
        if (c.kind == AutoPilotConditionKind::Objective) objective(cq, c.obj, sp + ".until");
      }
    }
  }

  // ---- the UE set-piece layer (implementation-plan.md 4 U4): presentation only, so a reference that does not resolve
  // is a warning (the piece is skipped; the exporter fails on it, CoreTests setpieces_test pins the shipped table) ----
  for (const SetPieceZoneDef& z : setPieces_.zones) {
    constexpr std::string_view kFile = "set_pieces.json";
    const std::string zp = "zones." + z.zone;
    const MapDef* map = world_.FindMap(z.zone);
    if (map == nullptr) {
      ck.Warn(kFile, zp, "unknown zone '" + z.zone + "' (its pieces are skipped)");
      continue;
    }
    for (const SetPieceDef& p : z.pieces) {
      const std::string pp = zp + "." + p.id;
      switch (p.anchor) {
        case SetPieceAnchorKind::Tile: break;
        case SetPieceAnchorKind::Camp: {
          if (p.camp < 1 || static_cast<size_t>(p.camp) > map->camps.size()) {
            ck.Warn(kFile, pp + ".anchor", StrCat(z.zone, " has no camp ", p.camp));
          }
          bool known = p.ref.empty();
          for (const camp::CampPropSpec& spec : camp::kCampProps) known = known || p.ref == spec.type;
          if (!known) ck.Warn(kFile, pp + ".anchor", "no camp prop '" + p.ref + "' (CampLayout.h)");
          break;
        }
        case SetPieceAnchorKind::Entrance: {
          bool found = false;
          for (const SubDungeonEntranceDef& e : map->subDungeonEntrances) found = found || e.id == p.ref;
          if (!found) ck.Warn(kFile, pp + ".anchor", "no entrance '" + p.ref + "' on " + z.zone);
          break;
        }
        case SetPieceAnchorKind::Region: {
          bool found = false;
          for (const MapRegionDef& r : map->regions) found = found || r.id == p.ref;
          if (!found) ck.Warn(kFile, pp + ".anchor", "no region '" + p.ref + "' on " + z.zone);
          break;
        }
        case SetPieceAnchorKind::DefendTarget: {
          const QuestDef* q = quests_.Find(p.ref);
          if (q == nullptr || !q->hasDefendTarget || q->zone != z.zone) {
            ck.Warn(kFile, pp + ".anchor", "'" + p.ref + "' is no defend quest of " + z.zone);
          }
          break;
        }
      }
      // Phase 4 [R5]: a `when` flag no quest sets (setsFlags or a cleanse) would never hold (or never stop holding).
      for (const std::string* f : {&p.whenFlag, &p.whenNotFlag}) {
        if (!f->empty() && QuestsSettingFlag(quests_, *f).empty()) {
          ck.Warn(kFile, pp + ".when", "no quest sets flag '" + *f + "' (setsFlags)");
        }
      }
      for (const std::string& id : p.echoes) {
        const LoreEntryDef* e = lore_.Find(id);
        if (e == nullptr || e->zone != z.zone || e->spriteType != "echo") {
          ck.Warn(kFile, pp + ".echoes", "'" + id + "' is no echo lore of " + z.zone);
        }
      }
      if (assets_.loaded) {
        // Presentation art: a missing id is a warning (the art pipeline runs in parallel; UE logs the skipped piece).
        bool resolves = assets_.FindByGameId(p.gameId) != nullptr;
        for (const std::string& id : p.fallbackIds) resolves = resolves || assets_.FindByGameId(id) != nullptr;
        if (!resolves) ck.Warn(kFile, pp + ".gameId", "no asset for '" + p.gameId + "' or its fallbacks (assets.json)");
        for (const std::string& id : p.partners) {
          if (assets_.FindByGameId(id) == nullptr) ck.Warn(kFile, pp + ".partners", "no asset for '" + id + "' (assets.json)");
        }
      }
    }
  }

  // ---- Wave 3: breach_incursions.json ----
  {
    constexpr std::string_view kFile = "breach_incursions.json";
    if (!(breachIncursions_.durationMs > 0.0)) ck.Error(kFile, "durationMs", "expected > 0");
    if (!(breachIncursions_.radiusTiles > 0.0)) ck.Error(kFile, "radiusTiles", "expected > 0");
    if (!(breachIncursions_.interactRangeTiles > 0.0)) ck.Error(kFile, "interactRangeTiles", "expected > 0");
    if (breachIncursions_.maxWaves < 1) ck.Error(kFile, "maxWaves", "expected >= 1");
    if (breachIncursions_.armorTiers.tier2ShardCost <= 0 || breachIncursions_.armorTiers.tier3ShardCost <= 0) {
      ck.Error(kFile, "armorTiers", "tier shard costs must be > 0");
    }
    for (size_t zi = 0; zi < breachIncursions_.zones.size(); ++zi) {
      const BreachZoneDef& bz = breachIncursions_.zones[zi];
      const std::string zp = StrCat("zones[", zi, "]");
      const MapDef* zm = world_.FindMapProper(bz.zoneId);
      if (zm == nullptr) {
        ck.Error(kFile, zp + ".zoneId", "unknown overworld zone '" + bz.zoneId + "'");
      } else {
        for (size_t fi = 0; fi < bz.fissures.size(); ++fi) {
          const TilePos& fp = bz.fissures[fi];
          const std::string fpath = StrCat(zp, ".fissures[", fi, "]");
          if (!inGrid(*zm, fp)) {
            ck.Error(kFile, fpath, StrCat("tile (", fp.col, ",", fp.row, ") outside ", zm->id));
          }
          for (const MapCampDef& c : zm->camps) {
            const double dc = static_cast<double>(fp.col - c.pos.col);
            const double dr = static_cast<double>(fp.row - c.pos.row);
            const double minR = zm->safeZoneRadiusEffective;
            if (dc * dc + dr * dr < minR * minR) {
              ck.Error(kFile, fpath, "breach fissure inside camp safe zone");
            }
          }
        }
      }
      if (bz.wave1Pool.empty()) ck.Error(kFile, zp + ".wave1Pool", "must not be empty");
      if (bz.wave2Pool.empty()) ck.Error(kFile, zp + ".wave2Pool", "must not be empty");
      for (const std::string& mid : bz.wave1Pool) {
        if (!monsters_.Find(mid)) ck.Error(kFile, zp + ".wave1Pool", "unknown monster '" + mid + "'");
      }
      for (const std::string& mid : bz.wave2Pool) {
        if (!monsters_.Find(mid)) ck.Error(kFile, zp + ".wave2Pool", "unknown monster '" + mid + "'");
      }
      for (const std::string& mid : bz.wave3EscortPool) {
        if (!monsters_.Find(mid)) ck.Error(kFile, zp + ".wave3EscortPool", "unknown monster '" + mid + "'");
      }
      if (!monsters_.Find(bz.championId)) {
        ck.Error(kFile, zp + ".championId", "unknown monster '" + bz.championId + "'");
      }
    }
  }

  // ---- i18n ----
  if (!i18n_.HasLocale(LocaleId::ZhCN) || !i18n_.HasLocale(LocaleId::En)) {
    ck.Error("i18n", "", "zh-CN and en tables are required");
  }
  for (const MonsterDef& m : monsters_.defs) {
    if (!i18n_.Lookup(LocaleId::ZhCN, m.nameKey)) ck.Warn("i18n_zh-CN.json", m.nameKey, "monster name key missing");
  }
  for (const QuestDef& q : quests_.quests) {
    if (!i18n_.Lookup(LocaleId::ZhCN, q.nameKey)) ck.Warn("i18n_zh-CN.json", q.nameKey, "quest name key missing");
  }

  finalized_ = report.errors.size() == errorsBefore;
  return finalized_;
}

}  // namespace abyss
