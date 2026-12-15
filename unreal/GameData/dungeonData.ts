/**
 * Dungeon data — monster pool, boss definitions (M5 telegraphed kits + phases), and dungeon-exclusive items
 * for the Endless Labyrinth / Zone 6 dungeon system.
 */

import type { MonsterDefinition, LegendaryDefinition, SetDefinition } from './types';

const HIT_CAP = 35;

export const DungeonMonsterPool: string[] = [
  'imp',
  'lesser_demon',
  'succubus',
  'dungeon_shade',
  'dungeon_fiend',
];

export const DungeonExclusiveMonsters: Record<string, MonsterDefinition> = {
  dungeon_shade: {
    id: 'dungeon_shade',
    name: '深渊暗影',
    level: 44,
    hp: 750,
    damage: 55,
    defense: 22,
    speed: 80,
    aggroRange: 8,
    attackRange: 2.5,
    attackSpeed: 800,
    expReward: 360,
    goldReward: [55, 110],
    spriteKey: 'monster_dungeon_shade',
    hitCapHeroMaxHpPct: HIT_CAP,
    abilities: [
      {
        id: 'shade_lunge', kind: 'line', clip: 'Attack02', windupMs: 650, cooldownMs: 6000, rangeMin: 2.2, rangeMax: 5.5,
        aim: 'hero', shape: { length: 5.0, width: 1.2 }, dmgMul: 1.3, damageType: 'arcane', dash: true, priority: 1,
      },
    ],
    lootTable: [
      { quality: 'magic', dropRate: 0.25 },
      { quality: 'rare', dropRate: 0.1 },
    ],
    animCategory: 'flying',
  },
  dungeon_fiend: {
    id: 'dungeon_fiend',
    name: '深渊恶鬼',
    level: 47,
    hp: 1200,
    damage: 65,
    defense: 40,
    speed: 45,
    aggroRange: 7,
    attackRange: 2.0,
    attackSpeed: 1100,
    expReward: 420,
    goldReward: [65, 130],
    spriteKey: 'monster_dungeon_fiend',
    hitCapHeroMaxHpPct: HIT_CAP,
    abilities: [
      {
        id: 'fiend_cleave', kind: 'cone', clip: 'Attack02', windupMs: 750, cooldownMs: 6000,
        aim: 'hero', shape: { radius: 2.8, arcDeg: 120 }, dmgMul: 1.4, status: { type: 'bleed', ms: 3000, value: 15 }, priority: 1,
      },
    ],
    lootTable: [
      { quality: 'magic', dropRate: 0.28 },
      { quality: 'rare', dropRate: 0.12 },
      { quality: 'legendary', dropRate: 0.03 },
    ],
    animCategory: 'demonic',
  },
};

export const DungeonBossDef: MonsterDefinition = {
  id: 'dungeon_abyss_lord',
  name: '深渊之主·卡萨诺尔',
  level: 52,
  hp: 8000,
  damage: 95,
  defense: 55,
  speed: 42,
  aggroRange: 12,
  attackRange: 3.5,
  attackSpeed: 900,
  expReward: 1200,
  goldReward: [200, 400],
  spriteKey: 'monster_dungeon_boss',
  elite: true,
  isMiniBoss: true,
  isSubDungeonMiniBoss: true,
  hitCapHeroMaxHpPct: HIT_CAP,
  abilities: [
    {
      id: 'void_cleave', kind: 'cone', clip: 'Attack02', windupMs: 800, cooldownMs: 5000,
      aim: 'hero', shape: { radius: 4.0, arcDeg: 145 }, dmgMul: 1.45, damageType: 'arcane', priority: 1,
    },
    {
      id: 'shadow_barrage', kind: 'line', clip: 'Cast01', windupMs: 850, cooldownMs: 7000, rangeMax: 9.0,
      aim: 'hero', shape: { length: 8.5, width: 1.8 }, dmgMul: 1.6, damageType: 'arcane',
      status: { type: 'slow', ms: 2500, value: 30 }, priority: 2,
    },
    {
      id: 'void_nova', kind: 'ring', clip: 'Cast02', windupMs: 950, cooldownMs: 10500, hpBelowPct: 65,
      aim: 'self', shape: { radius: 6.5, innerRadius: 2.4 }, dmgMul: 1.75, damageType: 'arcane', priority: 4,
      hazard: { durationMs: 4500, tickMs: 500, tickDmgMul: 0.18, shape: { kind: 'circle', radius: 3.2 } },
    },
    {
      id: 'summon_shades', kind: 'summon', clip: 'Cast02', windupMs: 950, cooldownMs: 18000, initialCooldownMs: 5000,
      rangeMax: 12, aim: 'self', priority: 3,
      summon: { monsterId: 'dungeon_shade', count: 2, at: 'self', radius: 3.5, capAlive: 4, hpPct: 45 },
    },
  ],
  phases: [
    {
      hpBelowPct: 60, enterAction: 'roar', speedMul: 1.15, attackSpeedMul: 1.15,
      abilitiesOn: ['void_nova'],
      summons: [{ monsterId: 'dungeon_shade', count: 2, at: 'self', radius: 4.0, hpPct: 50, delayMs: 900, respawns: 0 }],
    },
    {
      hpBelowPct: 25, enterAction: 'roar', speedMul: 1.3, attackSpeedMul: 1.25,
      arena: { kind: 'ringShrink', fromR: 11.5, toR: 6.0, overMs: 22000, dpsPctMaxHp: 4.5, damageType: 'arcane' },
    },
  ],
  lootTable: [
    { quality: 'rare', dropRate: 1.0 },
    { quality: 'legendary', dropRate: 0.3 },
    { quality: 'set', dropRate: 0.15 },
    { itemId: 'leg_abyss_crown', quality: 'legendary', dropRate: 0.08 },
    { itemId: 'leg_void_edge', quality: 'legendary', dropRate: 0.08 },
    { itemId: 'set_aw_crown', quality: 'set', dropRate: 0.10 },
    { itemId: 'set_aw_blade', quality: 'set', dropRate: 0.10 },
  ],
  animCategory: 'large',
};

