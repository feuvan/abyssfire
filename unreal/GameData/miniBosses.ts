import type { MonsterDefinition, DialogueTree } from './types';

/**
 * Mini-boss definitions — one per zone, distinct from final bosses.
 * Each has elite: true, pre-fight dialogue, and guaranteed enhanced loot.
 */

// ─── Zone 1: 赤幡原 / The Red Field (dark remake, Docs/dark-remake/chapter1.md §10, monsters.md §2.5) ───
// 尸牧婆 / the Corpseherd: a washerwoman from the crusade's baggage train who keeps the dead walking "home". On the main
// path (M3). A ranged elite (range 3.0 authored, so the exporter's DECISIONS M5 override is gone) whose bell-toll bolt
// slows; Wave 2 (package 2F): Call the Flock (two raised at the pull, then one every 8 s, at most 3 alive; they collapse
// when she dies), the kite and Keen (chapter1.md §10). The Sheepfold's six seated dead are map corpse seeds
// (maps/emerald_plains.ts).
// 2F review: 600 HP (was 300). The main path brings the hero at Lv 10 (DR9's exp flow), where 300 HP died before Keen;
// at 600 every class sees the opening raise and, in most fights, Keen (500 left the warrior's Keen at 55-80 % of fights);
// the 8 s repeat raise is for a slower or earlier hero (chapter1.md §10, §19). More (1200+) made an early Lv 5 meeting a
// two-minute fight. She now has more life than the web's zone-2 mini-boss (520), which stays behind the sealed east gate
// (W7) until Chapter 2 is remade.
// 3B: 700 HP. With the Pit on the route before her (S7's skill point, the Pitwarden's drop) the warrior's Keen was back
// at 60-80 % of the fights per sweep at 600 (the acceptance is 60 %); at 700 it is 75-100 %.
export const miniBossEmeraldPlains: MonsterDefinition = {
  id: 'miniboss_corpseherd',
  name: '尸牧婆',
  level: 6,
  hp: 700,
  damage: 15,
  defense: 10,
  speed: 45,
  aggroRange: 7,
  attackRange: 3.0,
  attackSpeed: 1300,
  expReward: 95,
  goldReward: [15, 30],
  spriteKey: 'monster_miniboss_corpseherd',
  elite: true,
  isMiniBoss: true,
  animCategory: 'humanoid',
  // The Unburied (1B review; monsters.md §1.2: her breach-violet eyes are the Unburied marker): dead, the bell never
  // tolled for her (chapter1.md §10). Her voice stays the authored human lullaby and handbell (monsters.md §2.5 Sound).
  family: 'unburied',
  // The bell-toll bolt: a breach-violet ripple (DR5) that slows 20 % for 2 s on every hit.
  projectileColor: 0xb02fd0,
  onHitStatus: [{ status: 'slow', chance: 1, value: { kind: 'fixed', amount: 20 }, durationMs: 2000 }],
  hitCapHeroMaxHpPct: 35,
  abilities: [
    // 召羊 Call the Flock at the pull: she rings her bell (Cast01) and two corpses within 6 tiles stand as footmen at 40 %
    // life (no exp or loot, never respawn) under breach-violet markers for 900 ms; once per fight.
    {
      id: 'call_the_flock_pull', kind: 'raise', clip: 'Cast01', windupMs: 900, cooldownMs: 600000, rangeMax: 12, aim: 'corpse',
      priority: 2,
      summon: { monsterId: 'risen_footman', count: 2, at: 'corpse', radius: 6, capAlive: 3, hpPct: 40 },
    },
    // Then one every 8 s: at most 3 alive, at most one raise per 8 s (with the pull's two, the window holds the next).
    {
      id: 'call_the_flock', kind: 'raise', clip: 'Cast01', windupMs: 900, cooldownMs: 8000, initialCooldownMs: 8000, rangeMax: 12,
      aim: 'corpse', priority: 1,
      summon: { monsterId: 'risen_footman', count: 1, at: 'corpse', radius: 6, capAlive: 3, perWindowCap: 1, windowMs: 8000, hpPct: 40 },
    },
    // Keen (below 50 %): a crimson circle r4 round her, 800 ms (Cast02, FX_Keen), slow 25 % for 3 s and no damage
    // (chapter1.md §10; 2F review: a status-only strike, dmgMul 0); every 12 s (the design names no cooldown).
    {
      id: 'keen', kind: 'circle', clip: 'Cast02', windupMs: 800, cooldownMs: 12000, hpBelowPct: 50, aim: 'self',
      shape: { radius: 4 }, dmgMul: 0, status: { type: 'slow', ms: 3000, value: 25 },
    },
  ],
  // She holds 2-3 tiles from the hero (chapter1.md §10's 3-5 band fitted to her range 3.0, decision M5: a kite ends
  // within the attack range; 2F outcomes).
  kite: { min: 2, max: 3 },
  // Her body is a story beat (cs_rf_herd): remains, never raised or eaten.
  corpse: { leaves: 'remains' },
  lootTable: [
    { quality: 'magic', dropRate: 0.8 },
    { quality: 'rare', dropRate: 0.35 },
    { quality: 'legendary', dropRate: 0.03 },
  ],
};

