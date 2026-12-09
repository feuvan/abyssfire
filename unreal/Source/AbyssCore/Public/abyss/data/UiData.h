// Presentation tables the core loads and validates for the UE module: UI theme, render-quality profiles, and the
// later-milestone Abyss Labyrinth run tables. Sources: ui_theme.json, render_quality.json, abyss_run.json.
// The gameplay core does not read these (except the labyrinth milestone, later).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Platform.h"
#include "abyss/base/Stats.h"

namespace abyss {

struct UiThemeDef {
  int32_t designWidth = 1280, designHeight = 720;
  std::string background;
  LocaleId defaultLocale = LocaleId::ZhCN;
  std::vector<LocaleId> locales;
  std::string fontBody, fontTitle;
  std::vector<std::pair<std::string, std::string>> colors;   // name -> CSS colour (string entries)
  std::vector<std::pair<std::string, uint32_t>> colorNums;   // name -> 0xRRGGBB (numeric entries)
  std::array<std::string, EnumCount<ItemQuality>()> qualityHex{};
  std::vector<std::pair<std::string, double>> touchCssPx;
  double touchScaleMin = 1, touchScaleMax = 2;
  int32_t touchPointers = 4;
  double minTouchTargetPt = 44;
};

enum class RenderQuality : uint8_t { Low, Balanced, High, Epic };
ABYSS_ENUM_STRINGS(RenderQuality, "low", "balanced", "high", "epic")

struct RenderQualityProfileDef {
  RenderQuality quality = RenderQuality::Balanced;
  int32_t maxDynamicLights = 16;
  double lightingUpdateIntervalMs = 50;
  double particleFrequencyMultiplier = 1;
  bool bloom = true;
  bool colorGrading = true;
  double resolutionScale = 1;
};

struct RenderQualityTables {
  std::array<RenderQualityProfileDef, EnumCount<RenderQuality>()> profiles{};
  double lowPixelBudget = 5000000, highMaxPixelBudget = 3700000, highMinDpr = 2;
  int32_t constrainedCores = 4;
  double constrainedMemoryGb = 4;
};

// abyss_run.json (labyrinth milestone; loaded and validated now so the tables stay consistent).
enum class BoonRarity : uint8_t { Common, Rare, Epic };
ABYSS_ENUM_STRINGS(BoonRarity, "common", "rare", "epic")

struct BoonDef {
  std::string id;
  BoonRarity rarity = BoonRarity::Common;
  StatBag stats;
  int32_t maxStacks = 0;  // 0 = unlimited
  std::string glyph;
};

struct CurseDef {
  std::string id;
  double speedMul = 1, damageMul = 1, hpMul = 1;
  int32_t extraGroups = 0;
  double eliteChance = 0, visionMul = 1, regenPerSec = 0, deathBurst = 0;
  double lootBonus = 0, magicFind = 0;
};

struct FloorThemeDef {
  std::string id;
  MapTheme mapTheme = MapTheme::Plains;
  std::vector<std::string> monsters;
  std::string gatekeeper;
};

struct AbyssRunTables {
  std::vector<BoonDef> boons;
  std::array<double, EnumCount<BoonRarity>()> boonRarityWeight{};
  std::vector<CurseDef> curses;
  std::vector<FloorThemeDef> floorThemes;
  int32_t tierBaseLevel = 42;
  int32_t tierLevelStep = 2;
};

// Wave 2: Abyss Labyrinth 2.0 (labyrinth_2.json).
enum class LabyrinthPatron : uint8_t { Ember, Frost, Breach };
ABYSS_ENUM_STRINGS(LabyrinthPatron, "ember", "frost", "breach")

enum class LabyrinthBoonRarity : uint8_t { Common, Rare, Heroic };
ABYSS_ENUM_STRINGS(LabyrinthBoonRarity, "common", "rare", "heroic")

struct Labyrinth2BoonDef {
  std::string id;
  LabyrinthPatron patron = LabyrinthPatron::Ember;
  LabyrinthBoonRarity rarity = LabyrinthBoonRarity::Common;
  int32_t maxRank = 3;
  std::string icon;
  std::string nameKey;
  std::string descKey;
  std::array<double, 3> values{};
  std::array<double, 3> secondary{};

  double ValueAt(int32_t rank) const {
    if (rank <= 0) return 0.0;
    const size_t idx = static_cast<size_t>((std::min)(rank, 3) - 1);
    return values[idx];
  }
  double SecondaryAt(int32_t rank) const {
    if (rank <= 0) return 0.0;
    const size_t idx = static_cast<size_t>((std::min)(rank, 3) - 1);
    return secondary[idx];
  }
};

struct Labyrinth2CurseDef {
  std::string id;
  std::string nameKey;
  std::string descKey;
  double damageMul = 1.0;
  double speedMul = 1.0;
  double poiseMul = 1.0;
  double countMul = 1.0;
  double attackSpeedMul = 1.0;
  double potionHealMul = 1.0;
  double emberMul = 1.0;
  bool volatileOnDeath = false;
  double periodicHazardIntervalMs = 0.0;
};

struct Labyrinth2CursedBonuses {
  double emberMul = 1.4;
  double magicFindBonus = 60.0;
  bool guaranteedHeroicSlot = true;
  double uniqueDropBonus = 0.25;
};

struct ABYSS_API Labyrinth2Tables {
  std::string zoneId = "abyss_labyrinth";
  std::string nameKey = "data.labyrinth2.zone.name";
  int32_t cols = 36;
  int32_t rows = 36;
  std::string unlockQuest;
  int32_t wardenEveryFloors = 3;
  int32_t boonOfferCount = 3;
  int32_t maxBoonRank = 3;
  int32_t baseFloorEmbers = 6;
  int32_t embersPerFloor = 3;
  int32_t wardenBonusEmbers = 12;
  double deathEmberKeepFraction = 0.5;
  double extractStreakBonusPerFloor = 0.15;
  Labyrinth2CursedBonuses cursedBonuses;
  std::array<double, EnumCount<LabyrinthBoonRarity>()> rarityWeights{60.0, 30.0, 10.0};
  std::vector<std::string> earlyPackPool;
  std::vector<std::string> midPackPool;
  std::vector<std::string> deepPackPool;
  std::vector<std::string> wardenBosses;
  std::vector<Labyrinth2BoonDef> boons;
  std::vector<Labyrinth2CurseDef> curses;

  const Labyrinth2BoonDef* FindBoon(std::string_view id) const;
  const Labyrinth2CurseDef* FindCurse(std::string_view id) const;
};

}  // namespace abyss
