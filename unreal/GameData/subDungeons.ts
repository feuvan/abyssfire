/**
 * Sub-dungeon definitions — separate map areas accessible via entrance tiles.
 * Each has own spawns, a mini-boss, and an exit back to the parent zone.
 * Sub-dungeon entrances are interactable objects on the parent zone map.
 *
 * Dark remake (unreal/Docs/dark-remake/, Wave 3 package 3B): this module replaces the web's `src/data/subDungeons.ts`
 * (GameData/redirects.json). The web's two generated sub-dungeons stay as copied (nothing enters them: the core does
 * not port their generator; Chapters 3 and 5 are behind the sealed gate, DECISIONS W7). Chapter 1 adds 信者之坑 / the
 * Pit of the Faithful (`sub_rf_pit`, ./maps/sub_rf_pit.ts: hand-authored, entered from the Red Field) and its guardian,
 * 掘坑官 / the Pitwarden.
 */

import type { SubDungeonMapData, MonsterDefinition } from './types';
import { SubRfPitMap } from './maps/sub_rf_pit';
import { SubHwBarrowMap } from './maps/sub_hw_barrow';
import { SubDwarfMineMap } from './maps/sub_dwarf_mine';
import { SubDemonAltarMap } from './maps/sub_demon_altar';

// ─── Sub-Dungeon 1: Abandoned Dwarf Mine (Anvil Mountains — M5.3 hand-authored) ───
export const subDungeonDwarfMine: SubDungeonMapData = SubDwarfMineMap;

// ─── Sub-Dungeon 2: Demon Altar Cavern (Abyss Rift — M5.3 hand-authored) ───
export const subDungeonDemonAltar: SubDungeonMapData = SubDemonAltarMap;

