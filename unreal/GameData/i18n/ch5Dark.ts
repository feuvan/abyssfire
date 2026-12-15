/**
 * Chapter 5 — 渊火 · 渊之创口 / Abyssfire · The Open Wound (abyss_rift), plus Ch5 finale & Epilogue bell ending.
 * Dark-remake narrative parity (Docs/dark-remake/story-bible.md §5, §7, §11).
 */
export const CH5_DARK_STRINGS: Readonly<Record<string, readonly [zhCN: string, en: string]>> = {
  // ── Zone & Monster roster ──
  'data.zone.abyss_rift': ['渊之创口', 'The Open Wound'],
  'data.monster.imp': ['裂隙虫群', 'Rift-Grub'],
  'data.monster.lesser_demon': ['渊甲骑士', 'Breach-Knight'],
  'data.monster.succubus': ['无目恸哭者', 'The Keening'],
  'data.monster.demon_lord': ['焚誓者·伊格纳罗斯', 'Ignaroth, Abyssfire Incarnate'],
  'data.monster.miniboss_void_herald': ['守焰圣主', 'The Hierarch'],

  // ── Mini-boss pre-fight lines: The Hierarch (<= 60 zh) ──
  'data.miniBossDialogue.miniboss_void_herald.line1': [
    '九百年了。我是第一个在柴堆里听见他声音的人，也是最后一个替他传令的人。',
    'Nine hundred years. I was the first to hear him in the pyre, and the last to carry his orders.',
  ],
  'data.miniBossDialogue.miniboss_void_herald.line2': [
    '赤幡原的军令、绳林的执灯令、锁砧山的铁链——全盖着我的圣主印。',
    'The Red Field muster, the Hanging Wood writs, the Anvil chains—all bore my Hierarch seal.',
  ],
  'data.miniBossDialogue.miniboss_void_herald.line3': [
    '我领着圣战最后的旗队走下创口，只为把五盏灯带回他手里。',
    'I marched the crusade’s last host down into the wound to bring all five lamps home to him.',
  ],
  'data.miniBossDialogue.miniboss_void_herald.line4': [
    '你已经替他点亮了四盏。把手交出来，孩子——世界该重铸了。',
    'You already lit four for him. Give me your hand, child—it is time to recast the world.',
  ],

  // ── Main quests ──
  'data.quest.q_explore_abyss.name': ['最后的远征路', 'The Last March'],
  'data.quest.q_explore_abyss.desc': [
    '守焰圣主曾领着圣战残部步入创口。探查裂隙入口、黑焰尖塔与混沌王座，看清伊格纳罗斯的阵线。',
    'The Hierarch led the crusade’s last host down here. Scout the Rift Mouth, Black Spire, and Throne of Chaos.',
  ],
  'data.quest.q_explore_abyss.offer': [
    '艾瑟琳的血脉在这里守了一千年。上个月，守焰圣主带着圣战最后的骑兵走下了创口——没人回来。去看看他们变成了什么。',
    'Aethelyn’s line kept watch here a thousand years. Last month the Hierarch led the last crusaders down—none returned. Go see what they became.',
  ],
  'data.quest.q_explore_abyss.progress': [
    '你掌心的四道焰印在发烫。下面的东西认得它们。',
    'The four flames on your palm burn hot. What waits below knows them.',
  ],
  'data.quest.q_explore_abyss.complete': [
    '五道封印同时亮起时，锁就变成了钥匙。……你一路带来的，正是他等了一千年的钥匙。',
    'When all five seals light together, the lock becomes the key. ...You carried what he waited a millennium for.',
  ],

  'data.quest.q_kill_demons.name': ['渊甲残军', 'The Breach-Knights'],
  'data.quest.q_kill_demons.desc': [
    '圣战残部已被渊火融进黑甲。放倒二十只裂隙虫与十名渊甲骑士，撕开王座前线。',
    'The last crusaders fused with abyssal plate. Put down twenty Rift-Grubs and ten Breach-Knights.',
  ],
  'data.quest.q_kill_demons.offer': [
    '那些黑甲里穿的还是灰誓圣战的罩袍。裂隙虫从他们甲缝里爬出来。清掉二十只虫群、十名渊甲骑士，别让他们冲上守望哨。',
    'Under that black plate they still wear crusade tabards, rift-grubs spilling from the seams. Clear twenty grubs and ten Breach-Knights.',
  ],
  'data.quest.q_kill_demons.progress': [
    '渊甲骑士挥斧带血焰，侧闪进他左肋再还手。',
    'Breach-knights cleave wide with blood-flame—dodge inside their left flank.',
  ],
  'data.quest.q_kill_demons.complete': [
    '倒下的黑甲里掉出十枚烧弯的名牌。丧钟堡的钟，敲不到这么深的地方。',
    'Ten warped name-tags fell from the black plate. Knellwatch’s bell cannot reach this deep.',
  ],

  'data.quest.q_collect_demon_essence.name': ['以渊为引', 'Kindled from the Wound'],
  'data.quest.q_collect_demon_essence.desc': [
    '从渊甲骑士、裂隙虫与无目恸哭者身上取十五团黑焰精华，按艾瑟琳古法重铸闭门之引。',
    'Harvest fifteen Dark Essences from the rift host to forge Aethelyn’s closing tinder.',
  ],
  'data.quest.q_collect_demon_essence.offer': [
    '艾瑟琳留下的手札说：夺走的火只能焚世，交还的火才能闭门。取十五团深渊精华回来，我们替心火造一具引炉。',
    'Aethelyn’s journal says seized fire burns, only given fire closes the wound. Bring fifteen dark essences to prime the hearth.',
  ],
  'data.quest.q_collect_demon_essence.progress': [
    '恸哭者的黑雾会拖慢脚步，先打断她们的哀嚎。',
    'The Keening’s black mist slows your step—break their wail first.',
  ],
  'data.quest.q_collect_demon_essence.complete': [
    '精华齐了。我的灯送去余烬之塔了——那里的火，从不问人要命。',
    'Enough essence. I sent my lamp to the Ember Tower—its fire asks no one to pay.',
  ],

  'data.quest.q_forge_seal.name': ['终焉之钥', 'The Final Key'],
  'data.quest.q_forge_seal.desc': [
    '在历代守望者残碑旁拾齐五片古印残片，铸成闭门之钥。',
    'Gather five Seal Fragments beside the fallen Wardens’ monument to forge the closing key.',
  ],
  'data.quest.q_forge_seal.offer': [
    '纪念碑下埋着三百代守望者，每人死前只留下一片印骨。拾齐五片残片，以命运之锤铸成终焉之钥——只是代价，你心里已经明白了。',
    'Three hundred generations of Wardens lie under that monument. Gather five seal shards to forge the Final Key—you already know its price.',
  ],
  'data.quest.q_forge_seal.progress': [
    '五片残片都在纪念碑周围，带着微弱的银白余温。',
    'All five shards rest near the monument, faintly warm with silver light.',
  ],
  'data.quest.q_forge_seal.complete': [
    '钥匙铸成了。掌心那空着的一处，本来就是留给心火的。去吧。',
    'The key is forged. The empty heart in your palm was always meant for the Heartflame. Go.',
  ],

  'data.quest.q_kill_abyss_lord.name': ['焚誓者', 'The Oathburner'],
  'data.quest.q_kill_abyss_lord.desc': [
    '直面被凿去名字的第六位守火人——焚誓者·伊格纳罗斯，亲手交还心火，终结千年誓锁。',
    'Face the erased sixth keeper—Ignaroth the Oathburner—return the Heartflame, and end the thousand-year cage.',
  ],
  'data.quest.q_kill_abyss_lord.offer': [
    '他就在混沌王座上。千年以来，没有人为他敲过钟，所以他把全世界的誓言都锁成了囚笼。去告诉他：这火，不是他的。',
    'He waits on the Throne of Chaos. No bell ever tolled for him, so he turned every oath into a cage. Tell him this fire is not his.',
  ],
  'data.quest.q_kill_abyss_lord.progress': [
    '他每一次踏碎五印，裂隙火环都会向内收紧。守住中场。',
    'Each time he shatters the seals, the fire ring shrinks inward. Hold the center.',
  ],
  'data.quest.q_kill_abyss_lord.complete': [
    '你松开了手掌。渊裂合拢了……五片土地上，所有站着的死人，今夜同时躺下了。',
    'You opened your palm. The wound closed... Across all five lands, every standing dead lay down at once.',
  ],

  // ── Side quests + Ch5 Moral Dilemma (q_corrupted_souls) ──
  'data.quest.q_corrupted_souls.name': ['三个背誓者', 'Three Oathbreakers'],
  'data.quest.q_corrupted_souls.desc': [
    '了结堕落骑士在渊中失落的三个部下，再决定是焚毁他们的名牌，还是交还守望哨敲钟。',
    'Put down the Fallen Knight’s three lost soldiers, then decide whether to burn their tags or return their names.',
  ],
  'data.quest.q_corrupted_souls.offer': [
    '卡隆、莉丝、吉格曾随我下渊，后来全向圣主签了血誓。我没脸动手，替我放倒他们——至于他们的名牌，烧掉还是入册，你定。',
    'Karon, Lyss, and Gig marched down with me, then signed the Hierarch’s blood-oath. End them for me—burn their tags or keep their names, your choice.',
  ],
  'data.quest.q_corrupted_souls.progress': [
    '三人各守一处裂口。别听他们念旧军令。',
    'Each holds a separate rift. Ignore their old drill-cries.',
  ],
  'data.quest.q_corrupted_souls.complete': [
    '三枚烧焦的名牌都在这儿了。他们背过誓，但也曾替活人挡过火。怎么处置？',
    'All three scorched tags are here. They broke their oath, yet once they shielded the living. What now?',
  ],
  'data.questChoice.q_corrupted_souls.burn': ['焚毁背誓名牌（断誓重刃）', 'Burn the Oathbreaker Tags (Blade)'],
  'data.questChoice.q_corrupted_souls.toll': ['交还守望哨入册（守夜重甲）', 'Return Names to the Vigil (Armor)'],

  'data.quest.q_fallen_hero.progress': ['两处残碑刻着三百年前守望者留下的半句遗言。', 'Two broken steles hold the two halves of the old Warden’s testament.'],
  'data.quest.q_void_crystals.progress': ['东边裂隙边的紫晶会呼吸。赶在它炸开前采五块。', 'The violet crystals east breathe like lungs. Harvest five before they split.'],
  'data.quest.q_demon_weaponry.progress': ['南方军械营的莫拉克斯握着渊甲军团的调兵符。', 'Quartermaster Morax holds the Breach-Knights’ muster sigil south.'],
  'data.quest.q_defend_seal_abyss.progress': ['五波渊潮冲向封印石。寸步别让。', 'Five waves rush the seal stone. Give not one step.'],

  // ── NPC dark re-voicing + moral choice reactions (<= 60 zh) ──
  'data.npc.quest_warden.name': ['守望者·艾莉亚', 'Warden Elya of the Vigil'],
  'data.npc.quest_warden.dialogue.0': [
    '艾瑟琳的哨所只剩我一个人。只要钟架还立着，门就还没彻底开。',
    "I'm the last left at Aethelyn's Vigil. While this watch stands, the gate is not all the way open.",
  ],
  'data.npc.quest_warden.choice.ar_s3_burned_oaths': [
    '你烧了那三个背誓者的名牌。灰归灰——守望哨的账簿只记没松手的人。',
    'You burned the three oathbreakers’ tags. Ash to ash—the Vigil ledger keeps only those who held.',
  ],
  'data.npc.quest_warden.choice.ar_s3_tolled_oaths': [
    '你把他们的名字交回来了。好。背誓也是名字，总比被凿空强。',
    'You returned their names. Good. Even a broken name is better than a chiselled blank.',
  ],
  'data.npc.abyss_fallen_knight.name': ['断誓骑士·马库斯', 'Oathbroken Knight Marcus'],
  'data.npc.abyss_fallen_knight.dialogue.0': [
    '别离我太近。我胸口这枚渊甲还在往骨头里长。',
    "Don't stand too close. This breach-plate on my ribs is still growing into the bone.",
  ],
  'data.npc.abyss_fallen_knight.choice.ar_s3_burned_oaths': [
    '烧了也好。我们这群签过血誓的，本来就不配再占一口钟。',
    'Better burned. Men who signed a blood-oath have no right to ask for a bell.',
  ],
  'data.npc.abyss_fallen_knight.choice.ar_s3_tolled_oaths': [
    '你替他们留了名字……谢了。等我甲壳长满那天，别替我留。',
    'You kept their names... Thank you. When this plate finishes taking me, leave mine off.',
  ],
  'data.npc.abyss_void_researcher.name': ['听渊人·奥伦', 'Rift-Listener Orin'],
  'data.npc.abyss_void_researcher.dialogue.0': [
    '我听得见裂隙里每一声低语。他从不撒谎，只瞒着谁来付代价。',
    'I hear every whisper in the rift. He never lies about the price—only about who pays.',
  ],

  // ── Dark Lore ──
  'data.lore.lore_ar_01.name': ['六印原碑', 'Stele of Six Keepers'],
  'data.lore.lore_ar_01.text': [
    '碑面并排刻着六道名字：艾兰迪尔、塞琳娜、布鲁恩、娜芙莎、艾瑟琳，以及一道被凿得深可见骨的空白。',
    'Six names stood side by side: Elandir, Selenne, Bruun, Nafsha, Aethelyn—and a sixth gouged down to raw stone.',
  ],
  'data.lore.lore_ar_02.name': ['守焰圣主遗令', "The Hierarch's Final Order"],
  'data.lore.lore_ar_02.text': [
    '「灰誓圣战并未失败。凡死在东境的、吊在林中的、锁在砧前的，全在替主上守着五盏灯。今夜我亲赴渊底迎灯。」',
    '"The Ashen Crusade did not fail. Slain on the field, hung in the wood, chained at the anvil—all kept the five lamps. Tonight I go down to meet them."',
  ],
  'data.lore.lore_ar_03.name': ['呼吸的紫晶', 'Breathing Rift-Crystal'],
  'data.lore.lore_ar_03.text': [
    '触碰晶面时，你听见一声极轻、极温柔的叹息：「他们为每一个名字敲钟。从来没有人，为我敲过。」',
    'Touch the crystal and a gentle sigh brushes your ear: "They toll a bell for every name. No one ever tolled one for me."',
  ],

  // ── Story Card, Boss Intro, Ch5 Finale Cutscene & Story-Bible Epilogue Bell Line ──
  'story.chapter.abyss_rift.title': ['渊火', 'Abyssfire'],
  'story.chapter.abyss_rift.subtitle': ['渊之创口', 'The Open Wound'],
  'story.chapter.abyss_rift.text': [
    '五地血路尽归此处。守焰圣主领着最后一支圣战大军走下创口，再未回头。掌心五焰齐明，而心火正待归还。',
    'All five roads end in this wound. The Hierarch led the crusade’s last host down and never looked back. Five flames burn on your palm; the Heartflame awaits return.',
  ],
  'story.boss.demon_lord.name': ['焚誓者·伊格纳罗斯', 'Ignaroth the Oathburner'],
  'story.boss.demon_lord.epithet': ['被凿去名字的第六人', 'The Erased Sixth Keeper'],

  // Ch5 finale cutscene (cs_ar_finale, 6 steps, speakers in abyss_rift, strict zh limits)
  'story.cs_ar_finale.2': [
    '你回来了。……你真的松开了手掌，把心火还给了大地。',
    'You came back. ...You truly opened your palm and gave the Heartflame back to the earth.',
  ],
  'story.cs_ar_finale.3': [
    '创口深处再无紫焰翻涌。一丝暖而不灼的余光顺着五地灵脉散开。',
    'No violet flame surges in the wound. A warm, gentle glow spreads outward along all five ley lines.',
  ],
  'story.cs_ar_finale.5.title': ['渊火归还', 'Heartflame Returned'],
  'story.cs_ar_finale.5.subtitle': ['火被交还则暖世', 'Given, the Fire Warms'],
  'story.cs_ar_finale.6': [
    '从赤幡原到锁砧山，所有仍在执行最后军令的死人，在同一刻放下了刀，安静躺倒。',
    'From the Red Field to the Chained Anvil, every dead soldier still holding a last order laid down steel and rested.',
  ],
  'story.cs_ar_finale.7': [
    '……这样就好。',
    '...That is enough.',
  ],
  'story.cs_ar_finale.8': [
    '守望哨的钟架空了一千年。从今天起，你不用再做任何人的灯了，守火人。',
    "The Vigil's bell-frame stood empty a thousand years. From today you are no one's lamp, Flamekeeper.",
  ],

  // Story-bible closing epilogue slide 6 (<= 110 zh): Captain Serin's final bell toll for the hero
  'story.epilogue.6.title': ['为你而鸣的钟', 'A Bell for You'],
  'story.epilogue.6.text': [
    '东境的灰雪停了。瑟琳队长带着丧钟堡的活人向东重开道路。黄昏时分，古钟独自响了一声。她对着风轻声说：「我替你敲了一下钟。不为死人，为你。」',
    'The ash-snow stopped east. Captain Serin led Knellwatch’s survivors onto the road. At dusk the old bell tolled once. She spoke softly into the wind: "I rang the bell once for you. Not for the dead. For you."',
  ],
};
