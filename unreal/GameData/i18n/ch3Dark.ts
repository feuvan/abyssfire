/**
 * Chapter 3 — 命运之锤 · 锁砧山 / The Hammer of Fate · The Chained Anvil (anvil_mountains).
 * Dark-remake narrative parity (Docs/dark-remake/story-bible.md §5, §7, §11).
 * Strict zh-CN code-point limits: offer <= 70, progress/complete <= 50, dialogue/whisper <= 60,
 * narration <= 70, title <= 12, epithet <= 14.
 */
export const CH3_DARK_STRINGS: Readonly<Record<string, readonly [zhCN: string, en: string]>> = {
  // ── Zone, sub-dungeon & gate ──
  'data.zone.anvil_mountains': ['锁砧山', 'The Chained Anvil'],
  'data.subDungeon.sub_dwarf_mine.name': ['深班矿井', 'The Deep Shift'],
  'data.subDungeonEntrance.entrance_dwarf_mine': ['深班矿井', 'The Deep Shift'],
  'zone.exit.sealedChapter4': [
    '完成第三章「篡座者」重燃铁砧之印后开启盐葬海商道',
    'Complete Chapter 3 (The Usurper) to relight the Anvil Seal and open the Salt Pyre road',
  ],

  // ── Monster roster ──
  'data.monster.gargoyle': ['誓石翼兽', 'Oathstone Gargoyle'],
  'data.monster.stone_golem': ['炉渣魔像', 'Slag Golem'],
  'data.monster.mountain_troll': ['篡座者·戈尔姆', 'Gorm on the Empty Throne'],
  'data.monster.miniboss_iron_guardian': ['铁甲守卫', 'The Iron Guardian'],
  'data.monster.sub_mine_guardian': ['锁炉监工', 'The Chain-Foreman'],

  // ── Mini-boss pre-fight lines (<= 60 zh) ──
  'data.miniBossDialogue.miniboss_iron_guardian.line1': [
    '军需官的印还在我胸口。仗没赢，谁都不许下班。',
    "The quartermaster's seal is still on my chest. Until the war is won, no shift ends.",
  ],
  'data.miniBossDialogue.miniboss_iron_guardian.line2': [
    '铁匠死在砧前，骨头也得继续敲。这是最后一道军令。',
    'When a smith dies at the anvil, his bones keep hammering. That was the last order.',
  ],
  'data.miniBossDialogue.miniboss_iron_guardian.line3': [
    '你要砸断锁链？那先过我这面盾。',
    'Come to break the chains? Get past this shield first.',
  ],

  // ── Main quests (progress <= 50, offer <= 70, complete <= 50) ──
  'data.quest.q_explore_dwarf_ruins.name': ['锁住的铁砧', 'The Chained Anvils'],
  'data.quest.q_explore_dwarf_ruins.desc': [
    '灰誓圣战曾征用深炉，把铁匠锁在砧前。探查矿井口、锻造大厅与先王座，看看里面还剩什么。',
    'The Ashen Crusade chained the smiths to their deep forges. Scout the mine mouth, Forge Hall, and Empty Throne.',
  ],
  'data.quest.q_explore_dwarf_ruins.offer': [
    '去年秋天圣战过境，把深炉全征了，铁匠脚上都拷了链子——说仗打赢了才开锁。仗败在东境，锤声却一夜没停。去看看。',
    'Last autumn the crusade took our deep forges and shackled every smith "until the war is won." The war died east, yet the hammers never stopped. Go look.',
  ],
  'data.quest.q_explore_dwarf_ruins.progress': [
    '山腹里的锤声没停过。那不是活人在敲。',
    'The hammering inside the mountain never stops. Those are not living hands.',
  ],
  'data.quest.q_explore_dwarf_ruins.complete': [
    '都死了，还拴在砧边敲空铁……末门锁得住风雪，锁不住那声音。',
    'All dead, still chained to their anvils beating cold air... The Last Gate keeps out snow, not that sound.',
  ],

  'data.quest.q_kill_gargoyles.name': ['誓石猎手', 'Oathstone Hunters'],
  'data.quest.q_kill_gargoyles.desc': [
    '山巅的誓石翼兽专猎离开锁砧山的逃工。击碎十五头，打通通往深炉的路。',
    'Oathstone gargoyles hunt anyone who leaves the forges. Shatter fifteen to clear the ridge.',
  ],
  'data.quest.q_kill_gargoyles.offer': [
    '圣战军需官走前，在山脊立了誓石像。凡是想下山的匠人，都被它们从半空扑回炉坑。砸碎十五头，路才能走。',
    'Before the quartermaster marched east, he set oathstone beasts on the ridge to drag runaway smiths back. Smash fifteen so we can move.',
  ],
  'data.quest.q_kill_gargoyles.progress': [
    '它们只认山脊的界线。别背对着悬崖。',
    "They guard the ridge line. Don't turn your back to the drop.",
  ],
  'data.quest.q_kill_gargoyles.complete': [
    '碎了一地灰石。今晚末门外头，总算听不见爪子刮岩壁了。',
    'Nothing left but grey rubble. Tonight the Last Gate is free of claws on stone.',
  ],

  'data.quest.q_collect_dwarf_relics.name': ['未冷的炉渣', 'Uncooled Slag'],
  'data.quest.q_collect_dwarf_relics.desc': [
    '从炉渣魔像与誓石翼兽身上取回秘银锭与符文碎片。末门的长老与死匠都在等你做决定。',
    'Recover mithril ingots and rune shards from Slag Golems and Gargoyles—then decide the chained smiths’ fate.',
  ],
  'data.quest.q_collect_dwarf_relics.offer': [
    '炉渣魔像胸口烧着工匠的骨灰和秘银。取五块秘银锭、十片符文石回来——然后你得替我选：砸断死匠的链子，还是留着誓锁续炉火。',
    'Slag golems burn with mithril and dead smiths. Bring five ingots and ten rune shards—then choose: shatter their chains, or keep the oath-locks burning.',
  ],
  'data.quest.q_collect_dwarf_relics.progress': [
    '魔像胸口发红的时候，离它远两步。',
    'When a golem’s chest glows bright, step two paces back.',
  ],
  'data.quest.q_collect_dwarf_relics.complete': [
    '链子一断，深炉会冷一半；留着链子，死人就永远下不了班。你说吧。',
    'Break the chains and the forge cools; leave them and the dead never rest. Your call.',
  ],
  'data.questChoice.q_collect_dwarf_relics.free': ['砸断死匠的锁链（遗锤）', 'Break the Smiths’ Chains (Hammer)'],
  'data.questChoice.q_collect_dwarf_relics.keep': ['留住誓锁续炉火（铁盾）', 'Keep the Oath-Locks (Shield)'],

  'data.quest.q_reforge_artifact.name': ['命运之锤', 'The Hammer of Fate'],
  'data.quest.q_reforge_artifact.desc': [
    '布鲁恩王的命运之锤能锻印，也能锻钥匙。夺回三枚秘银核心重铸神锤。',
    'King Bruun’s Hammer forged the seals—and can forge a key. Recover three mithril cores to reforge it.',
  ],
  'data.quest.q_reforge_artifact.offer': [
    '先王布鲁恩的锤断在七层深炉里。取回三枚秘银核心，我们重铸它。只是记住——锤能锻印，也能锻钥匙。',
    'King Bruun’s hammer shattered in the deep forge. Bring three mithril cores to reforge it. Remember: a hammer makes seals—and keys.',
  ],
  'data.quest.q_reforge_artifact.progress': [
    '秘银核心沉在最老的炉渣魔像腹中。',
    'The mithril cores lie in the oldest slag golems.',
  ],
  'data.quest.q_reforge_artifact.complete': [
    '锤身还在发烫。火里那道低语……它也在等这把锤响。',
    'The head is still hot. That whisper in the coals... it was waiting for this ring.',
  ],

  'data.quest.q_kill_stone_guardian.name': ['篡座者', 'The Usurper'],
  'data.quest.q_kill_stone_guardian.desc': [
    '戈尔姆披着先王的铁链踞于空王座之上，低语就缠在链环里。放倒它，重燃铁砧之印。',
    'Gorm sits on the empty throne draped in the dead king’s chains. Bring him down and relight the Anvil Seal.',
  ],
  'data.quest.q_kill_stone_guardian.offer': [
    '空王座上坐着戈尔姆，脖子上缠着先王的锁链。风一吹，链环里就有人低语。带着命运之锤上去，让铁砧之印再响一次。',
    'Gorm sits on the empty throne wrapped in the dead king’s chains, whispering in the wind. Take the Hammer up there and make the Anvil ring.',
  ],
  'data.quest.q_kill_stone_guardian.progress': [
    '戈尔姆拖着铁链砸地时，别站在裂纹里。',
    "When Gorm slams his chained maul, don't stand on the cracks.",
  ],
  'data.quest.q_kill_stone_guardian.complete': [
    '赤焰亮了。深炉里敲了一冬的空砧，今夜终于停了。',
    'The red flame lit. The dead hammers that rang all winter stopped tonight.',
  ],

  // ── Side quests (progress <= 50) ──
  'data.quest.q_crystal_mining.progress': ['凿水晶时手轻点，震动会招来山脊的翼兽。', 'Strike clean—vibration draws gargoyles off the ridge.'],
  'data.quest.q_trapped_miners.progress': ['走矿道北侧避风。他腿伤了，走不快。', 'Keep to the north drift out of the wind. His leg slows him.'],
  'data.quest.q_mountain_bandits.progress': ['碎岩者每砸塌一处井口，灰里就会多几个名字。', 'Every shaft Rockbreaker caves in adds names to the tally.'],
  'data.quest.q_dragon_egg.progress': ['北峰石巢冷得像铁。先把守巢的翼兽清干净。', 'The north roost is iron-cold. Clear the brood mother first.'],
  'data.quest.q_investigate_ruins_mountains.progress': ['四块碑记着军需官征炉那夜的账。一块别漏。', 'Four stones record the night the crusade took the forges. Miss none.'],
  'data.quest.q_craft_dwarf_weapon.progress': ['把秘银与符文送给末门铸匠，炉火还够打最后一柄。', 'Take the mithril and runes to the Last Gate smith while the coals hold.'],
  'data.quest.q_pet_jade_tortoise.progress': ['古神龛的魂片藏在雪下，带着一点不冷的青光。', 'The tortoise shards lie under snow with a warm jade glow.'],
  'data.quest.q_pet_dragon.progress': ['龙蛋不能离火太久。取三团熔炉余烬送去铁匠炉。', 'The egg cannot stay cold long. Bring three embers to the forge.'],

  // ── NPC dark re-voicing + moral choice reactions (<= 60 zh) ──
  'data.npc.quest_dwarf.name': ['末门长老·托林', 'Elder Torin of the Last Gate'],
  'data.npc.quest_dwarf.dialogue.0': [
    '末门从里面闩了四十天。外面不是雪，是没下班的死人。',
    'The Last Gate has been barred from inside forty days. Not against snow—against the dead shift.',
  ],
  'data.npc.quest_dwarf.choice.am_s3_freed_smiths': [
    '你砸断了他们的链子。炉温降了三成，可我今晚头一回听见山里安静。',
    'You broke their chains. The forge lost a third of its heat, yet for once the mountain is quiet.',
  ],
  'data.npc.quest_dwarf.choice.am_s3_kept_forge': [
    '你留住了誓锁。炉火没熄，城保住了……只是那锤声，我会记一辈子。',
    "You kept the oath-locks. The hearth holds and the town lives... I'll hear those hammers till I die.",
  ],
  'data.npc.blacksmith_advanced.name': ['末门铸匠·柯兰', 'Forge-Hand Corran'],
  'data.npc.blacksmith_advanced.dialogue.0': [
    '从赤幡原逃出来后，我只剩一双能拉风箱的手。铁拿来，我替你打。',
    'After the Red Field, bellows work is all these hands are good for. Bring iron; I’ll forge it.',
  ],
  'data.npc.blacksmith_advanced.choice.am_s3_freed_smiths': [
    '你放那些死匠歇了。好。世上不该有人死了还要替军旗打铁。',
    'You let those dead smiths rest. Good. Nobody should hammer iron for a banner after dying.',
  ],
  'data.npc.blacksmith_advanced.choice.am_s3_kept_forge': [
    '炉火还在烧，军备不断。只是我拉风箱时，总觉得地下有人在替我数锤。',
    'The coals still roar. Only when I pump the bellows, it feels like dead men below count every blow.',
  ],
  'data.npc.mountain_miner.name': ['老矿工·巴尔德', 'Old Miner Bard'],
  'data.npc.mountain_miner.dialogue.0': [
    '深班的铁门一关，我弟弟就在里头。门上还挂着圣战军需官的铅封。',
    "When the Deep Shift door shut, my brother was inside. The crusade's lead seal still hangs on it.",
  ],
  'data.npc.mountain_rune_scholar.name': ['刻碑人·艾琳', 'Rune-Cutter Elin'],
  'data.npc.mountain_rune_scholar.dialogue.0': [
    '以前我给铁砧刻祝福，现在只给塌方的矿井刻名单。',
    'I used to carve blessings on anvils. Now I only carve names for caved-in shafts.',
  ],

  // ── Dark Lore (<= 110 zh) ──
  'data.lore.lore_am_01.name': ['征炉军令', 'Forge Requisition Order'],
  'data.lore.lore_am_01.text': [
    '「凡锁砧山深炉匠人，即日起锁砧锻兵，至东境大捷方准解枷。违者以背誓论。」——灰誓圣战军需官印',
    '"All deep-forge smiths of the Chained Anvil are shackled to their stations until victory east. Deserters answer as oathbreakers." — Crusade Quartermaster',
  ],
  'data.lore.lore_am_02.name': ['最后一次换班账', 'The Last Shift Ledger'],
  'data.lore.lore_am_02.text': [
    '第三十七日，铁甲守卫锁死了升降梯。纸页底端只留一行炭字：「东境败报已至，守卫不认，仍令敲砧。」',
    'Day 37: The Iron Guardian bolted the lift. Charcoal scrawled at the foot: "Word of defeat east arrived. The Guardian refuses it. Still orders us to hammer."',
  ],
  'data.lore.lore_am_03.name': ['死王的锁链铭', 'Inscription of the Dead King’s Chains'],
  'data.lore.lore_am_03.text': [
    '「布鲁恩王以火锁渊，未料千年后，锁链先锁住了他自己的子民。」',
    '"King Bruun chained the Abyss with fire, never guessing the chains would bind his own people first."',
  ],
  'data.lore.lore_am_04.name': ['末门石碑', 'The Last Gate Stone'],
  'data.lore.lore_am_04.text': [
    '门框内侧密密麻麻刻着八十四道划痕。那是长老亲手放下闸门那夜，门外响过的八十四下敲门声。',
    'Eighty-four scratches line the inner jamb—one for each knock heard outside the night the Elder dropped the gate.',
  ],

  // ── Story Card & Boss Intro ──
  'story.chapter.anvil_mountains.title': ['命运之锤', 'The Hammer of Fate'],
  'story.chapter.anvil_mountains.subtitle': ['锁砧山', 'The Chained Anvil'],
  'story.chapter.anvil_mountains.text': [
    '圣战东征时锁死了这座山的深炉。大军已死在赤幡原，可山腹里的锤声至今未停。铁链缠上了空王座，也缠住了未冷的誓言。',
    'The crusade chained these deep forges before marching east. Its host died on the Red Field, yet the hammers below never stopped. Chains wrap the empty throne—and the oaths that will not cool.',
  ],
  'story.boss.mountain_troll.name': ['篡座者·戈尔姆', 'Gorm the Usurper'],
  'story.boss.mountain_troll.epithet': ['披先王铁链者', 'Warden of the Empty Throne'],
};
