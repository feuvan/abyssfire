import type { DialogueTree } from './types';

/**
 * Branching dialogue trees for quest NPCs — one per zone.
 * All text in Simplified Chinese.
 */

/**
 * Zone 1: 赤幡原 / The Red Field — 瑟琳·哈洛队长 / Captain Serin Harrow (quest_elder), dark remake
 * (Docs/dark-remake/chapter1.md §4, package 1B part 2). Thirteen nodes, three quest triggers (M1, M2, S1) and the
 * one-time reward (DECISIONS Q1: 30 gold / 50 exp, paid once per choice). The text is i18n
 * (`data.dialogue.quest_elder.<node>.text / .choice.<i>`, GameData/i18n/ch1Npcs.ts); the strings here are the zh-CN
 * data copies. The bot's tree walk is reward_ask → help → other_work → accept_ichor (implementation-plan.md §6).
 */
export const elderDialogueTree: DialogueTree = {
  startNodeId: 'root',
  nodes: {
    root: {
      id: 'root',
      text: '坑里爬出来的。能站着，就能拿刀。',
      choices: [
        { text: '你是谁？', nextNodeId: 'who' },
        { text: '那口钟……', nextNodeId: 'bell' },
        { text: '有什么要我做的？', nextNodeId: 'help' },
        { text: '有饷吗？', nextNodeId: 'reward_ask' },
        { text: '告辞。', nextNodeId: 'farewell' },
      ],
    },
    who: {
      id: 'who',
      text: '瑟琳·哈洛，第三营队长。现在是这座堡里军衔最高的活人。',
      choices: [
        { text: '元帅呢？', nextNodeId: 'marshal' },
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    bell: {
      id: 'bell',
      text: '钟比教会还老，是守火人留下的。黄昏时，一个名字敲一下。',
      choices: [
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    marshal: {
      id: 'marshal',
      text: '元帅下令死守，我下令撤退。我们俩，总有一个是叛徒。他的弩手死了都不放下弩。',
      choices: [
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    help: {
      id: 'help',
      text: '北边埋骨壕。收尸队没回来。',
      choices: [
        { text: '我去。', nextNodeId: 'accept_burial', questTrigger: 'q_rf_burial_detail' },
        { text: '城下的麦田呢？', nextNodeId: 'gnawers_first', prereqQuests: ['q_rf_burial_detail'] },
        { text: '还有别的吗？', nextNodeId: 'other_work' },
      ],
    },
    accept_burial: {
      id: 'accept_burial',
      text: '带上灯。别带希望。',
      isEnd: true,
    },
    gnawers_first: {
      id: 'gnawers_first',
      text: '城下的麦田里，有东西在吃我们的人。',
      choices: [
        { text: '交给我。', nextNodeId: 'accept_gnawers', questTrigger: 'q_rf_gnawed_field' },
      ],
    },
    accept_gnawers: {
      id: 'accept_gnawers',
      text: '十二只。还有那个敲钟的。',
      isEnd: true,
    },
    reward_ask: {
      id: 'reward_ask',
      text: '饷？这是死人的饷。拿去吧，他用不上了。',
      choices: [
        // Q1: paid once per (npc, node, choice); the walk goes on to the work.
        { text: '收下。', nextNodeId: 'help', reward: { gold: 30, exp: 50 } },
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    other_work: {
      id: 'other_work',
      text: '玛勒要血样。神父那边也缺人手。南边沟里有个逃兵，在等人听他说话。',
      choices: [
        { text: '血样？', nextNodeId: 'accept_ichor', questTrigger: 'q_rf_black_blood' },
        { text: '神父？', nextNodeId: 'chaplain_pointer' },
      ],
    },
    accept_ichor: {
      id: 'accept_ichor',
      text: '别用手碰。玛勒会教你。',
      isEnd: true,
    },
    chaplain_pointer: {
      id: 'chaplain_pointer',
      text: '奥德温还在祈祷。我不知道，还有谁在听。',
      choices: [
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    farewell: {
      id: 'farewell',
      text: '天黑前回来。天黑以后，城门不开。',
      isEnd: true,
    },
  },
};

/** Zone 2: 绳林 — 割绳人葛蕾 (quest_scout, chapter2.md §3.3, 15 nodes) */
export const scoutDialogueTree: DialogueTree = {
  startNodeId: 'root',
  nodes: {
    root: {
      id: 'root',
      text: '新来的？手给我看看。……烫过的。行，不是执灯的手。',
      choices: [
        { text: '你是谁？', nextNodeId: 'who' },
        { text: '树上那些……', nextNodeId: 'ropes' },
        { text: '要我做什么？', nextNodeId: 'work' },
        { text: '有吃的吗？', nextNodeId: 'ration', reward: { gold: 50, exp: 80 } },
        { text: '告辞。', nextNodeId: 'farewell' },
      ],
    },
    who: {
      id: 'who',
      text: '葛蕾。白天磨面，夜里割绳子。别人叫我割绳人，随他们叫。',
      choices: [
        { text: '割绳子？', nextNodeId: 'cutting' },
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    ropes: {
      id: 'ropes',
      text: '执灯人挂的。几百年了，林子一个都没放走。',
      choices: [{ text: '回去', nextNodeId: 'root' }],
    },
    cutting: {
      id: 'cutting',
      text: '割下来，裹好，埋了。天亮，他们又在树上。可我弟弟说过：割一个，算一个。',
      choices: [
        { text: '你弟弟？', nextNodeId: 'tam', prereqQuests: ['q_kill_undead'] },
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    tam: {
      id: 'tam',
      text: '塔姆。割到第四十个，执灯人把他也吊上去了。……别问我是哪棵树。',
      choices: [
        { text: '我替你去问。', nextNodeId: 'accept_tam', questTrigger: 'q_ancient_relic' },
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    accept_tam: {
      id: 'accept_tam',
      text: '诺拉听得见绳子说话。布兰知道规矩。问完了，回来告诉我。',
      isEnd: true,
    },
    work: {
      id: 'work',
      text: '先认路。低枝林、空坟场、灯道。活着回来，再说别的。',
      choices: [
        { text: '我去。', nextNodeId: 'accept_road', questTrigger: 'q_explore_forest' },
        { text: '树上的呢？', nextNodeId: 'accept_empty', questTrigger: 'q_kill_undead', prereqQuests: ['q_explore_forest'] },
        { text: '灯祠里唱歌的是谁？', nextNodeId: 'accept_name', questTrigger: 'q_talk_hermit', prereqQuests: ['q_defend_camp_forest'] },
        { text: '还有别的吗？', nextNodeId: 'other' },
      ],
    },
    accept_road: {
      id: 'accept_road',
      text: '走路中间。听见绳子响，就别站着。',
      isEnd: true,
    },
    accept_empty: {
      id: 'accept_empty',
      text: '六个吊着的，六个泡着的。放倒了，我好去埋。',
      isEnd: true,
    },
    accept_name: {
      id: 'accept_name',
      text: '就是你认识的那个修士。让他停下。然后往东，去找熄了灯的老头。',
      isEnd: true,
    },
    ration: {
      id: 'ration',
      text: '逃难的每人一份。你是从坑里出来的？……拿两份。',
      choices: [{ text: '回去', nextNodeId: 'root' }],
    },
    other: {
      id: 'other',
      text: '赫达在浅滩那边追狗。诺拉在南边缝殓布。东边还有个熄了灯的老头。',
      choices: [
        { text: '有人走丢了？', nextNodeId: 'accept_lost', questTrigger: 'q_lost_scout', prereqQuests: ['q_explore_forest'] },
        { text: '赫达在悬赏什么？', nextNodeId: 'accept_bounty', questTrigger: 'q_collect_wolf_pelts', prereqQuests: ['q_kill_undead'] },
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    accept_lost: {
      id: 'accept_lost',
      text: '磨坊主的儿子，七夜前拔了门闩往溪边去了。赫达在追脚印。',
      isEnd: true,
    },
    accept_bounty: {
      id: 'accept_bounty',
      text: '灰鬃，她家犬舍的头犬，如今领着西南那一窝。她自己下不了手。',
      isEnd: true,
    },
    farewell: {
      id: 'farewell',
      text: '天黑别出门。……算了，这里一直是黑的。',
      isEnd: true,
    },
  },
};

/** Zone 2: 绳林 — 熄灯人布兰 (forest_hermit, chapter2.md §3.3, 4 nodes) */
export const hermitDialogueTree: DialogueTree = {
  startNodeId: 'root',
  nodes: {
    root: {
      id: 'root',
      text: '灯我不点了。点着的时候，我看见的都是该吊的人。',
      choices: [
        { text: '树底下还有谁？', nextNodeId: 'keeper', prereqQuests: ['q_kill_werewolf_alpha'] },
        { text: '告辞。', nextNodeId: 'farewell' },
      ],
    },
    keeper: {
      id: 'keeper',
      text: '首灯威斯坦。我们入会那天，都要下去见他一面。他念你的名字，再记进灯册。',
      choices: [
        { text: '我下去。', nextNodeId: 'accept_seal', questTrigger: 'q_seal_dark_source' },
        { text: '回去', nextNodeId: 'root' },
      ],
    },
    accept_seal: {
      id: 'accept_seal',
      text: '根口在橡树西南。下去以后，他念谁的名字，你都别应。办完了，去告诉葛蕾。',
      isEnd: true,
    },
    farewell: {
      id: 'farewell',
      text: '路上别提灯。……我是说，别像我那样提。',
      isEnd: true,
    },
  },
};

/** Zone 3: 铁砧山脉 — 矮人长老 (quest_dwarf) */
export const dwarfDialogueTree: DialogueTree = {
  startNodeId: 'root',
  nodes: {
    root: {
      id: 'root',
      text: '欢迎来到铁砧山脉。这曾是我族辉煌的家园...直到石像鬼和巨魔占据了我们的遗迹。',
      choices: [
        { text: '你们为什么离开了？', nextNodeId: 'history' },
        { text: '我来帮你们夺回遗迹', nextNodeId: 'reclaim' },
        { text: '山脉里有什么宝藏？', nextNodeId: 'treasure' },
      ],
    },
    history: {
      id: 'history',
      text: '百年前一场大地震唤醒了沉睡的石像鬼群。它们攻击了我们的矿洞和锻造厅，我族被迫撤退到山脚下的营地。现在只剩下几个老矮人还记得那段历史。',
      choices: [
        { text: '是时候夺回家园了', nextNodeId: 'reclaim' },
        { text: '石像鬼有什么弱点？', nextNodeId: 'weakness' },
        { text: '我听说山里还有龙蛋？', nextNodeId: 'dragon_egg', prereqQuests: ['q_kill_gargoyles'] },
      ],
    },
    reclaim: {
      id: 'reclaim',
      text: '真的吗？太好了！首先你需要了解遗迹的布局。矿洞入口、锻造大厅和矮人王座是三个关键区域。',
      choices: [
        { text: '我去探索这三个区域', nextNodeId: 'accept_explore', questTrigger: 'q_explore_dwarf_ruins' },
        { text: '先告诉我更多情报', nextNodeId: 'intel' },
      ],
    },
    treasure: {
      id: 'treasure',
      text: '我族的宝藏不是金银珠宝，而是秘银——一种比钢铁更坚韧、更轻巧的金属。如果你能帮我找回秘银矿脉，我可以为你锻造一件武器。先收下这些金币作为诚意。',
      choices: [
        { text: '听起来不错，我帮你（获得金币）', nextNodeId: 'reclaim', reward: { gold: 100, exp: 120 } },
        { text: '还有什么值钱的东西？', nextNodeId: 'more_treasure' },
      ],
    },
    weakness: {
      id: 'weakness',
      text: '石像鬼白天会变得迟钝，它们在黑暗中更加凶猛。另外，它们的石皮对物理攻击有一定抵抗力，但魔法攻击效果更好。',
      choices: [
        { text: '了解了，我去对付它们', nextNodeId: 'accept_gargoyles', questTrigger: 'q_kill_gargoyles', prereqQuests: ['q_explore_dwarf_ruins'] },
        { text: '我先去了解遗迹布局', nextNodeId: 'accept_explore', questTrigger: 'q_explore_dwarf_ruins' },
      ],
    },
    intel: {
      id: 'intel',
      text: '矿洞入口在山脉北部，那里的石像鬼数量最少。锻造大厅在中央区域，有大量石巨人守卫。矮人王座在南部最深处，那里有最强的守卫。',
      choices: [
        { text: '从矿洞入口开始', nextNodeId: 'accept_explore', questTrigger: 'q_explore_dwarf_ruins' },
        { text: '直奔锻造大厅', nextNodeId: 'accept_explore', questTrigger: 'q_explore_dwarf_ruins' },
      ],
    },
    accept_explore: {
      id: 'accept_explore',
      text: '祝你好运。山脉中的通道错综复杂，注意标记你走过的路。如果遇到麻烦就回来找我。',
      isEnd: true,
    },
    accept_gargoyles: {
      id: 'accept_gargoyles',
      text: '消灭15只石像鬼应该能大大削弱它们的势力。它们主要盘踞在遗迹的高处和通道交叉口。',
      isEnd: true,
    },
    dragon_egg: {
      id: 'dragon_egg',
      text: '哼，矿工们嚷嚷北峰有“龙蛋”。我活了三百年，没见过一条龙。可北峰那窝石像鬼确实护着个什么东西……你要是有胆，去看看。',
      choices: [
        { text: '我去闯石像鬼的巢穴', nextNodeId: 'accept_dragon', questTrigger: 'q_dragon_egg' },
        { text: '听起来太危险了', nextNodeId: 'farewell' },
      ],
    },
    accept_dragon: {
      id: 'accept_dragon',
      text: '巢穴在北峰东侧，守巢的是一头大家伙。宰了它，把那颗“蛋”带给符文学者——我倒要看看，到底是个什么东西。',
      isEnd: true,
    },
    more_treasure: {
      id: 'more_treasure',
      text: '锻造大厅里有我族先祖留下的符文石板。矿工老汉还说，北坡新塌出一条水晶矿脉。水晶能给武器附魔，非常珍贵。',
      choices: [
        { text: '我去北坡凿水晶', nextNodeId: 'accept_crystal', questTrigger: 'q_crystal_mining' },
        { text: '还是先帮你夺回遗迹吧', nextNodeId: 'reclaim' },
      ],
    },
    accept_crystal: {
      id: 'accept_crystal',
      text: '矿脉在北坡，石像鬼就在头顶盘旋。手脚麻利些，趁它们不注意凿6块下来，交给矿工老汉。',
      isEnd: true,
    },
    farewell: {
      id: 'farewell',
      text: '没关系。铁砧山脉等得了，等你准备好了再来。',
      isEnd: true,
    },
  },
};

/** Zone 4: 灼热沙漠 — 沙漠游牧民 (quest_nomad) */
export const nomadDialogueTree: DialogueTree = {
  startNodeId: 'root',
  nodes: {
    root: {
      id: 'root',
      text: '旅行者，你竟然穿越了沙暴来到这里...你比大多数人勇敢。灼热沙漠正被火焰吞噬。',
      choices: [
        { text: '火焰？这不是正常的沙漠吗？', nextNodeId: 'fire_explain' },
        { text: '我来探索这片沙漠', nextNodeId: 'explore' },
        { text: '你们游牧民怎么在这里生存？', nextNodeId: 'survival' },
      ],
    },
    fire_explain: {
      id: 'fire_explain',
      text: '不，这不正常。沙漠深处有一道火焰裂隙在不断扩大，释放出大量火焰元素。如果不封印它，整片沙漠都会变成熔岩地狱。',
      choices: [
        { text: '我来帮你封印裂隙', nextNodeId: 'seal_path' },
        { text: '火焰元素有多危险？', nextNodeId: 'fire_danger' },
        { text: '有没有更简单的任务？', nextNodeId: 'simple_tasks' },
      ],
    },
    explore: {
      id: 'explore',
      text: '勇气可嘉！沙漠分为烈焰荒地和蝎谷两个主要区域。烈焰荒地有大量火焰元素，蝎谷则盘踞着巨型蝎子。',
      choices: [
        { text: '我先去侦察地形', nextNodeId: 'accept_explore', questTrigger: 'q_explore_desert' },
        { text: '沙漠里有水源吗？', nextNodeId: 'water' },
      ],
    },
    survival: {
      id: 'survival',
      text: '我们靠绿洲生存。沙漠中有一片隐藏的绿洲，那是整个沙漠中唯一安全的水源地。但最近火焰元素开始向绿洲逼近了。',
      choices: [
        { text: '我可以帮你保护绿洲', nextNodeId: 'protect_oasis' },
        { text: '绿洲在哪里？', nextNodeId: 'oasis_location', prereqQuests: ['q_kill_fire_elementals'] },
      ],
    },
    seal_path: {
      id: 'seal_path',
      text: '要封印裂隙，你需要先消灭沙漠中的火焰元素削弱火焰之力，然后找到隐藏绿洲中的古老力量，最后击败守护裂隙的凤凰。',
      choices: [
        { text: '我先去消灭火焰元素', nextNodeId: 'accept_fire', questTrigger: 'q_kill_fire_elementals', prereqQuests: ['q_explore_desert'] },
        { text: '先让我了解一下沙漠地形', nextNodeId: 'accept_explore', questTrigger: 'q_explore_desert' },
      ],
    },
    fire_danger: {
      id: 'fire_danger',
      text: '火焰元素免疫火焰伤害，物理攻击对它们效果有限。冰系魔法是克制它们的最好方式。它们的核心在身体中央，打碎它就能消灭一只。',
      choices: [
        { text: '了解了，我去对付它们', nextNodeId: 'accept_fire', questTrigger: 'q_kill_fire_elementals', prereqQuests: ['q_explore_desert'] },
        { text: '我需要先准备冰系装备', nextNodeId: 'farewell' },
      ],
    },
    simple_tasks: {
      id: 'simple_tasks',
      text: '当然。寻水者的占卜杖在西边沙地里颤个不停，说下面有泉眼，正缺人去找。东边岩谷里，蝎群之母赛丝还在害我们的驼队。拿着这些沙漠补给上路吧。',
      choices: [
        { text: '我去帮寻水者找泉（获得补给）', nextNodeId: 'accept_water', questTrigger: 'q_water_supply', reward: { gold: 80, exp: 150 } },
        { text: '我去猎杀毒后赛丝', nextNodeId: 'accept_venom', questTrigger: 'q_scorpion_venom' },
        { text: '还是先了解沙漠情况吧', nextNodeId: 'accept_explore', questTrigger: 'q_explore_desert' },
      ],
    },
    accept_explore: {
      id: 'accept_explore',
      text: '白天的沙暴会遮蔽视线，尽量在沙暴间隙移动。记住，如果迷路了就往东走，绿洲在东南方。',
      isEnd: true,
    },
    water: {
      id: 'water',
      text: '沙漠里没有天然水源，只有绿洲有水。不过寻水者说，西边沙地下还藏着一眼泉，只是好像有东西先占了它。',
      choices: [
        { text: '我去找那眼泉', nextNodeId: 'accept_water', questTrigger: 'q_water_supply' },
        { text: '我先去探索沙漠', nextNodeId: 'accept_explore', questTrigger: 'q_explore_desert' },
      ],
    },
    protect_oasis: {
      id: 'protect_oasis',
      text: '如果你真的愿意帮忙，先去消灭沙漠中的火焰元素。它们是对绿洲最大的威胁。',
      choices: [
        { text: '我先去侦察沙漠', nextNodeId: 'accept_explore', questTrigger: 'q_explore_desert' },
      ],
    },
    oasis_location: {
      id: 'oasis_location',
      text: '绿洲藏在沙漠东南方的一片沙丘后面。那里有古老的神殿遗迹，也许能找到封印火焰的线索。',
      choices: [
        { text: '我这就去绿洲', nextNodeId: 'accept_oasis', questTrigger: 'q_explore_oasis' },
        { text: '我先处理其他事情', nextNodeId: 'farewell' },
      ],
    },
    accept_oasis: {
      id: 'accept_oasis',
      text: '小心绿洲附近的沙虫，它们在地下活动，突然出现时很危险。',
      isEnd: true,
    },
    accept_fire: {
      id: 'accept_fire',
      text: '消灭12只火焰元素应该能削弱火焰裂隙的力量。它们主要出没在烈焰荒地区域。',
      isEnd: true,
    },
    accept_water: {
      id: 'accept_water',
      text: '跟着寻水者的杖尖走，找到三处湿沙，泉就在最后一处。小心，占着泉的东西不会轻易让出来。',
      isEnd: true,
    },
    accept_venom: {
      id: 'accept_venom',
      text: '赛丝盘踞在东边的岩谷里，身边总跟着几只蝎子。割下她的毒囊带回来，我们用它做解药。别让她的尾针碰到你！',
      isEnd: true,
    },
    farewell: {
      id: 'farewell',
      text: '沙漠不等人，旅行者。希望你下次来时能帮上忙。',
      isEnd: true,
    },
  },
};

/** Zone 5: 深渊裂隙 — 深渊守望者 (quest_warden) */
export const wardenDialogueTree: DialogueTree = {
  startNodeId: 'root',
  nodes: {
    root: {
      id: 'root',
      text: '你...你竟然来到了深渊裂隙的边缘。这里是凡间与地狱的交界处。恶魔大军正在集结，我们的时间不多了。',
      choices: [
        { text: '深渊裂隙是怎么形成的？', nextNodeId: 'origin' },
        { text: '我来封印裂隙', nextNodeId: 'seal_plan' },
        { text: '这里有多危险？', nextNodeId: 'danger' },
      ],
    },
    origin: {
      id: 'origin',
      text: '三百年前，六位守夜人铸下封印锁住深渊。可史书只留下五个名字——被抹去的第六人伊格纳罗斯在裂缝的余烬里燃烧至今。如今五枚封印逐一崩裂，他正呼唤你腕上的烙印。',
      choices: [
        { text: '告诉我封印的方法', nextNodeId: 'seal_plan' },
        { text: '被抹去的第六人现在在哪？', nextNodeId: 'fallen_mage' },
      ],
    },
    seal_plan: {
      id: 'seal_plan',
      text: '要重新封印裂隙，你需要：一，探索深渊的三大区域找到封印碎片；二，消灭恶魔收集它们的精华作为封印材料；三，击败深渊领主，它是维持裂隙的核心力量。',
      choices: [
        { text: '我先去探索深渊', nextNodeId: 'accept_explore', questTrigger: 'q_explore_abyss' },
        { text: '直接去打恶魔', nextNodeId: 'direct_fight', prereqQuests: ['q_explore_abyss'] },
        { text: '我需要更多准备时间', nextNodeId: 'prepare' },
      ],
    },
    danger: {
      id: 'danger',
      text: '极度危险。深渊中有小恶魔、次级恶魔、魅魔...还有深渊领主本身。这里的空气都带有腐蚀性，普通人一刻都待不了。你最好确保自己足够强大。',
      choices: [
        { text: '我已经准备好了', nextNodeId: 'seal_plan' },
        { text: '有什么能帮助我抵抗腐蚀的？', nextNodeId: 'resistance' },
      ],
    },
    fallen_mage: {
      id: 'fallen_mage',
      text: '伊格纳罗斯早已不是凡人。三百年的深渊心火将他锻成了深渊领主——他既是封印的看守，也是裂隙本身的锁芯。要终结这一切，你必须直面他。',
      choices: [
        { text: '我来挑战深渊领主', nextNodeId: 'seal_plan' },
        { text: '听起来很艰难...', nextNodeId: 'encourage' },
      ],
    },
    accept_explore: {
      id: 'accept_explore',
      text: '裂隙入口在北部，恶魔尖塔在东部，混沌王座在南部最深处。每个区域都有封印碎片的线索。记住，在深渊中不要停留太久。',
      isEnd: true,
    },
    direct_fight: {
      id: 'direct_fight',
      text: '勇敢！但别冲动。先消灭周围的小恶魔和次级恶魔，收集恶魔精华来增强封印的力量。',
      choices: [
        { text: '好，我去驱逐恶魔', nextNodeId: 'accept_demons', questTrigger: 'q_kill_demons' },
        { text: '我也去帮虚空研究者采结晶', nextNodeId: 'accept_crystals', questTrigger: 'q_void_crystals' },
      ],
    },
    prepare: {
      id: 'prepare',
      text: '明智之举。先在外围做些准备：堕落骑士有三个背誓的部下要了结，虚空研究者也在找人去采裂隙边的结晶。这是守望者的紧急物资，拿去用吧。',
      choices: [
        { text: '感谢补给，我去了结那三个背誓者', nextNodeId: 'accept_souls', questTrigger: 'q_corrupted_souls', reward: { gold: 150, exp: 300 } },
        { text: '那些结晶在哪里？', nextNodeId: 'crystal_location' },
        { text: '还是直接进去吧', nextNodeId: 'accept_explore', questTrigger: 'q_explore_abyss' },
      ],
    },
    resistance: {
      id: 'resistance',
      text: '虚空结晶或许能挡一挡深渊的侵蚀，虚空研究者正在研究它们。另外，三百年前封印深渊的人留下过遗言，刻在神殿和纪念碑上。读懂它，比任何护甲都管用。',
      choices: [
        { text: '我去采虚空结晶', nextNodeId: 'accept_crystals', questTrigger: 'q_void_crystals' },
        { text: '我去拓下英雄的遗言', nextNodeId: 'accept_hero', questTrigger: 'q_fallen_hero', prereqQuests: ['q_explore_abyss'] },
        { text: '我已经足够强了', nextNodeId: 'seal_plan' },
      ],
    },
    encourage: {
      id: 'encourage',
      text: '我理解你的顾虑。但请记住，你不是一个人在战斗。整个世界都在依靠像你这样的勇士。每消灭一只恶魔，裂隙就弱一分。',
      choices: [
        { text: '你说得对，我不会退缩', nextNodeId: 'seal_plan' },
        { text: '我需要先变得更强', nextNodeId: 'prepare' },
        { text: '让我再考虑一下', nextNodeId: 'farewell' },
      ],
    },
    accept_demons: {
      id: 'accept_demons',
      text: '消灭20只小恶魔和10只次级恶魔。它们主要聚集在裂隙入口和恶魔尖塔附近。小心魅魔的魅惑魔法！',
      isEnd: true,
    },
    accept_crystals: {
      id: 'accept_crystals',
      text: '结晶长在东边的裂隙边缘，会像活物一样呼吸。采5块交给虚空研究者，趁它们还没长成新的裂口。',
      isEnd: true,
    },
    accept_souls: {
      id: 'accept_souls',
      text: '卡隆、莉丝、吉格，曾是骑士麾下最好的兵。他们在深渊里各据一方，身边跟着小恶魔。别手软——他们已经不是人了。',
      isEnd: true,
    },
    crystal_location: {
      id: 'crystal_location',
      text: '结晶长在深渊东边的裂隙边缘，那里空间扭曲最严重。它们会呼吸，泛着淡紫色的光，很好认。采5块就够了。',
      choices: [
        { text: '我去采虚空结晶', nextNodeId: 'accept_crystals', questTrigger: 'q_void_crystals' },
        { text: '我先去探索深渊', nextNodeId: 'accept_explore', questTrigger: 'q_explore_abyss' },
      ],
    },
    accept_hero: {
      id: 'accept_hero',
      text: '陨落神殿在深渊西南，英雄纪念碑在南边中央。两处各刻着半句遗言，拓下来，带回给我。',
      isEnd: true,
    },
    farewell: {
      id: 'farewell',
      text: '深渊不会等人。尽快做好准备回来找我。',
      isEnd: true,
    },
  },
};

/** Map NPC IDs to their dialogue trees. */
export const DialogueTrees: Record<string, DialogueTree> = {
  quest_elder: elderDialogueTree,
  quest_scout: scoutDialogueTree,
  forest_hermit: hermitDialogueTree,
  quest_dwarf: dwarfDialogueTree,
  quest_nomad: nomadDialogueTree,
  quest_warden: wardenDialogueTree,
};
