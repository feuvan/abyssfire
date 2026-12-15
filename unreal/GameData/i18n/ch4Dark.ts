/**
 * Chapter 4 — 日冕余烬 · 盐葬海 / Embers of the Sun Crown · The Salt Pyre (scorching_desert).
 * Dark-remake narrative parity (Docs/dark-remake/story-bible.md §5, §7, §11).
 */
export const CH4_DARK_STRINGS: Readonly<Record<string, readonly [zhCN: string, en: string]>> = {
  // ── Zone, sub-dungeon & gate ──
  'data.zone.scorching_desert': ['盐葬海', 'The Salt Pyre'],
  'data.subDungeon.sub_demon_altar.name': ['盐墓祭坛', 'The Salt Altar'],
  'data.subDungeonEntrance.entrance_demon_altar': ['盐墓祭坛', 'The Salt Altar'],
  'zone.exit.sealedChapter5': [
    '完成第四章「日冕之印」解救赫莉娅后开启渊之创口',
    'Complete Chapter 4 (The Sun Seal) to free Helia and open The Open Wound',
  ],

  // ── Monster roster ──
  'data.monster.fire_elemental': ['焚柴魂', 'Pyre-Soul'],
  'data.monster.desert_scorpion': ['盐蝎', 'Salt Scorpion'],
  'data.monster.sandworm': ['吞路沙虫', 'Road-Eating Worm'],
  'data.monster.phoenix': ['缚日神鸟·赫莉娅', 'Helia, the Chained Sun-Bird'],
  'data.monster.miniboss_sand_wraith': ['不死大祭司', 'The Deathless High Priest'],
  'data.monster.sub_altar_keeper': ['守柴祭司', 'Pyre Keeper'],

  // ── Mini-boss pre-fight lines (<= 60 zh) ──
  'data.miniBossDialogue.miniboss_sand_wraith.line1': [
    '九百年前，我在柴堆里听见了第一声圣音。它说：守火，便不会死。',
    'Nine hundred years ago I heard the first voice in a pyre. It said: keep the flame, and you will not die.',
  ],
  'data.miniBossDialogue.miniboss_sand_wraith.line2': [
    '我砸碎了日印，把神鸟锁在祭坛上。王国烧成盐海，可我活了下来。',
    'I broke the Sun Seal and chained the sun-bird to the pyre. The kingdom turned to salt, yet I lived.',
  ],
  'data.miniBossDialogue.miniboss_sand_wraith.line3': [
    '经文是我亲手写下的。整个守焰教会，跪拜的都是那道火里的声音。',
    'I wrote the scripture by hand. The entire Church of the Kept Flame kneels to that voice in the fire.',
  ],
  'data.miniBossDialogue.miniboss_sand_wraith.line4': [
    '你掌心的火太亮了。来，替柴堆添最后一把薪。',
    'The flame on your palm burns bright. Come—feed the pyre one last time.',
  ],

  // ── Main quests ──
  'data.quest.q_explore_desert.name': ['盐与柴堆', 'Salt and Pyres'],
  'data.quest.q_explore_desert.desc': [
    '守焰教会诞生于这片盐葬海。探查焦盐荒原与蝎谷，找到通往大柴堆的古道。',
    'The Church of the Kept Flame was born on these salt flats. Scout the Charred Wastes and Scorpion Valley.',
  ],
  'data.quest.q_explore_desert.offer': [
    '盐井底下早就没水了，只剩先祖留下的柴灰。九百年前教会在这里起家，抽签焚人以喂圣火。先去探清荒原与蝎谷。',
    'The Salt Well dried long ago; only pyre-ash remains. The church was born here by drawing lots to feed the fire. Scout the wastes and valley first.',
  ],
  'data.quest.q_explore_desert.progress': [
    '白盐下面埋的不是沙，是烧透的骨灰。',
    'Under the white salt lies not sand, but burned bone-ash.',
  ],
  'data.quest.q_explore_desert.complete': [
    '柴堆还在冒烟，九百年没灭过。那不是太阳的火。',
    'The pyres still smoke after nine centuries. That is no sun-fire.',
  ],

  'data.quest.q_kill_fire_elementals.name': ['焚柴之魂', 'Souls of the Pyre'],
  'data.quest.q_kill_fire_elementals.desc': [
    '当年被抽签烧死的献祭者化作焚柴魂在盐滩游荡。熄灭十二团，让他们不再灼烧。',
    'The sacrificed wander the flats as Pyre-Souls. Extinguish twelve so their burning ends.',
  ],
  'data.quest.q_kill_fire_elementals.offer': [
    '盐滩上飘着的火团，都是当年抽中短签的活人。他们死了，火却不肯松口。扑灭十二团焚柴魂，别让他们再烧下去了。',
    'Those flames drifting over the salt drew the short lot long ago. They died, yet the fire never let go. Put out twelve Pyre-Souls.',
  ],
  'data.quest.q_kill_fire_elementals.progress': [
    '靠近它们时会听见木柴爆裂声——那是他们最后听见的。',
    'Near them you hear timber crack—the last sound they ever heard.',
  ],
  'data.quest.q_kill_fire_elementals.complete': [
    '火灭了，盐面上只剩一圈灰。……这次不用再抽签了。',
    'Twelve put out, leaving only rings of ash on the salt. ...No more lots for them.',
  ],

  'data.quest.q_explore_oasis.name': ['井底经文', 'Scripture in the Cistern'],
  'data.quest.q_explore_oasis.desc': [
    '前往枯涸的日冕王庭遗址，找寻大祭司留下的创教初稿。',
    'Reach the dry oasis ruins of the Sun Crown to uncover the High Priest’s founding scripture.',
  ],
  'data.quest.q_explore_oasis.offer': [
    '东南沙丘后藏着日冕王国的旧泉。大祭司打破日印前，把教会最初的经文藏在了水池底下。去看看那上面写着谁的名字。',
    'Behind the southeast dunes lies the royal cistern. The High Priest hid the church’s first scripture there. Go see whose name it bears.',
  ],
  'data.quest.q_explore_oasis.progress': [
    '旧泉早已干成盐壳，石阶下面藏着暗室。',
    'The royal spring is crusted salt now; look below the steps.',
  ],
  'data.quest.q_explore_oasis.complete': [
    '「火中圣音」就是伊格纳罗斯……九百年来，教会一直在替囚徒传道。',
    'The "Voice of the Flame" was Ignaroth... Nine hundred years of preaching for a prisoner.',
  ],

  'data.quest.q_kill_sandworms.name': ['盐下的抽签匣', 'The Lot-Box Beneath Salt'],
  'data.quest.q_kill_sandworms.desc': [
    '清除八条吞路沙虫打通大祭坛之路，并决断盐井里仍在私下流传的抽签木匣。',
    'Clear eight Road-Eating Worms along the altar road, then judge the secret lot-box kept at the Salt Well.',
  ],
  'data.quest.q_kill_sandworms.offer': [
    '吞路沙虫截断了通往大柴堆的盐道。杀八条清路——还有，我在长老帐里翻出了新的抽签匣。回来告诉我：当众烧了它，还是瞒下来。',
    'Road-eating worms cut off the pyre road. Kill eight—and I found a fresh lot-box in the elder’s tent. Tell me on return: burn it openly, or bury the secret.',
  ],
  'data.quest.q_kill_sandworms.progress': [
    '脚下盐壳发颤时立刻侧滚，沙虫专从正下方破土。',
    'Roll aside when the salt crust trembles—the worm strikes straight up.',
  ],
  'data.quest.q_kill_sandworms.complete': [
    '路通了，抽签匣也在你手里。盐井以后怎么活，由你定。',
    'The road is clear, and the lot-box is in your hand. You decide how the Salt Well lives on.',
  ],
  'data.questChoice.q_kill_sandworms.burn': ['当众焚毁抽签匣（断誓刃）', 'Burn the Lot-Box Openly (Blade)'],
  'data.questChoice.q_kill_sandworms.hide': ['暗中销毁保全名姓（盐纹甲）', 'Destroy It Quietly (Armor)'],

  'data.quest.q_seal_fire_rift.name': ['日冕之印', 'The Sun Seal'],
  'data.quest.q_seal_fire_rift.desc': [
    '神鸟赫莉娅被金锁钉在大柴堆上，灼烧不死。击败并斩断它的锁链，重燃第四道日冕之印。',
    'Helia hangs chained to the great pyre, burning without end. Break her shackles and relight the Sun Seal.',
  ],
  'data.quest.q_seal_fire_rift.offer': [
    '赫莉娅不是恶兽，它是日冕最后的守火鸟，被大祭司钉在柴堆上烧了九百年。上去放倒它，斩断那副金锁，让它喘口气。',
    'Helia is no monster—she kept the Sun Crown’s hearth until the priest chained her to the pyre. Bring her down and break the chains.',
  ],
  'data.quest.q_seal_fire_rift.progress': [
    '它振翅卷起火环时，向锁链内侧或外圈退避。',
    'When her wings sweep a fire ring, step cleanly inside or past the rim.',
  ],
  'data.quest.q_seal_fire_rift.complete': [
    '金焰入掌，柴堆熄了。赫莉娅留下一枚温热的余烬跟在你肩边。',
    'Gold flame entered your palm and the pyre went out. Helia left one warm ember at your side.',
  ],

  // ── Side quests progress ──
  'data.quest.q_water_supply.progress': ['跟着占卜杖的颤动找三处湿盐，最后一处藏着吞泉巨虫。', 'Follow the rod’s tremor to three damp salt crusts—watch the last one.'],
  'data.quest.q_scorpion_venom.progress': ['紫黑毒斑是毒后赛丝留下的。割下毒囊就撤。', 'Those violet welts are Sesh’s sting. Take the venom sac and pull back.'],
  'data.quest.q_buried_treasure.progress': ['四片石板拼起来，正是教会不敢让人看的那段旧史。', 'Four shards spell the history the church dare not print.'],
  'data.quest.q_mirage_beasts.progress': ['热浪里的两团火互为灯芯，必须一并扑灭。', 'Both flames in the mirage share one wick—extinguish them together.'],
  'data.quest.q_escort_survivor_desert.progress': ['护着他绕开盐蝎窝，水囊撑不到天黑。', 'Keep him clear of scorpion dens; his waterskin won’t last till dusk.'],
  'data.quest.q_craft_fire_ward.progress': ['集齐净水与蝎毒后找盐井商队铸成抗火护符。', 'Bring purified water and venom to the Salt Well trader for the ward.'],

  // ── NPC dark re-voicing + moral choice reactions (<= 60 zh) ──
  'data.npc.quest_nomad.name': ['盐井长老·拉希德', 'Elder Rashid of the Salt Well'],
  'data.npc.quest_nomad.dialogue.0': [
    '盐井里的人都是旧祭司的后代。我们躲进枯井，是为了不再点柴堆。',
    'Everyone in the Salt Well descends from the old priests. We live in a dry cistern so no pyre is lit again.',
  ],
  'data.npc.quest_nomad.choice.sd_s3_burned_lots': [
    '你当众烧了签匣。孩子们第一次看见长老发抖……或许早该这样了。',
    'You burned the lot-box before everyone. First time the children saw an elder shake... Maybe it was overdue.',
  ],
  'data.npc.quest_nomad.choice.sd_s3_kept_rite': [
    '你替我把签匣埋进盐底了。谢谢。盐井不用再背九百年前的耻辱活下去。',
    'You buried the box quietly under salt. Thank you. The well need not wear nine-hundred-year shame.',
  ],
  'data.npc.desert_water_diviner.name': ['寻水人·萨拉', 'Water-Diviner Sara'],
  'data.npc.desert_water_diviner.dialogue.0': [
    '井水干了九百年，可杖尖还记得暗河走过的路。',
    'The well has been dry nine centuries, yet my rod still remembers where the river ran.',
  ],
  'data.npc.desert_water_diviner.choice.sd_s3_burned_lots': [
    '签匣烧成灰那刻，盐井里刮进了一阵凉风。人们终于敢抬头看日头了。',
    'When the lot-box turned to ash, a cool wind crossed the cistern. People finally looked up at the sun.',
  ],
  'data.npc.desert_water_diviner.choice.sd_s3_kept_rite': [
    '长老不再半夜数木签了。不管你私下跟他说了什么，盐井欠你一条命。',
    'The elder stopped counting sticks at midnight. Whatever you told him, the well owes you.',
  ],
  'data.npc.desert_archaeologist.name': ['抄碑人·纳迪尔', 'Scribe Nadir'],
  'data.npc.desert_archaeologist.dialogue.0': [
    '教会烧了外面所有旧典，只有埋在盐壳底下的石头留住了真话。',
    'The church burned every old book outside; only stone under the salt crust kept the truth.',
  ],

  // ── Dark Lore ──
  'data.lore.lore_sd_01.name': ['初签残碑', 'Stele of the First Lots'],
  'data.lore.lore_sd_01.text': [
    '「火冷之年，每户出一签。中短签者登柴堆，其名刻于金柱，永不被忘。」柱上名字早已烧得辨认不出。',
    '"In the cold year, each house draws a lot. The short stick mounts the pyre, its name cut in gold, never forgotten." Every name is burned blank.',
  ],
  'data.lore.lore_sd_02.name': ['大祭司手稿', "The High Priest's Draft"],
  'data.lore.lore_sd_02.text': [
    '「我问火中圣音尊讳为何。它答：他们凿去了我的名字。你只管写——守火，世界便不会冷。」',
    '"I asked the Voice in the fire its name. It answered: they chiselled it away. Write only—keep the flame, and the world will not grow cold."',
  ],
  'data.lore.lore_sd_03.name': ['断链金羽', 'Shackled Gold Plume'],
  'data.lore.lore_sd_03.text': [
    '一根沾着熔铜的凤凰长羽。羽根有锁环勒出的焦痕，摸上去却像刚熄的灶火一样温热。',
    'A long sun-bird plume stained with melted bronze. Scorched by shackles at the quill, yet warm as a banked hearth.',
  ],
  'data.lore.lore_sd_04.name': ['枯泉铭文', 'Cistern Inscription'],
  'data.lore.lore_sd_04.text': [
    '「娜芙莎以此泉养日冕之火，未尝索一人之命。后来者以人替柴，泉水遂一夜竭。」',
    '"Nafsha tended the Sun Crown by this spring and asked no life. When later priests fed it men, the water died in one night."',
  ],

  // ── Story Card & Boss Intro ──
  'story.chapter.scorching_desert.title': ['日冕余烬', 'Embers of the Sun Crown'],
  'story.chapter.scorching_desert.subtitle': ['盐葬海', 'The Salt Pyre'],
  'story.chapter.scorching_desert.text': [
    '守焰教会九百年前在此诞生。大祭司为求不死砸碎日印，将神鸟赫莉娅锁在大柴堆上。白盐之下，埋着最初的谎言。',
    'Here the Church of the Kept Flame was born nine centuries ago. The High Priest broke the Sun Seal for undying life and chained Helia to the pyre. Under white salt lies the first lie.',
  ],
  'story.boss.phoenix.name': ['缚日神鸟·赫莉娅', 'Helia the Sun-Bird'],
  'story.boss.phoenix.epithet': ['大柴堆的囚鸟', 'Prisoner of the Great Pyre'],
};
