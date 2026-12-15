// Phase 4, package 4K: the Chapter 2 core requests (Docs/dark-remake/chapter2.md 20; DECISIONS DR18) and the section's
// "still unverified" core behaviours, on synthetic fixtures:
//   [R1] the chapter table (monster_ai.json port.chapters) and the sealed gates (world_constants.json sealedGates with
//        openWhen): FindChapter per zone (a sub-dungeon reads its parent's row), M7 on two chapters, the boss wind-up
//        floor and the Q4 questArea fix per row, the gate by flag with milestone1 on and off, the Finalize refusals;
//   [R4] a dormant entry respawns as one group, dormant, on its formation tiles, only out of the hero's sight (retried
//        every 5 s), never member by member; a spawn variant drops the entry's dormant block; a seeded replay digest;
//   [R5] SetPieceDef::when (flags only), its loader rules, the Finalize warnings and SetPieceShownNow;
//   [R6] MonsterDef::tether in force in phase 0 (a row's leash replaces it, a row without one drops it), the bound
//        fight, the snapshot;
//   [R7] the five MapTheme names and the data's theme parents;
//   unverified: `at` on six entries, a dormant line on a generated map, a dormant guard with a line, a ring with an
//        innerRadius on a mini-boss, count-0 variants, phase rows with summons and no enterAction, a cleansedFlag read by
//        spawn variants and by the chapter's dawn, an onWall set piece on a generated zone.
//
// The fixtures edit the real export in memory: the web's Chapter 2 zone (twilight_forest) with its web ids stands in as a
// second chapter (no Chapter 2 content is authored here). No content change moves these tests except where they read
// the shipped Chapter 1 row, gate or Pit on purpose.
// Suites: data, monsters, world.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "SimHarness.h"
#include "TestContent.h"
#include "TestUtil.h"
#include "abyss/base/Json.h"
#include "abyss/base/Math.h"
#include "abyss/base/SimClock.h"
#include "abyss/base/StrUtil.h"
#include "abyss/combat/StatusEffects.h"
#include "abyss/data/DataStore.h"
#include "abyss/hero/Hero.h"
#include "abyss/monsters/MonsterAI.h"
#include "abyss/monsters/MonsterAbilities.h"
#include "abyss/monsters/MonsterSystem.h"
#include "abyss/monsters/Phases.h"
#include "abyss/quests/QuestSystem.h"
#include "abyss/sim/GameSim.h"
#include "abyss/sim/Snapshot.h"
#include "abyss/story/StoryDirector.h"
#include "abyss/world/Locomotion.h"
#include "abyss/world/MapGen.h"
#include "abyss/world/SetPieces.h"
#include "abyss/world/WorldState.h"
#include "abyss/world/Zone.h"
#include "doctest/doctest.h"

using namespace abyss;

namespace {

// ---- ids --------------------------------------------------------------------------------------------------------------

constexpr char kCh1Zone[] = "emerald_plains";
constexpr char kCh2Zone[] = "twilight_forest";        // Chapter 2 zone (shipped row 1)
constexpr char kCh2Boss[] = "volgan";                 // Chapter 2 story boss (single spawn entry)
constexpr char kCh2BossQuest[] = "q_kill_werewolf_alpha";
constexpr char kCh2Closing[] = "q_seal_dark_source";
constexpr char kCh2Finale[] = "cs_tf_finale";
constexpr char kCh2Dawn[] = "hw_chapter_dawn";
constexpr char kFxGate[] = "fx_c2_gate_open";         // set by a Chapter 1 quest in the gate fixture
constexpr int32_t kDormantEntry = 4;                  // the Chapter 1 entry the dormant fixtures hang (oath_zealot x 5)

// ---- data editing -----------------------------------------------------------------------------------------------------

JsonValue C2Parse(std::string_view text) {
  JsonValue v;
  JsonParseError err;
  const bool ok = ParseJson(text, v, &err);
  REQUIRE_MESSAGE(ok, "bad test JSON: " << text);
  return v;
}

JsonValue* C2At(JsonValue& root, std::initializer_list<std::string_view> keys) {
  JsonValue* v = &root;
  for (std::string_view k : keys) {
    v = v->FindMutable(k);
    REQUIRE_MESSAGE(v != nullptr, "missing key " << k);
  }
  return v;
}

JsonValue* C2ById(JsonValue& arr, std::string_view id, std::string_view key = "id") {
  for (JsonValue& e : arr.MutableItems()) {
    if (e.Get(key).AsString() == id) return &e;
  }
  FAIL("no element " << id);
  return nullptr;
}

JsonValue C2Str(std::string_view s) { return JsonValue::String(s); }

using C2Edits = std::vector<std::pair<std::string, std::function<void(JsonValue&)>>>;

// The real export with `edits` applied in memory (several edits of one file run in order on one document).
std::unique_ptr<DataStore> C2LoadEdited(const C2Edits& edits, DataLoadReport& report) {
  std::map<std::string, JsonValue> docs;
  for (const auto& [file, edit] : edits) {
    if (docs.count(file) == 0) docs.emplace(file, C2Parse(test::ReadFile(test::DataDir() + "/" + file)));
    edit(docs.at(file));
  }
  std::map<std::string, std::string> texts;
  for (const auto& [file, doc] : docs) texts.emplace(file, WriteJson(doc));
  auto store = std::make_unique<DataStore>();
  store->LoadAll(
      [&](std::string_view name, std::string& out) {
        const auto it = texts.find(std::string(name));
        out = it != texts.end() ? it->second : test::ReadFile(test::DataDir() + "/" + std::string(name));
        return !out.empty();
      },
      report);
  return store;
}

std::unique_ptr<DataStore> C2Load(const C2Edits& edits) {
  DataLoadReport report;
  std::unique_ptr<DataStore> s = C2LoadEdited(edits, report);
  INFO(report.Summary(20));
  REQUIRE(report.Ok());
  return s;
}

bool C2Has(const std::vector<DataIssue>& issues, std::string_view file, std::string_view pathPart, std::string_view text) {
  for (const DataIssue& e : issues) {
    if (e.file == file && e.path.find(pathPart) != std::string::npos && e.message.find(text) != std::string::npos) return true;
  }
  return false;
}

// Replaces Chapter 2's dawnFlag (or removes Chapter 2's row) in monster_ai.json for single-vs-two-chapter fixtures.
void RemoveSecondChapter(C2Edits& e) {
  e.emplace_back("monster_ai.json", [](JsonValue& d) {
    JsonValue& arr = *C2At(d, {"port", "chapters"});
    JsonValue only = JsonValue::Array();
    only.Append(arr.MutableItems()[0]);
    C2At(d, {"port"})->Set("chapters", std::move(only));
  });
}

void SetSecondChapterDawn(C2Edits& e, std::string_view dawnFlag) {
  const std::string flag(dawnFlag);
  e.emplace_back("monster_ai.json", [flag](JsonValue& d) {
    C2At(d, {"port", "chapters"})->MutableItems()[1].Set("dawnFlag", C2Str(flag));
  });
}

const DataStore& OneChapterOnly() {
  static const std::unique_ptr<DataStore> store = [] {
    C2Edits e;
    RemoveSecondChapter(e);
    return C2Load(e);
  }();
  return *store;
}

// ---- rigs -------------------------------------------------------------------------------------------------------------

// MonsterSystem over a zone of `data` with a hero, statuses and quests; timers route to the monsters, kills to their
// respawn rules. No AI tick unless a test calls TickAI.
struct C2MonsterRig {
  C2MonsterRig(const DataStore& data, std::string_view zoneId, uint64_t seed, Vec2 heroPos)
      : h(seed, data),
        hero(std::make_unique<Hero>(data, ClassId::Warrior)),
        status(data.Classes().statusRules),
        zone(h.ctx),
        quests(data, h.events, h.bus),
        monsters(h.ctx) {
    SimSystems& s = h.ctx.sys;
    s.hero = hero.get();
    s.status = &status;
    s.zone = &zone;
    s.quests = &quests;
    s.monsters = &monsters;
    h.onTimer = [this](const Timer& t) {
      if (t.owner == TimerOwner::Monsters) monsters.OnTimer(t);
    };
    h.bus.Subscribe<MonsterKilledMsg>([this](const MonsterKilledMsg& m) { monsters.OnMonsterKilled(m); });
    h.session.currentMap = std::string(zoneId);
    ok = zone.EnterZone(zoneId, true, heroPos);
    hero->RecalcDerived(h.ctx.equip);
    hero->FillHpMana();
  }
  std::vector<const MonsterInstance*> AliveOf(std::string_view defId) const {
    std::vector<const MonsterInstance*> out;
    for (const MonsterInstance& m : monsters.All()) {
      if (m.IsAlive() && m.def.id == defId) out.push_back(&m);
    }
    return out;
  }
  std::vector<const MonsterInstance*> Entry(int32_t entry, bool aliveOnly = true) const {
    std::vector<const MonsterInstance*> out;
    for (const MonsterInstance& m : monsters.All()) {
      if (m.spawnEntry == entry && (!aliveOnly || m.IsAlive())) out.push_back(&m);
    }
    return out;
  }
  void Kill(EntityId id) {
    DamageFlags f;
    f.attacker = kHeroEntityId;
    f.source = KillSource::HeroBasic;
    monsters.ApplyDamage(id, 1e9, f);
  }
  void KillEntry(int32_t entry) {
    std::vector<EntityId> ids;
    for (const MonsterInstance* m : Entry(entry)) ids.push_back(m->id);
    for (EntityId id : ids) Kill(id);
  }
  void SetFlags(std::vector<std::string> flags) {
    std::sort(flags.begin(), flags.end());
    h.session.worldFlags = std::move(flags);
  }
  test::SimHarness h;
  std::unique_ptr<Hero> hero;
  StatusEffectSystem status;
  ZoneRuntime zone;
  QuestSystem quests;
  MonsterSystem monsters;
  bool ok = false;
};

QuestProgress C2Record(const DataStore& d, const std::string& id, QuestStatus st) {
  const QuestDef* q = d.FindQuest(id);
  REQUIRE(q != nullptr);
  std::vector<int32_t> cur;
  for (const QuestObjectiveDef& o : q->objectives) cur.push_back(st == QuestStatus::Active ? 0 : o.required);
  return QuestProgress{id, st, cur};
}

std::unique_ptr<GameSim> C2Start(const DataStore& data, uint64_t seed) {
  auto sim = GameSim::Create(data, SimConfig{});
  REQUIRE(sim != nullptr);
  REQUIRE(sim->NewGame(ClassId::Warrior, Difficulty::Normal, seed));
  sim->Context().sys.story->FinishAllBeats();
  sim->Step();
  return sim;
}

void C2Steps(GameSim& sim, int n) {
  for (int i = 0; i < n; ++i) {
    sim.Step();
    sim.Context().sys.story->FinishAllBeats();
  }
}

int StepsFor(double ms) { return static_cast<int>(std::ceil(ms / kSimStepMs)) + 2; }

// ---- digests ----------------------------------------------------------------------------------------------------------

struct C2Fnv {
  uint64_t h = 0xcbf29ce484222325ull;
  void Bytes(const void* p, size_t n) {
    const auto* b = static_cast<const unsigned char*>(p);
    for (size_t i = 0; i < n; ++i) {
      h ^= b[i];
      h *= 0x100000001b3ull;
    }
  }
  void U64(uint64_t v) {
    unsigned char b[8];
    for (int i = 0; i < 8; ++i) b[i] = static_cast<unsigned char>(v >> (8 * i));
    Bytes(b, 8);
  }
  void D(double d) {
    uint64_t bits = 0;
    std::memcpy(&bits, &d, sizeof bits);
    U64(bits);
  }
  void V(Vec2 v) {
    D(v.x);
    D(v.y);
  }
  void S(std::string_view s) {
    U64(s.size());
    Bytes(s.data(), s.size());
  }
};

void C2Digest(C2Fnv& f, std::span<const Event> events) {
  for (const Event& e : events) {
    f.U64(e.index());
    if (const EvEntitySpawned* s = std::get_if<EvEntitySpawned>(&e)) {
      f.U64(s->id);
      f.U64(static_cast<uint64_t>(s->kind));
      f.S(s->defId);
      f.V(s->pos);
    } else if (const EvEntityDespawned* d = std::get_if<EvEntityDespawned>(&e)) {
      f.U64(d->id);
      f.U64(static_cast<uint64_t>(d->reason));
    } else if (const EvPlayAnim* a = std::get_if<EvPlayAnim>(&e)) {
      f.U64(a->entity);
      f.U64(static_cast<uint64_t>(a->action));
      f.D(a->startMs);
    } else if (const EvLog* l = std::get_if<EvLog>(&e)) {
      f.S(l->text.key);
    }
  }
}

// The Chapter 1 zone's hand-authored sub-dungeon (the Pit; read from the data, never spelled).
const SubDungeonDef& C2Pit() {
  for (const SubDungeonDef& sd : test::RealData().World().subDungeons) {
    if (sd.hasMap && sd.parentZone == test::ch1::kZone) return sd;
  }
  FAIL("no hand-authored sub-dungeon under the Chapter 1 zone");
  return test::RealData().World().subDungeons.front();
}

// ---- the dormant fixture ([R4], unverified "a dormant line on a generated map") -----------------------------------------

// The Chapter 1 entry kDormantEntry hangs dormant in a line along +col (its five members on generator anchors).
void HangEntry(C2Edits& e, int32_t entry, bool line = true) {
  e.emplace_back("maps.json", [entry, line](JsonValue& d) {
    JsonValue& sp = C2At(d, {"maps", kCh1Zone, "spawns"})->MutableItems()[static_cast<size_t>(entry)];
    sp.Set("dormant", C2Parse(line ? R"({"wakeRange": 3, "line": {"dCol": 1, "dRow": 0}, "faceDeg": 180})"
                                   : R"({"wakeRange": 3, "faceDeg": 180})"));
  });
}

const DataStore& DormantData() {
  static const std::unique_ptr<DataStore> store = [] {
    C2Edits e;
    HangEntry(e, kDormantEntry);
    return C2Load(e);
  }();
  return *store;
}

}  // namespace