// ─── Zone 2: 绳林 / The Hanging Wood (dark remake, Docs/dark-remake/chapter2.md §10) ───
// 绳林领唱 / The Cantor of the Hanged (Brother Aldwin, turned): raises Hanged from the Chantry's six corpse seeds,
// dark-bell aura (`wooddead` attackSpeed x1.2), and safe-inside ring strike `the_rest` below 50% HP.
export const miniBossTwilightForest: MonsterDefinition = {
  id: 'miniboss_cantor',
  name: '绳林领唱',
  level: 17,
  hp: 2400,
  damage: 30,
  defense: 16,
  speed: 46,
  aggroRange: 8,
  attackRange: 5.0,
  attackSpeed: 1400,
  expReward: 240,
  goldReward: [25, 50],
  spriteKey: 'monster_miniboss_cantor',
  elite: true,
  isMiniBoss: true,
  animCategory: 'humanoid',
  family: 'wooddead',
  projectileColor: 0x9fe0c8,
  onHitStatus: [{ status: 'slow', chance: 1, value: { kind: 'fixed', amount: 20 }, durationMs: 2000 }],
  hitCapHeroMaxHpPct: 35,
  abilities: [
    // Opening raise: two bodies at the pull (60s cooldown, immediate)
    {
      id: 'open_verse', kind: 'raise', clip: 'Cast01', windupMs: 900, cooldownMs: 60000, rangeMax: 12, aim: 'corpse',
      priority: 3,
      summon: { monsterId: 'hanged_one', count: 2, at: 'corpse', radius: 7, capAlive: 3, hpPct: 50 },
    },
    // Repeat raise: Lead the Verse, every 8s up to 3 alive
    {
      id: 'lead_verse', kind: 'raise', clip: 'Cast01', windupMs: 900, cooldownMs: 8000, initialCooldownMs: 8000, rangeMax: 12,
      aim: 'corpse', priority: 2,
      summon: { monsterId: 'hanged_one', count: 1, at: 'corpse', radius: 7, capAlive: 3, perWindowCap: 1, windowMs: 8000, hpPct: 50 },
    },
    // The Rest (below 50%): safe-inside ring (outer 5, inner 2) — step in to him or out past 5
    {
      id: 'the_rest', kind: 'ring', clip: 'Cast02', windupMs: 900, cooldownMs: 12000, hpBelowPct: 50, aim: 'self',
      shape: { radius: 5, innerRadius: 2 }, dmgMul: 1.2, damageType: 'arcane',
      status: { type: 'slow', ms: 3000, value: 30 }, priority: 1,
    },
  ],
  aura: { stat: 'attackSpeed', mul: 1.2, radius: 6, family: 'wooddead' },
  kite: { min: 3, max: 5 },
  corpse: { leaves: 'remains' },
  lootTable: [
    { quality: 'magic', dropRate: 0.8 },
    { quality: 'rare', dropRate: 0.35 },
    { quality: 'legendary', dropRate: 0.03 },
  ],
};

// ─── Zone 3: Anvil Mountains (M5: telegraphed Iron Guardian kit + Phase 2 Bulwark) ───
export const miniBossAnvilMountains: MonsterDefinition = {
  id: 'miniboss_iron_guardian',
  name: '铁甲守卫',
  level: 24,
  hp: 1650,
  damage: 40,
  defense: 35,
  speed: 32,
  aggroRange: 7,
  attackRange: 2.0,
  attackSpeed: 1500,
  expReward: 260,
  goldReward: [40, 80],
  spriteKey: 'monster_iron_guardian',
  elite: true,
  isMiniBoss: true,
  animCategory: 'large',
  hitCapHeroMaxHpPct: 35,
  abilities: [
    {
      id: 'anvil_sweep', kind: 'cone', clip: 'Attack02', windupMs: 750, cooldownMs: 5500,
      aim: 'hero', shape: { radius: 3.0, arcDeg: 130 }, dmgMul: 1.4, priority: 1,
    },
    {
      id: 'iron_shockwave', kind: 'circle', clip: 'Cast01', windupMs: 850, cooldownMs: 8000, rangeMax: 5.5,
      aim: 'self', shape: { radius: 3.4 }, dmgMul: 1.5, status: { type: 'slow', ms: 2500, value: 35 }, priority: 2,
    },
    {
      id: 'bulwark_call', kind: 'buff', clip: 'Cast02', windupMs: 800, cooldownMs: 14000, hpBelowPct: 60,
      aim: 'self', buff: { stat: 'damage', mul: 1.25, ms: 6000, radius: 0 }, priority: 3,
    },
  ],
  phases: [
    { hpBelowPct: 50, enterAction: 'roar', speedMul: 1.2, attackSpeedMul: 1.18 },
  ],
  lootTable: [
    { quality: 'magic', dropRate: 0.8 },
    { quality: 'rare', dropRate: 0.45 },
    { quality: 'legendary', dropRate: 0.05 },
  ],
};

