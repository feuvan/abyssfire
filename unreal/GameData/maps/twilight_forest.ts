import type { MapData } from '../types';

// Tile/collision arrays are generated at runtime by MapGenerator
// Size: 120x120 (expanded from 80x80 for deeper exploration)
// Tile types: 0=grass, 1=dirt_path, 2=stone, 3=water, 4=wall, 5=camp_ground

/**
 * Chapter 2 of the dark remake: 绳林 / The Hanging Wood (Docs/dark-remake/chapter2.md §2, §14). The zone id stays
 * `twilight_forest` and the generator theme stays `forest`.
 *
 * Package 4A step 1 (the dry run, DECISIONS DR19): the map baseline only. Generator inputs kept (chapter2.md §14): seed
 * and theme, the 10 spawn entries' `col` / `row`, the three camps, playerStart, both exits, the two field-NPC tiles, the
 * hidden area, the three story decorations (positions and spriteType). The one golden re-baseline of this zone (the
 * Chapter 2 counterpart of DR4) adds the Root Barrow entrance below (79,95); its other inputs are landmarks outside this
 * file: the quest areas, explore spots and the fourth Well-Water clue in ../quests/all_quests.ts, `lore_tf_03`'s move
 * and the three echoes in ../loreCollectibles.ts.
 *
 * Not generator inputs, checked on the generated grid by CoreTests/tests/content_ch2_test.cpp: each pack's `at`
 * (stage H, DR17 item 7: where the pack stands; the entry's `col` / `row` keep feeding the generator). The roster is
 * still the web's (monsters, quests and story are the next 4A steps); the zone stays behind the sealed gate
 * (../config.ts `sealedGates`).
 *
 * Withheld until their content lands: the presentation theme `hangwood`, the `gallows_oak` mood region (90,90) r14
 * (its `zone_moods` row is §15's), the Chantry's corpse seeds (§10) and the dormant blocks (§14). The Crow Carts' safe
 * radius 4 (§3.1) waits for a per-camp radius in the core (the map has one `safeZoneRadius`; DR19 hands it to 4K), so the
 * zone keeps the default 9.
 */
