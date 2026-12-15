import type { NPCDefinition } from './types';
import { DialogueTrees } from './dialogueTrees';

// Chapter 1 of the dark remake (Docs/dark-remake/chapter1.md §2-3, package 1B part 2): the kept ids are role keys
// (DECISIONS DR3) re-cast for Knellwatch (丧钟堡): blacksmith = Hald Swordmelter, merchant = Quartermaster Vira, stash =
// Tamsin the Gravewarden, quest_elder = Captain Serin Harrow, plains_herbalist = Mother Marl, plains_wanderer = Corran
// the deserter; knell_chaplain (Brother Aldwin) and crow_trader (Mag Crowe) are new. `blacksmith`, `merchant` and `stash`
// also stand in later chapters' camps, which stay sealed in milestone 1 (DECISIONS W7) until their own dark pass. The
// words live in i18n; `name` / `dialogue` here are the zh-CN data copies.
//
// Wave 2 (package 2F, chapter1.md §3 *Quest-gated lines*, K6 `lines`): once a quest is turned in an NPC says its after
// line (`data.npc.<id>.after.<questId>`, GameData/i18n/ch1Npcs.ts). The first holding line is logged on interaction, the
// linear panel shows the second (else the first): a one-line NPC puts the after line in front of its Wave 1 line, so
// before the turn-in the W1 line is both logged and shown, after it the after line is logged and the panel keeps the W1
// line; Brother Aldwin gates his line 0 with `notTurnedIn` and keeps his always-on second line (2E review R6).
const afterTurnIn = (npcId: string, questId: string) =>
  ({ key: `data.npc.${npcId}.after.${questId}`, when: { quest: questId, state: 'turnedIn' as const } });
