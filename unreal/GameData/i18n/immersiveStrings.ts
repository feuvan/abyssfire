/**
 * Immersive Experience Masterplan (M1-M5) strings: [zh-CN, en] pairs.
 */
export const IMMERSIVE_STRINGS: Readonly<Record<string, readonly [zhCN: string, en: string]>> = {
  // M1: Opening 3 min, Zero-Friction Fixes & Homestead clarity
  'zone.subDungeon.pitTooEarly': [
    '坑底热浪逼人，先熟悉战备再来（需达到 Lv.4 或完成「收尸队」）。',
    'Heat rises from the pit. Ready yourself first (requires Lv.4 or completing The Burial Detail).',
  ],
  'ui.levelUp.hint': [
    '[C] 分配属性点 · [K] 升级技能树',
    '[C] Spend Stat Points · [K] Upgrade Skills',
  ],
  'ui.emberTower.enterRequired': [
    '请先点击右上角「进入余烬之塔」后再进行建造、收获、远征或祈福操作。',
    'Enter the Ember Tower first to upgrade wings, harvest, send expeditions, or claim blessings.',
  ],
  'ui.emberTower.sendShortExpedition': ['短途远征', 'Short Expedition'],
  'ui.emberTower.sendLongExpedition': ['长途远征', 'Long Expedition'],
  'ui.emberTower.blessingActiveTime': ['生效中 · 剩余 {time}', 'Active · {time} left'],
  'ui.buff.remaining': ['剩余 {seconds} 秒', '{seconds}s remaining'],
  'ui.buff.stat.damageReduction': ['减伤 +{value}%', 'Damage Reduction +{value}%'],
  'ui.buff.stat.defenseBonus': ['防御 +{value}%', 'Defense +{value}%'],
  'ui.buff.stat.damageBonus': ['伤害 +{value}%', 'Damage +{value}%'],
  'ui.buff.stat.attackSpeed': ['攻速 +{value}%', 'Attack Speed +{value}%'],
  'ui.buff.stat.poisonDamage': ['涂毒附伤 +{value}%', 'Poison Coating +{value}%'],
  'ui.buff.stat.stealthDamage': ['潜行伏击 +{value}%', 'Stealth Ambush +{value}%'],
  'ui.buff.stat.manaShield': ['法力护盾吸收 {value}%', 'Mana Shield absorbs {value}%'],
  'ui.buff.stat.critBonus': ['下次攻击暴击 +{value}%', 'Next Hit Crit +{value}%'],
  'ui.buff.stat.slowEffect': ['移动减速 -{value}%', 'Slowed -{value}%'],
  'ui.buff.stat.taunted': ['嘲讽中', 'Taunted'],
  'ui.buff.stat.riposte': ['反击就绪：下次攻击必暴并增伤', 'Riposte Ready: Guaranteed Crit & Bonus Damage'],
  'ui.buff.stat.awakened': ['灵力觉醒：全属性爆发', 'Awakened: Empowered Form'],
  'ui.buff.stat.shieldGuard': ['举盾格挡中', 'Shield Guarding'],
  'ui.buff.stat.swapStrike': ['切换突袭：下次攻击必暴', 'Swap Strike: Guaranteed Crit'],
  'ui.buff.stat.moveSpeed': ['移速 +{value}%', 'Move Speed +{value}%'],

  // M2: 3-Class Distinct Resources
  'ui.hud.resource.rage': ['怒气', 'Rage'],
  'ui.hud.resource.energy': ['能量', 'Energy'],
  'ui.hud.resource.mana': ['法力', 'Mana'],

  // M3: Loot Dopamine, Bulk Salvage & DPS Comparison
  'ui.forge.bulkSalvage': ['一键分解白/蓝装 ({count})', 'Bulk Salvage Common/Magic ({count})'],
  'ui.compare.powerUp': ['▲ 综合战力预估 +{val}', '▲ Est. Combat Power +{val}'],
  'ui.compare.powerDown': ['▼ 综合战力预估 -{val}', '▼ Est. Combat Power -{val}'],

  // M4: Interactive World Shrines, Moral Choice Reactions & Class-Reactive NPC Greetings
  'ui.interact.shrine': ['激活圣坛', 'Activate Shrine'],
  'world.shrine.fury.name': ['余烬狂怒圣坛', 'Shrine of Ember Fury'],
  'world.shrine.fury.desc': ['圣坛祝福：伤害提升 +35%（持续 30 秒）', 'Shrine Blessing: +35% Damage for 30s'],
  'world.shrine.haste.name': ['疾风圣坛', 'Shrine of Haste'],
  'world.shrine.haste.desc': ['圣坛祝福：攻速 +30% · 移速 +25%（持续 30 秒）', 'Shrine Blessing: +30% Attack Speed & +25% Move Speed for 30s'],
  'world.shrine.fortune.name': ['贪婪圣坛', 'Shrine of Fortune'],
  'world.shrine.fortune.desc': ['圣坛祝福：暴击率 +25%（45 秒）并获得 150 金币', 'Shrine Blessing: +25% Crit Chance (45s) & +150 Gold'],
  'world.shrine.sanctuary.name': ['圣殿庇护圣坛', 'Shrine of Sanctuary'],
  'world.shrine.sanctuary.desc': ['圣坛祝福：完全恢复生命与能量 · 减伤 +40%（20 秒）', 'Shrine Blessing: Full HP/Resource Restore & +40% Damage Reduction (20s)'],

  // M4 Moral choice reactive lines
  'data.npc.blacksmith.choice.rf_s3_returned_tags': [
    '你把名牌都交给了我。那孩子的铁牌我钉在炉边了——剑身不会忘，炉火也不会。',
    'You brought the tags back to the anvil. The boy’s iron sits beside my coals now—neither blade nor fire forgets.',
  ],
  'data.npc.blacksmith.choice.rf_s3_kept_silver': [
    '你把死人的银子熔成了戒指。行，活人总比骨头更需要戴着它走出去。',
    'You had the dead men’s silver cast into a ring. Fair enough—the living need steel and luck more than bones do.',
  ],
  'data.npc.quest_elder.choice.rf_s4_gave_serin': [
    '哈克的头挂上了丧钟堡的旗杆。柯兰今晚大概不会再回涵洞了——你替军法做了决定。',
    'Harke’s head hangs from Knellwatch’s banner pole. Corran won’t sleep in that culvert tonight—you sided with military law.',
  ],
  'data.npc.quest_elder.choice.rf_s4_gave_corran': [
    '你把哈克的头给了逃兵柯兰。……也好，有些债不该由军旗替他收。',
    'You handed Harke’s head to the deserter Corran. ...Perhaps that’s right; some debts don’t belong to the banner.',
  ],
  'data.npc.plains_wanderer.choice.rf_s4_gave_corran': [
    '丧钟堡的门终于肯放我进去了。你给我的不只是哈克的头，是一条活路。',
    'Knellwatch finally unbarred the gate for me. You gave me more than Harke’s head—you gave me a way back inside.',
  ],
  'data.npc.plains_wanderer.choice.rf_s4_gave_serin': [
    '听说你把哈克交给了瑟琳队长。没关系，我习惯在涵洞里听风了。',
    'Heard you turned Harke over to Captain Serin. No hard feelings—I’m used to listening to the wind in this culvert.',
  ],
  'data.npc.quest_scout.choice.hw_s4_cut_tam': [
    '你把塔姆放下来了。绳子空了一根，今晚林子里的风好像轻了一点。',
    'You cut Tam down. One rope hangs empty now, and the wind in the boughs feels a fraction lighter tonight.',
  ],
  'data.npc.quest_scout.choice.hw_s4_left_tam': [
    '你把他留在了树上。也许你是对的……有些名字，放下来反而叫不醒了。',
    'You left him hanging. Maybe you’re right... some names won’t wake just because you cut the hemp.',
  ],
  'data.npc.forest_hermit.choice.hw_s4_cut_tam': [
    '你割了绳。埋深点，别让月光照见他的眼皮。',
    'You cut the cord. Bury him deep, where the moonlight can’t find his eyelids.',
  ],
  'data.npc.forest_hermit.choice.hw_s4_left_tam': [
    '留着他吧。执灯人点过的名字，风会替他们念完最后一遍。',
    'Leave him be. The names the Lantern-Keepers spoke—the wind will finish reading them for us.',
  ],

  // M4 Class-reactive NPC greetings
  'data.npc.blacksmith.class.warrior': [
    '看你虎口的茧子，重剑和战斧才配得上你的腕力。',
    'Calluses like yours belong on heavy iron and war-axes.',
  ],
  'data.npc.blacksmith.class.mage': [
    '法师也来逛铁匠铺？法杖镶块好宝石，比念十遍咒都管用。',
    'A mage at the forge? Socket a clean gem into that staff—works faster than ten incantations.',
  ],
  'data.npc.blacksmith.class.rogue': [
    '步子这么轻，差点没听见你进来。匕首我磨得够薄，别崩了刃。',
    'Light feet—barely heard you step up. I ground the daggers razor-thin; don’t chip the edge.',
  ],
  'data.npc.quest_elder.class.warrior': [
    '战士，站到前排去。丧钟堡最缺的就是能扛住第一波冲锋的盾。',
    'Warrior—take the front line. Knellwatch is desperate for a shield that holds the first charge.',
  ],
  'data.npc.quest_elder.class.mage': [
    '小心使用你的奥术——红野上烧焦的土地，多半是火与誓言留下的。',
    'Keep a tight rein on your arcane fire—half the ash on the Red Field came from broken oaths and flame.',
  ],
  'data.npc.quest_elder.class.rogue': [
    '游侠的眼睛比哨塔好用。斥候没回来的地方，就交给你去摸清底细。',
    'A rogue’s eyes beat a watchtower. Scout the hollows my patrol never came back from.',
  ],
  'data.npc.quest_scout.class.warrior': [
    '穿这么厚的铁甲进绳林，小心树根绊脚——但也正好能劈开执灯人的网。',
    'Heavy plate in the Hanging Wood? Watch the roots—though you’ll cleave right through the Keepers’ snares.',
  ],
  'data.npc.quest_scout.class.mage': [
    '别在低枝林里乱放火球，干枯的麻绳一点就着。',
    'Easy with the fireballs under the low boughs—dry hemp goes up in a heartbeat.',
  ],
  'data.npc.quest_scout.class.rogue': [
    '同行。你在暗影里走得比我稳，割绳的活儿交给你正好。',
    'Kindred trade. You move cleaner in the shadows than I do—perfect hands for cutting hemp.',
  ],

  // M5: Dedicated Ch3-5 regional camp NPCs
  'data.npc.merchant_dwarf.name': ['矮人补给官·博林', 'Quartermaster Borin'],
  'data.npc.merchant_dwarf.dialogue.0': ['暴雪封山了，药水和卷轴省着点用。', 'Blizzards sealed the passes—ration your potions and scrolls.'],
  'data.npc.merchant_dwarf.dialogue.1': ['只要你肯付金币，炉火旁永远有热汤和补给。', 'So long as your coin rings true, there’s hot broth and stock by the hearth.'],
  'data.npc.stash_dwarf.name': ['铁砧库管·格伦', 'Vaultkeeper Grun'],
  'data.npc.stash_dwarf.dialogue.0': ['铁砧堡的石库连龙息都烧不穿，放心寄放吧。', 'Anvil Keep’s stone vaults turn back dragonfire—your gear is safe here.'],
  'data.npc.stash_desert.name': ['沙海仓管·法里德', 'Caravan Keeper Farid'],
  'data.npc.stash_desert.dialogue.0': ['风沙盖不住我的驼箱，你的战利品我替你锁好。', 'No sandstorm buries my lockboxes—I’ll keep your spoils sealed tight.'],
  'data.npc.blacksmith_abyss.name': ['余烬铸匠·维克', 'Embersmith Vek'],
  'data.npc.blacksmith_abyss.dialogue.0': ['裂隙边缘的炉火够烈——拿最硬的料来，我们锻把能弑神的刃。', 'The rift’s edge burns hot enough to forge god-slaying steel. Bring me your finest iron.'],
  'data.npc.stash_abyss.name': ['守望者军械官·赛拉斯', 'Armorer Silas'],
  'data.npc.stash_abyss.dialogue.0': ['所有踏入裂隙的守夜人都把遗物存在这里——希望你是回来取走它们的那一个。', 'Every Warden who stepped into the Rift left their keepsakes here—make sure you come back for yours.'],
};
