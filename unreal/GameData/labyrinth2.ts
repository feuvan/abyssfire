/**
 * Abyss Labyrinth 2.0 (Wave 2): 15 build-altering Run Boons across 3 Patrons
 * (ember, frost, breach), 6 Cursed Floor Modifiers, deterministic 36x36 arena
 * generator tuning, and Warden Boss floor rules.
 *
 * Exported to unreal/Data/labyrinth_2.json.
 */

export type LabyrinthPatronId = 'ember' | 'frost' | 'breach';
export type LabyrinthBoonRarity = 'common' | 'rare' | 'heroic';

export interface LabyrinthBoonDef {
  id: string;
  patron: LabyrinthPatronId;
  rarity: LabyrinthBoonRarity;
  maxRank: number;
  icon: string;
  nameKey: string;
  descKey: string;
  /** Per-rank primary magnitude (rank 1, 2, 3). */
  values: readonly [number, number, number];
  /** Optional per-rank secondary magnitude (radius, duration, cap, etc.). */
  secondary: readonly [number, number, number];
}

export interface LabyrinthCurseDef {
  id: string;
  nameKey: string;
  descKey: string;
  damageMul: number;
  speedMul: number;
  poiseMul: number;
  countMul: number;
  attackSpeedMul: number;
  potionHealMul: number;
  emberMul: number;
  volatileOnDeath: boolean;
  periodicHazardIntervalMs: number;
}

