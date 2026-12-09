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
  name: '绳林',
  cols: 120,
  rows: 120,
  tiles: [],
  collisions: [],
  theme: 'forest',
  presentationTheme: 'hangwood',
  seed: 24690,
  bgColor: '#141a22',
  // The 4A dry run (DECISIONS DR19) moved three `at` tiles of chapter2.md §14 (old -> new): entry 3 (14,40) -> (22,37) and
  // entry 10 (97,74) -> (101,77), whose ±3 placement boxes reached 9.06 / 9.0 tiles from the Hollow Mill / the Dark
  // Lantern (Chapter 1's bar, DR17 item 7: every member at least 12 from a camp centre and from playerStart); entry 4
  // (38,22) -> (39,22), whose dormant line north crossed the wall (38,20).
  spawns: [
    // Q1 — top-left quadrant
    {
      col: 25, row: 15, monsterId: 'hanged_one', count: 8,
      dormant: { wakeRange: 2.5, rise: true },
      variants: [{ whenFlag: 'hw_barrow_cleansed', monsterId: 'moon_hound', count: 3 }],
    }, // 1 the Low Boughs (M1)
    {
      col: 40, row: 40, at: { col: 46, row: 48 }, monsterId: 'moonsick', count: 6,
      variants: [{ whenFlag: 'hw_barrow_cleansed', monsterId: 'moonsick', count: 3 }],
    }, // 2 Mosswick (M3's road east)
    {
      col: 15, row: 45, at: { col: 22, row: 37 }, monsterId: 'fenbound', count: 8,
      variants: [{ whenFlag: 'hw_barrow_cleansed', monsterId: 'fenbound', count: 0 }],
    }, // 3 the Sunk Wheel (M2)
    // Q2 — top-right quadrant
    {
      col: 80, row: 18, at: { col: 39, row: 22 }, monsterId: 'hanged_one', count: 6,
      dormant: { wakeRange: 2.5, rise: true, line: { dCol: 0, dRow: -1 } },
      variants: [{ whenFlag: 'hw_barrow_cleansed', monsterId: 'hanged_one', count: 0 }],
    }, // 4 the Middle Boughs (M2)
    {
      col: 95, row: 40, at: { col: 70, row: 50 }, monsterId: 'lamp_netter', count: 5,
      mix: [{ monsterId: 'lamp_netter', count: 3 }, { monsterId: 'lamp_warden', count: 2 }],
      leader: { monsterId: 'lamp_warden' },
    }, // 5 the Lamp Line (M3, S6)
    // Q3 — bottom-left quadrant
    {
      col: 30, row: 70, monsterId: 'moon_hound', count: 6,
      mix: [{ monsterId: 'moon_hound', count: 5 }, { monsterId: 'hound_packleader', count: 1 }],
      leader: { monsterId: 'hound_packleader' },
      variants: [{ whenFlag: 'hw_volgan_down', monsterId: 'moon_hound', count: 3 }],
    }, // 6 the Wolf Run (S2)
    {
      col: 20, row: 95, monsterId: 'moon_hound', count: 6,
      mix: [{ monsterId: 'moon_hound', count: 4 }, { monsterId: 'hound_packleader', count: 2 }],
      leader: { monsterId: 'hound_packleader' },
      variants: [{ whenFlag: 'hw_volgan_down', monsterId: 'moon_hound', count: 3 }],
    }, // 7 Ashcoat's Den (S1)
    // Q4 — bottom-right quadrant
    {
      col: 85, row: 80, at: { col: 78, row: 74 }, monsterId: 'moonsick', count: 6,
      mix: [{ monsterId: 'moonsick', count: 4 }, { monsterId: 'moon_hound', count: 2 }],
    }, // 8 the Kennel Ruins
    { col: 90, row: 90, monsterId: 'volgan', count: 1 }, // 9 the Gallows-Oak (M4 storyBoss)
    {
      col: 100, row: 65, at: { col: 101, row: 77 }, monsterId: 'lamp_netter', count: 4,
      mix: [{ monsterId: 'lamp_netter', count: 3 }, { monsterId: 'lamp_warden', count: 1 }],
      leader: { monsterId: 'lamp_warden' },
    }, // 10 the Chain Watch (M4)
  ],
  camps: [
    // 空磨坊 / the Hollow Mill, 鸦车 / the Crow Carts, 熄灯庐 / the Dark Lantern (§3.1).
    { col: 18, row: 52, npcs: ['mill_smith', 'mill_trader', 'quest_scout', 'mill_stash', 'mill_wick'] },
    { col: 105, row: 100, npcs: ['crow_carter'] },
    { col: 100, row: 62, npcs: ['forest_hermit'] },
  ],
  playerStart: { col: 3, row: 58 },
  exits: [
    { col: 0, row: 58, targetMap: 'emerald_plains', targetCol: 118, targetRow: 60 },
    // The east road to Chapter 3; opens once hw_chapter_dawn is set (../config.ts `sealedGates`).
    { col: 119, row: 119, targetMap: 'anvil_mountains', targetCol: 2, targetRow: 58 },
  ],
  petSpawns: [
    { col: 70, row: 35, petId: 'pet_void_butterfly', chance: 0.08 },
    { col: 45, row: 100, petId: 'pet_void_butterfly', chance: 0.08 },
  ],
  levelRange: [13, 20] as [number, number],

  // ─── Mood region: The Gallows-Oak (chapter2.md §9.1, §15) ──────────────
  regions: [
    { id: 'gallows_oak', col: 90, row: 90, radius: 14, mood: 'gallows_oak' },
  ],

  // ─── Corpse seeds: The Chantry of Lamps (chapter2.md §10) ──────────────
  corpseSeeds: [
    { col: 52, row: 32, monsterId: 'hanged_one' },
    { col: 53, row: 33, monsterId: 'hanged_one' },
    { col: 54, row: 34, monsterId: 'hanged_one' },
    { col: 55, row: 34, monsterId: 'hanged_one' },
    { col: 57, row: 33, monsterId: 'hanged_one' },
    { col: 58, row: 32, monsterId: 'hanged_one' },
  ],

  // ─── Field NPCs: Hedda's blind, Nora's shroud-yard ─────────────────────
  fieldNpcs: [
    { col: 60, row: 50, npcId: 'forest_tracker' },
    { col: 35, row: 85, npcId: 'forest_spirit_medium' },
  ],

  // ─── Hidden area: the Moon Shrine (tile, radius and rewards kept) ──────
  hiddenAreas: [
    {
      id: 'hidden_hw_moon_shrine',
      name: '月祠',
      col: 110,
      row: 15,
      radius: 5,
      discoveryText: '林子最密的地方，藏着一口干了的井和一圈石凳。石凳上还摆着九只碗。',
      rewards: [
        { type: 'chest', value: 'rare', col: 110, row: 15 },
        { type: 'lore', col: 112, row: 14 },
      ],
    },
  ],

  // ─── 根冢 / the Root Barrow mouth (chapter2.md §9.2): unsealed cleanly! ─
  subDungeonEntrances: [
    {
      id: 'entrance_hw_barrow',
      name: '根冢',
      col: 79,
      row: 95,
      targetSubDungeon: 'sub_hw_barrow',
    },
  ],

  // ─── Story decorations (positions and spriteType kept; chapter2.md §12) ─
  storyDecorations: [
    {
      id: 'story_hw_lantern_row',
      name: '七盏灯',
      description: '七根灯杆插在路边，灯还亮着。提灯的人不在了。',
      col: 48, row: 28,
      spriteType: 'skeletal_remains',
    },
    {
      id: 'story_hw_dry_font',
      name: '枯月盆',
      description: '石盆是干的，盆沿上的银环被刮掉了。有人在盆里放了一束干花。',
      col: 72, row: 60,
      spriteType: 'broken_altar',
    },
    {
      id: 'story_hw_first_stump',
      name: '头桩',
      description: '磨坊主的祖父砍倒了这棵橡树，免得有人被吊上去。树皮上的绳痕还在。',
      col: 15, row: 75,
      spriteType: 'charred_tree',
    },
  ],
};
