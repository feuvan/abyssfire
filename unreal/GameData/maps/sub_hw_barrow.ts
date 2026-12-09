import type { SubDungeonMapData } from '../types';

/**
 * 根冢 / The Root Barrow (`sub_hw_barrow`, Docs/dark-remake/chapter2.md §9.2):
 * A hand-authored 36 × 26 3-room sub-dungeon entered from `(79,95)` in `twilight_forest`,
 * returning to `(80,96)`. Cleansed on M5 `q_seal_dark_source` (`hw_barrow_cleansed`).
 *
 * Three rooms on one path:
 *   - Room 1: The Root Stair (根阶): cols 2-10, rows 2-8; exit alcove cols 4-6, rows 9-10
 *     (arrival (5,5), exit (5,10) clear of the room's floor).
 *   - Passage: cols 11-16, rows 5-6.
 *   - Room 2: The Hanging Gallery (悬根廊): cols 17-31, rows 4-8 — 6 dormant `hanged_one`
 *     in a line at (20,6), (22,6), (24,6), (26,6), (28,6), (30,6) (`wakeRange: 2.5`, `rise: true`).
 *   - Corridor: cols 30-31, rows 9-13.
 *   - Room 3: The Seal Chamber (月井室): cols 16-32, rows 14-23 — `sub_rootbound` at (24,18)
 *     with 2 dormant guard `hanged_one` at (21,17) & (27,17), paved dais at (22-26, 20-22),
 *     and lectern `story_hw_ledger` at (18,15).
 */

// One character per tile, 36 cols × 26 rows:
//   #  wall (4)      .  stone (2)      ,  root earth (0)      :  dug earth (1)      =  paved dais (5)
const ROWS: readonly string[] = [
  /*         000000000011111111112222222222333333 */
  /*         012345678901234567890123456789012345 */
  /*  0 */ '####################################',
  /*  1 */ '####################################',
  /*  2 */ '##,,.....,,#########################',
  /*  3 */ '##,,.....,,#########################',
  /*  4 */ '##.........######...............####',
  /*  5 */ '##..............................####',
  /*  6 */ '##..............................####',
  /*  7 */ '##,,.....,,######...............####',
  /*  8 */ '##,,.....,,######...............####',
  /*  9 */ '####,,,#######################..####',
  /* 10 */ '####,,,#######################..####',
  /* 11 */ '##############################..####',
  /* 12 */ '##############################..####',
  /* 13 */ '##############################..####',
  /* 14 */ '################.................###',
  /* 15 */ '################..:::::::::::::..###',
  /* 16 */ '################..:::::::::::::..###',
  /* 17 */ '################..:::::::::::::..###',
  /* 18 */ '################..:::::::::::::..###',
  /* 19 */ '################..:::::::::::::..###',
  /* 20 */ '################......=====......###',
  /* 21 */ '################......=====......###',
  /* 22 */ '################......=====......###',
  /* 23 */ '################.................###',
  /* 24 */ '####################################',
  /* 25 */ '####################################',
];

const TILE_OF: Readonly<Record<string, number>> = { '#': 4, '.': 2, ',': 0, ':': 1, '=': 5 };
const BLOCKED = '#';

export const SubHwBarrowMap: SubDungeonMapData = {
  id: 'sub_hw_barrow',
  name: '根冢',
  parentZone: 'twilight_forest',
  cols: 36,
  rows: 26,
  theme: 'forest',
  seed: 99904,
  presentationTheme: 'barrow',
  tiles: ROWS.map(row => [...row].map(ch => TILE_OF[ch])),
  collisions: ROWS.map(row => [...row].map(ch => !BLOCKED.includes(ch))),
  spawns: [
    // Room 2: The Hanging Gallery — 6 dormant Hanged in a line along row 6 (cols 20,22,24,26,28,30)
    {
      col: 20, row: 6, monsterId: 'hanged_one', count: 6,
      dormant: { wakeRange: 2.5, rise: true, line: { dCol: 2, dRow: 0 }, faceDeg: 180 },
    },
    // Room 3: The Seal Chamber — Wystan's 2 dormant Hanged guards at (21,17) and (27,17)
    {
      col: 21, row: 17, monsterId: 'hanged_one', count: 2, guard: true,
      dormant: { wakeRange: 5, rise: true, line: { dCol: 6, dRow: 0 }, faceDeg: 270 },
    },
  ],
  miniBoss: { col: 24, row: 18, monsterId: 'sub_rootbound' },
  playerStart: { col: 5, row: 5 },
  exit: { col: 5, row: 10, returnCol: 80, returnRow: 96 },
  levelRange: [18, 19],
  bgColor: '#0c1614',
  cleansedFlag: 'hw_barrow_cleansed',
  storyDecorations: [
    {
      id: 'story_hw_ledger',
      name: '灯册',
      description: '一页一个名字，几百年的名字。每一页的页脚都写着同一句：“已记，未放。”',
      col: 18, row: 15,
      spriteType: 'broken_altar',
    },
  ],
};