export const LABYRINTH_2_BOONS: readonly LabyrinthBoonDef[] = [
  // ── Ember Patron (5 boons) ─────────────────────────────────────────────────
  {
    id: 'ember_parry_nova',
    patron: 'ember',
    rarity: 'rare',
    maxRank: 3,
    icon: 'icon_boon_ember_parry_nova',
    nameKey: 'data.labyrinth2.boon.ember_parry_nova.name',
    descKey: 'data.labyrinth2.boon.ember_parry_nova.desc',
    values: [1.0, 1.45, 1.9],     // fire nova base+weapon damage multiplier
    secondary: [3.2, 3.5, 3.8],   // nova radius in tiles
  },
  {
    id: 'ember_heavy_quake',
    patron: 'ember',
    rarity: 'common',
    maxRank: 3,
    icon: 'icon_boon_ember_heavy_quake',
    nameKey: 'data.labyrinth2.boon.ember_heavy_quake.name',
    descKey: 'data.labyrinth2.boon.ember_heavy_quake.desc',
    values: [0.45, 0.65, 0.85],   // +45%/65%/85% poise break bonus
    secondary: [3.0, 3.3, 3.6],   // shockwave radius in tiles
  },
  {
    id: 'ember_exec_frenzy',
    patron: 'ember',
    rarity: 'rare',
    maxRank: 3,
    icon: 'icon_boon_ember_exec_frenzy',
    nameKey: 'data.labyrinth2.boon.ember_exec_frenzy.name',
    descKey: 'data.labyrinth2.boon.ember_exec_frenzy.desc',
    values: [0.20, 0.28, 0.35],   // +20% HP heal fraction (+30/40/50 spirit)
    secondary: [0.25, 0.35, 0.45], // +25%/35%/45% attack speed for 6s
  },
  {
    id: 'ember_awaken_surge',
    patron: 'ember',
    rarity: 'heroic',
    maxRank: 3,
    icon: 'icon_boon_ember_awaken_surge',
    nameKey: 'data.labyrinth2.boon.ember_awaken_surge.name',
    descKey: 'data.labyrinth2.boon.ember_awaken_surge.desc',
    values: [0.40, 0.60, 0.80],   // +40%/60%/80% awakening duration
    secondary: [0.55, 0.75, 0.95], // combo shockwave fire damage multiplier
  },
  {
    id: 'ember_tar_alchemist',
    patron: 'ember',
    rarity: 'common',
    maxRank: 3,
    icon: 'icon_boon_ember_tar_alchemist',
    nameKey: 'data.labyrinth2.boon.ember_tar_alchemist.name',
    descKey: 'data.labyrinth2.boon.ember_tar_alchemist.desc',
    values: [2.6, 3.0, 3.4],      // oil splash radius in tiles
    secondary: [8000, 9500, 11000], // oil duration ms
  },

  // ── Frost Patron (5 boons) ─────────────────────────────────────────────────
  {
    id: 'frost_dodge_shatter',
    patron: 'frost',
    rarity: 'rare',
    maxRank: 3,
    icon: 'icon_boon_frost_dodge_shatter',
    nameKey: 'data.labyrinth2.boon.frost_dodge_shatter.name',
    descKey: 'data.labyrinth2.boon.frost_dodge_shatter.desc',
    values: [1800, 2200, 2600],   // freeze nova duration ms
    secondary: [3.2, 3.6, 4.0],   // nova radius in tiles
  },
  {
    id: 'frost_combo_chill',
    patron: 'frost',
    rarity: 'common',
    maxRank: 3,
    icon: 'icon_boon_frost_combo_chill',
    nameKey: 'data.labyrinth2.boon.frost_combo_chill.name',
    descKey: 'data.labyrinth2.boon.frost_combo_chill.desc',
    values: [0.20, 0.30, 0.40],   // Vulnerable +20%/30%/40% damage taken
    secondary: [4000, 5000, 6000], // duration ms
  },
  {
    id: 'frost_parry_lance',
    patron: 'frost',
    rarity: 'rare',
    maxRank: 3,
    icon: 'icon_boon_frost_parry_lance',
    nameKey: 'data.labyrinth2.boon.frost_parry_lance.name',
    descKey: 'data.labyrinth2.boon.frost_parry_lance.desc',
    values: [3, 4, 5],            // number of piercing ice lances
    secondary: [0.95, 1.25, 1.55], // per-lance damage multiplier
  },
  {
    id: 'frost_shatter_echo',
    patron: 'frost',
    rarity: 'heroic',
    maxRank: 3,
    icon: 'icon_boon_frost_shatter_echo',
    nameKey: 'data.labyrinth2.boon.frost_shatter_echo.name',
    descKey: 'data.labyrinth2.boon.frost_shatter_echo.desc',
    values: [0.60, 0.95, 1.30],   // +60%/95%/130% Shatter AoE damage
    secondary: [0.15, 0.22, 0.30], // 15%/22%/30% MaxHP frost barrier
  },
  {
    id: 'frost_ranged_barrage',
    patron: 'frost',
    rarity: 'common',
    maxRank: 3,
    icon: 'icon_boon_frost_ranged_barrage',
    nameKey: 'data.labyrinth2.boon.frost_ranged_barrage.name',
    descKey: 'data.labyrinth2.boon.frost_ranged_barrage.desc',
    values: [0.45, 0.60, 0.75],   // split bolt damage multiplier
    secondary: [2, 2, 2],         // +2 extra split bolts on combo hit 3
  },

  // ── Breach Patron (5 boons) ────────────────────────────────────────────────
  {
    id: 'breach_swap_strike',
    patron: 'breach',
    rarity: 'common',
    maxRank: 3,
    icon: 'icon_boon_breach_swap_strike',
    nameKey: 'data.labyrinth2.boon.breach_swap_strike.name',
    descKey: 'data.labyrinth2.boon.breach_swap_strike.desc',
    values: [0.35, 0.55, 0.75],   // +35%/55%/75% guaranteed crit damage bonus
    secondary: [3000, 3500, 4000], // buff window ms
  },
  {
    id: 'breach_poison_roll',
    patron: 'breach',
    rarity: 'common',
    maxRank: 3,
    icon: 'icon_boon_breach_poison_roll',
    nameKey: 'data.labyrinth2.boon.breach_poison_roll.name',
    descKey: 'data.labyrinth2.boon.breach_poison_roll.desc',
    values: [0.45, 0.70, 0.95],   // poison miasma DPS as hero baseDamage multiplier
    secondary: [2.2, 2.6, 3.0],   // trail radius in tiles
  },
  {
    id: 'breach_wallslam_reaper',
    patron: 'breach',
    rarity: 'rare',
    maxRank: 3,
    icon: 'icon_boon_breach_wallslam_reaper',
    nameKey: 'data.labyrinth2.boon.breach_wallslam_reaper.name',
    descKey: 'data.labyrinth2.boon.breach_wallslam_reaper.desc',
    values: [2.0, 2.5, 3.0],      // wall-slam damage multiplier (2x/2.5x/3x)
    secondary: [0.60, 0.90, 1.20], // +60%/90%/120% poise shred
  },
  {
    id: 'breach_chain_lightning',
    patron: 'breach',
    rarity: 'heroic',
    maxRank: 3,
    icon: 'icon_boon_breach_chain_lightning',
    nameKey: 'data.labyrinth2.boon.breach_chain_lightning.name',
    descKey: 'data.labyrinth2.boon.breach_chain_lightning.desc',
    values: [2, 3, 4],            // nearby foes arced
    secondary: [0.45, 0.60, 0.75], // arc damage fraction of crit hit
  },
  {
    id: 'breach_cursed_greed',
    patron: 'breach',
    rarity: 'heroic',
    maxRank: 3,
    icon: 'icon_boon_breach_cursed_greed',
    nameKey: 'data.labyrinth2.boon.breach_cursed_greed.name',
    descKey: 'data.labyrinth2.boon.breach_cursed_greed.desc',
    values: [0.35, 0.55, 0.75],   // +35%/55%/75% outgoing damage
    secondary: [0.15, 0.20, 0.25], // +15%/20%/25% incoming damage taken (+50%/75%/100% MF & Embers)
  },
];