// ─── Zone 4: Scorching Desert (M5: telegraphed Sand Wraith kit + Phase 2 Mirage) ───
export const miniBossScorchingDesert: MonsterDefinition = {
  id: 'miniboss_sand_wraith',
  name: '沙漠亡灵',
  level: 34,
  hp: 2400,
  damage: 52,
  defense: 30,
  speed: 65,
  aggroRange: 8,
  attackRange: 3.0,
  attackSpeed: 1000,
  expReward: 380,
  goldReward: [65, 130],
  spriteKey: 'monster_sand_wraith',
  elite: true,
  isMiniBoss: true,
  animCategory: 'demonic',
  hitCapHeroMaxHpPct: 35,
  abilities: [
    {
      id: 'mirage_lunge', kind: 'line', clip: 'Attack02', windupMs: 700, cooldownMs: 6000, rangeMin: 2.5, rangeMax: 6.5,
      aim: 'hero', shape: { length: 6.0, width: 1.5 }, dmgMul: 1.45, dash: true, priority: 2,
    },
    {
      id: 'blinding_dust', kind: 'cone', clip: 'Cast01', windupMs: 750, cooldownMs: 7500,
      aim: 'hero', shape: { radius: 3.8, arcDeg: 110 }, dmgMul: 1.3, status: { type: 'slow', ms: 3000, value: 40 }, priority: 1,
    },
    {
      id: 'sand_vortex', kind: 'circle', clip: 'Cast02', windupMs: 900, cooldownMs: 9500, rangeMax: 7.5,
      aim: 'heroAtWindup', shape: { radius: 2.6 }, dmgMul: 1.55, damageType: 'fire', priority: 3,
      hazard: { durationMs: 4500, tickMs: 500, tickDmgMul: 0.18, shape: { kind: 'circle', radius: 2.6 } },
    },
  ],
  phases: [
    { hpBelowPct: 50, enterAction: 'roar', speedMul: 1.25, attackSpeedMul: 1.2 },
  ],
  lootTable: [
    { quality: 'magic', dropRate: 0.7 },
    { quality: 'rare', dropRate: 0.5 },
    { quality: 'legendary', dropRate: 0.08 },
  ],
};

// ─── Zone 5: Abyss Rift (M5: telegraphed Void Herald kit + Phase 2 Rift Call) ───
export const miniBossAbyssRift: MonsterDefinition = {
  id: 'miniboss_void_herald',
  name: '虚空先驱',
  level: 44,
  hp: 3800,
  damage: 66,
  defense: 42,
  speed: 52,
  aggroRange: 8,
  attackRange: 3.5,
  attackSpeed: 1000,
  expReward: 480,
  goldReward: [110, 220],
  spriteKey: 'monster_void_herald',
  elite: true,
  isMiniBoss: true,
  animCategory: 'demonic',
  hitCapHeroMaxHpPct: 35,
  abilities: [
    {
      id: 'void_beam', kind: 'line', clip: 'Cast01', windupMs: 800, cooldownMs: 6500, rangeMax: 7.5,
      aim: 'hero', shape: { length: 7.5, width: 1.6 }, dmgMul: 1.55, damageType: 'arcane', priority: 2,
    },
    {
      id: 'rift_eruption', kind: 'circle', clip: 'Cast02', windupMs: 850, cooldownMs: 9000, rangeMax: 8.0,
      aim: 'heroAtWindup', shape: { radius: 2.6 }, dmgMul: 1.6, damageType: 'arcane', priority: 3,
      hazard: { durationMs: 4500, tickMs: 500, tickDmgMul: 0.18, shape: { kind: 'circle', radius: 2.6 } },
    },
    {
      id: 'shadow_call', kind: 'summon', clip: 'Cast02', windupMs: 900, cooldownMs: 16000, initialCooldownMs: 5000,
      rangeMax: 12, aim: 'self', priority: 1,
      summon: { monsterId: 'imp', count: 2, at: 'self', radius: 3.0, capAlive: 3, hpPct: 50 },
    },
  ],
  phases: [
    { hpBelowPct: 50, enterAction: 'roar', speedMul: 1.2, attackSpeedMul: 1.2 },
  ],
  lootTable: [
    { quality: 'rare', dropRate: 0.75 },
    { quality: 'legendary', dropRate: 0.12 },
    { quality: 'set', dropRate: 0.05 },
  ],
};

