// Chapter 2 content pins (Docs/dark-remake/chapter2.md; package 4A step 1, the dry run, DECISIONS DR19): the generated
// twilight_forest map after the zone's one golden re-baseline (the Chapter 2 counterpart of DR4) and every tile the
// spec names, checked on the real generator's grid. The roster, quests and story are still the web's; the next 4A
// steps add their pins here (as content_ch1_test.cpp does for Chapter 1). The map baseline:
//   - the generator inputs kept (seed, theme, the 10 spawn tiles, three camps, playerStart, both exits, the field-NPC
//     tiles, the hidden area, the three story decorations, three of the four lore tiles, the mini-boss tile);
//   - the re-baseline: M5's explore landmark (19,64) removed and its questArea moved to the Barrow mouth (80,94); the
//     Root Barrow entrance (79,95); M1's Chantry spot (58,26) r10 -> the Lantern Row (42,27) r5 (the spec's (44,27)
//     failed the aggro rule below) and the Low Boughs spot r10 -> r4; M2's questArea (30,30) r15 -> (26,31) r17; S6's
//     questArea (40,88) -> (70,50); S8's fourth clue (30,90); lore_tf_03 (25,105) -> (97,59) (the spec's (96,58) is
//     under a camp blocker); three echoes (27,9) (57,28) (76,84).
// The golden fixture is CoreTests/golden/maps/twilight_forest.json (tilesSha b9e09c362391a2a5, decorSha
// 0083fde3063240d1, 11672 walkable; the web map was 69726f1529497960 / 2badccd8450f9f42 / 11668).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "TestUtil.h"
#include "WorldFixtures.h"
#include "abyss/data/DataStore.h"
#include "abyss/quests/QuestGuide.h"
#include "abyss/world/MapGen.h"
#include "abyss/world/Pathfinding.h"
#include "doctest/doctest.h"

using namespace abyss;

