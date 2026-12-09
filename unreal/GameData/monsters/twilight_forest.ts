import type { MonsterDefinition, RemakeCorpse } from '../types';

/**
 * Chapter 2 roster of the dark remake (绳林 / The Hanging Wood): Docs/dark-remake/chapter2.md §4, §11.
 *
 * Three families:
 *   - wooddead (林中亡者): `hanged_one` (dormant overhead ambusher), `fenbound` (slow bog tank with poison puddle)
 *   - moonbitten (月噬): `moon_hound`, `hound_packleader` (SKEL_Quadruped pack hunters), `moonsick` (turning bruiser),
 *     `volgan` (3-Act storyBoss: The Chain -> The Chain Breaks -> Eclipse)
 *   - living (执灯人): `lamp_netter` (ranged kiting snarer), `lamp_warden` (fire lamplight hazard leader)
 *
 * Order matters: the zone list's first entry is the random-event fallback monster.
 */

const HIT_CAP = 35;
const CORPSE: RemakeCorpse = { leaves: 'corpse' };

export const TwilightForestMonsters: MonsterDefinition[] = [
  // hanged_one: Wood's Dead, dormant overhead ambusher
  {
    id: 'hanged_one',
    name: '绳上人',
    level: 14,
    hp: 180,
    damage: 22,
    defense: 10,
    speed: 62,
    aggroRange: 6,
    attackRange: 1.6,
    attackSpeed: 1100,
    expReward: 15,
    goldReward: [3, 7],
    spriteKey: 'monster_hanged_one',
    animCategory: 'humanoid',
    family: 'wooddead',
    hitCapHeroMaxHpPct: HIT_CAP,
    corpse: CORPSE,
    abilities: [
      {
        id: 'rope_lash', kind: 'line', clip: 'Attack02', windupMs: 700, cooldownMs: 6000, rangeMax: 3.5,
        aim: 'hero', shape: { length: 3.5, width: 1 }, dmgMul: 1.2, status: { type: 'slow', ms: 1500, value: 30 },
      },
    ],
    lootTable: [
      { quality: 'normal', dropRate: 0.4 },
      { quality: 'magic', dropRate: 0.1 },
    ],
  },
  // fenbound: Wood's Dead, slow bog tank with poison puddle on death
  {
    id: 'fenbound',
    name: '沉沼尸',
    level: 13,
    hp: 300,
    damage: 20,
    defense: 14,
    speed: 30,
    aggroRange: 4,
    attackRange: 1.3,
    attackSpeed: 1900,
    expReward: 14,
    goldReward: [4, 9],
    spriteKey: 'monster_fenbound',
    animCategory: 'humanoid',
    family: 'wooddead',
    hitCapHeroMaxHpPct: HIT_CAP,
    corpse: { leaves: 'none' },
    abilities: [
      {
        id: 'mire_grasp', kind: 'circle', clip: 'Cast01', windupMs: 800, cooldownMs: 7000, rangeMax: 4,
        aim: 'heroAtWindup', shape: { radius: 1.6 }, dmgMul: 1.1, status: { type: 'slow', ms: 2000, value: 35 },
      },
    ],
    onDeath: {
      kind: 'puddle', shape: { kind: 'circle', radius: 1.6 }, dmg: 6, damageType: 'poison',
      puddle: { durationMs: 4000, tickMs: 500 }, capHeroMaxHpPct: 20,
    },
    lootTable: [
      { quality: 'normal', dropRate: 0.45 },
      { quality: 'magic', dropRate: 0.12 },
    ],
  },
  // moon_hound: Moon-Bitten, fast quadruped pack hunter (SKEL_Quadruped)
  {
    id: 'moon_hound',
    name: '食月犬',
    level: 15,
    hp: 170,
    damage: 21,
    defense: 8,
    speed: 125,
    aggroRange: 7,
    attackRange: 1.3,
    attackSpeed: 850,
    expReward: 12,
    goldReward: [1, 4],
    spriteKey: 'monster_moon_hound',
    animCategory: 'beast',
    family: 'moonbitten',
    hitCapHeroMaxHpPct: HIT_CAP,
    packAggro: 8,
    morale: { fleeOnLeaderDeathMs: 4000, fleeRadius: 8 },
    corpse: { leaves: 'remains' },
    abilities: [
      {
        id: 'pounce', kind: 'line', clip: 'Pounce', windupMs: 650, cooldownMs: 5000, rangeMin: 2, rangeMax: 4.5,
        aim: 'hero', shape: { length: 4, width: 1.2 }, dmgMul: 1.3, dash: true,
      },
    ],
    lootTable: [
      { quality: 'normal', dropRate: 0.35 },
      { quality: 'magic', dropRate: 0.12 },
    ],
  },
  // moonsick: Moon-Bitten, bruiser that turns below 40% HP
  {
    id: 'moonsick',
    name: '月病者',
    level: 16,
    hp: 340,
    damage: 28,
    defense: 14,
    speed: 60,
    aggroRange: 6,
    attackRange: 1.7,
    attackSpeed: 950,
    expReward: 20,
    goldReward: [6, 12],
    spriteKey: 'monster_moonsick',
    animCategory: 'humanoid',
    family: 'moonbitten',
    hitCapHeroMaxHpPct: HIT_CAP,
    corpse: CORPSE,
    abilities: [
      {
        id: 'rake', kind: 'cone', clip: 'Attack02', windupMs: 700, cooldownMs: 5000,
        aim: 'hero', shape: { radius: 2.2, arcDeg: 100 }, dmgMul: 1.3, status: { type: 'bleed', ms: 3000, value: 5 },
      },
    ],
    phases: [
      { hpBelowPct: 40, enterAction: 'roar', speedMul: 1.6, attackSpeedMul: 1.3, damageTakenMul: 1.15 },
    ],
    lootTable: [
      { quality: 'normal', dropRate: 0.35 },
      { quality: 'magic', dropRate: 0.15 },
      { quality: 'rare', dropRate: 0.03 },
    ],
  },
  // lamp_netter: Living (Lamp-Bearer), ranged kiting snarer
  {
    id: 'lamp_netter',
    name: '执灯网手',
    level: 16,
    hp: 230,
    damage: 24,
    defense: 11,
    speed: 52,
    aggroRange: 8,
    attackRange: 6.0,
    attackSpeed: 2000,
    expReward: 18,
    goldReward: [8, 14],
    spriteKey: 'monster_lamp_netter',
    animCategory: 'humanoid',
    family: 'living',
    projectileColor: 0xd8d2c0,
    hitCapHeroMaxHpPct: HIT_CAP,
    kite: { min: 3, max: 6 },
    morale: { fleeOnLeaderDeathMs: 5000, fleeRadius: 8 },
    corpse: CORPSE,
    abilities: [
      {
        id: 'throw_net', kind: 'circle', clip: 'Cast01', windupMs: 900, cooldownMs: 9000, rangeMax: 6,
        aim: 'heroAtWindup', shape: { radius: 1.6 }, dmgMul: 0, status: { type: 'slow', ms: 2500, value: 60 },
      },
    ],
    lootTable: [
      { quality: 'normal', dropRate: 0.35 },
      { quality: 'magic', dropRate: 0.16 },
      { quality: 'rare', dropRate: 0.03 },
    ],
  },
  // lamp_warden: Living (Lamp-Bearer), fire hazard leader
  {
    id: 'lamp_warden',
    name: '执灯卫',
    level: 17,
    hp: 430,
    damage: 26,
    defense: 18,
    speed: 48,
    aggroRange: 7,
    attackRange: 1.8,
    attackSpeed: 1400,
    expReward: 24,
    goldReward: [10, 18],
    spriteKey: 'monster_lamp_warden',
    animCategory: 'humanoid',
    family: 'living',
    hitCapHeroMaxHpPct: HIT_CAP,
    corpse: CORPSE,
    abilities: [
      {
        id: 'lamplight', kind: 'hazard', clip: 'Cast01', windupMs: 900, cooldownMs: 10000, rangeMax: 6,
        aim: 'heroAtWindup', shape: { kind: 'circle', radius: 2.5 }, damageType: 'fire',
        hazard: { durationMs: 4000, tickMs: 500, tickDmgMul: 0.25 },
      },
    ],
    lootTable: [
      { quality: 'magic', dropRate: 0.25 },
      { quality: 'rare', dropRate: 0.06 },
    ],
  },
  // hound_packleader: Moon-Bitten, quadruped pack leader (Pounce + Howl call)
  {
    id: 'hound_packleader',
    name: '头犬',
    level: 17,
    hp: 470,
    damage: 30,
    defense: 14,
    speed: 115,
    aggroRange: 8,
    attackRange: 1.5,
    attackSpeed: 1000,
    expReward: 26,
    goldReward: [4, 8],
    spriteKey: 'monster_hound_packleader',
    animCategory: 'beast',
    family: 'moonbitten',
    hitCapHeroMaxHpPct: HIT_CAP,
    packAggro: 8,
    corpse: { leaves: 'remains' },
    abilities: [
      {
        id: 'pounce', kind: 'line', clip: 'Pounce', windupMs: 700, cooldownMs: 5000, rangeMin: 2, rangeMax: 4.5,
        aim: 'hero', shape: { length: 4, width: 1.2 }, dmgMul: 1.4, dash: true, priority: 1,
      },
      {
        id: 'howl', kind: 'call', clip: 'Cast01', windupMs: 1000, cooldownMs: 10000, rangeMax: 10,
        aim: 'self', buff: { stat: 'attackSpeed', mul: 1.2, ms: 5000, radius: 10, family: 'moonbitten' }, priority: 2,
      },
    ],
    lootTable: [
      { quality: 'magic', dropRate: 0.25 },
      { quality: 'rare', dropRate: 0.06 },
    ],
  },
  // volgan: Chapter 2 storyBoss — 噬月者·沃尔甘 / Volgan the Moon-Eater (chapter2.md §11)
  // Act 1 (100-60%, phase 0): tether {radius: 5}, chain_sweep, snap, chain_slam.
  // Act 2 (60-30%, phases 1..3 at 60/50/40%): breaks tether, summons 3+2+2 = 7 moon_hounds, pounce, howl, feed (r4, 1.5%).
  // Act 3 (<30%, phase 4 Eclipse): EvMonsterPhase 4 + ringShrink (10 -> 6 over 20s, 4%/s arcane) + moonbite (r2.4 + 4s arcane pool).
  {
    id: 'volgan',
    name: '噬月者·沃尔甘',
    level: 19,
    hp: 14000,
    damage: 36,
    defense: 20,
    speed: 62,
    aggroRange: 9,
    attackRange: 2.2,
    attackSpeed: 1100,
    expReward: 400,
    goldReward: [50, 100],
    spriteKey: 'monster_volgan',
    elite: true,
    animCategory: 'beast',
    family: 'moonbitten',
    hitCapHeroMaxHpPct: HIT_CAP,
    corpse: { leaves: 'remains' },
    tether: { radius: 5 },
    abilities: [
      // Act 1..3 melee sweep
      {
        id: 'chain_sweep', kind: 'cone', clip: 'Attack02', windupMs: 800, cooldownMs: 5000,
        aim: 'hero', shape: { radius: 3.2, arcDeg: 140 }, dmgMul: 1.3, priority: 1,
      },
      // Act 1..3 forward snap bleed
      {
        id: 'snap', kind: 'line', clip: 'Snap', windupMs: 700, cooldownMs: 7000, rangeMax: 4,
        aim: 'hero', shape: { length: 4, width: 1.4 }, dmgMul: 1.6, status: { type: 'bleed', ms: 3000, value: 8 }, priority: 2,
      },
      // Act 1 only (switched off in phase 1): reaches past the 5-tile tether
      {
        id: 'chain_slam', kind: 'circle', clip: 'Cast01', windupMs: 900, cooldownMs: 8000, rangeMin: 4, rangeMax: 9,
        aim: 'heroAtWindup', shape: { radius: 2 }, dmgMul: 1.5, status: { type: 'slow', ms: 2000, value: 30 }, priority: 3,
      },
      // Act 2..3 (switched on in phase 1): dash pounce
      {
        id: 'pounce', kind: 'line', clip: 'Pounce', windupMs: 800, cooldownMs: 7000, rangeMin: 3, rangeMax: 6,
        aim: 'hero', shape: { length: 6, width: 1.6 }, dmgMul: 1.6, dash: true, priority: 3,
      },
      // Act 2..3 (switched on in phase 1): pack haste call
      {
        id: 'howl', kind: 'call', clip: 'Cast02', windupMs: 1000, cooldownMs: 14000, rangeMax: 12,
        aim: 'self', buff: { stat: 'attackSpeed', mul: 1.2, ms: 5000, radius: 12, family: 'moonbitten' }, priority: 2,
      },
      // Act 3 only (switched on in phase 4): Eclipse Moonbite + 4s arcane moon-tarnish hazard pool
      {
        id: 'moonbite', kind: 'circle', clip: 'Cast01', windupMs: 900, cooldownMs: 9000, rangeMax: 8,
        aim: 'heroAtWindup', shape: { radius: 2.4 }, dmgMul: 1.7, damageType: 'arcane', priority: 4,
        hazard: { durationMs: 4000, tickMs: 500, tickDmgMul: 0.15, shape: { kind: 'circle', radius: 2.4 } },
      },
    ],
    phases: [
      // Phase 1 (<60%): The Chain Breaks — tether dropped, +3 moon_hounds, feed enabled
      {
        hpBelowPct: 60, enterAction: 'roar', speedMul: 1.15,
        abilitiesOff: ['chain_slam'], abilitiesOn: ['pounce', 'howl'],
        summons: [
          {
            monsterId: 'moon_hound', count: 3, at: 'anchors',
            anchors: [{ col: 85, row: 91 }, { col: 91, row: 95 }, { col: 94, row: 87 }],
            delayMs: 1200, respawns: 0,
          },
        ],
        feed: { radius: 4, healPct: 1.5, delayMs: 1500 },
        stinger: 'stinger_volgan_chain_break',
      },
      // Phase 2 (<50%): Second hound wave (+2 moon_hounds)
      {
        hpBelowPct: 50, speedMul: 1.15,
        summons: [
          {
            monsterId: 'moon_hound', count: 2, at: 'anchors',
            anchors: [{ col: 85, row: 91 }, { col: 94, row: 87 }],
            delayMs: 1200, respawns: 0,
          },
        ],
        feed: { radius: 4, healPct: 1.5, delayMs: 1500 },
      },
      // Phase 3 (<40%): Third hound wave (+2 moon_hounds, total 7)
      {
        hpBelowPct: 40, speedMul: 1.15,
        summons: [
          {
            monsterId: 'moon_hound', count: 2, at: 'anchors',
            anchors: [{ col: 91, row: 95 }, { col: 85, row: 91 }],
            delayMs: 1200, respawns: 0,
          },
        ],
        feed: { radius: 4, healPct: 1.5, delayMs: 1500 },
      },
      // Phase 4 (<30%): Eclipse — ringShrink 10 -> 6 over 20s (4%/s arcane) + moonbite
      {
        hpBelowPct: 30, enterAction: 'roar', speedMul: 1.25, attackSpeedMul: 1.25,
        abilitiesOn: ['moonbite'],
        arena: { kind: 'ringShrink', fromR: 10, toR: 6, overMs: 20000, dpsPctMaxHp: 4, damageType: 'arcane' },
        stinger: 'stinger_volgan_eclipse',
      },
    ],
    lootTable: [
      { quality: 'magic', dropRate: 0.4 },
      { quality: 'rare', dropRate: 0.2 },
      { quality: 'legendary', dropRate: 0.04 },
    ],
  },
];