/** All mini-boss definitions indexed by zone map ID. */
export const MiniBossByZone: Record<string, MonsterDefinition> = {
  emerald_plains: miniBossEmeraldPlains,
  twilight_forest: miniBossTwilightForest,
  anvil_mountains: miniBossAnvilMountains,
  scorching_desert: miniBossScorchingDesert,
  abyss_rift: miniBossAbyssRift,
};

// ─── Pre-fight Dialogue Trees (3+ lines each) ────────────────────────

export const MiniBossDialogues: Record<string, DialogueTree> = {
  // chapter1.md §10: the Corpseherd holds (Taunt) until the three lines are dismissed.
  miniboss_corpseherd: {
    startNodeId: 'line1',
    nodes: {
      line1: {
        id: 'line1',
        text: '嘘……别惊了我的羊群。',
        nextNodeId: 'line2',
      },
      line2: {
        id: 'line2',
        text: '我的两个儿子也在里面。我领着他们走，一圈，又一圈。',
        nextNodeId: 'line3',
      },
      line3: {
        id: 'line3',
        text: '天快黑了，他们得回家。你挡着路了。',
        isEnd: true,
      },
    },
  },
  miniboss_cantor: {
    startNodeId: 'line1',
    nodes: {
      line1: {
        id: 'line1',
        text: '是你啊，孩子。来，站近些，一起唱。',
        nextNodeId: 'line2',
      },
      line2: {
        id: 'line2',
        text: '我替每个名字念经，念到忘了念给谁。那声音说：那就别让他们走。',
        nextNodeId: 'line3',
      },
      line3: {
        id: 'line3',
        text: '你听。钟垒的，绳林的，都在。一个也没有被忘记。',
        isEnd: true,
      },
    },
  },
  miniboss_iron_guardian: {
    startNodeId: 'line1',
    nodes: {
      line1: {
        id: 'line1',
        text: '矮人的铁砧……已经沉寂了千年。你踏入这古老的领地，就必须面对守卫者的审判。',
        nextNodeId: 'line2',
      },
      line2: {
        id: 'line2',
        text: '我是远古矮人锻造的铁甲守卫，被赋予了守护山脉遗迹的使命。任何入侵者都将化为废铁。',
        nextNodeId: 'line3',
      },
      line3: {
        id: 'line3',
        text: '在这座山脉的深处，沉睡着矮人王朝最后的秘宝。而你，绝不能活着离开这里！',
        isEnd: true,
      },
    },
  },
  miniboss_sand_wraith: {
    startNodeId: 'line1',
    nodes: {
      line1: {
        id: 'line1',
        text: '灼热的沙风中……你听到了吗？那是千年前毁灭的沙漠王国中亡魂的哀嚎。',
        nextNodeId: 'line2',
      },
      line2: {
        id: 'line2',
        text: '我曾是沙漠王国的大祭司，如今化为不死的亡灵。火焰裂隙的力量让我重生，也让我永受诅咒。',
        nextNodeId: 'line3',
      },
      line3: {
        id: 'line3',
        text: '这片沙漠之下埋藏着王国覆灭的真相。你想知道？那就用你的鲜血来换取答案吧！',
        nextNodeId: 'line4',
      },
      line4: {
        id: 'line4',
        text: '沙漠的怒火将吞噬一切……准备好了吗，冒险者？',
        isEnd: true,
      },
    },
  },
  miniboss_void_herald: {
    startNodeId: 'line1',
    nodes: {
      line1: {
        id: 'line1',
        text: '深渊之门即将完全打开……你来得太迟了，凡人。虚空的意志不可阻挡。',
        nextNodeId: 'line2',
      },
      line2: {
        id: 'line2',
        text: '我是虚空先驱，深渊裂隙的第一使者。在魔王降临之前，我的使命是清除所有障碍。',
        nextNodeId: 'line3',
      },
      line3: {
        id: 'line3',
        text: '你以为封印深渊就能拯救这个世界？天真。深渊的力量早已渗透到了每一个角落。',
        nextNodeId: 'line4',
      },
      line4: {
        id: 'line4',
        text: '来吧，让我看看人类最后的挣扎！虚空的黑暗将是你的归宿！',
        isEnd: true,
      },
    },
  },
};

/** Mini-boss spawn positions per zone (col, row on the 120×120 grid).
 *  Placed in distinct, non-camp locations away from final bosses. */
export const MiniBossSpawns: Record<string, { col: number; row: number }> = {
  emerald_plains: { col: 60, row: 55 },
  twilight_forest: { col: 55, row: 30 },
  anvil_mountains: { col: 50, row: 70 },
  scorching_desert: { col: 70, row: 50 },
  abyss_rift: { col: 45, row: 55 },
};