namespace {

constexpr char kZone[] = "twilight_forest";
constexpr TilePos kStart{3, 58};
constexpr TilePos kMill{18, 52};         // camp 1, the Hollow Mill (hub)
constexpr TilePos kCrowCarts{105, 100};  // camp 2
constexpr TilePos kDarkLantern{100, 62}; // camp 3
constexpr TilePos kDais{90, 90};         // the Gallows-Oak: the story boss's spawn tile
constexpr TilePos kOakTrunk{90, 87};     // setpiece_gallows_oak stands on this wall tile (onWall, §9.1)
constexpr TilePos kCantor{55, 30};       // the mini-boss tile (generator landmark, margin 5)
constexpr TilePos kDefend{40, 35};       // S7's defend target (Gret's Ladder)
constexpr TilePos kBarrow{79, 95};       // entrance_hw_barrow
constexpr TilePos kBarrowReturn{80, 96}; // the sub-dungeon's exit back to the surface (§9.2)

// The spec's own numbers (chapter2.md §4.0, §9.1, §10, §11): aggro of the mini-boss and the story boss, Volgan's bound
// fight reach max(8, 10 + 2.6), the dormant wake range, the Crow Carts' safe radius as the spec wants it (§3.1).
constexpr double kCantorAggro = 8;
constexpr double kVolganAggro = 9;
constexpr double kVolganReach = 12.6;
constexpr double kWakeRange = 2.5;
constexpr double kCrowCartsSafeSpec = 4;

double TileDist(TilePos a, TilePos b) { return std::hypot(static_cast<double>(a.col - b.col), static_cast<double>(a.row - b.row)); }

struct Named {
  const char* what;
  TilePos at;
};

// Every walkable tile chapter2.md names on the surface (§2, §5-6, §9-12, §14), as verified by the dry run.
const std::vector<Named>& NamedTiles() {
  static const std::vector<Named> kTiles = {
      {"camp 1 the Hollow Mill", kMill}, {"camp 2 the Crow Carts", kCrowCarts}, {"camp 3 the Dark Lantern", kDarkLantern},
      {"1 the Low Boughs", {25, 15}}, {"2 Mosswick (at)", {46, 48}}, {"3 the Sunk Wheel (at)", {22, 37}},
      {"4 the Middle Boughs (at)", {39, 22}}, {"5 the Lamp Line (at)", {70, 50}}, {"6 the Wolf Run", {30, 70}},
      {"7 Ashcoat's Den", {20, 95}}, {"8 the Kennel Ruins (at)", {78, 74}}, {"9 the Gallows-Oak dais", kDais},
      {"10 the Chain Watch (at)", {101, 77}},
      {"M1 the Low Boughs", {26, 10}}, {"M1 the Empty Graves", {10, 29}}, {"M1 the Lantern Row", {42, 27}},
      {"M2 questArea", {26, 31}}, {"M5 questArea", {80, 94}}, {"S1 questArea", {22, 94}}, {"S5 questArea", {84, 48}},
      {"S6 questArea", {70, 50}}, {"S8 questArea", {30, 40}},
      {"S3 gather", {12, 30}}, {"S5 gather", {86, 50}}, {"S7 defend target", kDefend},
      {"S8 clue lampole", {15, 60}}, {"S8 clue root", {20, 25}}, {"S8 clue stream", {50, 40}}, {"S8 the Still Spring", {30, 90}},
      {"S2 clue doorbar", {30, 60}}, {"S2 clue shoe", {36, 70}}, {"S2 clue shirt", {44, 76}}, {"S5 the Hollow Oak", {80, 44}},
      {"hunt Ashcoat", {22, 96}}, {"hunt Riftjaw", {48, 79}},
      {"the Cantor", kCantor},
      {"corpse seed 1", {52, 32}}, {"corpse seed 2", {53, 33}}, {"corpse seed 3", {54, 34}}, {"corpse seed 4", {55, 34}},
      {"corpse seed 5", {57, 33}}, {"corpse seed 6", {58, 32}},
      {"Volgan anchor A", {85, 91}}, {"Volgan anchor B", {91, 95}}, {"Volgan anchor C", {94, 87}},
      {"the Barrow mouth", kBarrow}, {"the Barrow return", kBarrowReturn},
      {"lore Writ", {50, 65}}, {"lore Scraped Stone", {109, 24}}, {"lore First Lamp", {97, 59}}, {"lore Moon Well shard", {80, 89}},
      {"echo 1", {27, 9}}, {"echo 2", {57, 28}}, {"echo 3", {76, 84}},
      {"hidden area", {110, 15}}, {"hidden lore", {112, 14}},
      {"deco the Lantern Row", {48, 28}}, {"deco the Dry Font", {72, 60}}, {"deco the First Stump", {15, 75}},
      {"Hedda's blind", {60, 50}}, {"Nora's shroud-yard", {35, 85}},
      // Entry 4's dormant line (§14, a later 4A step): six bundles from (39,22) north, one per row.
      {"line 4 (39,17)", {39, 17}}, {"line 4 (39,18)", {39, 18}}, {"line 4 (39,19)", {39, 19}},
      {"line 4 (39,20)", {39, 20}}, {"line 4 (39,21)", {39, 21}}, {"line 4 (39,22)", {39, 22}},
  };
  return kTiles;
}

bool Reached(const std::vector<uint8_t>& seen, const ZoneGrid& g, TilePos p) {
  return seen[static_cast<size_t>(p.row) * static_cast<size_t>(g.Cols()) + static_cast<size_t>(p.col)] != 0;
}

}  // namespace