/** Sub-dungeon mini-boss definitions. */
export const SubDungeonMiniBosses: Record<string, MonsterDefinition> = {
  sub_mine_guardian: {
    id: 'sub_mine_guardian',
    name: '矿道铁卫',
    level: 26,
    hp: 1300,
    damage: 42,
    defense: 38,
    speed: 28,
    aggroRange: 8,
    attackRange: 2.0,
    attackSpeed: 1500,
    expReward: 280,
    goldReward: [45, 90],
    spriteKey: 'monster_sub_mine_guardian',
    elite: true,
    isMiniBoss: true,
    isSubDungeonMiniBoss: true,
    animCategory: 'large',
    hitCapHeroMaxHpPct: 35,
    abilities: [
      {
        id: 'pickaxe_cleave', kind: 'cone', clip: 'Attack02', windupMs: 750, cooldownMs: 5500,
        aim: 'hero', shape: { radius: 2.8, arcDeg: 120 }, dmgMul: 1.4, priority: 1,
      },
      {
        id: 'cave_in', kind: 'circle', clip: 'Cast01', windupMs: 850, cooldownMs: 8000, rangeMax: 6.0,
        aim: 'heroAtWindup', shape: { radius: 2.4 }, dmgMul: 1.5, status: { type: 'slow', ms: 2500, value: 35 }, priority: 2,
      },
    ],
    lootTable: [
      { quality: 'magic', dropRate: 0.9 },
      { quality: 'rare', dropRate: 0.5 },
      { quality: 'legendary', dropRate: 0.05 },
    ],
  },
  sub_altar_keeper: {
    id: 'sub_altar_keeper',
    name: '祭坛守卫者',
    level: 46,
    hp: 3800,
    damage: 72,
    defense: 45,
    speed: 48,
    aggroRange: 9,
    attackRange: 3.0,
    attackSpeed: 950,
    expReward: 520,
    goldReward: [120, 240],
    spriteKey: 'monster_sub_altar_keeper',
    elite: true,
    isMiniBoss: true,
    isSubDungeonMiniBoss: true,
    animCategory: 'demonic',
    hitCapHeroMaxHpPct: 35,
    abilities: [
      {
        id: 'abyss_slash', kind: 'cone', clip: 'Attack02', windupMs: 750, cooldownMs: 5500,
        aim: 'hero', shape: { radius: 3.2, arcDeg: 130 }, dmgMul: 1.4, damageType: 'arcane', priority: 1,
      },
      {
        id: 'blood_ritual', kind: 'circle', clip: 'Cast01', windupMs: 850, cooldownMs: 8500, rangeMax: 7.0,
        aim: 'heroAtWindup', shape: { radius: 2.5 }, dmgMul: 1.55, damageType: 'fire', priority: 2,
        hazard: { durationMs: 4500, tickMs: 500, tickDmgMul: 0.18, shape: { kind: 'circle', radius: 2.5 } },
      },
    ],
    lootTable: [
      { quality: 'rare', dropRate: 0.8 },
      { quality: 'legendary', dropRate: 0.12 },
      { quality: 'set', dropRate: 0.05 },
    ],
  },
  // ─── Chapter 1 (dark remake): 掘坑官 / the Pitwarden, the Pit of the Faithful's guardian (monsters.md §2.0, §2.2) ───
  // An Unburied officer with a ditching spade: he dug the pits before the battle "for whoever won't hold" (lore_rf_02)
  // and still digs one that is already full. He stands in the Pitwarden's Cut behind two shieldbearers
  // (./maps/sub_rf_pit.ts); S7 `q_rf_the_pit` kills him, and the Pit cannot be cleansed while he stands.
  // Numbers: the §2.0 row (Lv 8, 11 defence, speed 40, aggro 7, reach 1.8, a chop every 1500 ms, 20-40 gold, 110 exp)
  // but for his life and his damage (DR9 *3B review*): 1500 and 28 where the row says 420 and 17. The hero S7 sends
  // down is Lv 9-10. At 420 the frame-perfect warrior's fight lasted 1.4 s at the median; at 3B's 840 it lasted 3-7 s
  // by class and the Pit as a whole was the safest stretch of the chapter (the largest hit taken inside 0.6-2.8 % of
  // the hero's life at the median, against 7-12 % on the surface): the review asked for a Pit that registers. At
  // 1500 / 28, with his two shieldbearers now his guard (one pack: ./maps/sub_rf_pit.ts), the fight is 6 / 10 / 20 s
  // at the median (warrior / mage / rogue), the largest hit inside 3.8-7.6 % of life at the median and up to 21 % (the
  // hit cap is 35 %), Dig in every fight, a second Dig in most of the rogue's. The playthrough sweep pins floors for
  // both (the guardian's fight, the largest hit inside).
  // Clips and beats are the art lane's (Art/Export/manifest.json SK_Mon_Pitwarden `abilities`): Attack01 the chop
  // (Contact 620), Attack02 the sweep (Contact 700), Cast01 Dig (Plant 330, Contact 800).
  sub_pitwarden: {
    id: 'sub_pitwarden',
    name: '掘坑官',
    level: 8,
    hp: 1500,
    damage: 28,
    defense: 11,
    speed: 40,
    aggroRange: 7,
    attackRange: 1.8,
    attackSpeed: 1500,
    expReward: 110,
    goldReward: [20, 40],
    spriteKey: 'monster_sub_pitwarden',
    elite: true,
    isMiniBoss: true,
    isSubDungeonMiniBoss: true,
    animCategory: 'humanoid',
    family: 'unburied',
    hitCapHeroMaxHpPct: 35,
    // 3B review: one pack with his two shieldbearers (the map's `guard` entry). A guard that is provoked brings him
    // from anywhere in the Cut; his own alarm wakes the two (they stand dormant until then).
    packAggro: 12,
    abilities: [
      // 掘 Dig: he drives the spade in (Cast01; the blade bites at 330 ms) and a crimson line of 4 tiles toward where
      // the hero stood collapses 800 ms after the windup began: x1.2 and slow 30 % for 2.5 s. Every 12 s, and his
      // opener: a ranged special (rangeMax past his 2.16-tile swing reach), so it meets a hero walking in.
      {
        id: 'dig', kind: 'line', clip: 'Cast01', windupMs: 800, cooldownMs: 12000, rangeMax: 4, aim: 'heroAtWindup',
        shape: { length: 4, width: 1 }, dmgMul: 1.2, status: { type: 'slow', ms: 2500, value: 30 }, priority: 2,
      },
      // 铲扫 Spade Sweep: a 100 degree cone r2.2 toward where the hero stood, 700 ms (Attack02: the mini-boss windup
      // floor), x1.3; every 6 s.
      {
        id: 'spade_sweep', kind: 'cone', clip: 'Attack02', windupMs: 700, cooldownMs: 6000, initialCooldownMs: 2500,
        aim: 'heroAtWindup', shape: { radius: 2.2, arcDeg: 100 }, dmgMul: 1.3, priority: 1,
      },
    ],
    // His fall is the cleanse's beat: remains, never raised or eaten (the art's `corpse.guard`).
    corpse: { leaves: 'remains' },
    // 3B review: the Corpseherd's table (miniBosses.ts), no richer - he is a Lv 8 side-quest guardian, not the web's
    // Lv 26 mine guardian whose table 3B had copied. He drops it once per save (the core: a guardian killed again is
    // spent and pays nothing).
    lootTable: [
      { quality: 'magic', dropRate: 0.8 },
      { quality: 'rare', dropRate: 0.35 },
      { quality: 'legendary', dropRate: 0.03 },
    ],
  },
  // ─── Chapter 2 (dark remake): 树根守墓者·维斯坦 / Wystan the Rootbound (chapter2.md §9.2) ───
  sub_rootbound: {
    id: 'sub_rootbound',
    name: '缚根首灯·威斯坦',
    level: 19,
    hp: 4000,
    damage: 34,
    defense: 18,
    speed: 24,
    aggroRange: 9,
    attackRange: 2.2,
    attackSpeed: 1600,
    expReward: 260,
    goldReward: [30, 60],
    spriteKey: 'monster_sub_rootbound',
    elite: true,
    isMiniBoss: true,
    isSubDungeonMiniBoss: true,
    animCategory: 'humanoid',
    family: 'wooddead',
    hitCapHeroMaxHpPct: 35,
    packAggro: 12,
    tether: { radius: 1.5 },
    abilities: [
      {
        id: 'lantern_beam', kind: 'line', clip: 'Cast01', windupMs: 900, cooldownMs: 6000, rangeMax: 10,
        aim: 'heroAtWindup', shape: { length: 10, width: 1.2 }, dmgMul: 1.4, damageType: 'fire', priority: 2,
      },
      {
        id: 'root_burst', kind: 'circle', clip: 'Cast03', windupMs: 800, cooldownMs: 5000, initialCooldownMs: 2000, rangeMax: 10,
        aim: 'heroAtWindup', shape: { radius: 1.8 }, dmgMul: 1.2, status: { type: 'slow', ms: 2000, value: 40 }, priority: 2,
      },
      {
        id: 'root_sweep', kind: 'cone', clip: 'Attack02', windupMs: 700, cooldownMs: 5000,
        aim: 'heroAtWindup', shape: { radius: 3, arcDeg: 160 }, dmgMul: 1.3, priority: 1,
      },
      {
        id: 'lights_out', kind: 'ring', clip: 'Cast02', windupMs: 1000, cooldownMs: 10000, rangeMax: 10,
        aim: 'self', shape: { radius: 10, innerRadius: 2.5 }, dmgMul: 1.5, damageType: 'arcane', priority: 3,
      },
    ],
    phases: [
      {
        hpBelowPct: 50, enterAction: 'roar', attackSpeedMul: 1.2,
        abilitiesOn: ['lights_out'],
        summons: [
          {
            monsterId: 'hanged_one', count: 2, at: 'anchors',
            anchors: [{ col: 20, row: 20 }, { col: 28, row: 20 }],
            delayMs: 1200, respawns: 0,
          },
        ],
      },
    ],
    corpse: { leaves: 'remains' },
    lootTable: [
      { quality: 'magic', dropRate: 0.9 },
      { quality: 'rare', dropRate: 0.5 },
      { quality: 'legendary', dropRate: 0.05 },
    ],
  },
};

/** All sub-dungeon map data indexed by sub-dungeon ID. */
export const AllSubDungeons: Record<string, SubDungeonMapData> = {
  sub_dwarf_mine: subDungeonDwarfMine,
  sub_demon_altar: subDungeonDemonAltar,
  sub_rf_pit: SubRfPitMap,
  sub_hw_barrow: SubHwBarrowMap,
};

/** Map from parent zone ID → sub-dungeon IDs available in that zone. */
export const SubDungeonsByZone: Record<string, string[]> = {
  anvil_mountains: ['sub_dwarf_mine'],
  abyss_rift: ['sub_demon_altar'],
  emerald_plains: ['sub_rf_pit'],
  twilight_forest: ['sub_hw_barrow'],
};