export const LABYRINTH_2_CURSES: readonly LabyrinthCurseDef[] = [
  {
    id: 'cursed_blood_moon',
    nameKey: 'data.labyrinth2.curse.cursed_blood_moon.name',
    descKey: 'data.labyrinth2.curse.cursed_blood_moon.desc',
    damageMul: 1.25,
    speedMul: 1.25,
    poiseMul: 1.0,
    countMul: 1.0,
    attackSpeedMul: 1.0,
    potionHealMul: 1.0,
    emberMul: 1.0,
    volatileOnDeath: false,
    periodicHazardIntervalMs: 0,
  },
  {
    id: 'cursed_iron_poise',
    nameKey: 'data.labyrinth2.curse.cursed_iron_poise.name',
    descKey: 'data.labyrinth2.curse.cursed_iron_poise.desc',
    damageMul: 1.0,
    speedMul: 1.0,
    poiseMul: 1.45,
    countMul: 1.0,
    attackSpeedMul: 1.0,
    potionHealMul: 1.0,
    emberMul: 1.0,
    volatileOnDeath: false,
    periodicHazardIntervalMs: 0,
  },
  {
    id: 'cursed_volatile_ash',
    nameKey: 'data.labyrinth2.curse.cursed_volatile_ash.name',
    descKey: 'data.labyrinth2.curse.cursed_volatile_ash.desc',
    damageMul: 1.0,
    speedMul: 1.0,
    poiseMul: 1.0,
    countMul: 1.0,
    attackSpeedMul: 1.0,
    potionHealMul: 1.0,
    emberMul: 1.0,
    volatileOnDeath: true,
    periodicHazardIntervalMs: 0,
  },
  {
    id: 'cursed_haste_swarm',
    nameKey: 'data.labyrinth2.curse.cursed_haste_swarm.name',
    descKey: 'data.labyrinth2.curse.cursed_haste_swarm.desc',
    damageMul: 1.0,
    speedMul: 1.0,
    poiseMul: 1.0,
    countMul: 1.2,
    attackSpeedMul: 1.25,
    potionHealMul: 1.0,
    emberMul: 1.0,
    volatileOnDeath: false,
    periodicHazardIntervalMs: 0,
  },
  {
    id: 'cursed_chilling_mist',
    nameKey: 'data.labyrinth2.curse.cursed_chilling_mist.name',
    descKey: 'data.labyrinth2.curse.cursed_chilling_mist.desc',
    damageMul: 1.0,
    speedMul: 1.0,
    poiseMul: 1.0,
    countMul: 1.0,
    attackSpeedMul: 1.0,
    potionHealMul: 1.0,
    emberMul: 1.0,
    volatileOnDeath: false,
    periodicHazardIntervalMs: 5500,
  },
  {
    id: 'cursed_ember_tax',
    nameKey: 'data.labyrinth2.curse.cursed_ember_tax.name',
    descKey: 'data.labyrinth2.curse.cursed_ember_tax.desc',
    damageMul: 1.0,
    speedMul: 1.0,
    poiseMul: 1.0,
    countMul: 1.0,
    attackSpeedMul: 1.0,
    potionHealMul: 0.75,
    emberMul: 1.8,
    volatileOnDeath: false,
    periodicHazardIntervalMs: 0,
  },
];

export const LABYRINTH_2_CONFIG = {
  zoneId: 'abyss_labyrinth',
  nameKey: 'data.labyrinth2.zone.name',
  cols: 36,
  rows: 36,
  unlockQuest: 'q_rf_last_toll',
  wardenEveryFloors: 3,
  boonOfferCount: 3,
  maxBoonRank: 3,
  baseFloorEmbers: 6,
  embersPerFloor: 3,
  wardenBonusEmbers: 12,
  deathEmberKeepFraction: 0.5,
  extractStreakBonusPerFloor: 0.15,
  cursedBonuses: {
    emberMul: 1.4,
    magicFindBonus: 60,
    guaranteedHeroicSlot: true,
    uniqueDropBonus: 0.25,
  },
  rarityWeights: {
    common: 60,
    rare: 30,
    heroic: 10,
  },
  packPools: {
    early: ['risen_footman', 'risen_arbalest', 'risen_shieldbearer', 'gravegnawer', 'cinderbloat'],
    mid: ['oath_zealot', 'breachclot', 'bonegorger', 'dungeon_shade', 'dead_standard_bearer'],
    deep: ['dungeon_shade', 'dungeon_fiend', 'imp', 'lesser_demon', 'succubus'],
  },
  wardenBosses: ['dungeon_mid_boss', 'dungeon_abyss_lord'],
  boons: LABYRINTH_2_BOONS,
  curses: LABYRINTH_2_CURSES,
} as const;