TEST_SUITE("world") {
  using namespace abyss::test::world_fx;

  TEST_CASE("Chapter 2 re-baseline: twilight_forest golden facts, landmarks and RNG checkpoints (DR19)") {
    const DataStore& data = test::RealData();
    const MapDef* map = data.FindMap(kZone);
    REQUIRE(map != nullptr);
    CHECK(map->seed == 24690);
    CHECK(map->playerStart == kStart);
    REQUIRE(map->camps.size() == 3);
    CHECK(map->camps[0].pos == kMill);
    CHECK(map->camps[1].pos == kCrowCarts);
    CHECK(map->camps[2].pos == kDarkLantern);
    // 33 web landmarks: + 3 echoes, - M5's explore spot, + S8's fourth clue (a location and a clue landmark).
    REQUIRE(map->generatorAvoid.size() == 37);
    MapGenTrace trace;
    MapGenInput in;
    in.map = map;
    in.avoid = map->generatorAvoid;
    const ZoneGrid g = GenerateMap(data.World().mapGen, in, &trace);
    CHECK(trace.afterSecondary == 229505186);
    CHECK(trace.drawsSecondary == 13924);
    CHECK(trace.afterWalls == 730247195);
    CHECK(trace.drawsWalls == 27380);
    CHECK(trace.afterPaths == 337470857);
    CHECK(trace.drawsPaths == 31556);
    CHECK(trace.afterLakes == 421660356);
    CHECK(trace.drawsLakes == 31605);
    CHECK(trace.afterDecorations == 409502690);
    CHECK(trace.drawsDecorations == 42718);
    std::array<int32_t, 7> counts{};
    for (TileType t : g.Tiles()) ++counts[static_cast<size_t>(t)];
    CHECK(counts == std::array<int32_t, 7>{9625, 1759, 0, 111, 2542, 288, 75});
    CHECK(WorldWalkableCount(g) == 11672);
    CHECK(g.Decorations().size() == 1323);
    // The tiles the spec names as walls stay walls: the oak's trunk and the draft's rejected tiles (entry 10's
    // (108,74), the Cantor's fourth seed (56,34), the hunts' (48,80) and (46,94)), and the old line tile (38,20).
    for (const TilePos t : {kOakTrunk, TilePos{108, 74}, TilePos{56, 34}, TilePos{48, 80}, TilePos{46, 94}, TilePos{38, 20}}) {
      CAPTURE(t.col);
      CAPTURE(t.row);
      CHECK(g.Tile(t.col, t.row) == TileType::Wall);
    }
    // The re-baseline's own landmarks are open ground (the First Lamp's notes lie inside the Dark Lantern's camp;
    // the spec's (96,58) is camp ground under the corner torch and barrel on the built grid, so they moved to (97,59)).
    for (const TilePos t : {kBarrow, TilePos{80, 94}, TilePos{42, 27}, TilePos{26, 31}, TilePos{70, 50}, TilePos{30, 90},
                            TilePos{27, 9}, TilePos{57, 28}, TilePos{76, 84}}) {
      CAPTURE(t.col);
      CAPTURE(t.row);
      CHECK(g.Tile(t.col, t.row) == TileType::Grass);
    }
    CHECK(g.Tile(97, 59) == TileType::Camp);
  }

  TEST_CASE("Chapter 2 dry run: every tile the spec names is walkable and reached from the start on the built grid") {
    const DataStore& data = test::RealData();
    const MapDef& map = *data.FindMap(kZone);
    const ZoneGrid raw = BuildRawZoneGrid(data, map);
    const ZoneGrid g = BuildZoneGrid(data, map);  // + camp blockers and tall decorations (W5 / W11)
    const std::vector<uint8_t> seen = WorldReachable(g, map.playerStart);
    for (const Named& n : NamedTiles()) {
      const std::string what = n.what;
      CAPTURE(what);
      CHECK(raw.Walkable(n.at.col, n.at.row));
      CHECK(g.Walkable(n.at.col, n.at.row));
      CHECK(Reached(seen, g, n.at));
    }
    // Every spawn stands on reachable ground; `at` keeps the generator tile (stage H).
    for (const MapSpawnDef& s : map.spawns) {
      CAPTURE(s.pos.col);
      CAPTURE(s.pos.row);
      CHECK(Reached(seen, g, s.pos));
      CHECK(raw.Tile(SpawnGeneratorAnchor(s).col, SpawnGeneratorAnchor(s).row) != TileType::Wall);
    }
    // Every open tile a pack member can be placed on (the +-3 box, spawnJitter) is reached from the start, and so is every
    // gather spot of the zone's two gather objectives (q_spider_nest:0, q_pet_owl:0; the area holds two closed pockets).
    for (const MapSpawnDef& s : map.spawns) {
      for (int32_t dr = -3; dr <= 3; ++dr) {
        for (int32_t dc = -3; dc <= 3; ++dc) {
          const TilePos t{s.pos.col + dc, s.pos.row + dr};
          if (!g.Walkable(t.col, t.row)) continue;
          CAPTURE(t.col);
          CAPTURE(t.row);
          CHECK(Reached(seen, g, t));
        }
      }
    }
    for (const char* qid : {"q_spider_nest", "q_pet_owl"}) {
      const QuestDef* q = data.FindQuest(qid);
      REQUIRE(q != nullptr);
      const QuestObjectiveDef& o = q->objectives[0];
      const std::vector<TilePos> spots = ResolveGatherSpots(
          o.gatherArea, o.gatherCount, [&g](int32_t c, int32_t r) { return g.Walkable(c, r); }, std::string(qid) + ":0");
      CHECK(static_cast<int32_t>(spots.size()) == o.gatherCount);
      for (const TilePos t : spots) {
        CAPTURE(qid);
        CAPTURE(t.col);
        CAPTURE(t.row);
        CHECK(Reached(seen, g, t));
      }
    }
    // The route the bot walks (§2), leg by leg on the built grid: A* finds every leg.
    Pathfinder pf(g);
    const TilePos legs[] = {kStart,   kMill,    {26, 10}, {10, 29},     {42, 27}, kMill,    {22, 37},  {39, 22},
                            kMill,    kDefend,  kMill,    {30, 70},     {48, 79}, {35, 85}, {20, 95},  kMill,
                            {12, 30}, kCantor,  {50, 40}, {60, 50},     {70, 50}, kDarkLantern, {86, 50}, {101, 77},
                            kDais,    kDarkLantern, kBarrow, {78, 74},  {35, 85}, kMill};
    for (size_t i = 1; i < std::size(legs); ++i) {
      CAPTURE(i);
      std::vector<TilePos> path;
      CHECK(pf.FindPath(legs[i - 1].col, legs[i - 1].row, legs[i].col, legs[i].row, path));
      CHECK(WorldPathValid(g, legs[i - 1], path));
    }
  }

  TEST_CASE("Chapter 2 dry run: the arenas (the Gallows-Oak's dais, the Chantry) as the spec measures them") {
    const DataStore& data = test::RealData();
    const MapDef& map = *data.FindMap(kZone);
    const ZoneGrid raw = BuildRawZoneGrid(data, map);
    const ZoneGrid g = BuildZoneGrid(data, map);
    auto within = [&raw](TilePos c, double r, bool walls) {
      int32_t n = 0;
      for (int32_t row = 0; row < raw.Rows(); ++row) {
        for (int32_t col = 0; col < raw.Cols(); ++col) {
          if (TileDist({col, row}, c) <= r && raw.Walkable(col, row) != walls) ++n;
        }
      }
      return n;
    };
    // §9.1: 15 wall tiles within 8 of the dais, 6 within 6; the Chantry: 21 of the 149 tiles within 7 are wall.
    CHECK(within(kDais, 8, true) == 15);
    CHECK(within(kDais, 6, true) == 6);
    CHECK(within(kCantor, 7, true) == 21);
    CHECK(within(kCantor, 7, true) + within(kCantor, 7, false) == 149);
    // Every walkable tile within 10 of the dais (the eclipse ring's outer edge) is reached from the dais, raw and built.
    const std::vector<uint8_t> fromDaisRaw = WorldReachable(raw, kDais);
    const std::vector<uint8_t> fromDais = WorldReachable(g, kDais);
    for (int32_t row = 80; row <= 100; ++row) {
      for (int32_t col = 80; col <= 100; ++col) {
        if (TileDist({col, row}, kDais) > 10) continue;
        CAPTURE(col);
        CAPTURE(row);
        if (raw.Walkable(col, row)) CHECK(Reached(fromDaisRaw, raw, {col, row}));
        if (g.Walkable(col, row)) CHECK(Reached(fromDais, g, {col, row}));
      }
    }
    // Volgan's tether (5) and the hound anchors sit inside the ring's smallest radius (6); the Barrow mouth and its
    // return tile and echo 3 stand outside his aggro (§9.1, §12).
    for (const TilePos a : {TilePos{85, 91}, TilePos{91, 95}, TilePos{94, 87}}) CHECK(TileDist(a, kDais) <= 6);
    CHECK(TileDist(kBarrow, kDais) > kVolganAggro);
    CHECK(TileDist(kBarrow, kDais) == doctest::Approx(12.083).epsilon(1e-3));
    CHECK(TileDist(kBarrowReturn, kDais) > kVolganAggro);
    CHECK(TileDist({76, 84}, kDais) > kVolganAggro);
    CHECK(TileDist({57, 28}, kCantor) == doctest::Approx(2.828).epsilon(1e-3));
    // The packs that stand nearest the oak: none inside the 14-tile region (§9.1).
    CHECK(TileDist({101, 77}, kDais) > 14);
    CHECK(TileDist({78, 74}, kDais) > 14);
  }

  TEST_CASE("Chapter 2 dry run: keep-offs - packs off the camps, the start, the defend target, field NPCs and gathers") {
    const DataStore& data = test::RealData();
    const MapDef& map = *data.FindMap(kZone);
    const ZoneGrid raw = BuildRawZoneGrid(data, map);
    REQUIRE(map.spawns.size() == 10);
    REQUIRE(map.fieldNpcs.size() == 2);
    const TilePos gathers[] = {{12, 30}, {86, 50}};
    for (size_t i = 0; i < map.spawns.size(); ++i) {
      const MapSpawnDef& s = map.spawns[i];
      CAPTURE(i);
      for (const MapCampDef& c : map.camps) CHECK(TileDist(s.pos, c.pos) >= 12);
      CHECK(TileDist(s.pos, map.playerStart) >= 12);
      CHECK(TileDist(s.pos, kDefend) >= 11);
      for (const FieldNpcDef& n : map.fieldNpcs) CHECK(TileDist(s.pos, n.pos) >= 9);
      for (const TilePos gc : gathers) CHECK(TileDist(s.pos, gc) > 8);
      // DECISIONS DR17 (7): `at` is outside every camp's safe radius, and so is the whole placement box (spawnJitter 3):
      // every open tile a member can be placed on is at least 12 from each camp centre and from playerStart, Chapter 1's
      // bar (the spec's (14,40) and (97,74) reached 9.06 and 9.0). Volgan's own entry is checked in the arena case.
      for (const MapCampDef& c : map.camps) CHECK(TileDist(s.pos, c.pos) > map.safeZoneRadiusEffective);
      if (s.pos == kDais) continue;
      double nearest = 1e9;
      for (int32_t dr = -3; dr <= 3; ++dr) {
        for (int32_t dc = -3; dc <= 3; ++dc) {
          const TilePos t{s.pos.col + dc, s.pos.row + dr};
          if (!raw.Walkable(t.col, t.row)) continue;
          for (const MapCampDef& c : map.camps) nearest = std::min(nearest, TileDist(t, c.pos));
          nearest = std::min(nearest, TileDist(t, map.playerStart));
          for (const TilePos gc : gathers) CHECK(TileDist(t, gc) > 8);
          // No member of a regular pack is placed inside Volgan's bound fight.
          CHECK(TileDist(t, kDais) > kVolganReach);
        }
      }
      CHECK(nearest >= 12);
    }
    // No M1 explore circle reaches into the Cantor's aggro (§5 M1; the spec's (44,27) r5 ended 6.4 tiles from him).
    const QuestDef* m1 = data.FindQuest("q_explore_forest");
    REQUIRE(m1 != nullptr);
    REQUIRE(m1->objectives.size() == 3);
    auto at = [](const TileCircle& c) { return TilePos{c.col, c.row}; };
    CHECK(at(m1->objectives[0].location) == TilePos{26, 10});
    CHECK(m1->objectives[0].location.radius == 4);
    CHECK(at(m1->objectives[2].location) == TilePos{42, 27});
    CHECK(m1->objectives[2].location.radius == 5);
    for (const QuestObjectiveDef& o : m1->objectives) {
      CHECK(TileDist(at(o.location), kCantor) - o.location.radius >= kCantorAggro);
    }
    // The Low Boughs: the explore spot is 5.1 tiles north of the pack's anchor, so with r4 the anchor is outside the circle
    // (a jittered member can still stand inside it: the beat is the walk from the mill, which meets the pack first); the
    // first echo stands outside the dormant wake range of that tile.
    CHECK(TileDist({26, 10}, {25, 15}) == doctest::Approx(5.099).epsilon(1e-3));
    CHECK(TileDist({27, 9}, {25, 15}) > kWakeRange);
    // Camp keep-off against Volgan's bound fight (§9.1). The Mill and the Dark Lantern clear it with the zone radius;
    // the Crow Carts only with the spec's per-camp r4, which the core does not have (MapDef::safeZoneRadius is per map):
    // with the zone's 9 the circle starts 9.03 tiles from the dais. Handed to 4K as a request (DR19).
    CHECK(map.safeZoneRadiusEffective == 9);
    CHECK(TileDist(kMill, kDais) - map.safeZoneRadiusEffective > kVolganReach);
    CHECK(TileDist(kDarkLantern, kDais) - map.safeZoneRadiusEffective > kVolganReach);
    CHECK(TileDist(kCrowCarts, kDais) - kCrowCartsSafeSpec > kVolganReach);
    CHECK(TileDist(kCrowCarts, kDais) - map.safeZoneRadiusEffective < kVolganReach);
  }

  TEST_CASE("Chapter 2 live: the Barrow mouth is unsealed, both of the Wood's exits are conditionally gated") {
    const DataStore& data = test::RealData();
    const MapDef& map = *data.FindMap(kZone);
    REQUIRE(map.subDungeonEntrances.size() == 1);
    const SubDungeonEntranceDef& e = map.subDungeonEntrances[0];
    CHECK(e.id == "entrance_hw_barrow");
    CHECK(e.pos == kBarrow);
    CHECK(e.targetSubDungeon == "sub_hw_barrow");
    CHECK_FALSE(e.sealed);
    CHECK(data.World().FindEnterableSubDungeon("sub_hw_barrow") != nullptr);
    const WorldConstants& wc = data.World().constants;
    REQUIRE(wc.sealedGates.size() == 4);
    const SealedGateDef* ch2Gate = wc.SealedGateTo("twilight_forest");
    REQUIRE(ch2Gate != nullptr);
    CHECK(ch2Gate->hasOpenWhen);  // opens on rf_chapter_dawn
    const SealedGateDef* east = wc.SealedGateTo("anvil_mountains");
    REQUIRE(east != nullptr);
    CHECK(east->messageKey == "zone.exit.sealedChapter3");
    CHECK(east->hasOpenWhen);  // opens on hw_chapter_dawn
    const SealedGateDef* ch4Gate = wc.SealedGateTo("scorching_desert");
    REQUIRE(ch4Gate != nullptr);
    CHECK(ch4Gate->messageKey == "zone.exit.sealedChapter4");
    CHECK(ch4Gate->hasOpenWhen);  // opens on am_chapter_dawn
    const SealedGateDef* ch5Gate = wc.SealedGateTo("abyss_rift");
    REQUIRE(ch5Gate != nullptr);
    CHECK(ch5Gate->messageKey == "zone.exit.sealedChapter5");
    CHECK(ch5Gate->hasOpenWhen);  // opens on sd_chapter_dawn
    CHECK(data.Monsters().ai.chapters.size() == 5);
    REQUIRE(map.exits.size() == 2);
    CHECK(map.exits[1].targetMap == "anvil_mountains");
    CHECK(map.exits[1].pos == TilePos{119, 119});
  }
}  // TEST_SUITE
