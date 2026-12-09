/**
 * 3A Action-RPG Combat & Buildcraft tuning table (Wave 1 Re-Architecture).
 * Exported to unreal/Data/combat_3a.json; epic render profile merged into render_quality.json.
 */

export type WeaponArchetypeId =
  | 'unarmed'
  | 'sword'
  | 'axe'
  | 'mace'
  | 'dagger'
  | 'bow'
  | 'staff'
  | 'wand'
  | 'shield';

export type WeaponFinisherKind = 'cleave' | 'pierce' | 'splash';

export interface WeaponArchetypeRow {
  id: WeaponArchetypeId;
  ranged: boolean;
  offhand: boolean;
  rangeTiles: number;
  arcDeg: number;
  attackSpeedMs: number;
  primaryStat: 'str' | 'dex' | 'int';
  poiseRating: number;
  comboMultipliers: [number, number, number];
  finisher: WeaponFinisherKind;
  finisherArcDeg: number;
  finisherRangeBonus: number;
  lungeTiles: number;
  projectileSpeedTilesPerSec: number;
  blockMitigation: number;
  blockArcDeg: number;
}

export const WEAPON_ARCHETYPES: Readonly<Record<WeaponArchetypeId, WeaponArchetypeRow>> = {
  unarmed: {
    id: 'unarmed',
    ranged: false,
    offhand: false,
    rangeTiles: 1.65,
    arcDeg: 110,
    attackSpeedMs: 760,
    primaryStat: 'str',
    poiseRating: 1.0,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'cleave',
    finisherArcDeg: 160,
    finisherRangeBonus: 0.35,
    lungeTiles: 0.25,
    projectileSpeedTilesPerSec: 0,
    blockMitigation: 0,
    blockArcDeg: 0,
  },
  sword: {
    id: 'sword',
    ranged: false,
    offhand: false,
    rangeTiles: 2.15,
    arcDeg: 125,
    attackSpeedMs: 720,
    primaryStat: 'str',
    poiseRating: 1.2,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'cleave',
    finisherArcDeg: 185,
    finisherRangeBonus: 0.45,
    lungeTiles: 0.25,
    projectileSpeedTilesPerSec: 0,
    blockMitigation: 0,
    blockArcDeg: 0,
  },
  axe: {
    id: 'axe',
    ranged: false,
    offhand: false,
    rangeTiles: 2.25,
    arcDeg: 135,
    attackSpeedMs: 860,
    primaryStat: 'str',
    poiseRating: 1.65,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'cleave',
    finisherArcDeg: 210,
    finisherRangeBonus: 0.5,
    lungeTiles: 0.25,
    projectileSpeedTilesPerSec: 0,
    blockMitigation: 0,
    blockArcDeg: 0,
  },
  mace: {
    id: 'mace',
    ranged: false,
    offhand: false,
    rangeTiles: 2.05,
    arcDeg: 120,
    attackSpeedMs: 840,
    primaryStat: 'str',
    poiseRating: 1.8,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'cleave',
    finisherArcDeg: 175,
    finisherRangeBonus: 0.4,
    lungeTiles: 0.25,
    projectileSpeedTilesPerSec: 0,
    blockMitigation: 0,
    blockArcDeg: 0,
  },
  dagger: {
    id: 'dagger',
    ranged: false,
    offhand: false,
    rangeTiles: 1.75,
    arcDeg: 105,
    attackSpeedMs: 540,
    primaryStat: 'dex',
    poiseRating: 0.95,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'cleave',
    finisherArcDeg: 155,
    finisherRangeBonus: 0.35,
    lungeTiles: 0.28,
    projectileSpeedTilesPerSec: 0,
    blockMitigation: 0,
    blockArcDeg: 0,
  },
  bow: {
    id: 'bow',
    ranged: true,
    offhand: false,
    rangeTiles: 7.5,
    arcDeg: 25,
    attackSpeedMs: 680,
    primaryStat: 'dex',
    poiseRating: 1.05,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'pierce',
    finisherArcDeg: 0,
    finisherRangeBonus: 1.2,
    lungeTiles: 0,
    projectileSpeedTilesPerSec: 18.0,
    blockMitigation: 0,
    blockArcDeg: 0,
  },
  staff: {
    id: 'staff',
    ranged: true,
    offhand: false,
    rangeTiles: 6.5,
    arcDeg: 30,
    attackSpeedMs: 760,
    primaryStat: 'int',
    poiseRating: 1.15,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'splash',
    finisherArcDeg: 0,
    finisherRangeBonus: 0.5,
    lungeTiles: 0,
    projectileSpeedTilesPerSec: 14.5,
    blockMitigation: 0,
    blockArcDeg: 0,
  },
  wand: {
    id: 'wand',
    ranged: true,
    offhand: false,
    rangeTiles: 6.5,
    arcDeg: 28,
    attackSpeedMs: 640,
    primaryStat: 'int',
    poiseRating: 1.0,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'splash',
    finisherArcDeg: 0,
    finisherRangeBonus: 0.4,
    lungeTiles: 0,
    projectileSpeedTilesPerSec: 16.0,
    blockMitigation: 0,
    blockArcDeg: 0,
  },
  shield: {
    id: 'shield',
    ranged: false,
    offhand: true,
    rangeTiles: 1.65,
    arcDeg: 110,
    attackSpeedMs: 820,
    primaryStat: 'str',
    poiseRating: 1.35,
    comboMultipliers: [1.0, 1.15, 1.45],
    finisher: 'cleave',
    finisherArcDeg: 140,
    finisherRangeBonus: 0.25,
    lungeTiles: 0.2,
    projectileSpeedTilesPerSec: 0,
    blockMitigation: 0.7,
    blockArcDeg: 120,
  },
};