export const NPCDefinitions: Record<string, NPCDefinition> = {
  blacksmith: {
    id: 'blacksmith',
    name: '哈尔德·熔剑',
    type: 'blacksmith',
    dialogue: ['每把剑的柄脚都刻着名字。剑我熔了，名字留给队长。'],
    // After S3: reactive to the player's moral choice (returned tags to Hald vs melted silver into a ring), plus fallback.
    lines: [
      { key: 'data.npc.blacksmith.choice.rf_s3_returned_tags', when: { flag: 'rf_s3_returned_tags' } },
      { key: 'data.npc.blacksmith.choice.rf_s3_kept_silver', when: { flag: 'rf_s3_kept_silver' } },
      afterTurnIn('blacksmith', 'q_rf_tag_thief'),
      { key: 'data.npc.blacksmith.dialogue.0' },
    ],
    shopItems: ['w_short_sword', 'w_broad_sword', 'w_dagger', 'w_stiletto', 'w_short_bow', 'w_oak_staff', 'w_wooden_shield', 'a_leather_helm', 'a_leather_armor', 'a_leather_gloves', 'a_leather_boots', 'a_leather_belt'],
  },
  merchant: {
    id: 'merchant',
    name: '军需官薇拉',
    type: 'merchant',
    dialogue: ['一个名字，省下一份口粮。今晚又省了三份。'],
    shopItems: ['c_hp_potion_s', 'c_hp_potion_m', 'c_mp_potion_s', 'c_mp_potion_m', 'c_antidote', 'c_tp_scroll', 'c_id_scroll', 'g_ruby_1', 'g_sapphire_1', 'g_emerald_1', 'g_topaz_1'],
  },
  stash: {
    id: 'stash',
    name: '守冢人塔姆欣',
    type: 'stash',
    dialogue: ['死人的东西我替他们收着。活人的，也行。'],
  },
  quest_elder: {
    id: 'quest_elder',
    name: '瑟琳·哈洛队长',
    type: 'quest',
    dialogue: ['坑里爬出来的。能站着，就能拿刀。'],
    // After S4: reactive to whether Harke's head went to Captain Serin or Corran, plus fallback.
    lines: [
      { key: 'data.npc.quest_elder.choice.rf_s4_gave_serin', when: { flag: 'rf_s4_gave_serin' } },
      { key: 'data.npc.quest_elder.choice.rf_s4_gave_corran', when: { flag: 'rf_s4_gave_corran' } },
      afterTurnIn('quest_elder', 'q_rf_oathless'),
      { key: 'data.npc.quest_elder.dialogue.0' },
    ],
    // The main line and S1 (chapter1.md §7: six quests).
    quests: ['q_rf_burial_detail', 'q_rf_black_blood', 'q_rf_gnawed_field', 'q_rf_ashwheat', 'q_rf_marshal', 'q_rf_last_toll'],
    dialogueTree: DialogueTrees['quest_elder'],
  },
  quest_scout: {
    id: 'quest_scout',
    name: '割绳人葛蕾',
    type: 'quest',
    dialogue: ['新来的？手给我看看。……烫过的。行，不是执灯的手。'],
    lines: [
      { key: 'data.npc.quest_scout.choice.hw_s4_cut_tam', when: { flag: 'hw_s4_cut_tam' } },
      { key: 'data.npc.quest_scout.choice.hw_s4_left_tam', when: { flag: 'hw_s4_left_tam' } },
      afterTurnIn('quest_scout', 'q_talk_hermit'),
      { key: 'data.npc.quest_scout.dialogue.0' },
    ],
    quests: ['q_explore_forest', 'q_kill_undead', 'q_seal_dark_source', 'q_ancient_relic', 'q_defend_camp_forest'],
    dialogueTree: DialogueTrees['quest_scout'],
  },
  forest_hermit: {
    id: 'forest_hermit',
    name: '熄灯人布兰',
    type: 'quest',
    dialogue: ['灯我不点了。点着的时候，我看见的都是该吊的人。'],
    lines: [
      { key: 'data.npc.forest_hermit.active.q_ancient_relic', when: { quest: 'q_ancient_relic', state: 'active' } },
      { key: 'data.npc.forest_hermit.choice.hw_s4_cut_tam', when: { flag: 'hw_s4_cut_tam' } },
      { key: 'data.npc.forest_hermit.choice.hw_s4_left_tam', when: { flag: 'hw_s4_left_tam' } },
      afterTurnIn('forest_hermit', 'q_seal_dark_source'),
      { key: 'data.npc.forest_hermit.dialogue.0' },
    ],
    quests: ['q_talk_hermit', 'q_kill_werewolf_alpha', 'q_pet_owl'],
    dialogueTree: DialogueTrees['forest_hermit'],
  },
  blacksmith_advanced: {
    id: 'blacksmith_advanced',
    name: '末门铸匠·柯兰',
    type: 'blacksmith',
    dialogue: ['从赤幡原逃出来后，我只剩一双能拉风箱的手。铁拿来，我替你打。'],
    lines: [
      { key: 'data.npc.blacksmith_advanced.choice.am_s3_freed_smiths', when: { flag: 'am_s3_freed_smiths' } },
      { key: 'data.npc.blacksmith_advanced.choice.am_s3_kept_forge', when: { flag: 'am_s3_kept_forge' } },
      { key: 'data.npc.blacksmith_advanced.dialogue.0' },
    ],
    shopItems: ['w_battle_axe', 'w_arcane_staff', 'w_iron_shield', 'a_chain_mail', 'a_iron_helm', 'a_chain_gloves', 'a_chain_boots', 'a_heavy_belt'],
  },
  quest_dwarf: {
    id: 'quest_dwarf',
    name: '末门长老·托林',
    type: 'quest',
    dialogue: ['末门从里面闩了四十天。外面不是雪，是没下班的死人。'],
    lines: [
      { key: 'data.npc.quest_dwarf.choice.am_s3_freed_smiths', when: { flag: 'am_s3_freed_smiths' } },
      { key: 'data.npc.quest_dwarf.choice.am_s3_kept_forge', when: { flag: 'am_s3_kept_forge' } },
      { key: 'data.npc.quest_dwarf.dialogue.0' },
    ],
    quests: ['q_explore_dwarf_ruins', 'q_kill_gargoyles', 'q_collect_dwarf_relics', 'q_dragon_egg', 'q_reforge_artifact', 'q_kill_stone_guardian', 'q_craft_dwarf_weapon', 'q_pet_dragon'],
    dialogueTree: DialogueTrees['quest_dwarf'],
  },
  quest_nomad: {
    id: 'quest_nomad',
    name: '盐井长老·拉希德',
    type: 'quest',
    dialogue: ['盐井里的人都是旧祭司的后代。我们躲进枯井，是为了不再点柴堆。'],
    lines: [
      { key: 'data.npc.quest_nomad.choice.sd_s3_burned_lots', when: { flag: 'sd_s3_burned_lots' } },
      { key: 'data.npc.quest_nomad.choice.sd_s3_kept_rite', when: { flag: 'sd_s3_kept_rite' } },
      { key: 'data.npc.quest_nomad.dialogue.0' },
    ],
    quests: ['q_explore_desert', 'q_kill_fire_elementals', 'q_scorpion_venom', 'q_explore_oasis', 'q_kill_sandworms', 'q_seal_fire_rift', 'q_escort_survivor_desert', 'q_craft_fire_ward'],
    dialogueTree: DialogueTrees['quest_nomad'],
  },
  quest_warden: {
    id: 'quest_warden',
    name: '守望者·艾莉亚',
    type: 'quest',
    dialogue: ['艾瑟琳的哨所只剩我一个人。只要钟架还立着，门就还没彻底开。'],
    lines: [
      { key: 'data.npc.quest_warden.choice.ar_s3_burned_oaths', when: { flag: 'ar_s3_burned_oaths' } },
      { key: 'data.npc.quest_warden.choice.ar_s3_tolled_oaths', when: { flag: 'ar_s3_tolled_oaths' } },
      { key: 'data.npc.quest_warden.dialogue.0' },
    ],
    quests: ['q_explore_abyss', 'q_kill_demons', 'q_collect_demon_essence', 'q_demon_weaponry', 'q_forge_seal', 'q_kill_abyss_lord', 'q_defend_seal_abyss'],
    dialogueTree: DialogueTrees['quest_warden'],
  },
  merchant_desert: {
    id: 'merchant_desert',
    name: '沙漠商人',
    type: 'merchant',
    dialogue: ['沙漠里水比金子还贵...', '不过我有你需要的一切。'],
    shopItems: ['c_hp_potion_m', 'c_hp_potion_l', 'c_mp_potion_m', 'c_antidote', 'c_tp_scroll', 'c_id_scroll', 'g_ruby_2', 'g_sapphire_2', 'g_diamond_1'],
  },
  // M5.2: Dedicated Ch3-5 camp NPCs so Knellwatch's lines never leak into later chapters.
  merchant_dwarf: {
    id: 'merchant_dwarf',
    name: '矮人补给官·博林',
    type: 'merchant',
    dialogue: ['暴雪封山了，药水和卷轴省着点用。', '只要你肯付金币，炉火旁永远有热汤和补给。'],
    shopItems: ['c_hp_potion_m', 'c_hp_potion_l', 'c_mp_potion_m', 'c_antidote', 'c_tp_scroll', 'c_id_scroll', 'g_ruby_1', 'g_sapphire_1', 'g_emerald_1', 'g_topaz_1'],
  },
  stash_dwarf: {
    id: 'stash_dwarf',
    name: '铁砧库管·格伦',
    type: 'stash',
    dialogue: ['铁砧堡的石库连龙息都烧不穿，放心寄放吧。'],
  },
  stash_desert: {
    id: 'stash_desert',
    name: '沙海仓管·法里德',
    type: 'stash',
    dialogue: ['风沙盖不住我的驼箱，你的战利品我替你锁好。'],
  },
  blacksmith_abyss: {
    id: 'blacksmith_abyss',
    name: '余烬铸匠·维克',
    type: 'blacksmith',
    dialogue: ['裂隙边缘的炉火够烈——拿最硬的料来，我们锻把能弑神的刃。'],
    shopItems: ['w_battle_axe', 'w_arcane_staff', 'w_iron_shield', 'a_chain_mail', 'a_iron_helm', 'a_chain_gloves', 'a_chain_boots', 'a_heavy_belt'],
  },
  stash_abyss: {
    id: 'stash_abyss',
    name: '守望者军械官·赛拉斯',
    type: 'stash',
    dialogue: ['所有踏入裂隙的守夜人都把遗物存在这里——希望你是回来取走它们的那一个。'],
  },

  // ─── Zone 1: the Red Field — field NPCs: Marl's dressing station (50,30), Corran's culvert (70,65) ─────────────────
  plains_herbalist: {
    id: 'plains_herbalist',
    name: '军医玛勒',
    type: 'merchant',
    // S1's talk target (the breach-blood samples); leaves for the Ember Tower in the finale (tower_herbalist).
    dialogue: ['别碰那黑血。碰过的人都不喊疼了——那才最疼。'],
    // After S1 (the Captain's card turns it in): S1's discovery is hers, 「血里有声音……」 (chapter1.md §19).
    lines: [afterTurnIn('plains_herbalist', 'q_rf_black_blood'), { key: 'data.npc.plains_herbalist.dialogue.0' }],
    // 2F review (chapter1.md §3, cs_rf_finale step 12: she leaves for the tower in the finale; K6 `visibleWhen`): gone from
    // the dressing station once M5 is turned in - unless S1 is under way then, which needs her (the validator's rule).
    visibleWhen: { any: [{ quest: 'q_rf_last_toll', state: 'notTurnedIn' }, { quest: 'q_rf_black_blood', state: 'active' }] },
    shopItems: ['c_hp_potion_s', 'c_hp_potion_m', 'c_mp_potion_s', 'c_antidote'],
  },
  plains_wanderer: {
    id: 'plains_wanderer',
    name: '逃兵柯兰',
    type: 'quest',
    dialogue: ['我跑了，我活下来了。这两件事，哪件更丢人？'],
    lines: [
      { key: 'data.npc.plains_wanderer.choice.rf_s4_gave_corran', when: { flag: 'rf_s4_gave_corran' } },
      { key: 'data.npc.plains_wanderer.choice.rf_s4_gave_serin', when: { flag: 'rf_s4_gave_serin' } },
      { key: 'data.npc.plains_wanderer.dialogue.0' },
    ],
    // S4: the bounty on his old sergeant.
    quests: ['q_rf_oathless'],
  },

  // ─── Zone 2: Twilight Forest — New Field NPCs ────────────────────────
  // ─── Chapter 1 (dark remake, Docs/dark-remake/chapter1.md §3): new NPCs; the kept ids above are role keys ───
  // Brother Aldwin stands in Knellwatch (camp 1, the 4th slot) and gives S2, S3, S5, S6 and (Wave 3) S7. His second
  // line is always on (chapter1.md §3); no dialogue tree.
  knell_chaplain: {
    id: 'knell_chaplain',
    name: '奥德温修士',
    type: 'quest',
    dialogue: ['钟声是给活人听的。死人……另有人在跟他们说话。', '我替每个名字念一遍经。念到第三百个，我开始怕自己忘了念给谁。'],
    // After M5 his blessing replaces line 0; line 1 stays on (chapter1.md §3).
    lines: [
      afterTurnIn('knell_chaplain', 'q_rf_last_toll'),
      { key: 'data.npc.knell_chaplain.dialogue.0', when: { quest: 'q_rf_last_toll', state: 'notTurnedIn' } },
      { key: 'data.npc.knell_chaplain.dialogue.1' },
    ],
    quests: ['q_rf_barrowmoss', 'q_rf_tag_thief', 'q_rf_lanternwisp', 'q_rf_hallowed_ground', 'q_rf_the_pit'],
  },
  // Mag Crowe trades in Crowmarket (camp 2), which used the shared `merchant` before: same wares.
  crow_trader: {
    id: 'crow_trader',
    name: '鸦嫂玛格',
    type: 'merchant',
    dialogue: ['别问靴子是谁的。问价钱。'],
    shopItems: ['c_hp_potion_s', 'c_hp_potion_m', 'c_mp_potion_s', 'c_mp_potion_m', 'c_antidote', 'c_tp_scroll', 'c_id_scroll', 'g_ruby_1', 'g_sapphire_1', 'g_emerald_1', 'g_topaz_1'],
  },

  // ─── Chapter 2 (dark remake, chapter2.md §3.2): Hollow Mill & Crow Carts NPCs ───
  mill_smith: {
    id: 'mill_smith',
    name: '磨坊主哈尔',
    type: 'blacksmith',
    dialogue: ['石磨的铁箍，我一圈圈拆下来打刀。面是磨不成了。'],
    lines: [afterTurnIn('mill_smith', 'q_lost_scout'), { key: 'data.npc.mill_smith.dialogue.0' }],
    shopItems: ['w_short_sword', 'w_broad_sword', 'w_dagger', 'w_stiletto', 'w_short_bow', 'w_oak_staff', 'w_wooden_shield', 'a_leather_helm', 'a_leather_armor', 'a_leather_gloves', 'a_leather_boots', 'a_leather_belt'],
  },
  mill_trader: {
    id: 'mill_trader',
    name: '粮婆贝丝',
    type: 'merchant',
    dialogue: ['按人头，一人一勺。别跟我讲价，跟你的肚子讲。'],
    lines: [
      { key: 'data.npc.mill_trader.after.hw_barrow_cleansed', when: { flag: 'hw_barrow_cleansed' } },
      { key: 'data.npc.mill_trader.dialogue.0' },
    ],
    shopItems: ['c_hp_potion_s', 'c_hp_potion_m', 'c_mp_potion_s', 'c_mp_potion_m', 'c_antidote', 'g_ruby_1', 'g_sapphire_1', 'g_emerald_1', 'g_topaz_1'],
  },
  mill_stash: {
    id: 'mill_stash',
    name: '看仓的奥多',
    type: 'stash',
    dialogue: ['面仓空了，正好放东西。走了的人留下的，我都没动。'],
  },
  mill_wick: {
    id: 'mill_wick',
    name: '老韦',
    type: 'quest',
    dialogue: ['我数麻袋。数清楚了，夜里才睡得着。'],
  },
  crow_carter: {
    id: 'crow_carter',
    name: '拾荒人乔里',
    type: 'merchant',
    dialogue: ['鸦嫂叫我先来探路。林子里捡得到的只有绳子——好绳子，没人要。'],
    shopItems: ['c_hp_potion_s', 'c_hp_potion_m', 'c_mp_potion_s', 'c_mp_potion_m', 'c_antidote', 'g_ruby_1', 'g_sapphire_1', 'g_emerald_1', 'g_topaz_1'],
  },

  forest_tracker: {
    id: 'forest_tracker',
    name: '守犬人赫达',
    type: 'quest',
    dialogue: ['我家替月祭司养了九代狗，都是沃尔甘的种。现在，我替它们收尸。'],
    lines: [afterTurnIn('forest_tracker', 'q_kill_werewolf_alpha'), { key: 'data.npc.forest_tracker.dialogue.0' }],
    quests: ['q_collect_wolf_pelts', 'q_lost_scout'],
  },
  forest_spirit_medium: {
    id: 'forest_spirit_medium',
    name: '殓婆诺拉',
    type: 'quest',
    dialogue: ['把耳朵贴在绳上，听得见名字。没人问过他们叫什么——除了我。'],
    lines: [
      { key: 'data.npc.forest_spirit_medium.active.q_ancient_relic', when: { quest: 'q_ancient_relic', state: 'active' } },
      { key: 'data.npc.forest_spirit_medium.after.hw_barrow_cleansed', when: { flag: 'hw_barrow_cleansed' } },
      { key: 'data.npc.forest_spirit_medium.dialogue.0' },
    ],
    quests: ['q_spider_nest', 'q_investigate_corruption_forest', 'q_pet_cat'],
  },

  // ─── Zone 3: Anvil Mountains — New Field NPCs ────────────────────────
  mountain_miner: {
    id: 'mountain_miner',
    name: '矿工老汉',
    type: 'quest',
    dialogue: [
      '咳咳……这矿洞里的灰尘越来越多了。',
      '年轻人，铁砧山脉的深处藏着矮人王朝的宝库。',
      '但自从石像鬼占据了上层矿道，就没人敢深入了。我在西边发现了一条废弃的矿道入口，也许能通向宝库……',
    ],
    quests: ['q_crystal_mining', 'q_trapped_miners', 'q_pet_jade_tortoise'],
  },
  mountain_rune_scholar: {
    id: 'mountain_rune_scholar',
    name: '符文学者',
    type: 'quest',
    dialogue: [
      '矮人的符文铭刻技术堪称世间一绝。',
      '这些山脉中的每一块石头都可能刻有远古符文。我在研究一种能够激活矮人机关的古老密码。',
      '如果你在探索中发现任何刻有符文的石板，请告诉我，那对我的研究至关重要。',
    ],
    quests: ['q_mountain_bandits', 'q_investigate_ruins_mountains'],
  },

  // ─── Zone 4: Scorching Desert — New Field NPCs ───────────────────────
  desert_archaeologist: {
    id: 'desert_archaeologist',
    name: '沙漠考古学家',
    type: 'quest',
    dialogue: [
      '这片沙漠下面埋着一个完整的古代文明！',
      '我已经发掘了数十件文物，但最重要的发现是一座半埋在沙丘下的地下神殿。',
      '神殿入口就在东南方向，里面可能藏有沙漠王国最后的秘宝……但也充满了不死守卫。',
    ],
    quests: ['q_buried_treasure'],
  },
  desert_water_diviner: {
    id: 'desert_water_diviner',
    name: '寻水人·萨拉',
    type: 'quest',
    dialogue: [
      '井水干了九百年，可杖尖还记得暗河走过的路。',
    ],
    lines: [
      { key: 'data.npc.desert_water_diviner.choice.sd_s3_burned_lots', when: { flag: 'sd_s3_burned_lots' } },
      { key: 'data.npc.desert_water_diviner.choice.sd_s3_kept_rite', when: { flag: 'sd_s3_kept_rite' } },
      { key: 'data.npc.desert_water_diviner.dialogue.0' },
    ],
    quests: ['q_water_supply', 'q_mirage_beasts'],
  },

  // ─── Zone 5: Abyss Rift — New Field NPCs ─────────────────────────────
  abyss_fallen_knight: {
    id: 'abyss_fallen_knight',
    name: '断誓骑士·马库斯',
    type: 'quest',
    dialogue: [
      '别离我太近。我胸口这枚渊甲还在往骨头里长。',
    ],
    lines: [
      { key: 'data.npc.abyss_fallen_knight.choice.ar_s3_burned_oaths', when: { flag: 'ar_s3_burned_oaths' } },
      { key: 'data.npc.abyss_fallen_knight.choice.ar_s3_tolled_oaths', when: { flag: 'ar_s3_tolled_oaths' } },
      { key: 'data.npc.abyss_fallen_knight.dialogue.0' },
    ],
    quests: ['q_corrupted_souls', 'q_fallen_hero'],
  },
  abyss_void_researcher: {
    id: 'abyss_void_researcher',
    name: '虚空研究者',
    type: 'quest',
    dialogue: [
      '迷人……又可怕。虚空的能量遵循着完全不同的法则。',
      '我冒着生命危险来到这里收集虚空结晶样本。这些结晶中蕴含着扭曲空间的力量。',
      '东边有一处虚空能量特别集中的区域，那里的空间已经开始扭曲。我放了一些标记，你可以去探索。',
    ],
    quests: ['q_void_crystals'],
  },

  // ─── 余烬之塔 (Ember Tower): each chapter's ally tends one wing ───────────
  // Standing in `ember_tower` only once their wing is unlocked (EmberTower);
  // talking to them opens that wing's page of the homestead panel.
  tower_elder: {
    id: 'tower_elder',
    name: '村长',
    type: 'quest',
    spriteId: 'quest_elder',
    dialogue: ['塔还是那座塔，可如今有了炉火。', '想修哪一翼，跟老头子说。'],
    quests: [],
  },
  // Mother Marl, sent by the Chapter 1 finale (cs_rf_finale; homestead.ts herb_garden). Hidden with the tower in
  // milestone 1 (DECISIONS Q3).
  tower_herbalist: {
    id: 'tower_herbalist',
    name: '军医玛勒',
    type: 'quest',
    spriteId: 'plains_herbalist',
    dialogue: ['这里的火，不要人偿。药圃我守着。', '你在外头每放倒一个，园子就多长一寸。别问我为什么。'],
    quests: [],
  },
  tower_hermit: {
    id: 'tower_hermit',
    name: '森林隐士',
    type: 'quest',
    spriteId: 'forest_hermit',
    dialogue: ['月井的水映着月光，灵兽们爱在这里歇脚。'],
    quests: [],
  },
  tower_dwarf: {
    id: 'tower_dwarf',
    name: '矮人工匠',
    type: 'quest',
    spriteId: 'quest_dwarf',
    dialogue: ['三颗碎石头，炉火一吹，就是一颗好宝石。'],
    quests: [],
  },
  tower_nomad: {
    id: 'tower_nomad',
    name: '游牧民',
    type: 'quest',
    spriteId: 'quest_nomad',
    dialogue: ['商队的骆驼已经喂饱了。让你的灵兽跟我们走一趟吧。'],
    quests: [],
  },
  tower_warden: {
    id: 'tower_warden',
    name: '深渊守望者',
    type: 'quest',
    spriteId: 'quest_warden',
    dialogue: ['心焰的余温还在祭坛里。献上余烬，它会护你一程。'],
    quests: [],
  },
};
