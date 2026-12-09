/**
 * Wave 3: Dynamic Breach Fissure Incursions & Visual Armor Tier Progression (Tier 1..3).
 *
 * Exported to unreal/Data/breach_incursions.json.
 * Overworld zones spawn dormant Breach Fissures outside camps & boss arenas; interacting
 * opens a 60-second timed 3-wave Breach Incursion (Vanguard -> Surge + hazards -> Breach
 * Herald Champion) with Breach Instability (1..3), Embers & Breach Shards rewards, and
 * guaranteed enhanced loot on Seal.
 */

export interface BreachFissureAnchorDef {
  col: number;
  row: number;
}

export interface BreachZoneDef {
  zoneId: string;
  fissures: readonly BreachFissureAnchorDef[];
  wave1Pool: readonly string[];
  wave2Pool: readonly string[];
  wave3EscortPool: readonly string[];
  championId: string;
  wave1Count: number;
  wave2Count: number;
  wave3EscortCount: number;
  zoneLevelBonus: number;
}

export interface BreachArmorTierConfigDef {
  tier2ShardCost: number;
  tier3ShardCost: number;
  tier2RareMinLevel: number;
  tier2MagicPieceCount: number;
  tier3LegendaryMinLevel: number;
  tier3HighRareMinLevel: number;
  tier3HighRarePieceCount: number;
  tier3SingleRareMinLevel: number;
}

export interface BreachIncursionConfigDef {
  durationMs: number;
  radiusTiles: number;
  interactRangeTiles: number;
  maxWaves: number;
  campExclusionMarginTiles: number;
  bossExclusionRadiusTiles: number;
  wave2HazardIntervalMs: number;
  wave3HazardIntervalMs: number;
  hazardRadiusTiles: number;
  hazardDurationMs: number;
  instabilityTier2Points: number;
  instabilityTier3Points: number;
  sealEmbersMin: number;
  sealEmbersMax: number;
  sealBaseEmbers: number;
  sealEmbersPerInstability: number;
  sealShardsMin: number;
  sealShardsMax: number;
  sealBaseShards: number;
  sealShardsPerInstability: number;
  sealMagicFindBase: number;
  sealMagicFindPerInstability: number;
  collapseEmbersPerWave: number;
  collapseShardsPerWave: number;
  armorTiers: BreachArmorTierConfigDef;
  zones: readonly BreachZoneDef[];
}

export const BREACH_INCURSION_CONFIG: BreachIncursionConfigDef = {
  durationMs: 60000,
  radiusTiles: 9.0,
  interactRangeTiles: 3.5,
  maxWaves: 3,
  campExclusionMarginTiles: 4.0,
  bossExclusionRadiusTiles: 14.0,
  wave2HazardIntervalMs: 4500,
  wave3HazardIntervalMs: 3600,
  hazardRadiusTiles: 2.3,
  hazardDurationMs: 4200,
  instabilityTier2Points: 4,
  instabilityTier3Points: 8,
  sealEmbersMin: 8,
  sealEmbersMax: 20,
  sealBaseEmbers: 8,
  sealEmbersPerInstability: 3,
  sealShardsMin: 3,
  sealShardsMax: 8,
  sealBaseShards: 2,
  sealShardsPerInstability: 2,
  sealMagicFindBase: 60,
  sealMagicFindPerInstability: 25,
  collapseEmbersPerWave: 2,
  collapseShardsPerWave: 1,
  armorTiers: {
    tier2ShardCost: 5,
    tier3ShardCost: 12,
    tier2RareMinLevel: 6,
    tier2MagicPieceCount: 2,
    tier3LegendaryMinLevel: 9,
    tier3HighRareMinLevel: 9,
    tier3HighRarePieceCount: 2,
    tier3SingleRareMinLevel: 15,
  },
  zones: [
    {
      zoneId: 'emerald_plains',
      fissures: [
        { col: 42, row: 26 },
        { col: 84, row: 44 },
        { col: 48, row: 84 },
      ],
      wave1Pool: ['breachclot', 'risen_footman', 'gravegnawer'],
      wave2Pool: ['cinderbloat', 'oath_zealot', 'risen_arbalest', 'risen_shieldbearer'],
      wave3EscortPool: ['oath_zealot', 'risen_shieldbearer'],
      championId: 'bonegorger',
      wave1Count: 4,
      wave2Count: 5,
      wave3EscortCount: 2,
      zoneLevelBonus: 0,
    },
    {
      zoneId: 'twilight_forest',
      fissures: [
        { col: 42, row: 64 },
        { col: 78, row: 32 },
        { col: 68, row: 84 },
      ],
      wave1Pool: ['hanged_one', 'fenbound'],
      wave2Pool: ['fenbound', 'moonsick', 'moon_hound'],
      wave3EscortPool: ['moonsick', 'lamp_netter'],
      championId: 'hound_packleader',
      wave1Count: 4,
      wave2Count: 5,
      wave3EscortCount: 2,
      zoneLevelBonus: 1,
    },
    {
      zoneId: 'anvil_mountains',
      fissures: [
        { col: 42, row: 34 },
        { col: 82, row: 52 },
        { col: 36, row: 92 },
      ],
      wave1Pool: ['gargoyle', 'stone_golem'],
      wave2Pool: ['stone_golem', 'mountain_troll'],
      wave3EscortPool: ['gargoyle'],
      championId: 'mountain_troll',
      wave1Count: 4,
      wave2Count: 5,
      wave3EscortCount: 2,
      zoneLevelBonus: 2,
    },
    {
      zoneId: 'scorching_desert',
      fissures: [
        { col: 44, row: 32 },
        { col: 38, row: 76 },
        { col: 88, row: 28 },
      ],
      wave1Pool: ['desert_scorpion', 'fire_elemental'],
      wave2Pool: ['fire_elemental', 'sandworm'],
      wave3EscortPool: ['fire_elemental'],
      championId: 'phoenix',
      wave1Count: 4,
      wave2Count: 5,
      wave3EscortCount: 2,
      zoneLevelBonus: 3,
    },
    {
      zoneId: 'abyss_rift',
      fissures: [
        { col: 42, row: 24 },
        { col: 80, row: 44 },
        { col: 34, row: 88 },
      ],
      wave1Pool: ['imp', 'lesser_demon'],
      wave2Pool: ['lesser_demon', 'succubus'],
      wave3EscortPool: ['succubus'],
      championId: 'lesser_demon',
      wave1Count: 5,
      wave2Count: 6,
      wave3EscortCount: 2,
      zoneLevelBonus: 3,
    },
  ],
};