// =======================================================================================================================
// [R1] the chapter table and the sealed gates
// =======================================================================================================================

TEST_SUITE("data") {
  TEST_CASE("C2 R1: the shipped table holds Chapters 1 and 2 and their conditional gates; FindChapter reads sub-dungeons") {
    const DataStore& d = test::RealData();
    const MonsterAiDef& ai = d.Monsters().ai;
    REQUIRE(ai.chapters.size() == 5);  // Full 5-act campaign chapter rows (Ch1-Ch5)
    const ChapterDef& row = ai.chapters[0];
    // The values M7, the finale and the dawn read before the table existed (Chapter 1's pins do not move).
    CHECK(row.zone == test::ch1::kZone);
    CHECK(row.storyBossId == test::ch1::kStoryBoss);
    CHECK(row.storyBossNotAfterQuestTurnIn == test::ch1::kQuestM4);
    CHECK(row.chapterCompleteQuest == test::ch1::kQuestM5);
    CHECK(row.storyBossOncePerVisit);
    CHECK(row.storyBossFarmableAfterChapter);
    // The finale is the beat M5's turn-in plays (story.json), named by the row.
    bool finale = false;
    for (const StoryTriggerDef& t : d.Story().triggers) {
      finale = finale || (t.on == StoryTriggerOn::QuestTurnedIn && t.subjectId == row.chapterCompleteQuest &&
                          t.cutscene == row.chapterFinaleCutscene);
    }
    CHECK(finale);
    CHECK(row.dawnFlag == "rf_chapter_dawn");
    const ChapterDef& row2 = ai.chapters[1];
    CHECK(row2.zone == kCh2Zone);
    CHECK(row2.storyBossId == kCh2Boss);
    CHECK(row2.storyBossNotAfterQuestTurnIn == kCh2BossQuest);
    CHECK(row2.chapterCompleteQuest == kCh2Closing);
    CHECK(row2.chapterFinaleCutscene == kCh2Finale);
    CHECK(row2.dawnFlag == kCh2Dawn);
    CHECK(d.FindChapter(test::ch1::kZone) == &row);
    CHECK(d.FindChapter(kCh2Zone) == &row2);
    REQUIRE_FALSE(d.World().subDungeons.empty());
    for (const SubDungeonDef& sd : d.World().subDungeons) {
      CHECK(d.FindChapter(sd.id) == d.FindChapter(sd.parentZone));
    }
    CHECK(d.FindChapter("anvil_mountains") != nullptr);
    CHECK(d.FindChapter("scorching_desert") != nullptr);
    CHECK(d.FindChapter("abyss_rift") != nullptr);
    CHECK(d.FindChapter("no_such_zone") == nullptr);
    CHECK(ai.IsAnyStoryBoss(test::ch1::kStoryBoss));
    CHECK(ai.IsAnyStoryBoss(kCh2Boss));
    CHECK(ai.IsAnyStoryBoss("mountain_troll"));
    CHECK(ai.IsAnyStoryBoss("phoenix"));
    CHECK(ai.IsAnyStoryBoss("demon_lord"));
    // [R4] defaults: 16 tiles, 5 s (monster_ai.json port.dormantRespawn).
    CHECK(ai.dormantRespawnHeroFartherThan == 16);
    CHECK(ai.dormantRespawnRetryMs == 5000);
    // All four inter-chapter sealed gates carry conditional openWhen dawn flags (Ch1->Ch2->Ch3->Ch4->Ch5).
    const WorldConstants& wc = d.World().constants;
    REQUIRE(wc.sealedGates.size() == 4);
    CHECK(wc.sealedGates[0].exitTo == kCh2Zone);
    CHECK(wc.sealedGates[0].hasOpenWhen);
    CHECK(wc.sealedGates[1].exitTo == "anvil_mountains");
    CHECK(wc.sealedGates[1].hasOpenWhen);
    CHECK(wc.sealedGates[2].exitTo == "scorching_desert");
    CHECK(wc.sealedGates[2].hasOpenWhen);
    CHECK(wc.sealedGates[3].exitTo == "abyss_rift");
    CHECK(wc.sealedGates[3].hasOpenWhen);
    CHECK(wc.SealedGateTo(kCh2Zone) == &wc.sealedGates[0]);
    CHECK(wc.SealedGateTo(kCh1Zone) == nullptr);
  }

  TEST_CASE("C2 R1: a second chapter loads; the questArea fix and the boss wind-up floor read its row") {
    const DataStore& d = test::RealData();
    REQUIRE(d.Monsters().ai.chapters.size() == 5);
    const ChapterDef* ch2 = d.FindChapter(kCh2Zone);
    REQUIRE(ch2 != nullptr);
    CHECK(ch2->storyBossId == kCh2Boss);
    CHECK(ch2->dawnFlag == kCh2Dawn);
    CHECK(d.FindChapter(kCh1Zone)->storyBossId == test::ch1::kStoryBoss);
    CHECK(d.Monsters().ai.IsAnyStoryBoss(kCh2Boss));
    // Q4 per row: an off-centre boss questArea is re-centred on its boss spawn when the row exists, untouched when removed.
    TilePos bossTile{};
    for (const MapSpawnDef& sp : d.FindMap(kCh2Zone)->spawns) {
      if (sp.monsterId == kCh2Boss) bossTile = sp.pos;
    }
    REQUIRE(bossTile.col > 0);
    for (const bool withRow : {false, true}) {
      C2Edits e;
      if (!withRow) RemoveSecondChapter(e);
      e.emplace_back("quests.json", [](JsonValue& qd) {
        JsonValue* q = C2ById(*C2At(qd, {"quests"}), kCh2BossQuest);
        q->Set("questArea", C2Parse(R"({"col": 58, "row": 58, "radius": 10})"));
      });
      const std::unique_ptr<DataStore> loaded = C2Load(e);
      const QuestDef* q = loaded->FindQuest(kCh2BossQuest);
      REQUIRE(q != nullptr);
      REQUIRE(q->hasQuestArea);
      CHECK((q->questArea.col == bossTile.col && q->questArea.row == bossTile.row) == withRow);
    }
    // The wind-up floor: a special of the second chapter's boss winding up < 700 ms is refused iff its row exists.
    for (const bool second : {false, true}) {
      C2Edits e;
      if (!second) RemoveSecondChapter(e);
      e.emplace_back("monsters.json", [](JsonValue& md) {
        C2At(md, {"defs", kCh2Boss, "abilities"})->MutableItems()[0].Set("windupMs", JsonValue::Number(600));
      });
      DataLoadReport report;
      C2LoadEdited(e, report);
      CHECK(C2Has(report.errors, "monsters.json", StrCat("defs.", kCh2Boss, ".abilities"), "winds up >= 700 ms") == second);
    }
  }

  TEST_CASE("C2 R1: the loader and Finalize refuse broken chapter rows and sealed gates") {
    const auto issues = [](C2Edits e) {
      DataLoadReport report;
      C2LoadEdited(e, report);
      return report;
    };
    const auto rowEdit = [](std::function<void(JsonValue&)> f) {
      C2Edits e;
      e.emplace_back("monster_ai.json", [f](JsonValue& d) { f(C2At(d, {"port", "chapters"})->MutableItems()[1]); });
      return e;
    };
    {  // a second row for the same zone
      C2Edits e;
      e.emplace_back("monster_ai.json", [](JsonValue& d) {
        JsonValue copy = C2At(d, {"port", "chapters"})->MutableItems()[0];
        C2At(d, {"port", "chapters"})->Append(std::move(copy));
      });
      CHECK(C2Has(issues(e).errors, "monster_ai.json", "chapters", "a second chapter row"));
    }
    {
      const std::string pit = C2Pit().id;
      const DataLoadReport r = issues(rowEdit([pit](JsonValue& row) { row.Set("zone", C2Str(pit)); }));
      CHECK(C2Has(r.errors, "monster_ai.json", "chapters[1].zone", "is a sub-dungeon"));
    }
    {
      const DataLoadReport r = issues(rowEdit([](JsonValue& row) {
        C2At(row, {"storyBoss"})->Set("monsterId", C2Str(test::ch1::kStoryBoss));
      }));
      CHECK(C2Has(r.errors, "monster_ai.json", "chapters[1].storyBoss.monsterId", "has no spawn entry of its own"));
    }
    {
      const DataLoadReport r = issues(rowEdit([](JsonValue& row) { row.Set("chapterCompleteQuest", C2Str(test::ch1::kQuestM5)); }));
      CHECK(C2Has(r.errors, "monster_ai.json", "chapters[1].chapterCompleteQuest", "is a quest of"));
    }
    {
      const DataLoadReport r = issues(rowEdit([](JsonValue& row) {
        C2At(row, {"storyBoss"})->Set("notAfterQuestTurnIn", C2Str(kCh2Closing));
      }));
      CHECK(C2Has(r.errors, "monster_ai.json", "chapters[1].storyBoss.notAfterQuestTurnIn", "no kill objective"));
    }
    {
      const DataLoadReport r = issues(rowEdit([](JsonValue& row) { row.Set("chapterFinaleCutscene", C2Str("fx_no_beat")); }));
      CHECK(C2Has(r.errors, "monster_ai.json", "chapters[1].chapterFinaleCutscene", "unknown cutscene"));
    }
    {  // a dawn flag no quest sets: a warning (it never dawns), the data loads
      const DataLoadReport r = issues(rowEdit([](JsonValue& row) { row.Set("dawnFlag", C2Str("fx_never_set")); }));
      CHECK(r.Ok());
      CHECK(C2Has(r.warnings, "monster_ai.json", "chapters[1].dawnFlag", "no quest sets flag"));
    }
    // Gates.
    const auto gateEdit = [](std::string_view json) {
      C2Edits e;
      const std::string text(json);
      e.emplace_back("world_constants.json", [text](JsonValue& d) {
        JsonValue list = JsonValue::Array();
        list.Append(C2Parse(text));
        d.Set("sealedGates", std::move(list));
      });
      return e;
    };
    CHECK(C2Has(issues(gateEdit(R"({"exitTo": "no_zone", "messageKey": "zone.exit.sealedChapter2"})")).errors,
                "world_constants.json", "sealedGates[0].exitTo", "unknown map"));
    CHECK(C2Has(issues(gateEdit(R"({"exitTo": "twilight_forest", "messageKey": "fx.no.key"})")).errors,
                "world_constants.json", "sealedGates[0].messageKey", "i18n key missing"));
    CHECK(C2Has(issues(gateEdit(R"({"exitTo": "twilight_forest", "messageKey": "zone.exit.sealedChapter2",
                                    "openWhen": {"quest": "fx_no_quest", "state": "turnedIn"}})")).errors,
                "world_constants.json", "sealedGates[0].openWhen", "unknown quest"));
    CHECK_FALSE(issues(gateEdit(R"({"exitTo": "twilight_forest", "messageKey": "zone.exit.sealedChapter2",
                                    "openWhen": {}})")).Ok());
    const DataLoadReport unset = issues(gateEdit(R"({"exitTo": "twilight_forest", "messageKey": "zone.exit.sealedChapter2",
                                                    "openWhen": {"flag": "fx_never_set"}})"));
    CHECK(unset.Ok());
    CHECK(C2Has(unset.warnings, "world_constants.json", "sealedGates[0].openWhen", "no quest sets flag"));
    {  // two gates to one zone
      C2Edits e;
      e.emplace_back("world_constants.json", [](JsonValue& d) {
        JsonValue copy = C2At(d, {"sealedGates"})->MutableItems()[0];
        C2At(d, {"sealedGates"})->Append(std::move(copy));
      });
      CHECK(C2Has(issues(e).errors, "world_constants.json", "sealedGates", "a second sealed gate"));
    }
  }
}

TEST_SUITE("monsters") {
  TEST_CASE("C2 R1: M7 runs per chapter row - each zone's own story boss, quests and chapter completion") {
    const DataStore& d = test::RealData();
    // Chapter 2's zone: its boss stays absent before its main quest is triggered, and spawns as StoryBoss once active.
    {
      C2MonsterRig pre(d, kCh2Zone, 7, Vec2(5, 58));
      REQUIRE(pre.ok);
      pre.quests.Load({C2Record(d, test::ch1::kQuestM4, QuestStatus::TurnedIn)});
      pre.monsters.SpawnZonePopulation();
      CHECK(pre.AliveOf(kCh2Boss).empty());
      // Accepting Chapter 2's boss quest brings Volgan in once.
      pre.quests.Load({C2Record(d, test::ch1::kQuestM4, QuestStatus::TurnedIn),
                       C2Record(d, kCh2BossQuest, QuestStatus::Active)});
      CHECK(pre.monsters.SpawnStoryBossForQuests().size() == 1);
      std::vector<const MonsterInstance*> bosses = pre.AliveOf(kCh2Boss);
      REQUIRE(bosses.size() == 1);
      CHECK(bosses[0]->role == MonsterRole::StoryBoss);
      CHECK(bosses[0]->noRespawn);
      CHECK(pre.monsters.ZoneChapter() == d.FindChapter(kCh2Zone));
      // Its own quest turned in: gone; the chapter complete too: farmable again.
      C2MonsterRig after(d, kCh2Zone, 7, Vec2(5, 58));
      after.quests.Load({C2Record(d, kCh2BossQuest, QuestStatus::TurnedIn)});
      after.monsters.SpawnZonePopulation();
      CHECK(after.AliveOf(kCh2Boss).empty());
      C2MonsterRig done(d, kCh2Zone, 7, Vec2(5, 58));
      done.quests.Load({C2Record(d, kCh2BossQuest, QuestStatus::TurnedIn), C2Record(d, kCh2Closing, QuestStatus::TurnedIn)});
      done.monsters.SpawnZonePopulation();
      CHECK(done.AliveOf(kCh2Boss).size() == 1);
      // Before its quest, SpawnStoryBossForQuests does nothing; once active, it spawns the boss.
      C2MonsterRig back(d, kCh2Zone, 9, Vec2(5, 58));
      back.monsters.SpawnZonePopulation();
      CHECK(back.AliveOf(kCh2Boss).empty());
      CHECK(back.monsters.SpawnStoryBossForQuests().empty());
      back.quests.Load({C2Record(d, kCh2BossQuest, QuestStatus::Active)});
      CHECK(back.monsters.SpawnStoryBossForQuests().size() == 1);
    }
    // Chapter 1's zone keeps its own row: Chapter 2's quests do not unlock or block Valdras; his own quest gates him.
    {
      C2MonsterRig rig(d, kCh1Zone, 7, Vec2(15, 22));
      rig.quests.Load({C2Record(d, kCh2BossQuest, QuestStatus::TurnedIn),
                       C2Record(d, test::ch1::kQuestM4, QuestStatus::Active)});
      rig.monsters.SpawnZonePopulation();
      std::vector<const MonsterInstance*> v = rig.AliveOf(test::ch1::kStoryBoss);
      REQUIRE(v.size() == 1);
      CHECK(v[0]->role == MonsterRole::StoryBoss);
      C2MonsterRig blocked(d, kCh1Zone, 7, Vec2(15, 22));
      blocked.quests.Load({C2Record(d, test::ch1::kQuestM4, QuestStatus::TurnedIn)});
      blocked.monsters.SpawnZonePopulation();
      CHECK(blocked.AliveOf(test::ch1::kStoryBoss).empty());
    }
    // Without the Chapter 2 row, Volgan falls back to a regular spawn of its zone once his main quest is triggered.
    {
      C2MonsterRig rig(OneChapterOnly(), kCh2Zone, 7, Vec2(5, 58));
      rig.quests.Load({C2Record(OneChapterOnly(), kCh2BossQuest, QuestStatus::Active)});
      rig.monsters.SpawnZonePopulation();
      std::vector<const MonsterInstance*> a = rig.AliveOf(kCh2Boss);
      REQUIRE(a.size() == 1);
      CHECK(a[0]->role == MonsterRole::Regular);
      CHECK(rig.monsters.ZoneChapter() == nullptr);
    }
  }
}

TEST_SUITE("world") {
  TEST_CASE("C2 R1: a sealed gate opens by its openWhen, whatever milestone1 says; milestone1 seals nothing") {
    // The gate opens on a flag a Chapter 1 quest sets (the content switch's rf_chapter_dawn, renamed for the fixture).
    C2Edits e;
    e.emplace_back("world_constants.json", [](JsonValue& d) {
      C2At(d, {"sealedGates"})->MutableItems()[0].Set("openWhen", C2Parse(StrCat(R"({"flag": ")", kFxGate, R"("})")));
    });
    e.emplace_back("quests.json", [](JsonValue& d) {
      JsonValue& q = *C2ById(*C2At(d, {"quests"}), test::ch1::kQuestM5);
      JsonValue flags = q.Get("setsFlags");
      flags.Append(C2Str(kFxGate));
      q.Set("setsFlags", std::move(flags));
    });
    const std::unique_ptr<DataStore> d = C2Load(e);
    for (const bool milestone1 : {true, false}) {
      INFO("milestone1 " << milestone1);
      test::SimHarness h(5, *d);
      h.config.milestone1 = milestone1;
      Hero hero(*d, ClassId::Warrior);
      ZoneRuntime zone(h.ctx);
      h.ctx.sys.hero = &hero;
      h.ctx.sys.zone = &zone;
      h.session.currentMap = kCh1Zone;
      REQUIRE(zone.EnterZone(kCh1Zone, false, {}));
      REQUIRE(zone.Exits().size() == 1);
      CHECK(zone.Exits()[0].gate == 0);
      CHECK(zone.Exits()[0].sealed);
      CHECK(zone.RefreshExitSeals() == 0);
      h.session.worldFlags = {kFxGate};
      CHECK(zone.RefreshExitSeals() == 1);
      CHECK_FALSE(zone.Exits()[0].sealed);
      h.session.worldFlags.clear();
      zone.Tick();  // the tick re-reads the gate (a flag can only be set in play; a test may clear it)
      CHECK(zone.Exits()[0].sealed);
    }
    // The shipped gate opens on rf_chapter_dawn regardless of milestone1; without it, it stays closed; no gates -> open.
    for (const bool milestone1 : {true, false}) {
      test::SimHarness h(5, test::RealData());
      h.config.milestone1 = milestone1;
      Hero hero(test::RealData(), ClassId::Warrior);
      ZoneRuntime zone(h.ctx);
      h.ctx.sys.hero = &hero;
      h.ctx.sys.zone = &zone;
      REQUIRE(zone.EnterZone(kCh1Zone, false, {}));
      CHECK(zone.Exits()[0].sealed);
      h.session.worldFlags = {kFxGate, "rf_chapter_dawn"};  // sorted!
      CHECK(zone.RefreshExitSeals() == 1);
      CHECK_FALSE(zone.Exits()[0].sealed);
      test::SimHarness h2(5, test::GatesOpenData());
      h2.config.milestone1 = milestone1;
      Hero hero2(test::GatesOpenData(), ClassId::Warrior);
      ZoneRuntime zone2(h2.ctx);
      h2.ctx.sys.hero = &hero2;
      h2.ctx.sys.zone = &zone2;
      REQUIRE(zone2.EnterZone(kCh1Zone, false, {}));
      CHECK(zone2.Exits()[0].gate == -1);
      CHECK_FALSE(zone2.Exits()[0].sealed);
    }
    // A quest leaf opens it too (SealedGateClosed over WorldConditionHolds).
    SealedGateDef g;
    g.hasOpenWhen = true;
    g.openWhen.all.push_back(WorldConditionLeaf{WorldLeafKind::Flag, kFxGate, QuestGate::TurnedIn});
    std::vector<std::string> none, set = {kFxGate};
    CHECK(SealedGateClosed(g, WorldStateView{none, nullptr}));
    CHECK_FALSE(SealedGateClosed(g, WorldStateView{set, nullptr}));
    CHECK(SealedGateClosed(SealedGateDef{}, WorldStateView{set, nullptr}));
  }

  TEST_CASE("C2 R1: through the sim, the gate opens on the closing quest's turn-in and the exit then transitions") {
    C2Edits e;
    e.emplace_back("world_constants.json", [](JsonValue& d) {
      C2At(d, {"sealedGates"})->MutableItems()[0].Set("openWhen", C2Parse(R"({"flag": "rf_chapter_dawn"})"));
    });
    const std::unique_ptr<DataStore> d = C2Load(e);
    std::unique_ptr<GameSim> sim = C2Start(*d, 13);
    SimContext& ctx = sim->Context();
    REQUIRE(ctx.sys.zone->Exits()[0].sealed);
    ctx.session.worldFlags = {"rf_chapter_dawn"};  // as M5's turn-in sets it (setsFlags)
    sim->Step();
    CHECK_FALSE(ctx.sys.zone->Exits()[0].sealed);
    const Snapshot& snap = sim->View();
    bool marker = false;
    for (const WorldMarkerView& m : snap.markers) {
      if (m.kind == MarkerKind::Exit) marker = marker || !m.sealed;
    }
    CHECK(marker);
    const MapExitDef& ex = ctx.sys.zone->Exits()[0].def;
    ctx.sys.locomotion->Teleport(ex.pos.Center() + Vec2(-1.2, 0), TeleportReason::Debug);
    C2Steps(*sim, 3);
    CHECK(ctx.session.transitioning);
  }
}

// =======================================================================================================================
// [R7] the five theme names
// =======================================================================================================================

TEST_SUITE("data") {
  TEST_CASE("C2 R7: the five MapTheme names round-trip; mood rows load under them; the data's theme parents") {
    const std::pair<MapTheme, const char*> names[] = {{MapTheme::Hangwood, "hangwood"},
                                                      {MapTheme::HangwoodDawn, "hangwood_dawn"},
                                                      {MapTheme::GallowsOak, "gallows_oak"},
                                                      {MapTheme::Barrow, "barrow"},
                                                      {MapTheme::BarrowCleansed, "barrow_cleansed"}};
    for (const auto& [t, name] : names) {
      CHECK(EnumName(t) == std::string_view(name));
      MapTheme parsed = MapTheme::Plains;
      CHECK(ParseEnum(name, parsed));
      CHECK(parsed == t);
    }
    // Appended: Chapter 1's spellings keep their indices (tables index by them).
    CHECK(static_cast<int>(MapTheme::PitCleansed) == 9);
    CHECK(static_cast<int>(MapTheme::Hangwood) == 10);
    CHECK(EnumCount<MapTheme>() == 15);
    // A mood row under each new name loads (zone_moods.json is the content lane's; the fixture copies the march's).
    C2Edits e;
    e.emplace_back("zone_moods.json", [&names](JsonValue& d) {
      const JsonValue march = C2At(d, {"moods", "march"})[0];
      for (const auto& [t, name] : names) C2At(d, {"moods"})->Set(name, march);
      C2At(d, {"themeByZone"})->Set(kCh2Zone, C2Str("hangwood"));
    });
    const std::unique_ptr<DataStore> d = C2Load(e);
    for (const auto& [t, name] : names) CHECK(d->World().moods.moods[static_cast<size_t>(t)].defined);
    MapTheme zoneTheme = MapTheme::Plains;
    CHECK(d->World().moods.ThemeFor(kCh2Zone, zoneTheme));
    CHECK(zoneTheme == MapTheme::Hangwood);
    // terrain_styles.json themeParents (raw table, read by UE): hangwood -> march, barrow -> hangwood, pit -> march.
    const JsonValue* styles = test::RealData().RawTable("terrain_styles.json");
    REQUIRE(styles != nullptr);
    const JsonValue& parents = styles->Get("themeParents");
    CHECK(parents.Get("hangwood").AsString() == "march");
    CHECK(parents.Get("barrow").AsString() == "hangwood");
    CHECK(parents.Get("pit").AsString() == "march");
  }
}

// =======================================================================================================================
// [R6] a base tether
// =======================================================================================================================

namespace {

// Valdras with a base tether (`json`); his phase rows stay: row 1 has its own leash (radius 3), row 2 none.
std::unique_ptr<DataStore> TetheredBoss(std::string_view json) {
  C2Edits e;
  const std::string text(json);
  e.emplace_back("monsters.json", [text](JsonValue& d) { C2At(d, {"defs", test::ch1::kStoryBoss})->Set("tether", C2Parse(text)); });
  return C2Load(e);
}

}  // namespace

TEST_SUITE("data") {
  TEST_CASE("C2 R6: tether loads ({centre?, radius}); bad shapes are refused; it binds the fight") {
    const std::unique_ptr<DataStore> d = TetheredBoss(R"({"radius": 1.5})");
    const MonsterDef* v = d->FindMonster(test::ch1::kStoryBoss);
    REQUIRE(v != nullptr);
    CHECK(v->tether.present);
    CHECK_FALSE(v->tether.hasCentre);
    CHECK(v->tether.radius == 1.5);
    CHECK(PhaseTableBindsFight(*v));
    const std::unique_ptr<DataStore> c = TetheredBoss(R"({"centre": {"col": 16, "row": 96}, "radius": 2})");
    const MonsterDef* vc = c->FindMonster(test::ch1::kStoryBoss);
    CHECK(vc->tether.hasCentre);
    CHECK(vc->tether.centre == TilePos{16, 96});
    // PhaseFightReach counts it like a row: |centre - home| + radius + slack (when larger than the rows').
    MonsterDef plain = *vc;
    plain.phases.clear();
    const TilePos home{15, 95};
    CHECK(PhaseFightReach(plain, home, 1.2) == doctest::Approx(std::sqrt(2.0) + 2 + kTetherSlackTiles));
    MonsterDef none = plain;
    none.tether = PhaseLeashDef{};
    CHECK_FALSE(PhaseTableBindsFight(none));
    for (const char* bad : {R"({"radius": 0})", R"({"radius": 31})", R"({"radius": 2, "length": 3})"}) {
      INFO(bad);
      C2Edits e;
      const std::string text(bad);
      e.emplace_back("monsters.json", [text](JsonValue& md) { C2At(md, {"defs", test::ch1::kStoryBoss})->Set("tether", C2Parse(text)); });
      DataLoadReport report;
      C2LoadEdited(e, report);
      CHECK_FALSE(report.Ok());
    }
  }
}

TEST_SUITE("monsters") {
  TEST_CASE("C2 R6: the base tether holds in phase 0 from the first moment; a row's leash replaces it; no leash snaps it") {
    // (A centre-less tether is centred on the authored spawn tile, and the monster stands there: it never starts outside.)
    const std::unique_ptr<DataStore> d = TetheredBoss(R"({"radius": 1.5})");
    std::unique_ptr<GameSim> sim = C2Start(*d, 19);
    SimContext& ctx = sim->Context();
    ctx.sys.quests->Load({C2Record(*d, test::ch1::kQuestM4, QuestStatus::Active)});
    ctx.sys.monsters->SpawnStoryBossForQuests();
    const EntityId boss = ctx.sys.monsters->NearestAliveOfDef(test::ch1::kStoryBoss, ctx.sys.hero->Position());
    REQUIRE(boss != kNoEntity);
    const MonsterInstance* m = ctx.sys.monsters->Find(boss);
    REQUIRE(m != nullptr);
    CHECK(m->phase == 0);
    CHECK(m->hasTether);
    CHECK(m->tetherRadius == 1.5);
    CHECK(m->tetherCentre == m->homeTile.Center());
    const Vec2 home = m->homeTile.Center();
    // It spawned inside its tether (on its anchor: no placement jitter for a tethered monster).
    CHECK(m->pos == home);
    // The hero 5 tiles off his home (inside his aggro range, outside the tether + his reach): he walks to the edge and
    // waits there; he never leaves radius + slack.
    ctx.sys.locomotion->Teleport(home + Vec2(5, 0), TeleportReason::Debug);
    double farthest = 0;
    for (int i = 0; i < 360; ++i) {
      C2Steps(*sim, 1);
      m = ctx.sys.monsters->Find(boss);
      REQUIRE(m != nullptr);
      farthest = (std::max)(farthest, Dist(m->pos, home));
    }
    CHECK(m->IsAggro());
    CHECK(farthest > 0.5);  // he came toward the hero
    CHECK(farthest <= 1.5 + kTetherSlackTiles + 1e-9);
    // The snapshot carries it (UE draws the chain from it).
    const MonsterView* view = nullptr;
    for (const MonsterView& v : sim->View().monsters) {
      if (v.id == boss) view = &v;
    }
    REQUIRE(view != nullptr);
    CHECK(view->hasTether);
    CHECK(view->tetherRadius == 1.5);
    CHECK(view->tetherCentre == home);
    // A bound fight: the M1 leash is measured from home over the tether's reach (never shorter than leashRange).
    CHECK(MonsterLeashCentre(*m) == home);
    // Row 1 (below 65 %, its own leash of 3) replaces the base tether; row 2 (no leash) has none: the chain snaps.
    DamageFlags f;
    f.attacker = kHeroEntityId;
    f.source = KillSource::HeroBasic;
    ctx.sys.monsters->ApplyDamage(boss, m->maxHp * 0.40, f);
    C2Steps(*sim, 2);
    m = ctx.sys.monsters->Find(boss);
    REQUIRE(m->phase == 1);
    CHECK(m->hasTether);
    CHECK(m->tetherRadius == 3);
    ctx.sys.monsters->ApplyDamage(boss, m->maxHp * 0.40, f);
    C2Steps(*sim, 2);
    m = ctx.sys.monsters->Find(boss);
    REQUIRE(m->phase == 2);
    CHECK_FALSE(m->hasTether);
  }

  TEST_CASE("C2 R6: a monster without a tether is untouched (Chapter 1: no definition carries one)") {
    for (const MonsterDef& def : test::RealData().Monsters().defs) {
      INFO(def.id);
      if (def.id == "volgan" || def.id == "sub_rootbound") {
        CHECK(def.tether.present);
      } else {
        CHECK_FALSE(def.tether.present);
      }
    }
  }
}

// =======================================================================================================================
// [R4] dormant entries: the group respawn and variants
// =======================================================================================================================

TEST_SUITE("monsters") {
  TEST_CASE("C2 R4: a dormant entry respawns as one group, dormant, on its line, only with the hero > 16 tiles away") {
    const DataStore& d = DormantData();
    const MapSpawnDef& sp = d.FindMap(kCh1Zone)->spawns[kDormantEntry];
    REQUIRE(sp.dormant.present);
    const Vec2 anchor = sp.pos.Center();
    C2MonsterRig rig(d, kCh1Zone, 21, Vec2(15, 22));
    REQUIRE(rig.ok);
    rig.monsters.SpawnZonePopulation();
    std::vector<const MonsterInstance*> members = rig.Entry(kDormantEntry);
    REQUIRE(members.size() == static_cast<size_t>(sp.count));
    // Unverified (a dormant line on a generated map): every member stands on its line tile - the generator keeps the
    // line's tiles as anchors, so none falls back to the anchor.
    for (const MonsterInstance* m : members) {
      CHECK(m->dormant);
      CHECK(m->dormantEntry);
      CHECK(RoundToTile(m->pos) == DormantLineTile(sp, m->spawnMember));
    }
    std::vector<EntityId> firstIds;
    for (const MonsterInstance* m : members) firstIds.push_back(m->id);
    const double delay = d.Monsters().ai.respawnDelayMs;
    // One dies: nothing comes back alone, ever.
    rig.Kill(firstIds[0]);
    rig.h.Step(StepsFor(delay * 3));
    CHECK(rig.Entry(kDormantEntry).size() == members.size() - 1);
    CHECK(rig.h.timers.Empty());
    // The rest die with the hero standing 10 tiles off the anchor: no respawn while he stays (retried every 5 s).
    rig.hero->SetPosition(anchor + Vec2(0, 10));
    rig.KillEntry(kDormantEntry);
    REQUIRE(rig.Entry(kDormantEntry).empty());
    REQUIRE(rig.monsters.DormantEntryRespawnPending(kDormantEntry));
    rig.h.Step(StepsFor(delay + 3 * d.Monsters().ai.dormantRespawnRetryMs));
    CHECK(rig.Entry(kDormantEntry).empty());
    CHECK(rig.monsters.DormantEntryRespawnPending(kDormantEntry));
    // Exactly 16 tiles is not "more than 16": still nothing.
    rig.hero->SetPosition(anchor + Vec2(0, 16));
    rig.h.Step(StepsFor(d.Monsters().ai.dormantRespawnRetryMs));
    CHECK(rig.Entry(kDormantEntry).empty());
    // He walks away: within one retry the whole entry hangs again, together, dormant, on its line, facing as authored.
    rig.hero->SetPosition(anchor + Vec2(0, 17));
    rig.h.events.Clear();
    rig.h.Step(StepsFor(d.Monsters().ai.dormantRespawnRetryMs));
    std::vector<const MonsterInstance*> back = rig.Entry(kDormantEntry);
    REQUIRE(back.size() == members.size());
    for (const MonsterInstance* m : back) {
      CHECK(m->dormant);
      CHECK(m->dormantEntry);
      CHECK(m->dormantWakeRange == 3);
      CHECK(RoundToTile(m->pos) == DormantLineTile(sp, m->spawnMember));
      CHECK(m->heading.x == doctest::Approx(-1.0));
      CHECK(std::find(firstIds.begin(), firstIds.end(), m->id) == firstIds.end());
      CHECK(m->packId == back[0]->packId);  // one pack: it wakes as one again
    }
    CHECK(test::CountEvents<EvEntitySpawned>(rig.h.events) == members.size());
    CHECK_FALSE(rig.monsters.DormantEntryRespawnPending(kDormantEntry));
    // The snapshot says so (UE: no one-by-one rise to show).
    Snapshot snap;
    rig.monsters.FillSnapshot(snap);
    size_t marked = 0;
    for (const MonsterView& v : snap.monsters) marked += v.dormantEntry && v.dormant ? 1 : 0;
    CHECK(marked == members.size());
  }

  TEST_CASE("C2 R4: woken and fought, the respawned group still comes back only as a group; regular entries are unchanged") {
    const DataStore& d = DormantData();
    C2MonsterRig rig(d, kCh1Zone, 23, Vec2(15, 22));
    rig.monsters.SpawnZonePopulation();
    // A regular entry (entry 1): one member killed respawns alone after respawnDelayMs, as before.
    std::vector<const MonsterInstance*> regular = rig.Entry(1);
    REQUIRE_FALSE(regular.empty());
    CHECK_FALSE(regular[0]->dormantEntry);
    const size_t n = regular.size();
    rig.Kill(regular[0]->id);
    CHECK(rig.Entry(1).size() == n - 1);
    rig.h.Step(StepsFor(d.Monsters().ai.respawnDelayMs));
    CHECK(rig.Entry(1).size() == n);
    // The dormant entry twice over: kill, away, back; kill, away, back.
    for (int round = 0; round < 2; ++round) {
      INFO("round " << round);
      rig.KillEntry(kDormantEntry);
      rig.hero->SetPosition(Vec2(15, 22));  // far from (95,35)
      rig.h.Step(StepsFor(d.Monsters().ai.respawnDelayMs));
      CHECK(rig.Entry(kDormantEntry).size() == static_cast<size_t>(d.FindMap(kCh1Zone)->spawns[kDormantEntry].count));
    }
  }

  TEST_CASE("C2 R4 (b): a spawn variant drops the entry's dormant block - awake, placed as any spawn, respawning alone") {
    // Entry 0 (risen_footman x 8, its dawn variant gravegnawer x 8) hangs dormant in a line.
    C2Edits e;
    HangEntry(e, 0);
    const std::unique_ptr<DataStore> d = C2Load(e);
    const MapSpawnDef& sp = d->FindMap(kCh1Zone)->spawns[0];
    REQUIRE(sp.dormant.present);
    REQUIRE_FALSE(sp.variants.empty());
    {  // without the flag: dormant footmen on the line
      C2MonsterRig rig(*d, kCh1Zone, 25, Vec2(15, 22));
      rig.monsters.SpawnZonePopulation();
      for (const MonsterInstance* m : rig.Entry(0)) {
        CHECK(m->dormant);
        CHECK(m->def.id == sp.monsterId);
      }
    }
    {  // with it: the variant's gravegnawers stand awake, not on the line, and one killed respawns alone
      C2MonsterRig rig(*d, kCh1Zone, 25, Vec2(15, 22));
      rig.SetFlags({sp.variants[0].whenFlag});
      rig.monsters.SpawnZonePopulation();
      std::vector<const MonsterInstance*> ms = rig.Entry(0);
      REQUIRE(ms.size() == static_cast<size_t>(sp.variants[0].count));
      size_t onLine = 0;
      for (const MonsterInstance* m : ms) {
        CHECK_FALSE(m->dormant);
        CHECK_FALSE(m->dormantEntry);
        CHECK(m->def.id == sp.variants[0].monsterId);
        onLine += RoundToTile(m->pos) == DormantLineTile(sp, m->spawnMember) ? 1 : 0;
      }
      CHECK(onLine < ms.size());  // jittered placements, not the formation
      rig.Kill(ms[0]->id);
      rig.h.Step(StepsFor(d->Monsters().ai.respawnDelayMs));
      CHECK(rig.Entry(0).size() == ms.size());
    }
    {  // the flag set while the dormant entry lies dead: the group comes back as the variant, awake
      C2MonsterRig rig(*d, kCh1Zone, 25, Vec2(15, 22));
      rig.monsters.SpawnZonePopulation();
      rig.KillEntry(0);
      rig.SetFlags({sp.variants[0].whenFlag});
      rig.hero->SetPosition(Vec2(100, 100));  // out of sight of its anchor
      rig.h.Step(StepsFor(d->Monsters().ai.respawnDelayMs));
      std::vector<const MonsterInstance*> ms = rig.Entry(0);
      REQUIRE(ms.size() == static_cast<size_t>(sp.count));
      for (const MonsterInstance* m : ms) {
        CHECK_FALSE(m->dormant);
        CHECK(m->def.id == sp.variants[0].monsterId);
      }
    }
  }

  TEST_CASE("C2 R4: a dormant entry without a line comes back on the tiles its members first stood on") {
    C2Edits e;
    HangEntry(e, kDormantEntry, /*line=*/false);
    const std::unique_ptr<DataStore> d = C2Load(e);
    C2MonsterRig rig(*d, kCh1Zone, 27, Vec2(15, 22));
    rig.monsters.SpawnZonePopulation();
    std::map<int32_t, TilePos> first;
    for (const MonsterInstance* m : rig.Entry(kDormantEntry)) first[m->spawnMember] = RoundToTile(m->pos);
    REQUIRE_FALSE(first.empty());
    rig.KillEntry(kDormantEntry);
    rig.h.Step(StepsFor(d->Monsters().ai.respawnDelayMs));
    std::vector<const MonsterInstance*> back = rig.Entry(kDormantEntry);
    REQUIRE(back.size() == first.size());
    for (const MonsterInstance* m : back) {
      CHECK(m->dormant);
      CHECK(RoundToTile(m->pos) == first[m->spawnMember]);
    }
  }

  TEST_CASE("C2 R4 replay: a seeded run - the hung entry woken, killed, re-hung out of sight - replays the same log") {
    const auto run = [](uint64_t seed) {
      const DataStore& d = DormantData();
      std::unique_ptr<GameSim> sim = C2Start(d, seed);
      SimContext& ctx = sim->Context();
      const MapSpawnDef& sp = d.FindMap(kCh1Zone)->spawns[kDormantEntry];
      // Walk into the wake range: the line wakes as one and comes at the hero.
      ctx.sys.locomotion->Teleport(sp.pos.Center() + Vec2(0, 2.5), TeleportReason::Debug);
      C2Steps(*sim, 120);
      int awake = 0;
      for (const MonsterInstance& m : ctx.sys.monsters->All()) {
        awake += m.spawnEntry == kDormantEntry && m.IsAlive() && !m.dormant ? 1 : 0;
      }
      CHECK(awake == sp.count);
      DamageFlags f;
      f.attacker = kHeroEntityId;
      f.source = KillSource::HeroBasic;
      for (const MonsterInstance& m : ctx.sys.monsters->All()) {
        if (m.spawnEntry == kDormantEntry && m.IsAlive()) ctx.sys.monsters->ApplyDamage(m.id, 1e9, f);
      }
      C2Steps(*sim, StepsFor(d.Monsters().ai.respawnDelayMs));
      ctx.sys.locomotion->Teleport(Vec2(15, 22), TeleportReason::Debug);
      C2Steps(*sim, StepsFor(d.Monsters().ai.dormantRespawnRetryMs));
      int hung = 0;
      for (const MonsterInstance& m : ctx.sys.monsters->All()) {
        hung += m.spawnEntry == kDormantEntry && m.IsAlive() && m.dormant ? 1 : 0;
      }
      CHECK(hung == sp.count);
      C2Fnv fnv;
      C2Digest(fnv, sim->Events());
      for (const MonsterInstance& m : ctx.sys.monsters->All()) {
        fnv.U64(m.id);
        fnv.V(m.pos);
        fnv.U64(m.dormant ? 1 : 0);
      }
      for (const RngState& st : ctx.rng.GetStates()) {
        for (uint32_t w : st.s) fnv.U64(w);
      }
      return fnv.h;
    };
    const uint64_t a = run(41), b = run(41), c = run(42);
    CHECK(a == b);
    CHECK(a != c);
    MESSAGE("C2 R4 replay digest (seed 41): " << a);
    // Pinned on GCC and Clang (re-pin with the value the message prints when the event order changes on purpose).
    // Phase B3 playtest fix: re-pinned because chapter story bosses no longer spawn before their main quest is triggered.
    CHECK(a == 10158501128888670946ull);
  }
}

// =======================================================================================================================
// [R5] set-piece conditions
// =======================================================================================================================

TEST_SUITE("data") {
  TEST_CASE("C2 R5: set_pieces.json `when` loads (flags only); bad shapes are refused; unset flags warn; shown by flags") {
    const auto withWhen = [](std::string_view json) {
      C2Edits e;
      const std::string text(json);
      e.emplace_back("set_pieces.json", [text](JsonValue& d) {
        C2At(d, {"zones", kCh1Zone, "pieces"})->MutableItems()[0].Set("when", C2Parse(text));
      });
      return e;
    };
    {
      const std::unique_ptr<DataStore> d = C2Load(withWhen(R"({"flag": "rf_chapter_dawn", "notFlag": "rf_hungerbell_silenced"})"));
      const SetPieceZoneDef* z = d->SetPieces().ForZone(kCh1Zone);
      REQUIRE(z != nullptr);
      const SetPieceDef& p = z->pieces[0];
      CHECK(p.hasWhen);
      CHECK(p.whenFlag == "rf_chapter_dawn");
      CHECK(p.whenNotFlag == "rf_hungerbell_silenced");
      std::vector<std::string> none, dawn = {"rf_chapter_dawn"}, both = {"rf_chapter_dawn", "rf_hungerbell_silenced"};
      CHECK_FALSE(SetPieceShownNow(p, none));
      CHECK(SetPieceShownNow(p, dawn));
      CHECK_FALSE(SetPieceShownNow(p, both));
      // Every other piece (no `when`) always stands.
      CHECK(SetPieceShownNow(z->pieces[1], none));
      CHECK_FALSE(z->pieces[1].hasWhen);
    }
    for (const char* bad : {R"({})", R"({"flag": ""})", R"({"flag": "a", "notFlag": "a"})", R"({"quest": "q"})", R"("x")"}) {
      INFO(bad);
      DataLoadReport report;
      C2LoadEdited(withWhen(bad), report);
      CHECK_FALSE(report.Ok());
    }
    DataLoadReport report;
    C2LoadEdited(withWhen(R"({"notFlag": "fx_never_set"})"), report);
    CHECK(report.Ok());
    CHECK(C2Has(report.warnings, "set_pieces.json", ".when", "no quest sets flag 'fx_never_set'"));
    // The shipped table authors none (Chapter 1's pieces keep their bytes).
    for (const SetPieceZoneDef& z : test::RealData().SetPieces().zones) {
      for (const SetPieceDef& p : z.pieces) CHECK_FALSE(p.hasWhen);
    }
  }
}

// =======================================================================================================================
// chapter2.md 20 "still unverified" (core behaviour)
// =======================================================================================================================

TEST_SUITE("world") {
  TEST_CASE("C2 unverified: `at` on six entries of a generated map - the map does not move, each pack stands at its `at`") {
    const DataStore& real = test::RealData();
    const MapDef& map = *real.FindMap(kCh1Zone);
    const ZoneGrid grid = BuildZoneGrid(real, map);
    // For six entries without `at`, the nearest walkable tile 3-6 tiles off the generator anchor, outside the camps.
    std::vector<std::pair<size_t, TilePos>> moves;
    for (size_t i = 0; i < map.spawns.size() && moves.size() < 6; ++i) {
      const MapSpawnDef& sp = map.spawns[i];
      if (sp.hasGeneratorAnchor || sp.monsterId == test::ch1::kStoryBoss) continue;
      bool found = false;
      for (int32_t r = 3; r <= 6 && !found; ++r) {
        for (const TilePos off : {TilePos{r, 0}, TilePos{-r, 0}, TilePos{0, r}, TilePos{0, -r}}) {
          const TilePos t{sp.pos.col + off.col, sp.pos.row + off.row};
          bool inCamp = false;
          for (const MapCampDef& c : map.camps) inCamp = inCamp || Dist(t.Center(), c.pos.Center()) < map.safeZoneRadiusEffective + 2;
          if (grid.Walkable(t.col, t.row) && !inCamp) {
            moves.emplace_back(i, t);
            found = true;
            break;
          }
        }
      }
    }
    REQUIRE(moves.size() == 6);
    C2Edits e;
    e.emplace_back("maps.json", [moves](JsonValue& d) {
      for (const auto& [i, t] : moves) {
        JsonValue at = JsonValue::Object();
        at.Set("col", JsonValue::Integer(t.col));
        at.Set("row", JsonValue::Integer(t.row));
        C2At(d, {"maps", kCh1Zone, "spawns"})->MutableItems()[i].Set("at", std::move(at));
      }
    });
    const std::unique_ptr<DataStore> d = C2Load(e);
    const ZoneGrid moved = BuildZoneGrid(*d, *d->FindMap(kCh1Zone));
    CHECK(moved.Tiles() == grid.Tiles());
    CHECK(moved.Walk() == grid.Walk());
    C2MonsterRig rig(*d, kCh1Zone, 31, Vec2(15, 22));
    rig.monsters.SpawnZonePopulation();
    const int32_t jitter = d->Monsters().ai.spawnJitter;
    for (const auto& [i, t] : moves) {
      INFO("entry " << i);
      const std::vector<const MonsterInstance*> ms = rig.Entry(static_cast<int32_t>(i));
      REQUIRE_FALSE(ms.empty());
      for (const MonsterInstance* m : ms) {
        const TilePos at = RoundToTile(m->pos);
        CHECK(std::abs(at.col - t.col) <= jitter);
        CHECK(std::abs(at.row - t.row) <= jitter);
        CHECK(m->homeTile == t);
      }
    }
  }

  TEST_CASE("C2 unverified: a guard entry that is itself dormant with a line (the Pit's) - formation, the guardian's pack") {
    const DataStore& d = test::RealData();
    const SubDungeonDef* sd = &C2Pit();
    REQUIRE(sd != nullptr);
    REQUIRE(sd->hasMap);
    int32_t guard = -1;
    for (size_t i = 0; i < sd->map.spawns.size(); ++i) {
      if (sd->map.spawns[i].guard) guard = static_cast<int32_t>(i);
    }
    REQUIRE(guard >= 0);
    const MapSpawnDef& sp = sd->map.spawns[static_cast<size_t>(guard)];
    REQUIRE(sp.dormant.present);
    REQUIRE(sp.dormant.hasLine);
    C2MonsterRig rig(d, sd->id, 33, sd->playerStart.Center());
    REQUIRE(rig.ok);
    rig.monsters.SpawnZonePopulation();
    rig.monsters.SpawnMiniBoss();
    const std::vector<const MonsterInstance*> members = rig.Entry(guard);
    REQUIRE(members.size() == static_cast<size_t>(sp.count));
    const std::vector<const MonsterInstance*> boss = rig.AliveOf(sd->miniBossId);
    REQUIRE(boss.size() == 1);
    for (const MonsterInstance* m : members) {
      CHECK(m->dormant);
      CHECK(RoundToTile(m->pos) == DormantLineTile(sp, m->spawnMember));
      CHECK(m->packId == boss[0]->packId);
      CHECK(m->noRespawn);  // a sub-dungeon: nothing respawns, the group respawn included
    }
    // A hit on the guardian alarms his pack: the line wakes at its next step.
    DamageFlags f;
    f.attacker = kHeroEntityId;
    f.source = KillSource::HeroBasic;
    rig.monsters.ApplyDamage(boss[0]->id, 1, f);
    rig.h.Step();
    rig.monsters.TickAI(kSimStepMs);
    for (const MonsterInstance* m : rig.Entry(guard)) CHECK_FALSE(m->dormant);
    // Killed, the guard does not come back (no timer at all inside).
    rig.KillEntry(guard);
    CHECK_FALSE(rig.monsters.DormantEntryRespawnPending(guard));
  }

  TEST_CASE("C2 unverified: a ring with innerRadius on a mini-boss loads and spares the inner disc") {
    const std::string mini = test::RealData().Monsters().MiniBossFor(kCh1Zone)->monsterId;
    C2Edits e;
    e.emplace_back("monsters.json", [mini](JsonValue& d) {
      JsonValue& ability = C2At(d, {"defs", mini, "abilities"})->MutableItems()[2];
      ability.Set("kind", C2Str("ring"));
      ability.Set("shape", C2Parse(R"({"kind": "ring", "radius": 5, "innerRadius": 2})"));
    });
    const std::unique_ptr<DataStore> d = C2Load(e);
    const MonsterDef* m = d->FindMonster(mini);
    REQUIRE(m != nullptr);
    REQUIRE(m->isMiniBoss);
    const AbilityShapeDef& s = m->abilities[2].shape;
    CHECK(s.kind == AbilityShapeKind::Ring);
    CHECK(s.innerRadius == 2);
    const Vec2 o(50, 50), dir(1, 0);
    CHECK_FALSE(ShapeContains(s, o, dir, o, 0));             // the safe disc
    CHECK_FALSE(ShapeContains(s, o, dir, o + Vec2(1.5, 0), 0));
    CHECK(ShapeContains(s, o, dir, o + Vec2(3.5, 0), 0));    // the band
    CHECK_FALSE(ShapeContains(s, o, dir, o + Vec2(6, 0), 0));
    CHECK(ShapeReach(s) == 5);
  }

  TEST_CASE("C2 unverified: count-0 spawn variants - the entry stands empty, and its dead stay down once the flag is set") {
    C2Edits e;
    e.emplace_back("maps.json", [](JsonValue& d) {
      JsonValue& v = C2At(d, {"maps", kCh1Zone, "spawns"})->MutableItems()[0].FindMutable("variants")->MutableItems()[0];
      v.Set("count", JsonValue::Integer(0));
    });
    const std::unique_ptr<DataStore> d = C2Load(e);
    const MapSpawnDef& sp = d->FindMap(kCh1Zone)->spawns[0];
    REQUIRE(sp.variants[0].count == 0);
    {
      C2MonsterRig rig(*d, kCh1Zone, 35, Vec2(15, 22));
      rig.SetFlags({sp.variants[0].whenFlag});
      rig.monsters.SpawnZonePopulation();
      CHECK(rig.Entry(0, /*aliveOnly=*/false).empty());
    }
    {
      C2MonsterRig rig(*d, kCh1Zone, 35, Vec2(15, 22));
      rig.monsters.SpawnZonePopulation();
      REQUIRE(rig.Entry(0).size() == static_cast<size_t>(sp.count));
      rig.KillEntry(0);
      rig.SetFlags({sp.variants[0].whenFlag});
      rig.hero->SetPosition(Vec2(100, 100));  // out of sight of its anchor
      rig.h.Step(StepsFor(d->Monsters().ai.respawnDelayMs));
      CHECK(rig.Entry(0).empty());
    }
  }

  TEST_CASE("C2 unverified: a phase row with summons and no enterAction - no Roar, no root, the summons still stand up") {
    C2Edits e;
    e.emplace_back("monsters.json", [](JsonValue& d) {
      C2At(d, {"defs", test::ch1::kStoryBoss, "phases"})->MutableItems()[0].Remove("enterAction");
    });
    const std::unique_ptr<DataStore> d = C2Load(e);
    const MonsterPhaseDef& row = d->FindMonster(test::ch1::kStoryBoss)->phases[0];
    REQUIRE_FALSE(row.hasEnterAction);
    REQUIRE_FALSE(row.summons.empty());
    std::unique_ptr<GameSim> sim = C2Start(*d, 37);
    SimContext& ctx = sim->Context();
    ctx.sys.quests->Load({C2Record(*d, test::ch1::kQuestM4, QuestStatus::Active)});
    ctx.sys.monsters->SpawnStoryBossForQuests();
    const EntityId boss = ctx.sys.monsters->NearestAliveOfDef(test::ch1::kStoryBoss, ctx.sys.hero->Position());
    REQUIRE(boss != kNoEntity);
    ctx.sys.locomotion->Teleport(ctx.sys.monsters->Find(boss)->pos + Vec2(4, 0), TeleportReason::Debug);
    C2Steps(*sim, 2);
    size_t before = 0;
    for (const MonsterInstance& m : ctx.sys.monsters->All()) before += m.IsAlive() ? 1 : 0;
    DamageFlags f;
    f.attacker = kHeroEntityId;
    f.source = KillSource::HeroBasic;
    const double hit = ctx.sys.monsters->Find(boss)->maxHp * (1.0 - row.hpBelowPct / 100.0) + 10;
    ctx.sys.monsters->ApplyDamage(boss, hit, f);
    sim->Step();
    const MonsterInstance* m = ctx.sys.monsters->Find(boss);
    REQUIRE(m->phase == 1);
    CHECK(m->phaseActionUntilMs == 0);  // not rooted
    bool roar = false;
    for (const Event& ev : sim->Events()) {
      if (const EvPlayAnim* a = std::get_if<EvPlayAnim>(&ev); a != nullptr && a->entity == boss) {
        roar = roar || a->action == AnimAction::Roar;
      }
    }
    CHECK_FALSE(roar);
    double longest = 0;
    for (const PhaseSummonDef& s : row.summons) longest = (std::max)(longest, s.delayMs);
    C2Steps(*sim, StepsFor(longest + 500));
    size_t after = 0;
    for (const MonsterInstance& x : ctx.sys.monsters->All()) after += x.IsAlive() ? 1 : 0;
    CHECK(after > before);
  }

  TEST_CASE("C2 unverified: a cleansedFlag read by spawn variants and by a chapter's dawn (no setsFlags needed)") {
    const DataStore& real = test::RealData();
    const SubDungeonDef* pit = &C2Pit();
    REQUIRE(pit != nullptr);
    const std::string flag = pit->cleansedFlag;
    REQUIRE_FALSE(flag.empty());
    REQUIRE_FALSE(QuestsSettingFlag(real.Quests(), flag).empty());  // set by a cleanse, not by setsFlags
    const std::string other = real.FindMap(kCh1Zone)->spawns[2].monsterId;  // a regular of another entry
    C2Edits e;
    SetSecondChapterDawn(e, flag);  // a dawn read from a cleanse (Chapter 2: hw_barrow_cleansed)
    e.emplace_back("maps.json", [flag, other](JsonValue& d) {
      JsonValue& sp = C2At(d, {"maps", kCh1Zone, "spawns"})->MutableItems()[1];
      JsonValue list = JsonValue::Array();
      list.Append(C2Parse(StrCat(R"({"whenFlag": ")", flag, R"(", "monsterId": ")", other, R"(", "count": 2})")));
      sp.Set("variants", std::move(list));
    });
    DataLoadReport report;
    const std::unique_ptr<DataStore> d = C2LoadEdited(e, report);
    REQUIRE(report.Ok());
    CHECK_FALSE(C2Has(report.warnings, "monster_ai.json", "dawnFlag", "no quest sets flag"));
    CHECK_FALSE(C2Has(report.warnings, "maps.json", "spawns[1].variants", "no quest sets flag"));
    CHECK(d->FindChapter(kCh2Zone)->dawnFlag == flag);
    C2MonsterRig rig(*d, kCh1Zone, 39, Vec2(15, 22));
    rig.SetFlags({flag});
    rig.monsters.SpawnZonePopulation();
    const std::vector<const MonsterInstance*> ms = rig.Entry(1);
    REQUIRE(ms.size() == 2);
    for (const MonsterInstance* m : ms) CHECK(m->def.id == other);
  }

  TEST_CASE("C2 unverified: an onWall set piece on a generated zone places on its wall tile, its front to the floor") {
    const DataStore& real = test::RealData();
    const MapDef& map = *real.FindMap(kCh1Zone);
    const ZoneGrid grid = BuildZoneGrid(real, map);
    // A wall tile of the generated grid (the generator's, not the authored grid's: the exporter cannot see it, so
    // setpieces_test's per-zone check on the built grid is the guard) with a walkable 4-neighbour (+col), away from the
    // border.
    TilePos wall{-1, -1};
    for (int32_t r = 10; r < map.rows - 10 && wall.col < 0; ++r) {
      for (int32_t c = 10; c < map.cols - 10; ++c) {
        if (grid.Tile(c, r) == TileType::Wall && grid.Walkable(c + 1, r)) {
          wall = TilePos{c, r};
          break;
        }
      }
    }
    REQUIRE(wall.col >= 0);
    C2Edits e;
    e.emplace_back("set_pieces.json", [wall](JsonValue& d) {
      JsonValue piece = C2Parse(StrCat(R"({"id": "fx_c2_wall_lamp", "area": "fx", "gameId": "setpiece_pit_lamp",
        "fallbackIds": [], "variant": -1, "anchor": {"kind": "tile", "col": )", wall.col, R"(, "row": )", wall.row,
        R"(}, "offset": [0, 0], "ring": null, "facing": {"kind": "tile", "col": )", wall.col + 1, R"(, "row": )", wall.row,
        R"(}, "turnDeg": 0, "scale": 1, "partners": [], "effects": [], "emitters": [], "cues": [], "echoes": [],
        "echoTurnDeg": 0, "occluder": false, "walkOver": "a wall overlay", "yieldsToDefendTarget": false,
        "onWall": true, "note": ""})"));
      C2At(d, {"zones", kCh1Zone, "pieces"})->Append(std::move(piece));
    });
    DataLoadReport report;
    const std::unique_ptr<DataStore> d = C2LoadEdited(e, report);
    INFO(report.Summary(20));
    REQUIRE(report.Ok());
    const SetPieceZoneDef* z = d->SetPieces().ForZone(kCh1Zone);
    REQUIRE(z != nullptr);
    std::vector<SetPiecePlacement> out;
    ExpandSetPieces(*z, *d->FindMap(kCh1Zone), *d, SetPieceFrame{}, out);
    const SetPiecePlacement* p = nullptr;
    for (const SetPiecePlacement& x : out) {
      if (x.def->id == "fx_c2_wall_lamp") p = &x;
    }
    REQUIRE(p != nullptr);
    CHECK(p->def->onWall);
    CHECK(RoundToTile(p->pos) == wall);
    const Vec2 front = SetPieceFront(*p, SetPieceFrame{});
    CHECK(front.x == doctest::Approx(1.0));
    CHECK(front.y == doctest::Approx(0.0).epsilon(1e-9));
    // The generated grid keeps the wall: the overlay changes no walkability (the sim does not read set pieces).
    const ZoneGrid after = BuildZoneGrid(*d, *d->FindMap(kCh1Zone));
    CHECK(after.Tile(wall.col, wall.row) == TileType::Wall);
    CHECK_FALSE(after.Walkable(wall.col, wall.row));
    CHECK(after.Walkable(wall.col + 1, wall.row));
  }
}