export const COMBAT_3A_CONFIG = {
  comboChainWindowMs: 1650,
  meleeLungeTiles: 0.25,
  bowFinisherHalfWidth: 0.45,
  staffFinisherSplashRadius: 1.65,
  basicProjectileRadius: 0.45,
  parry: {
    windowMs: 180,
    cooldownMs: 750,
    poiseDamage: 75,
    spiritGain: 30,
    riposteDurationMs: 2500,
    riposteDamageBonus: 0.35,
    reflectSpeedMul: 1.6,
    reflectDamageMul: 2.5,
  },
  heavyAttack: {
    maxChargeMs: 650,
    minDamageMul: 1.25,
    maxDamageMul: 2.4,
    minPoiseMul: 2.0,
    maxPoiseMul: 3.8,
    shieldGuardMitigation: 0.7,
    shieldGuardArcDeg: 120,
    passiveShieldBlockChance: 0.25,
    passiveShieldBlockMitigation: 0.4,
  },
  dodgeRoll: {
    durationMs: 280,
    perfectWindowMs: 160,
    slowMoDurationMs: 140,
    slowMoTimeScale: 0.35,
    perfectSpiritGain: 25,
    perfectCdrMs: 1500,
  },
  physics: {
    separationRadiusTiles: 0.38,
    knockbackBaseTiles: 0.65,
    heavyKnockbackTiles: 1.35,
    wallSlamDamageBonus: 0.35,
    wallSlamPoiseBonus: 0.4,
  },
  poise: {
    baseMonsterPoise: 45,
    elitePoiseMul: 2.2,
    bossPoiseMul: 4.5,
    staggerDurationMs: 2600,
    regenDelayMs: 3500,
    regenPerSecPct: 0.2,
    executionRangeTiles: 2.2,
    executionDamageMul: 4.0,
    executionBossDamageMul: 2.2,
    executionHealPct: 0.15,
    executionSpiritGain: 25,
  },
  awakening: {
    durationMs: 7000,
    aoeRadius: 3.6,
    aoeDamageMul: 2.6,
    warriorShockwaveRange: 4.2,
    warriorShockwaveArcDeg: 140,
    warriorLeechPct: 0.12,
    mageCooldownRateMul: 2.0,
    mageSplitCount: 3,
    mageSplitSpreadDeg: 26,
    rogueSpeedBonus: 0.35,
    rogueEchoDamageMul: 0.55,
  },
  chemistry: {
    shatterDamageMul: 1.8,
    shatterRadius: 2.2,
    detonateDamageMul: 2.1,
    detonateRadius: 2.8,
    overloadDamageMul: 1.75,
    overloadRadius: 2.5,
    overloadStunMs: 1200,
    barrelExplosionRadius: 3.0,
    barrelDamageBase: 45,
    barrelDamagePerLevel: 12,
  },
  skillMorphs: {
    unlockRank: 5,
    branchADamageMul: 1.25,
    branchARadiusMul: 1.25,
    branchAPoiseMul: 1.2,
    branchBCooldownMul: 0.78,
    branchBManaMul: 0.8,
    branchBPoiseMul: 1.35,
  },
  respec: {
    baseGoldCost: 100,
    goldPerLevel: 25,
  },
  weaponArchetypes: WEAPON_ARCHETYPES,
} as const;

export const SHIELD_BASE_DEFENSE: Record<string, number> = {
  w_wooden_shield: 6,
  w_iron_shield: 14,
  w_tower_shield: 24,
  w_kite_shield: 32,
  w_runic_shield: 44,
  w_abyssal_shield: 58,
};

export const EPIC_RENDER_QUALITY = {
  profile: {
    quality: 'epic',
    maxDynamicLights: 32,
    lightingUpdateIntervalMs: 16,
    particleFrequencyMultiplier: 1.5,
    bloom: true,
    colorGrading: true,
  },
  resolutionScale: 1.0,
} as const;
