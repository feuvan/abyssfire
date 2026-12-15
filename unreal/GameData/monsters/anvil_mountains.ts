import type { MonsterDefinition } from '../types';

const HIT_CAP = 35;

export const AnvilMountainsMonsters: MonsterDefinition[] = [
  {
    id: 'gargoyle',
    name: '石像鬼',
    level: 18,
    hp: 320,
    damage: 28,
    defense: 20,
    speed: 65,
    aggroRange: 7,
    attackRange: 2.0,
    attackSpeed: 1100,
    expReward: 110,
    goldReward: [18, 35],
    spriteKey: 'monster_gargoyle',
    hitCapHeroMaxHpPct: HIT_CAP,
    abilities: [
      {
        id: 'stone_dive', kind: 'line', clip: 'Attack02', windupMs: 700, cooldownMs: 6500, rangeMin: 2.2, rangeMax: 5.5,
        aim: 'hero', shape: { length: 5, width: 1.3 }, dmgMul: 1.35, dash: true, priority: 1,
      },
    ],
    lootTable: [
      { quality: 'normal', dropRate: 0.35 },
      { quality: 'magic', dropRate: 0.15 },
      { quality: 'rare', dropRate: 0.03 },
    ],
    animCategory: 'flying',
  },
  {
    id: 'stone_golem',
    name: '石魔像',
    level: 21,
    hp: 550,
    damage: 24,
    defense: 32,
    speed: 25,
    aggroRange: 5,
    attackRange: 1.5,
    attackSpeed: 2200,
    expReward: 140,
    goldReward: [22, 45],
    spriteKey: 'monster_stone_golem',
    hitCapHeroMaxHpPct: HIT_CAP,
    abilities: [
      {
        id: 'ground_slam', kind: 'circle', clip: 'Attack02', windupMs: 850, cooldownMs: 7500, rangeMax: 3.0,
        aim: 'self', shape: { radius: 2.6 }, dmgMul: 1.45, status: { type: 'slow', ms: 2500, value: 35 }, priority: 1,
      },
    ],
    lootTable: [
      { quality: 'normal', dropRate: 0.3 },
      { quality: 'magic', dropRate: 0.18 },
      { quality: 'rare', dropRate: 0.05 },
    ],
    animCategory: 'large',
  },
  // Ch.3 Story Boss: Mountain Troll — 4 telegraphed abilities & 2 escalating froststorm phases.
  {
    id: 'mountain_troll',
    name: '山岭巨魔',
    level: 25,
    hp: 2600,
    damage: 48,
    defense: 32,
    speed: 38,
    aggroRange: 9,
    attackRange: 2.5,
    attackSpeed: 1650,
    expReward: 340,
    goldReward: [50, 100],
    spriteKey: 'monster_mountain_troll',
    elite: true,
    hitCapHeroMaxHpPct: HIT_CAP,
    abilities: [
      {
        id: 'boulder_sweep', kind: 'cone', clip: 'Attack02', windupMs: 800, cooldownMs: 5500,
        aim: 'hero', shape: { radius: 3.4, arcDeg: 130 }, dmgMul: 1.4, priority: 1,
      },
      {
        id: 'frost_tremor', kind: 'line', clip: 'Cast01', windupMs: 850, cooldownMs: 7500, rangeMax: 6.5,
        aim: 'hero', shape: { length: 6.5, width: 1.8 }, dmgMul: 1.5, damageType: 'ice',
        status: { type: 'slow', ms: 3000, value: 35 }, priority: 2,
      },
      {
        id: 'avalanche_stomp', kind: 'circle', clip: 'Cast02', windupMs: 950, cooldownMs: 9500, rangeMax: 8,
        aim: 'heroAtWindup', shape: { radius: 2.8 }, dmgMul: 1.65, damageType: 'ice', priority: 3,
        hazard: { durationMs: 4500, tickMs: 600, tickDmgMul: 0.18, status: { type: 'slow', ms: 1500, value: 25 }, shape: { kind: 'circle', radius: 2.8 } },
      },
      {
        id: 'crag_ring', kind: 'ring', clip: 'Cast02', windupMs: 950, cooldownMs: 12000, hpBelowPct: 55,
        aim: 'self', shape: { radius: 5.5, innerRadius: 2.2 }, dmgMul: 1.55, damageType: 'ice',
        status: { type: 'slow', ms: 2500, value: 30 }, priority: 4,
      },
    ],
    phases: [
      {
        hpBelowPct: 55, enterAction: 'roar', speedMul: 1.2, attackSpeedMul: 1.15,
        abilitiesOn: ['crag_ring'],
        summons: [{ monsterId: 'gargoyle', count: 2, at: 'self', radius: 3.5, hpPct: 60, delayMs: 900, respawns: 0 }],
      },
      {
        hpBelowPct: 25, enterAction: 'roar', speedMul: 1.35, attackSpeedMul: 1.3,
        arena: { kind: 'ringShrink', fromR: 11, toR: 6.5, overMs: 22000, dpsPctMaxHp: 3.5, damageType: 'ice' },
      },
    ],
    lootTable: [
      { quality: 'magic', dropRate: 0.5 },
      { quality: 'rare', dropRate: 0.25 },
      { quality: 'legendary', dropRate: 0.06 },
    ],
    animCategory: 'large',
  },
];