export const TwilightForestMap: MapData = {
  id: 'twilight_forest',
  name: '暮色森林',
  cols: 120,
  rows: 120,
  tiles: [],
  collisions: [],
  theme: 'forest',
  seed: 24690,
  bgColor: '#141a22',
  // The 4A dry run (DECISIONS DR19) moved three `at` tiles of chapter2.md §14 (old -> new): entry 3 (14,40) -> (22,37) and
  // entry 10 (97,74) -> (101,77), whose ±3 placement boxes reached 9.06 / 9.0 tiles from the Hollow Mill / the Dark
  // Lantern (Chapter 1's bar, DR17 item 7: every member at least 12 from a camp centre and from playerStart); entry 4
  // (38,22) -> (39,22), whose dormant line north crossed the wall (38,20).
  spawns: [
    // Q1 — top-left quadrant
    { col: 25, row: 15, monsterId: 'skeleton', count: 8 },                             // 1 the Low Boughs (M1)
    { col: 40, row: 40, at: { col: 46, row: 48 }, monsterId: 'zombie', count: 6 },     // 2 Mosswick (M3's road east)
    { col: 15, row: 45, at: { col: 22, row: 37 }, monsterId: 'zombie', count: 8 },     // 3 the Sunk Wheel (M2)
    // Q2 — top-right quadrant
    { col: 80, row: 18, at: { col: 39, row: 22 }, monsterId: 'skeleton', count: 6 },   // 4 the Middle Boughs (M2)
    { col: 95, row: 40, at: { col: 70, row: 50 }, monsterId: 'skeleton', count: 5 },   // 5 the Lamp Line (M3, S6)
    // Q3 — bottom-left quadrant
    { col: 30, row: 70, monsterId: 'werewolf', count: 6 },                             // 6 the Wolf Run (S2)
    { col: 20, row: 95, monsterId: 'werewolf', count: 6 },                             // 7 Ashcoat's Den (S1)
    // Q4 — bottom-right quadrant
    { col: 85, row: 80, at: { col: 78, row: 74 }, monsterId: 'werewolf', count: 6 },   // 8 the Kennel Ruins
    { col: 90, row: 90, monsterId: 'werewolf_alpha', count: 1 },                       // 9 the Gallows-Oak (M4)
    { col: 100, row: 65, at: { col: 101, row: 77 }, monsterId: 'zombie', count: 4 },   // 10 the Chain Watch (M4)
  ],
  camps: [
    // 空磨坊 / the Hollow Mill, 鸦车 / the Crow Carts, 熄灯庐 / the Dark Lantern (§3.1).
    { col: 18, row: 52, npcs: ['blacksmith', 'merchant', 'quest_scout'] },
    { col: 105, row: 100, npcs: ['merchant'] },
    { col: 100, row: 62, npcs: ['forest_hermit'] },
  ],
  playerStart: { col: 3, row: 58 },
  exits: [
    { col: 0, row: 58, targetMap: 'emerald_plains', targetCol: 118, targetRow: 60 },
    // The east road to Chapter 3; sealed while ../config.ts `sealedGates` holds its row.
    { col: 119, row: 119, targetMap: 'anvil_mountains', targetCol: 2, targetRow: 58 },
  ],
  petSpawns: [
    { col: 70, row: 35, petId: 'pet_void_butterfly', chance: 0.08 },
    { col: 45, row: 100, petId: 'pet_void_butterfly', chance: 0.08 },
  ],
  levelRange: [8, 17] as [number, number],

  // ─── Field NPCs: Hedda's blind, Nora's shroud-yard ─────────────────────
  fieldNpcs: [
    { col: 60, row: 50, npcId: 'forest_tracker' },
    { col: 35, row: 85, npcId: 'forest_spirit_medium' },
  ],

  // ─── Hidden area: the Moon Shrine (tile, radius and rewards kept) ──────
  hiddenAreas: [
    {
      id: 'hidden_tf_moonlight_shrine',
      name: '月光祭坛',
      col: 110,
      row: 15,
      radius: 5,
      discoveryText: '在茂密的树冠缝隙中，一道银白色的月光照射在一座古老的祭坛上。这就是传说中能净化亡灵的月光祭坛！',
      rewards: [
        { type: 'chest', value: 'rare', col: 110, row: 15 },
        { type: 'lore', col: 112, row: 14 },
      ],
    },
  ],

  // ─── 根冢 / the Root Barrow mouth (chapter2.md §9.2): a generator input of the one re-baseline ───
  // 12.1 tiles from the Gallows-Oak's dais, outside the story boss's aggro. Sealed until the Barrow exists
  // (`sub_hw_barrow`, a later 4A step; the seal and its toast are not generator inputs, so unsealing moves no golden).
  subDungeonEntrances: [
    {
      id: 'entrance_hw_barrow',
      name: '根冢',
      col: 79,
      row: 95,
      targetSubDungeon: 'sub_hw_barrow',
      sealed: true,
      sealedTextKey: 'data.subDungeonSealed.entrance_hw_barrow',
    },
  ],

  // ─── Story decorations (positions and spriteType kept; text is the story package's) ───
  storyDecorations: [
    {
      id: 'story_tf_skeletal_patrol',
      name: '巡逻亡灵遗骸',
      description: '数具身着铠甲的骷髅散落在林间小道旁。从他们的阵型来看，这曾是一支巡逻队。铠甲上的徽章表明他们是森林守卫骑士团的成员——在暮色降临时，他们是第一批牺牲的人。',
      col: 48, row: 28,
      spriteType: 'skeletal_remains',
    },
    {
      id: 'story_tf_corrupted_shrine',
      name: '被腐蚀的神龛',
      description: '一座本应供奉森林之神的小型神龛，如今被黑暗能量彻底腐蚀。神像面目模糊，周围的石板上渗出淡淡的紫色雾气。有人在神龛前留下了枯萎的花束。',
      col: 72, row: 60,
      spriteType: 'broken_altar',
    },
    {
      id: 'story_tf_ancient_tree_stump',
      name: '千年古树残桩',
      description: '一棵巨大的古树被拦腰折断，树桩的直径超过十人合抱。年轮中心处散发着微弱的绿光——这是森林生命之树的一部分。即使被摧毁，它仍在顽强地释放着生命能量。',
      col: 15, row: 75,
      spriteType: 'charred_tree',
    },
  ],
};