export const DungeonMidBossDef: MonsterDefinition = {
  id: 'dungeon_mid_boss',
  name: '深渊守卫',
  level: 48,
  hp: 4000,
  damage: 70,
  defense: 42,
  speed: 50,
  aggroRange: 10,
  attackRange: 2.5,
  attackSpeed: 1000,
  expReward: 600,
  goldReward: [120, 250],
  spriteKey: 'monster_dungeon_mid_boss',
  elite: true,
  isMiniBoss: true,
  hitCapHeroMaxHpPct: HIT_CAP,
  abilities: [
    {
      id: 'dark_slash', kind: 'cone', clip: 'Attack02', windupMs: 750, cooldownMs: 5500,
      aim: 'hero', shape: { radius: 3.4, arcDeg: 130 }, dmgMul: 1.45, damageType: 'arcane', priority: 1,
    },
    {
      id: 'rift_slam', kind: 'circle', clip: 'Cast01', windupMs: 850, cooldownMs: 8500, rangeMax: 7.5,
      aim: 'heroAtWindup', shape: { radius: 2.6 }, dmgMul: 1.55, damageType: 'arcane', priority: 2,
      hazard: { durationMs: 4000, tickMs: 500, tickDmgMul: 0.18, shape: { kind: 'circle', radius: 2.6 } },
    },
    {
      id: 'summon_imps', kind: 'summon', clip: 'Cast02', windupMs: 900, cooldownMs: 16000, initialCooldownMs: 6000,
      rangeMax: 12, aim: 'self', priority: 2,
      summon: { monsterId: 'imp', count: 2, at: 'self', radius: 3.0, capAlive: 3, hpPct: 50 },
    },
  ],
  phases: [
    { hpBelowPct: 50, enterAction: 'roar', speedMul: 1.2, attackSpeedMul: 1.2 },
  ],
  lootTable: [
    { quality: 'magic', dropRate: 1.0 },
    { quality: 'rare', dropRate: 0.4 },
    { quality: 'legendary', dropRate: 0.08 },
  ],
  animCategory: 'demonic',
};

export const DUNGEON_EXCLUSIVE_LEGENDARIES: LegendaryDefinition[] = [
  {
    id: 'leg_abyss_crown',
    baseId: 'a_dragon_helm',
    name: '深渊之冠',
    nameEn: 'Crown of the Abyss',
    fixedAffixes: [
      { affixId: 'leg_ac1', name: '虚空之力', stat: 'damagePercent', value: 25 },
      { affixId: 'leg_ac2', name: '深渊护佑', stat: 'allResist', value: 18 },
      { affixId: 'leg_ac3', name: '暗能灌注', stat: 'maxHp', value: 120 },
      { affixId: 'leg_ac4', name: '迷宫统御', stat: 'defense', value: 30 },
    ],
    specialEffect: 'dungeonDamageBonus',
    specialEffectValue: 15,
    specialEffectDescription: '在深渊迷宫中所有伤害额外增加15%',
  },
  {
    id: 'leg_void_edge',
    baseId: 'w_demon_blade',
    name: '虚空之刃',
    nameEn: 'Voidedge',
    fixedAffixes: [
      { affixId: 'leg_ve1', name: '虚空切割', stat: 'damage', value: 55 },
      { affixId: 'leg_ve2', name: '深渊吞噬', stat: 'lifeSteal', value: 10 },
      { affixId: 'leg_ve3', name: '暗影灌注', stat: 'critDamage', value: 30 },
      { affixId: 'leg_ve4', name: '毁灭之力', stat: 'str', value: 15 },
    ],
    specialEffect: 'voidStrike',
    specialEffectValue: 20,
    specialEffectDescription: '每次攻击20%概率触发虚空打击，造成额外50%暗影伤害',
  },
];

export const AllDungeonMonsters: Record<string, MonsterDefinition> = {
  ...DungeonExclusiveMonsters,
  [DungeonBossDef.id]: DungeonBossDef,
  [DungeonMidBossDef.id]: DungeonMidBossDef,
};

export const DUNGEON_EXCLUSIVE_SETS: SetDefinition[] = [
  {
    id: 'set_abyss_walker',
    name: '深渊行者',
    nameEn: 'Abyss Walker',
    pieces: ['set_aw_crown', 'set_aw_blade'],
    pieceAffixes: {
      set_aw_crown: [
        { affixId: 'set_aw_1', name: '深渊凝视', stat: 'allResist', value: 15 },
        { affixId: 'set_aw_2', name: '虚空感知', stat: 'critRate', value: 10 },
      ],
      set_aw_blade: [
        { affixId: 'set_aw_3', name: '深渊之刃', stat: 'damage', value: 40 },
        { affixId: 'set_aw_4', name: '虚空切裂', stat: 'critDamage', value: 25 },
      ],
    },
    bonuses: [
      { count: 2, description: '深渊迷宫中伤害+20%，全抗+15，击杀回复5%生命', stats: { damagePercent: 20, allResist: 15, killHealPercent: 5 } },
    ],
  },
];

export const DUNGEON_SET_PIECE_BASES: Record<string, string> = {
  set_aw_crown: 'a_dragon_helm',
  set_aw_blade: 'w_demon_blade',
};
