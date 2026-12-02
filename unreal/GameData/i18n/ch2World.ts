/**
 * Chapter 2 world strings of the dark remake (Docs/dark-remake/chapter2.md), same form as ./ch1World.ts: each key maps
 * to [zh-CN, en]. Package 4A step 1 (the map baseline, DECISIONS DR19) holds only what the re-baselined map names: the
 * three echoes (§12), S8's fourth clue (§6), the sealed Root Barrow entrance (§9.2) and the east road's sealed-gate
 * toast (§2). The rest of the zone's world strings are 4A's later steps.
 */
export const CH2_WORLD_STRINGS: Readonly<Record<string, readonly [zhCN: string, en: string]>> = {
  // ── Echoes (§12): landmarks of the one golden re-baseline ──
  'data.lore.lore_hw_echo_01.name': ['她指的那棵树', 'The Tree She Pointed To'],
  'data.lore.lore_hw_echo_01.text': ['一个双手被反绑的影子仰着头：“他们问我拜的是哪棵树。我指给他们看了。”',
    'A shade with bound hands looks up: "They asked which tree I prayed at. I showed them."'],
  'data.lore.lore_hw_echo_02.name': ['举灯的人', 'The One Holding the Lamp'],
  'data.lore.lore_hw_echo_02.text': ['一个影子把灯举到一张不在那儿的脸前：“灯照着，就不算黑。灯照着，就不算错。”',
    'A shade holds a lamp up to a face that is not there: "With the lamp on it, it isn\'t dark. With the lamp on it, it isn\'t wrong."'],
  'data.lore.lore_hw_echo_03.name': ['别吃', 'Don\'t Eat'],
  'data.lore.lore_hw_echo_03.text': ['一个跪着的影子，一只手平伸着，停在狼头的高度：“别吃，沃尔甘。……别吃。”',
    'A kneeling shade holds one hand out flat, at the height of a wolf\'s head: "Don\'t eat, Volgan. ...Don\'t eat."'],

  // ── S8's fourth clue (§6 S8, §14): a landmark of the re-baseline, so its name ships with it (the web's three clues
  // keep their web strings until the quest content lands) ──
  'data.questTarget.clue_hw_spring': ['静泉', 'The Still Spring'],

  // ── The east road to Chapter 3 (§2): GameData/config.ts `sealedGates` row 1 ──
  'zone.exit.sealedChapter3': ['第三章即将开放', 'Chapter 3 is coming soon'],

  // ── The Root Barrow mouth (§9.2), sealed until the Barrow exists ──
  'data.subDungeonEntrance.entrance_hw_barrow': ['根冢', 'The Root Barrow'],
  'data.subDungeonSealed.entrance_hw_barrow': ['一条车辕粗的树根从地里拱出来，把洞口堵死了。', 'A root as thick as a cart-shaft has broken the ground and stopped the opening.'],
};
