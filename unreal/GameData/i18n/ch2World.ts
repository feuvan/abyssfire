/**
 * Chapter 2 world strings of the dark remake (Docs/dark-remake/chapter2.md):
 * zone, roster, mini-boss & pre-fight dialogue, hunts, story boss Volgan, Root Barrow & Wystan,
 * lore, echoes, hidden area, story decorations, random events, sealed gates, and Wave 4 Boss Uniques.
 */
export const CH2_WORLD_STRINGS: Readonly<Record<string, readonly [zhCN: string, en: string]>> = {
  // ── Zone & Sub-dungeon ──
  'data.zone.twilight_forest': ['绳林', 'The Hanging Wood'],
  'data.subDungeon.sub_hw_barrow.name': ['根冢', 'The Root Barrow'],
  'data.subDungeonEntrance.entrance_hw_barrow': ['根冢', 'The Root Barrow'],

  // ── Monster roster (chapter2.md §4.0) ──
  'data.monster.hanged_one': ['绳上人', 'The Hanged'],
  'data.monster.fenbound': ['沉沼尸', 'Fenbound'],
  'data.monster.moon_hound': ['食月犬', 'Moon-hound'],
  'data.monster.moonsick': ['月病者', 'Moon-Sick'],
  'data.monster.lamp_netter': ['执灯网手', 'Lamp-Bearer Netter'],
  'data.monster.lamp_warden': ['执灯卫', 'Lamp-Bearer Warden'],
  'data.monster.hound_packleader': ['头犬', 'Pack-Leader'],
  'data.monster.miniboss_cantor': ['绳林领唱', 'The Cantor of the Hanged'],
  'data.monster.volgan': ['噬月者·沃尔甘', 'Volgan the Moon-Eater'],
  'data.monster.sub_rootbound': ['缚根首灯·威斯坦', 'Wystan, the Rootbound First Lamp'],

  // ── Hunts ──
  'data.monster.hunt_greymane': ['灰鬃', 'Ashcoat'],
  'data.monster.hunt_riftjaw': ['裂颚', 'Riftjaw'],

  // ── Cantor pre-fight lines (chapter2.md §10) ──
  'data.miniBossDialogue.miniboss_cantor.line1': ['是你啊，孩子。来，站近些，一起唱。',
    "It's you, child. Come, stand closer. Sing with us."],
  'data.miniBossDialogue.miniboss_cantor.line2': ['我替每个名字念经，念到忘了念给谁。那声音说：那就别让他们走。',
    'I said a prayer for every name until I forgot whom it was for. The voice said: then do not let them leave.'],
  'data.miniBossDialogue.miniboss_cantor.line3': ['你听。钟垒的，绳林的，都在。一个也没有被忘记。',
    "Listen. Knellwatch's, the wood's: they are all here. Not one has been forgotten."],

  // ── Lore & Echoes (chapter2.md §12) ──
  'data.lore.lore_hw_01.name': ['执灯令', "The Lamp-Bearers' Writ"],
  'data.lore.lore_hw_01.text': ['凡月下行礼者，以巫论处，悬于其所拜之树。——奉圣主印',
    "Whoever keeps a rite under the moon is a witch, to be hung from the tree she prayed at. — Under the Hierarch's seal"],
  'data.lore.lore_hw_02.name': ['被凿的石', 'The Scraped Stone'],
  'data.lore.lore_hw_02.text': ['祠前的石头上刻着六行名字。第六行被凿平了。凿得很旧，也很仔细。石面上还留着拓过的墨痕。',
    'Six lines of names are cut in the stone before the shrine. The sixth is chiselled flat. The work is old, and careful. The face still carries the ink of a rubbing.'],
  'data.lore.lore_hw_03.name': ['首灯手记', "The First Lamp's Notes"],
  'data.lore.lore_hw_03.text': ['我怕死。树不会死。那个声音说，树里还有地方。今夜我去母橡。——威斯坦',
    'I am afraid to die. A tree does not die. The voice says there is room in the tree. Tonight I go to the Mother Oak. — Wystan'],
  'data.lore.lore_hw_04.name': ['月井碎片', 'Shard of the Moon Well'],
  'data.lore.lore_hw_04.text': ['一片冷的银。照得出你的脸，照不出月亮。',
    'A sliver of cold silver. It shows your face. It does not show the moon.'],
  'data.lore.lore_hw_echo_01.name': ['她指的那棵树', 'The Tree She Pointed To'],
  'data.lore.lore_hw_echo_01.text': ['一个双手被反绑的影子仰着头：“他们问我拜的是哪棵树。我指给他们看了。”',
    'A shade with bound hands looks up: "They asked which tree I prayed at. I showed them."'],
  'data.lore.lore_hw_echo_02.name': ['举灯的人', 'The One Holding the Lamp'],
  'data.lore.lore_hw_echo_02.text': ['一个影子把灯举到一张不在那儿的脸前：“灯照着，就不算黑。灯照着，就不算错。”',
    'A shade holds a lamp up to a face that is not there: "With the lamp on it, it isn\'t dark. With the lamp on it, it isn\'t wrong."'],
  'data.lore.lore_hw_echo_03.name': ['别吃', "Don't Eat"],
  'data.lore.lore_hw_echo_03.text': ['一个跪着的影子，一只手平伸着，停在狼头的高度：“别吃，沃尔甘。……别吃。”',
    'A kneeling shade holds one hand out flat, at the height of a wolf\'s head: "Don\'t eat, Volgan. ...Don\'t eat."'],

  // ── Hidden area & Story decorations (chapter2.md §12) ──
  'data.hiddenArea.hidden_hw_moon_shrine.name': ['月祠', 'The Moon Shrine'],
  'data.hiddenArea.hidden_hw_moon_shrine.discovery': ['林子最密的地方，藏着一口干了的井和一圈石凳。石凳上还摆着九只碗。',
    'Where the wood is thickest there is a dry well and a ring of stone seats. Nine bowls still stand on the seats.'],
  'data.storyDeco.story_hw_lantern_row.name': ['七盏灯', 'Seven Lanterns'],
  'data.storyDeco.story_hw_lantern_row.desc': ['七根灯杆插在路边，灯还亮着。提灯的人不在了。',
    'Seven lantern poles stand in the verge, still lit. Nobody is holding them.'],
  'data.storyDeco.story_hw_dry_font.name': ['枯月盆', 'The Dry Font'],
  'data.storyDeco.story_hw_dry_font.desc': ['石盆是干的，盆沿上的银环被刮掉了。有人在盆里放了一束干花。',
    'The stone basin is dry and the silver ring on its rim has been scraped off. Someone has left dried flowers in it.'],
  'data.storyDeco.story_hw_first_stump.name': ['头桩', 'The First Stump'],
  'data.storyDeco.story_hw_first_stump.desc': ['磨坊主的祖父砍倒了这棵橡树，免得有人被吊上去。树皮上的绳痕还在。',
    "The miller's grandfather cut this oak down so no one could be hung from it. The rope marks are still in the bark."],
  'data.storyDeco.story_hw_ledger.name': ['灯册', 'The Lamp Ledger'],
  'data.storyDeco.story_hw_ledger.desc': ['一页一个名字，几百年的名字。每一页的页脚都写着同一句：“已记，未放。”',
    'One name to a page, hundreds of years of names. The foot of every page carries the same words: "Recorded. Not released."'],

  // ── Random events (chapter2.md §13) ──
  'sys.event.rescue.twilight_forest': ['网里的人', 'The Netted Traveller'],
  'sys.event.puzzle.twilight_forest.prompt': ['五块石头刻着月相，从朔到望。', 'Five stones carved with moon phases, from new to full.'],
  'sys.event.puzzle.twilight_forest.solution': ['按月相盈亏排好五块石头', 'Set the five moon-phase stones in order'],
  'sys.event.puzzle.twilight_forest.reward': ['月相石依次落定，石缝里滚出一个布包。', 'The stones settle in order, and a cloth pack rolls from the seam.'],

  // ── The east road to Chapter 3 (§2): GameData/config.ts `sealedGates` row 1 ──
  'zone.exit.sealedChapter3': ['完成第二章「月辉之印」后开启东山路', 'Complete Chapter 2 (The Moon Seal) to open the eastern mountain road'],

  // ── Wave 4 Chapter 2 Bespoke Boss Uniques (bossUniques.ts) ──
  'data.legendary.leg_volgan_moonfang.name': ['沃尔甘的蚀月断链斧', "Volgan's Eclipse Moonfang"],
  'data.legendary.leg_volgan_moonfang.effect': ['处决或命中蓄力重击释放蚀月黯银新星（奥术范围伤害），并获得+25%攻速与移速持续5秒',
    'Executions or landing Charged Heavy unleash Eclipse Moon-Tarnish Nova (arcane AoE + +25% ASPD/MoveSpeed for 5s)'],
  'data.legAffix.leg_volgan_mf_dmg': ['噬月裂锋', 'Moon-Eater Edge'],
  'data.legAffix.leg_volgan_mf_str': ['断链兽力', 'Broken-Chain Might'],
  'data.legAffix.leg_volgan_mf_aspd': ['月蚀狂奔', 'Eclipse Stride'],
  'data.legAffix.leg_volgan_mf_crit': ['狼牙撕裂', 'Fang Rend'],

  'data.legendary.leg_cantor_lantern.name': ['绳林领唱的黯钟提灯杖', "Cantor's Choir Lantern"],
  'data.legendary.leg_cantor_lantern.effect': ['精准弹反或连击第3段投射绳林合唱光环，造成奥术暗影伤害并施加冰缓减速',
    'Timed Parry or Combo Hit 3 projects a Hanged Choir Ring dealing arcane-shadow damage and Chill'],
  'data.legAffix.leg_cantor_lt_dmg': ['黯灯余辉', 'Lantern Glow'],
  'data.legAffix.leg_cantor_lt_int': ['绳林领唱', 'Cantor Verse'],
  'data.legAffix.leg_cantor_lt_spi': ['止声颂祷', 'Rest Prayer'],
  'data.legAffix.leg_cantor_lt_cdr': ['回响钟环', 'Choir Cadence'],

  'ui.unique.proc.eclipse_howl': ['蚀月嚎波!', 'ECLIPSE HOWL!'],
  'ui.unique.proc.cantor_choir_ring': ['绳林合唱环!', 'CHOIR RING!'],
};
