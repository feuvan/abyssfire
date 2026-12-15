import type { QuestDefinition } from '../types';

export const AllQuests: QuestDefinition[] = [
  // ═══════════════════════════════════════
  // Zone 1: 赤幡原 / The Red Field (Lv 1-10) — dark remake, Docs/dark-remake/chapter1.md §5-7
  // ═══════════════════════════════════════
  // Each remake quest holds its web slot (DECISIONS DR3): the same position in this list and every map-generator input
  // of the slot (objective locations, gather area and count, questArea, escort ends, the M5 gate; chapter1.md §17), so
  // the golden map moved only once (DR4, package 1B part 1). The text lives in i18n (GameData/i18n/ch1Quests.ts);
  // `name` / `description` / `targetName` here are the zh-CN data copies. Main gear choices are rare, side ones magic;
  // embers 2 per main and 1 per side turn-in unless `rewards.embers` says otherwise (20 in the chapter, as today).

  // --- Main line: 收尸队 → 啃食之野 → 灰麦村 → 不眠的元帅 → 最后的钟声 (giver: the Captain, quest_elder) ---
  // M1 (slot q_kill_slimes): the burial detail at the trenches. Turn-in → cs_rf_brand.
  {
    id: 'q_rf_burial_detail',
    name: '收尸队',
    description: '收尸队十个人黄昏出了门，再没回来。去东边的埋骨壕，放倒还站着的四名复起步卒。',
    zone: 'emerald_plains',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'risen_footman', targetName: '复起步卒', required: 4, current: 0 },
    ],
    rewards: { exp: 120, gold: 25 },
    level: 1,
    questArea: { col: 32, row: 12, radius: 12 },
    progressKey: 'data.quest.q_rf_burial_detail.progress',
  },
  // M2 (slot q_kill_goblins): twelve gravegnawers, then the Hungerbell that rings them to supper.
  {
    id: 'q_rf_gnawed_field',
    name: '啃食之野',
    description: '城下麦田里，啃冢者在吃后卫营的尸体。杀十二只，再找到那个摇钟叫它们开饭的东西。',
    zone: 'emerald_plains',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'gravegnawer', targetName: '啃冢者', required: 12, current: 0 },
      { type: 'kill', targetId: 'hunt_hungerbell', targetName: '饿钟', required: 1, current: 0 },
    ],
    rewards: { exp: 220, gold: 40 },
    prereqQuests: ['q_rf_burial_detail'],
    level: 3,
    questArea: { col: 34, row: 40, radius: 15 },
    // chapter1.md §5 M2 / §8: the night ringing over the Gnawed Field stops (UE's mood and emitters read the flag).
    setsFlags: ['rf_hungerbell_silenced'],
    hunts: [
      // 1B review (chapter1.md §5 M2 as built): hp x2 / dmg x1.0, not x3 / x1.3. The bonegorger is Lv 7 and M2 is the
      // Lv 3 quest: the M2 climax stays a bruiser a Lv 4-5 hero can take (420 HP, 17 damage per 1.7 s), not an elite
      // with 630 HP and 22 damage. Exp stays 3 x the base (the hunt minimum).
      // Wave 2 (monsters.md §2.4, 2F): its clapper rings the field to supper: a call that wakes every gravegnawer within 10
      // tiles (K5 social call), its own ability after the bonegorger's Clapper Slam. 2F review: no caster clip (its slam's
      // Attack02 told a harmless call and a lethal slam apart only by the slam's decal): the bell's ripple at the call
      // (EvMonsterBuffCast) is its tell until the art lane ships a bell-ring clip.
      {
        huntId: 'hunt_hungerbell', monsterId: 'bonegorger', name: '饿钟', col: 45, row: 35, hpMul: 2, dmgMul: 1.0, revealAfterPrevious: true,
        minions: { monsterId: 'gravegnawer', count: 3 },
        abilities: [
          {
            id: 'supper_bell', kind: 'call', windupMs: 800, cooldownMs: 9000, rangeMax: 12, aim: 'self',
            buff: { radius: 10, family: 'gravegnawers' },
          },
        ],
      },
    ],
    progressKey: 'data.quest.q_rf_gnawed_field.progress',
  },
  // M3 (slot q_explore_goblin_camp): the burned hamlet, then the Corpseherd at the Sheepfold (the raiser lesson on the
  // main path, before the boss). Turn-in opens the Ember Tower (homestead.ts) → cs_rf_whisper.
  {
    id: 'q_rf_ashwheat',
    name: '灰麦村',
    description: '灰麦村有灯火，可村里不该还有人。去看看，再循着车辙找到领走村民的人。',
    zone: 'emerald_plains',
    type: 'explore',
    category: 'main',
    objectives: [
      { type: 'explore', targetId: 'zone_rf_ashwheat', targetName: '灰麦村', required: 1, current: 0, location: { col: 40, row: 52, radius: 8 } },
      { type: 'kill', targetId: 'miniboss_corpseherd', targetName: '尸牧婆', required: 1, current: 0 },
    ],
    rewards: { exp: 260, gold: 40 },
    prereqQuests: ['q_rf_gnawed_field'],
    level: 5,
    progressKey: 'data.quest.q_rf_ashwheat.progress',
  },
  // M4 (slot q_find_goblin_chief): Lord-Marshal Valdras, the story boss (../config.ts, DECISIONS M7). The questArea keeps
  // the slot's (25,65) r10 (a generator input); the core centres it on the boss's spawn at load (DECISIONS Q4).
  {
    id: 'q_rf_marshal',
    name: '不眠的元帅',
    description: '瓦德拉斯元帅还守在渊裂边上，执行他最后的军令。去告诉他，仗打完了。',
    zone: 'emerald_plains',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'valdras', targetName: '焚旗元帅·瓦德拉斯', required: 1, current: 0 },
    ],
    rewards: { exp: 500, gold: 80, choices: ['weapon', 'armor'] },
    prereqQuests: ['q_rf_ashwheat'],
    level: 7,
    questArea: { col: 25, row: 65, radius: 10 },
    progressKey: 'data.quest.q_rf_marshal.progress',
  },
  // M5 (slot q_secure_plains), the chapter-complete quest: hold the Boneyard Gate (10,32) till dawn, 18 tiles from camp
  // 1, so neither the waves (the far half of the r8 ring, approachDeg = atan2(gate - camp) ~ 106 deg in tile space) nor
  // its defender stand in the safe radius (9). The gate is a generator landmark (margin 6), part of the one golden
  // re-baseline (DR4). Reacceptable: a fallen gate is offered again (the chapter stays completable). Accept →
  // cs_rf_siege; turn-in → cs_rf_finale; sends the herb_garden wing's ally (Mother Marl) to the tower.
  {
    id: 'q_rf_last_toll',
    name: '最后的钟声',
    description: '元帅倒了，赤幡原上的死人今夜都会走向丧钟堡。守住埋骨门，直到天亮。',
    zone: 'emerald_plains',
    type: 'defend',
    category: 'main',
    objectives: [
      { type: 'defend_wave', targetId: 'defend_rf_boneyard_gate', targetName: '守住埋骨门', required: 3, current: 0 },
    ],
    // embers: the main default 2 + 5 (chapter1.md §5 M5 / §7: the turn-in totals 23); `embers` replaces the default.
    rewards: { exp: 450, gold: 60, choices: ['jewelry', 'boots', 'gloves'], embers: 7 },
    prereqQuests: ['q_rf_marshal'],
    level: 8,
    defendTarget: {
      name: '埋骨门', spriteKey: 'decor_defend_boneyard_gate', col: 10, row: 32, totalWaves: 3, approachDeg: 106,
      waves: [
        [{ monsterId: 'risen_footman', count: 5 }],
        [{ monsterId: 'gravegnawer', count: 4 }, { monsterId: 'cinderbloat', count: 2 }],
        [{ monsterId: 'risen_shieldbearer', count: 2 }, { monsterId: 'dead_standard_bearer', count: 1 }, { monsterId: 'oath_zealot', count: 2 }],
      ],
    },
    reacceptable: true,
    progressKey: 'data.quest.q_rf_last_toll.progress',
    // chapter1.md §8: dawn. The ashfall stops (march_dawn), and the trench and the Dead Ranks spawn gravegnawers (the
    // spawn variants, maps/emerald_plains.ts).
    setsFlags: ['rf_chapter_dawn'],
  },

  // --- Side quests: each a plea, an order or a dying word, each a different shape (S5 and S6 hold the pet and escort
  // slots further down) ---
  // S1 (slot q_collect_slime_gel), the Captain: breach-blood samples for Marl's dressing station, delivered by hand.
  {
    id: 'q_rf_black_blood',
    name: '黑血',
    description: '玛勒要六团还温着的渊血。从渗血洼的凝块里取，别用手碰，送去她的救护站。',
    zone: 'emerald_plains',
    type: 'talk',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_breach_ichor', targetName: '渊血样本', required: 6, current: 0, source: { kind: 'drop', monsters: ['breachclot'], chance: 0.5 }, itemKind: 'ichor' },
      { type: 'talk', targetId: 'plains_herbalist', targetName: '把血样交给玛勒', required: 1, current: 0 },
    ],
    // chapter1.md §6 S1 [W2]: + 15 maximum life for good, once per difficulty (玛勒的苦药 / Marl's Bitter Draught).
    rewards: { exp: 110, gold: 35, items: ['c_hp_potion_s', 'c_hp_potion_s'], permanent: { maxLife: 15 } },
    level: 2,
    questArea: { col: 25, row: 20, radius: 10 },
    progressKey: 'data.quest.q_rf_black_blood.progress',
  },
  // S2 (slot q_herb_gathering), Brother Aldwin: barrowmoss from the trench edge, for the old burial rite.
  {
    id: 'q_rf_barrowmoss',
    name: '苦冢苔',
    description: '旧礼说，坟上烧苦冢苔，死人睡得沉些。去埋骨壕边采五把，连根拔。',
    zone: 'emerald_plains',
    type: 'collect',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_barrowmoss', targetName: '苦冢苔', required: 5, current: 0, source: { kind: 'gather', area: { col: 22, row: 26, radius: 9 }, count: 7 }, itemKind: 'moss' },
    ],
    rewards: { exp: 70, gold: 20, items: ['c_hp_potion_s'] },
    level: 2,
    questArea: { col: 20, row: 25, radius: 10 },
    progressKey: 'data.quest.q_rf_barrowmoss.progress',
  },
  // S3 (slot q_lost_pendant), Brother Aldwin: three clues on the dead, then Dreck the Silverpicker and his pouch of
  // name-tags. The silver is the hero's to decide: a ring cast from it, or a blade from Hald (labelled choices).
  {
    id: 'q_rf_tag_thief',
    name: '名牌窃贼',
    description: '有人在割死人颈上的名牌。顺着痕迹找到他，把名牌拿回来。',
    zone: 'emerald_plains',
    type: 'investigate',
    category: 'side',
    objectives: [
      { type: 'investigate_clue', targetId: 'clue_rf_tag_cord', targetName: '无名的死人', required: 1, current: 0, location: { col: 30, row: 24, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_rf_tag_cloth', targetName: '铁蒺藜', required: 1, current: 0, location: { col: 42, row: 34, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_rf_tag_ashes', targetName: '余火', required: 1, current: 0, location: { col: 54, row: 44, radius: 2 } },
      { type: 'kill', targetId: 'hunt_dreck', targetName: '拾银者·德雷克', required: 1, current: 0 },
      { type: 'collect', targetId: 'mat_tag_pouch', targetName: '名牌袋', required: 1, current: 0, source: { kind: 'drop', monsters: ['hunt_dreck'], chance: 1 }, itemKind: 'tags' },
    ],
    rewards: {
      exp: 180, gold: 40, choices: ['jewelry', 'weapon'],
      choiceLabels: ['data.questChoice.q_rf_tag_thief.jewelry', 'data.questChoice.q_rf_tag_thief.weapon'],
      choiceFlags: ['rf_s3_kept_silver', 'rf_s3_returned_tags'],
    },
    prereqQuests: ['q_rf_burial_detail'],
    level: 4,
    questArea: { col: 54, row: 44, radius: 10 },
    hunts: [
      { huntId: 'hunt_dreck', monsterId: 'deserter', name: '拾银者·德雷克', col: 60, row: 48, hpMul: 3, dmgMul: 1.2, revealAfterPrevious: true, minions: { monsterId: 'deserter', count: 2 } },
    ],
    progressKey: 'data.quest.q_rf_tag_thief.progress',
  },
  // S4 (slot q_bandit_trouble), Corran the deserter: his old sergeant's head. The chapter's dilemma: whose hand it goes
  // to (labelled choices: Corran's sword or the Captain's crusade shield).
  {
    id: 'q_rf_oathless',
    name: '悬赏：断誓者哈克',
    description: '柯兰的老军士哈克把朝圣者卖给赤誓会。柯兰要他的人头，拿去换丧钟堡的门。',
    zone: 'emerald_plains',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'kill', targetId: 'hunt_harke', targetName: '断誓者·哈克', required: 1, current: 0 },
    ],
    rewards: {
      exp: 260, gold: 60, choices: ['weapon', 'offhand'],
      choiceLabels: ['data.questChoice.q_rf_oathless.weapon', 'data.questChoice.q_rf_oathless.offhand'],
      choiceFlags: ['rf_s4_gave_corran', 'rf_s4_gave_serin'],
    },
    prereqQuests: ['q_rf_gnawed_field'],
    level: 7,
    questArea: { col: 80, row: 75, radius: 8 },
    hunts: [
      { huntId: 'hunt_harke', monsterId: 'deserter', name: '断誓者·哈克', col: 82, row: 72, hpMul: 5, dmgMul: 1.6, minions: { monsterId: 'deserter', count: 4 } },
    ],
    progressKey: 'data.quest.q_rf_oathless.progress',
  },
  // S7 (new, Wave 3; no web slot), Brother Aldwin: the floor under the burn pit the hero woke in (chapter1.md §6 S7,
  // §9.2; DECISIONS DR7: optional, a cleanse with a permanent reward). The three objectives are done in the Pit of the
  // Faithful (`sub_rf_pit`, ../maps/sub_rf_pit.ts): the Pitwarden's kill (objective `zone`, K7: the guide leads to the
  // pit mouth, then to him), and the cleanse - with him dead and at most 5 hostiles left the Pit's `cleansedFlag`
  // (`rf_pit_cleansed`) is set, its lamps light and nothing spawns there again. `after: 0`: the cleanse waits for the
  // kill objective, so a Pitwarden killed before the quest was taken is killed again (an uncleansed Pit is rebuilt on
  // every entry; he pays his exp and loot once per save). The flag is the sub-dungeon's, not a `setsFlags` entry. The
  // third objective (3B review) is the Flame Niche, the room S7 is about: an explore spot on the paving before the
  // empty niche, a dead end five steps past the Cut. Without it the guide turned to the stair the moment the Pit was
  // cleansed and Aldwin's turn-in line described a room the hero might never have seen. No questArea, location or
  // hunt (the niche's place is a `spot`, the sub-dungeon's own: ../types.ts): the quest adds no map-generator landmark
  // (DR4: the golden map does not move).
  {
    id: 'q_rf_the_pit',
    name: '信者之坑',
    description: '焚尸坑底下还有一层，有东西在下面挖。下去，放倒那个挖坑的，让坑底的死人躺下，再看看坑底留着什么。',
    zone: 'emerald_plains',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'kill', targetId: 'sub_pitwarden', targetName: '掘坑官', required: 1, current: 0, zone: 'sub_rf_pit' },
      { type: 'clear_area', targetId: 'sub_rf_pit', targetName: '信者之坑', required: 1, current: 0, maxRemaining: 5, after: 0 },
      { type: 'explore', targetId: 'zone_rf_flame_niche', targetName: '坑底的石龛', required: 1, current: 0, zone: 'sub_rf_pit',
        spot: { col: 20, row: 36, radius: 2 } },
    ],
    // chapter1.md §6 S7: + 1 skill point for good, once per difficulty (空龛余温 / The Empty Niche's Warmth).
    rewards: { exp: 300, gold: 50, permanent: { skillPoints: 1 } },
    prereqQuests: ['q_rf_gnawed_field'],
    level: 5,
    progressKey: 'data.quest.q_rf_the_pit.progress',
  },
  // ═══════════════════════════════════════
  // Zone 2: The Hanging Wood (绳林, Lv 13-20, chapter2.md §5-6)
  // ═══════════════════════════════════════

  // --- Main Line (M1-M5) ---
  {
    id: 'q_explore_forest',
    name: '绳道',
    description: '磨坊收了四十个逃难的。去认三处地方：低枝林、空坟场、灯道。走路中间，别抬头太久。灯道尽头的灯祠，先别进。',
    zone: 'twilight_forest',
    type: 'explore',
    category: 'main',
    objectives: [
      { type: 'explore', targetId: 'zone_hw_low_boughs', targetName: '低枝林', required: 1, current: 0, location: { col: 26, row: 10, radius: 4 } },
      { type: 'explore', targetId: 'zone_hw_empty_graves', targetName: '空坟场', required: 1, current: 0, location: { col: 10, row: 29, radius: 10 } },
      { type: 'explore', targetId: 'zone_hw_lantern_row', targetName: '灯道', required: 1, current: 0, location: { col: 42, row: 27, radius: 5 } },
    ],
    rewards: { exp: 420, gold: 60 },
    level: 13,
    progressKey: 'data.quest.q_explore_forest.progress',
  },
  {
    id: 'q_kill_undead',
    name: '空绳',
    description: '绳子不肯空着。树上的往下扑，沼里的往岸上爬，都是来拉人顶位子的。放倒六个吊着的，六个泡着的。我夜里去埋。',
    zone: 'twilight_forest',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'hanged_one', targetName: '绳上人', required: 6, current: 0 },
      { type: 'kill', targetId: 'fenbound', targetName: '沉沼尸', required: 6, current: 0 },
    ],
    rewards: { exp: 520, gold: 75, items: ['c_hp_potion_m'] },
    prereqQuests: ['q_explore_forest'],
    level: 14,
    questArea: { col: 26, row: 31, radius: 17 },
    progressKey: 'data.quest.q_kill_undead.progress',
  },
  {
    id: 'q_talk_hermit',
    name: '被抹去的名字',
    description: '灯祠里领唱的那个，怀里有一卷拓本，是从经台上拿的。让他停下，把拓本带来。那上面有我熄灯的缘故。',
    zone: 'twilight_forest',
    type: 'talk',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'miniboss_cantor', targetName: '绳林领唱', required: 1, current: 0 },
      { type: 'talk', targetId: 'forest_hermit', targetName: '把拓本带给熄灯人', required: 1, current: 0, labelKey: 'data.questObj.q_talk_hermit.rubbing' },
    ],
    rewards: { exp: 640, gold: 50, choices: ['armor', 'belt'] },
    prereqQuests: ['q_kill_undead', 'q_defend_camp_forest'],
    level: 15,
    questArea: { col: 100, row: 62, radius: 6 },
    setsFlags: ['hw_cantor_silenced'],
    progressKey: 'data.quest.q_talk_hermit.progress',
  },
  {
    id: 'q_kill_werewolf_alpha',
    name: '噬月者',
    description: '沃尔甘原是月祭司的圣狼。我们把它拴在绞架橡下，吊一个，喂一个。喂它的人还在。先让他们停手，再去把链子解了。',
    zone: 'twilight_forest',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'lamp_warden', targetName: '让守链岗停手', required: 1, current: 0, labelKey: 'data.questObj.q_kill_werewolf_alpha.watch' },
      { type: 'kill', targetId: 'volgan', targetName: '噬月者·沃尔甘', required: 1, current: 0 },
    ],
    rewards: { exp: 900, gold: 120, choices: ['weapon', 'helmet'] },
    prereqQuests: ['q_talk_hermit'],
    level: 17,
    questArea: { col: 58, row: 58, radius: 10 },
    setsFlags: ['hw_volgan_down'],
    progressKey: 'data.quest.q_kill_werewolf_alpha.progress',
  },
  {
    id: 'q_seal_dark_source',
    name: '月辉之印',
    description: '布兰说，树根底下有个洞，月印在下面。守着它的人叫威斯坦，守了几百年。下去，让他松手。',
    zone: 'twilight_forest',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'sub_rootbound', targetName: '缚根首灯·威斯坦', required: 1, current: 0, zone: 'sub_hw_barrow' },
      { type: 'clear_area', targetId: 'sub_hw_barrow', targetName: '净化根冢', required: 1, current: 0, maxRemaining: 2, after: 0 },
    ],
    rewards: { exp: 1000, gold: 150, choices: ['jewelry', 'helmet', 'belt'], embers: 6, permanent: { skillPoints: 1 } },
    prereqQuests: ['q_kill_werewolf_alpha'],
    level: 18,
    questArea: { col: 80, row: 94, radius: 8 },
    setsFlags: ['hw_chapter_dawn'],
    progressKey: 'data.quest.q_seal_dark_source.progress',
  },

  // --- Side Quests (S1-S4) ---
  {
    id: 'q_collect_wolf_pelts',
    name: '悬赏：灰鬃',
    description: '灰鬃是我家犬舍里最好的一条。项圈上的银环是月祭司的，我家一代代传给头犬。现在它领着一群吃人的。我自己下不了手。',
    zone: 'twilight_forest',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'kill', targetId: 'hunt_greymane', targetName: '灰鬃', required: 1, current: 0 },
    ],
    rewards: { exp: 300, gold: 110, choices: ['armor', 'helmet'] },
    prereqQuests: ['q_kill_undead'],
    level: 16,
    questArea: { col: 22, row: 94, radius: 8 },
    hunts: [
      {
        huntId: 'hunt_greymane', monsterId: 'hound_packleader', name: '灰鬃', col: 22, row: 96, hpMul: 4, dmgMul: 1.5,
        minions: { monsterId: 'moon_hound', count: 2 },
        abilities: [
          {
            id: 'long_howl', kind: 'call', clip: 'Cast01', windupMs: 1000, cooldownMs: 16000, rangeMax: 10,
            aim: 'self', buff: { stat: 'damage', mul: 1.3, ms: 6000, radius: 10, family: 'moonbitten' },
          },
        ],
      },
    ],
    progressKey: 'data.quest.q_collect_wolf_pelts.progress',
  },
  {
    id: 'q_lost_scout',
    name: '没回来的人',
    description: '磨坊主的儿子七夜前拔了门闩，往溪边走了。七夜，就认不得人了。顺着脚印找到他，别让他再往下走。',
    zone: 'twilight_forest',
    type: 'investigate',
    category: 'side',
    objectives: [
      { type: 'investigate_clue', targetId: 'clue_hw_doorbar', targetName: '门闩', required: 1, current: 0, location: { col: 30, row: 60, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_hw_shoe', targetName: '跑丢的鞋', required: 1, current: 0, location: { col: 36, row: 70, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_hw_shirt', targetName: '撑裂的衬衣', required: 1, current: 0, location: { col: 44, row: 76, radius: 2 } },
      { type: 'kill', targetId: 'hunt_riftjaw', targetName: '裂颚', required: 1, current: 0 },
      { type: 'collect', targetId: 'mat_mill_key', targetName: '磨坊钥匙', required: 1, current: 0, source: { kind: 'drop', monsters: ['hunt_riftjaw'], chance: 1 }, itemKind: 'pendant' },
      { type: 'talk', targetId: 'quest_scout', targetName: '把钥匙交给葛蕾', required: 1, current: 0, labelKey: 'data.questObj.q_lost_scout.key' },
    ],
    rewards: { exp: 280, gold: 90, choices: ['boots', 'gloves'] },
    prereqQuests: ['q_explore_forest'],
    level: 15,
    questArea: { col: 44, row: 76, radius: 10 },
    hunts: [
      {
        huntId: 'hunt_riftjaw', monsterId: 'moonsick', name: '裂颚', col: 48, row: 79, hpMul: 3.5, dmgMul: 1.4,
        revealAfterPrevious: true,
        abilities: [
          {
            id: 'leap', kind: 'circle', clip: 'Cast01', windupMs: 900, cooldownMs: 8000, rangeMin: 3, rangeMax: 7,
            aim: 'heroAtWindup', shape: { radius: 2 }, dmgMul: 1.6,
          },
        ],
      },
    ],
    progressKey: 'data.quest.q_lost_scout.progress',
  },
  {
    id: 'q_spider_nest',
    name: '空坟',
    description: '人留不住，坟就一直空着。去空坟场，把树下割断的绳头捡回来。一截绳头埋进去，也算有人躺过。',
    zone: 'twilight_forest',
    type: 'collect',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_rope_end', targetName: '割断的绳头', required: 5, current: 0, source: { kind: 'gather', area: { col: 12, row: 30, radius: 8 }, count: 6 }, itemKind: 'rope' },
    ],
    rewards: { exp: 180, gold: 70, items: ['c_mp_potion_m'] },
    prereqQuests: ['q_explore_forest'],
    level: 14,
    questArea: { col: 12, row: 30, radius: 9 },
    progressKey: 'data.quest.q_spider_nest.progress',
  },
  {
    id: 'q_ancient_relic',
    name: '塔姆',
    description: '诺拉说，她在绳上听见了塔姆的名字。我不敢去问。你替我问她。再问问布兰：把他放下来，会怎么样。',
    zone: 'twilight_forest',
    type: 'talk',
    category: 'side',
    objectives: [
      { type: 'talk', targetId: 'forest_spirit_medium', targetName: '问诺拉在绳上听见了什么', required: 1, current: 0, labelKey: 'data.questObj.q_ancient_relic.nora' },
      { type: 'talk', targetId: 'forest_hermit', targetName: '问布兰放他下来会怎样', required: 1, current: 0, labelKey: 'data.questObj.q_ancient_relic.bran' },
    ],
    rewards: {
      exp: 200, gold: 80, choices: ['jewelry', 'gloves'],
      choiceLabels: ['data.questChoice.q_ancient_relic.leave', 'data.questChoice.q_ancient_relic.cut'],
      choiceFlags: ['hw_s4_left_tam', 'hw_s4_cut_tam'],
    },
    prereqQuests: ['q_kill_undead'],
    level: 15,
    progressKey: 'data.quest.q_ancient_relic.progress',
  },

  // ═══════════════════════════════════════
  // Zone 3: Anvil Mountains (Lv 20-30)
  // ═══════════════════════════════════════

  // --- Main Line (reclaim dwarf ruins) ---
  {
    id: 'q_explore_dwarf_ruins',
    name: '沉默的铁砧',
    description: '百年前一场地震撕裂了铁砧山脉，矮人被迫弃城。探索矿洞入口、锻造大厅与矮人王座，看看故土如今的模样。',
    zone: 'anvil_mountains',
    type: 'explore',
    category: 'main',
    objectives: [
      { type: 'explore', targetId: 'zone_mine_entrance', targetName: '矿洞入口', required: 1, current: 0, location: { col: 26, row: 10, radius: 10 } },
      { type: 'explore', targetId: 'zone_forge_hall', targetName: '锻造大厅', required: 1, current: 0, location: { col: 48, row: 38, radius: 10 } },
      { type: 'explore', targetId: 'zone_throne_room', targetName: '矮人王座', required: 1, current: 0, location: { col: 45, row: 61, radius: 10 } },
    ],
    rewards: { exp: 1800, gold: 150 },
    level: 20,
    progressKey: 'data.quest.q_explore_dwarf_ruins.progress',
  },
  {
    id: 'q_kill_gargoyles',
    name: '石翼蔽日',
    description: '百年前那场“地震”惊醒了石像鬼，它们盘踞山巅，封死了商道。击碎它们，打通通往遗迹的路。',
    zone: 'anvil_mountains',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'gargoyle', targetName: '石像鬼', required: 15, current: 0 },
    ],
    rewards: { exp: 2200, gold: 180 },
    prereqQuests: ['q_explore_dwarf_ruins'],
    level: 22,
    questArea: { col: 46, row: 15, radius: 15 },
    progressKey: 'data.quest.q_kill_gargoyles.progress',
  },
  {
    id: 'q_collect_dwarf_relics',
    name: '先王遗物',
    description: '布鲁恩王的秘银锭被石魔像吞入腹中，符文碎片嵌在石像鬼身上。夺回这些遗物，为重铸神器做准备。',
    zone: 'anvil_mountains',
    type: 'collect',
    category: 'main',
    objectives: [
      { type: 'collect', targetId: 'mat_dwarf_ingot', targetName: '矮人秘银锭', required: 5, current: 0, source: { kind: 'drop', monsters: ['stone_golem'], chance: 0.4 }, itemKind: 'ingot' },
      { type: 'collect', targetId: 'mat_rune_fragment', targetName: '符文碎片', required: 10, current: 0, source: { kind: 'drop', monsters: ['gargoyle'], chance: 0.5 }, itemKind: 'rune' },
    ],
    rewards: {
      exp: 2500, gold: 200, choices: ['weapon', 'offhand'],
      choiceLabels: ['data.questChoice.q_collect_dwarf_relics.free', 'data.questChoice.q_collect_dwarf_relics.keep'],
      choiceFlags: ['am_s3_freed_smiths', 'am_s3_kept_forge'],
    },
    prereqQuests: ['q_kill_gargoyles'],
    level: 25,
    questArea: { col: 35, row: 40, radius: 15 },
    progressKey: 'data.quest.q_collect_dwarf_relics.progress',
  },
  {
    id: 'q_reforge_artifact',
    name: '命运之锤',
    description: '命运之锤曾锻出五道封印，也能锻出新的钥匙。取回秘银核心，让布鲁恩王的神锤重见天日。',
    zone: 'anvil_mountains',
    type: 'collect',
    category: 'main',
    objectives: [
      { type: 'collect', targetId: 'mat_mithril_core', targetName: '秘银核心', required: 3, current: 0, source: { kind: 'drop', monsters: ['stone_golem'], chance: 0.3 }, itemKind: 'mithril' },
    ],
    rewards: { exp: 2800, gold: 250 },
    prereqQuests: ['q_collect_dwarf_relics'],
    level: 27,
    questArea: { col: 55, row: 52, radius: 10 },
    progressKey: 'data.quest.q_reforge_artifact.progress',
  },
  {
    id: 'q_kill_stone_guardian',
    name: '篡座者',
    description: '巨魔戈尔姆盘踞在矮人王座之上，王座之下正是被低语侵蚀的铁砧之印。击败它，重燃第三道封印。',
    zone: 'anvil_mountains',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'mountain_troll', targetName: '山岭巨魔', required: 1, current: 0 },
    ],
    rewards: { exp: 3500, gold: 300, choices: ['armor', 'helmet', 'weapon'], embers: 8, permanent: { maxLife: 40, skillPoints: 1 } },
    setsFlags: ['am_chapter_dawn'],
    prereqQuests: ['q_reforge_artifact'],
    level: 28,
    questArea: { col: 45, row: 61, radius: 8 },
    progressKey: 'data.quest.q_kill_stone_guardian.progress',
  },

  // --- Side Quests ---
  {
    id: 'q_crystal_mining',
    name: '水晶矿脉',
    description: '矿工老汉发现北坡露出了一条水晶矿脉，可石像鬼就在头顶盘旋。趁它们不注意，把水晶凿下来。',
    zone: 'anvil_mountains',
    type: 'collect',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_crystal', targetName: '山脉水晶', required: 6, current: 0, source: { kind: 'gather', area: { col: 58, row: 16, radius: 10 }, count: 8 }, itemKind: 'crystal' },
    ],
    rewards: { exp: 1600, gold: 130, items: ['g_sapphire_1'] },
    level: 21,
    questArea: { col: 58, row: 16, radius: 10 },
    progressKey: 'data.quest.q_crystal_mining.progress',
  },
  {
    id: 'q_trapped_miners',
    name: '塌方之后',
    description: '南边的矿道塌了，一个矿工被压伤了腿，困在石魔像出没的地方。找到他，护送他回到矿工老汉身边。',
    zone: 'anvil_mountains',
    type: 'escort',
    category: 'side',
    objectives: [
      { type: 'escort', targetId: 'escort_miner', targetName: '护送受伤的矿工', required: 1, current: 0, location: { col: 55, row: 53, radius: 5 } },
    ],
    rewards: { exp: 2000, gold: 160, items: ['c_hp_potion_m', 'c_hp_potion_m'] },
    prereqQuests: ['q_explore_dwarf_ruins'],
    level: 22,
    questArea: { col: 55, row: 53, radius: 8 },
    escortNpc: { name: '受伤的矿工', spriteKey: 'npc_escort_wounded_explorer', startCol: 66, startRow: 84, destCol: 55, destRow: 53 },
    reacceptable: true,
    progressKey: 'data.quest.q_trapped_miners.progress',
  },
  {
    id: 'q_mountain_bandits',
    name: '悬赏：碎岩者',
    description: '一尊古老的石魔像失了控，矮人叫它“碎岩者”。它在东边的山坳里横冲直撞，砸塌了三座矿井。符文学者想要它核心里的符文——前提是有人能把它打碎。',
    zone: 'anvil_mountains',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'kill', targetId: 'hunt_rockbreaker', targetName: '碎岩者', required: 1, current: 0 },
    ],
    rewards: { exp: 2600, gold: 200, choices: ['weapon', 'offhand'] },
    prereqQuests: ['q_kill_gargoyles'],
    level: 23,
    questArea: { col: 85, row: 78, radius: 8 },
    hunts: [
      { huntId: 'hunt_rockbreaker', monsterId: 'stone_golem', name: '碎岩者', col: 86, row: 76, hpMul: 3.5, dmgMul: 1.4, minions: { monsterId: 'gargoyle', count: 3 } },
    ],
    progressKey: 'data.quest.q_mountain_bandits.progress',
  },
  {
    id: 'q_dragon_egg',
    name: '巢母之卵',
    description: '矿工们说北峰有“龙蛋”。矮人长老不信，但也想知道那到底是什么。闯进石像鬼的巢穴，击败守巢的巢母，把卵带给符文学者研究。',
    zone: 'anvil_mountains',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'kill', targetId: 'hunt_roost_mother', targetName: '巢母石像鬼', required: 1, current: 0 },
      { type: 'collect', targetId: 'mat_dragon_scale', targetName: '石像鬼之卵', required: 1, current: 0, source: { kind: 'drop', monsters: ['hunt_roost_mother'], chance: 1 }, itemKind: 'scale' },
      { type: 'talk', targetId: 'mountain_rune_scholar', targetName: '把卵交给符文学者', required: 1, current: 0 },
    ],
    rewards: { exp: 2800, gold: 220, choices: ['jewelry'] },
    prereqQuests: ['q_kill_gargoyles'],
    level: 24,
    questArea: { col: 85, row: 20, radius: 8 },
    hunts: [
      { huntId: 'hunt_roost_mother', monsterId: 'gargoyle', name: '巢母石像鬼', col: 86, row: 18, hpMul: 4, dmgMul: 1.4, minions: { monsterId: 'gargoyle', count: 3 } },
    ],
    progressKey: 'data.quest.q_dragon_egg.progress',
  },

  // ═══════════════════════════════════════
  // Zone 4: Scorching Desert (Lv 30-40)
  // ═══════════════════════════════════════

  // --- Main Line (quell fire threat) ---
  {
    id: 'q_explore_desert',
    name: '燃烧的沙海',
    description: '灼热沙漠曾是日冕王国的疆土，如今烈焰横行。探索烈焰荒地与蝎谷，认清这片沙海。',
    zone: 'scorching_desert',
    type: 'explore',
    category: 'main',
    objectives: [
      { type: 'explore', targetId: 'zone_fire_wastes', targetName: '烈焰荒地', required: 1, current: 0, location: { col: 26, row: 16, radius: 10 } },
      { type: 'explore', targetId: 'zone_scorpion_valley', targetName: '蝎谷', required: 1, current: 0, location: { col: 51, row: 32, radius: 10 } },
    ],
    rewards: { exp: 2800, gold: 200 },
    level: 30,
    progressKey: 'data.quest.q_explore_desert.progress',
  },
  {
    id: 'q_kill_fire_elementals',
    name: '无主之火',
    description: '从火焰裂隙中逸出的渊火碎屑化作火焰元素，在沙丘间游荡，所过之处沙化琉璃。扑灭它们，让沙海喘息。',
    zone: 'scorching_desert',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'fire_elemental', targetName: '火焰元素', required: 12, current: 0 },
    ],
    rewards: { exp: 3800, gold: 250, items: ['g_ruby_2'] },
    prereqQuests: ['q_explore_desert'],
    level: 32,
    questArea: { col: 42, row: 16, radius: 15 },
    progressKey: 'data.quest.q_kill_fire_elementals.progress',
  },
  {
    id: 'q_explore_oasis',
    name: '泉水的记忆',
    description: '隐秘的绿洲曾是日冕王国的皇家花园。前往那里聆听泉水，找寻王国覆灭的真相。',
    zone: 'scorching_desert',
    type: 'explore',
    category: 'main',
    objectives: [
      { type: 'explore', targetId: 'zone_desert_oasis', targetName: '沙漠绿洲', required: 1, current: 0, location: { col: 45, row: 22, radius: 10 } },
    ],
    rewards: { exp: 3200, gold: 220 },
    prereqQuests: ['q_kill_fire_elementals'],
    level: 35,
    progressKey: 'data.quest.q_explore_oasis.progress',
  },
  {
    id: 'q_kill_sandworms',
    name: '吞路之虫',
    description: '沙虫被地底的热力逼上地面，吞噬了通往南方的商路。清除它们，打开通往火焰裂隙的路。',
    zone: 'scorching_desert',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'sandworm', targetName: '沙虫', required: 8, current: 0 },
    ],
    rewards: {
      exp: 5000, gold: 350, choices: ['weapon', 'armor'],
      choiceLabels: ['data.questChoice.q_kill_sandworms.burn', 'data.questChoice.q_kill_sandworms.hide'],
      choiceFlags: ['sd_s3_burned_lots', 'sd_s3_kept_rite'],
    },
    prereqQuests: ['q_explore_oasis'],
    level: 36,
    questArea: { col: 49, row: 45, radius: 15 },
    progressKey: 'data.quest.q_kill_sandworms.progress',
  },
  {
    id: 'q_seal_fire_rift',
    name: '日冕之印',
    description: '日冕之印已碎，女王的圣鸟赫莉娅被渊火奴役，扇动着裂隙的烈焰。击败它，让它浴火重生，重燃第四道封印。',
    zone: 'scorching_desert',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'phoenix', targetName: '凤凰', required: 1, current: 0 },
    ],
    rewards: { exp: 6000, gold: 400, choices: ['jewelry', 'boots', 'helmet'], embers: 10, permanent: { maxLife: 60, statPoints: 2 } },
    setsFlags: ['sd_chapter_dawn'],
    prereqQuests: ['q_kill_sandworms'],
    level: 38,
    questArea: { col: 32, row: 70, radius: 8 },
    progressKey: 'data.quest.q_seal_fire_rift.progress',
  },

  // --- Side Quests ---
  {
    id: 'q_water_supply',
    name: '寻泉',
    description: '寻水者的占卜杖在西边的沙地里颤个不停——那下面有泉眼。跟着杖尖的指引找到三处湿沙，泉水就在最后一处。只是，好像有什么东西先占了它。',
    zone: 'scorching_desert',
    type: 'investigate',
    category: 'side',
    objectives: [
      { type: 'investigate_clue', targetId: 'clue_spring_1', targetName: '颤动的沙地', required: 1, current: 0, location: { col: 30, row: 62, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_spring_2', targetName: '湿润的沙层', required: 1, current: 0, location: { col: 36, row: 76, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_spring_3', targetName: '渗水的岩缝', required: 1, current: 0, location: { col: 48, row: 82, radius: 2 } },
      { type: 'kill', targetId: 'hunt_spring_eater', targetName: '吞泉者', required: 1, current: 0 },
    ],
    rewards: { exp: 3800, gold: 260, items: ['c_hp_potion_l'] },
    prereqQuests: ['q_explore_desert'],
    level: 31,
    questArea: { col: 48, row: 82, radius: 10 },
    hunts: [
      { huntId: 'hunt_spring_eater', monsterId: 'sandworm', name: '吞泉者', col: 52, row: 84, hpMul: 3.5, dmgMul: 1.4, revealAfterPrevious: true },
    ],
    progressKey: 'data.quest.q_water_supply.progress',
  },
  {
    id: 'q_scorpion_venom',
    name: '悬赏：毒后赛丝',
    description: '游牧民的驼队接连在东边的岩谷里出事，每具尸体上都有同一种紫黑色的毒斑。那是蝎群之母“赛丝”的毒。割下她的毒囊，游牧民会用它做解药。',
    zone: 'scorching_desert',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'kill', targetId: 'hunt_venom_queen', targetName: '毒后赛丝', required: 1, current: 0 },
      { type: 'collect', targetId: 'mat_venom_sac', targetName: '毒后的毒囊', required: 1, current: 0, source: { kind: 'drop', monsters: ['hunt_venom_queen'], chance: 1 }, itemKind: 'venom' },
    ],
    rewards: { exp: 4200, gold: 300, choices: ['armor', 'gloves'] },
    prereqQuests: ['q_kill_fire_elementals'],
    level: 32,
    questArea: { col: 95, row: 70, radius: 8 },
    hunts: [
      { huntId: 'hunt_venom_queen', monsterId: 'desert_scorpion', name: '毒后赛丝', col: 96, row: 68, hpMul: 4, dmgMul: 1.5, minions: { monsterId: 'desert_scorpion', count: 3 } },
    ],
    progressKey: 'data.quest.q_scorpion_venom.progress',
  },
  {
    id: 'q_buried_treasure',
    name: '沙下的石板',
    description: '考古学家挖到了一块刻满古字的石板，可它碎成了好几片，散在遗迹周围的沙里。把碎片找齐，拿给游牧民首领——只有他还认得这种字。',
    zone: 'scorching_desert',
    type: 'talk',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_tablet_shard', targetName: '石板碎片', required: 4, current: 0, source: { kind: 'gather', area: { col: 64, row: 48, radius: 9 }, count: 5 }, itemKind: 'rune' },
      { type: 'talk', targetId: 'quest_nomad', targetName: '请游牧民解读石板', required: 1, current: 0 },
    ],
    rewards: { exp: 3600, gold: 280, items: ['g_topaz_2'] },
    prereqQuests: ['q_explore_desert'],
    level: 30,
    questArea: { col: 64, row: 48, radius: 10 },
    progressKey: 'data.quest.q_buried_treasure.progress',
  },
  {
    id: 'q_mirage_beasts',
    name: '蜃景双生',
    description: '北边的热浪里常出现两团一模一样的火光，旅人追过去就再没回来。寻水者说那不是幻觉，是一对共生的火灵。走进蜃景，把它们一起熄灭。',
    zone: 'scorching_desert',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'explore', targetId: 'zone_mirage', targetName: '走进蜃景', required: 1, current: 0, location: { col: 85, row: 16, radius: 5 } },
      { type: 'kill', targetId: 'hunt_mirage_twin_a', targetName: '蜃景火灵·昼', required: 1, current: 0 },
      { type: 'kill', targetId: 'hunt_mirage_twin_b', targetName: '蜃景火灵·夜', required: 1, current: 0 },
    ],
    rewards: { exp: 4800, gold: 340, choices: ['helmet', 'belt'] },
    prereqQuests: ['q_kill_fire_elementals'],
    level: 34,
    questArea: { col: 85, row: 16, radius: 8 },
    hunts: [
      { huntId: 'hunt_mirage_twin_a', monsterId: 'fire_elemental', name: '蜃景火灵·昼', col: 82, row: 14, hpMul: 3, dmgMul: 1.3, revealAfterPrevious: true },
      { huntId: 'hunt_mirage_twin_b', monsterId: 'fire_elemental', name: '蜃景火灵·夜', col: 88, row: 18, hpMul: 3, dmgMul: 1.3, revealAfterPrevious: true },
    ],
    progressKey: 'data.quest.q_mirage_beasts.progress',
  },

  // ═══════════════════════════════════════
  // Zone 5: Abyss Rift (Lv 40-50)
  // ═══════════════════════════════════════

  // --- Main Line (seal the abyss) ---
  {
    id: 'q_explore_abyss',
    name: '渊火之门',
    description: '五地之火皆汇于此。探索裂隙入口、恶魔尖塔与混沌王座，看清伊格纳罗斯的阵地。',
    zone: 'abyss_rift',
    type: 'explore',
    category: 'main',
    objectives: [
      { type: 'explore', targetId: 'zone_rift_entrance', targetName: '裂隙入口', required: 1, current: 0, location: { col: 26, row: 10, radius: 10 } },
      { type: 'explore', targetId: 'zone_demon_spire', targetName: '恶魔尖塔', required: 1, current: 0, location: { col: 64, row: 38, radius: 10 } },
      { type: 'explore', targetId: 'zone_throne_of_chaos', targetName: '混沌王座', required: 1, current: 0, location: { col: 38, row: 70, radius: 10 } },
    ],
    rewards: { exp: 6000, gold: 400 },
    level: 40,
    progressKey: 'data.quest.q_explore_abyss.progress',
  },
  {
    id: 'q_kill_demons',
    name: '门缝之潮',
    description: '渊火之门每开一寸，便有更多恶魔涌出。驱逐小恶魔与次级恶魔，别让一只越过裂隙。',
    zone: 'abyss_rift',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'imp', targetName: '小恶魔', required: 20, current: 0 },
      { type: 'kill', targetId: 'lesser_demon', targetName: '次级恶魔', required: 10, current: 0 },
    ],
    rewards: { exp: 8000, gold: 500 },
    prereqQuests: ['q_explore_abyss'],
    level: 43,
    questArea: { col: 40, row: 30, radius: 15 },
    progressKey: 'data.quest.q_kill_demons.progress',
  },
  {
    id: 'q_collect_demon_essence',
    name: '以渊为引',
    description: '以渊火之物锁渊火之门，这是艾瑟琳留下的法子。猎杀深渊恶魔，收集它们的精华，作为终焉之钥的引子。',
    zone: 'abyss_rift',
    type: 'collect',
    category: 'main',
    objectives: [
      { type: 'collect', targetId: 'mat_demon_essence', targetName: '恶魔精华', required: 15, current: 0, source: { kind: 'drop', monsters: ['imp', 'lesser_demon', 'succubus'], chance: 0.45 }, itemKind: 'essence' },
    ],
    rewards: { exp: 7500, gold: 450, choices: ['helmet', 'armor'], embers: 8 },
    prereqQuests: ['q_kill_demons'],
    level: 45,
    questArea: { col: 45, row: 45, radius: 15 },
    progressKey: 'data.quest.q_collect_demon_essence.progress',
  },
  {
    id: 'q_forge_seal',
    name: '终焉之钥',
    description: '封印碎片散落在英雄纪念碑附近，是历代守望者以命换来的。收集它们，以命运之锤锻造终焉之钥。',
    zone: 'abyss_rift',
    type: 'collect',
    category: 'main',
    objectives: [
      { type: 'collect', targetId: 'mat_seal_fragment', targetName: '封印碎片', required: 5, current: 0, source: { kind: 'gather', area: { col: 55, row: 55, radius: 9 }, count: 6 }, itemKind: 'seal' },
    ],
    rewards: { exp: 9000, gold: 550 },
    prereqQuests: ['q_collect_demon_essence'],
    level: 47,
    questArea: { col: 55, row: 55, radius: 10 },
    progressKey: 'data.quest.q_forge_seal.progress',
  },
  {
    id: 'q_kill_abyss_lord',
    name: '焚誓者',
    description: '被抹去名字的第六位贤者伊格纳罗斯，化身深渊领主端坐于混沌王座。以终焉之钥与烙印之火，终结这场千年之劫。',
    zone: 'abyss_rift',
    type: 'kill',
    category: 'main',
    objectives: [
      { type: 'kill', targetId: 'demon_lord', targetName: '深渊领主', required: 1, current: 0 },
    ],
    rewards: { exp: 15000, gold: 1000, choices: ['weapon', 'armor', 'jewelry'], embers: 15, permanent: { maxLife: 80, skillPoints: 1 } },
    setsFlags: ['ar_chapter_dawn'],
    prereqQuests: ['q_forge_seal'],
    level: 50,
    questArea: { col: 38, row: 70, radius: 8 },
    progressKey: 'data.quest.q_kill_abyss_lord.progress',
  },

  // --- Side Quests ---
  {
    id: 'q_corrupted_souls',
    name: '三个背誓者',
    description: '堕落骑士当年的三名部下向恶魔献上了誓言，如今在深渊里各据一方。他没有脸面亲手了结他们，只能托付给你。',
    zone: 'abyss_rift',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'kill', targetId: 'hunt_oathbreaker_karon', targetName: '背誓者卡隆', required: 1, current: 0 },
      { type: 'kill', targetId: 'hunt_oathbreaker_lyss', targetName: '背誓者莉丝', required: 1, current: 0 },
      { type: 'kill', targetId: 'hunt_oathbreaker_gig', targetName: '背誓者吉格', required: 1, current: 0 },
    ],
    rewards: {
      exp: 7200, gold: 450, choices: ['weapon', 'armor'],
      choiceLabels: ['data.questChoice.q_corrupted_souls.burn', 'data.questChoice.q_corrupted_souls.toll'],
      choiceFlags: ['ar_s3_burned_oaths', 'ar_s3_tolled_oaths'],
    },
    prereqQuests: ['q_explore_abyss'],
    level: 42,
    questArea: { col: 70, row: 38, radius: 30 },
    progressKey: 'data.quest.q_corrupted_souls.progress',
    hunts: [
      { huntId: 'hunt_oathbreaker_karon', monsterId: 'lesser_demon', name: '背誓者卡隆', col: 70, row: 40, hpMul: 3, dmgMul: 1.3, minions: { monsterId: 'imp', count: 2 } },
      { huntId: 'hunt_oathbreaker_lyss', monsterId: 'succubus', name: '背誓者莉丝', col: 96, row: 58, hpMul: 3, dmgMul: 1.3, minions: { monsterId: 'imp', count: 2 } },
      { huntId: 'hunt_oathbreaker_gig', monsterId: 'imp', name: '背誓者吉格', col: 86, row: 24, hpMul: 4, dmgMul: 1.4, minions: { monsterId: 'imp', count: 3 } },
    ],
  },
  {
    id: 'q_fallen_hero',
    name: '英雄的遗言',
    description: '陨落神殿和英雄纪念碑上各刻着半句遗言，是三百年前封印深渊的人留下的。拓下两处的碑文，带给深渊守望者。',
    zone: 'abyss_rift',
    type: 'investigate',
    category: 'side',
    objectives: [
      { type: 'investigate_clue', targetId: 'clue_hero_shrine', targetName: '神殿残碑', required: 1, current: 0, location: { col: 26, row: 58, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_hero_memorial', targetName: '纪念碑铭文', required: 1, current: 0, location: { col: 55, row: 55, radius: 2 } },
      { type: 'talk', targetId: 'quest_warden', targetName: '把拓文交给深渊守望者', required: 1, current: 0 },
    ],
    rewards: { exp: 6500, gold: 400, items: ['g_diamond_2'] },
    prereqQuests: ['q_explore_abyss'],
    level: 44,
    progressKey: 'data.quest.q_fallen_hero.progress',
  },
  {
    id: 'q_void_crystals',
    name: '虚空结晶',
    description: '虚空研究者发现裂隙边缘长出了会“呼吸”的水晶。趁它们还没长成下一道裂口，采回来给他研究。',
    zone: 'abyss_rift',
    type: 'collect',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_void_crystal', targetName: '虚空结晶', required: 5, current: 0, source: { kind: 'gather', area: { col: 80, row: 44, radius: 10 }, count: 6 }, itemKind: 'void_crystal' },
    ],
    rewards: { exp: 6000, gold: 380, items: ['c_mp_potion_m', 'c_mp_potion_m'] },
    level: 42,
    questArea: { col: 80, row: 44, radius: 10 },
    progressKey: 'data.quest.q_void_crystals.progress',
  },
  {
    id: 'q_demon_weaponry',
    name: '军械官莫拉克斯',
    description: '恶魔军团的兵器都出自南方的一座军械营，看守它的是军械官莫拉克斯。杀了他，夺下他的兵符，守望者就能看懂恶魔的调兵令。',
    zone: 'abyss_rift',
    type: 'kill',
    category: 'side',
    objectives: [
      { type: 'kill', targetId: 'hunt_quartermaster', targetName: '军械官莫拉克斯', required: 1, current: 0 },
      { type: 'collect', targetId: 'mat_war_sigil', targetName: '恶魔兵符', required: 1, current: 0, source: { kind: 'drop', monsters: ['hunt_quartermaster'], chance: 1 }, itemKind: 'seal' },
    ],
    rewards: { exp: 7600, gold: 460, choices: ['weapon', 'offhand'] },
    prereqQuests: ['q_kill_demons'],
    level: 46,
    questArea: { col: 80, row: 80, radius: 8 },
    hunts: [
      { huntId: 'hunt_quartermaster', monsterId: 'lesser_demon', name: '军械官莫拉克斯', col: 80, row: 82, hpMul: 4, dmgMul: 1.4, minions: { monsterId: 'imp', count: 4 } },
    ],
    progressKey: 'data.quest.q_demon_weaponry.progress',
  },

  // ═══════════════════════════════════════
  // Pet Reward Quests
  // ═══════════════════════════════════════
  {
    id: 'q_pet_jade_tortoise',
    name: '玄武的试炼',
    description: '矿工老汉说，山里睡着一只远古玄武的魂。把散落在古神龛边的魂片拾回来，它的守魂像就会醒来考验你——赢了，它就跟你走。',
    zone: 'anvil_mountains',
    type: 'collect',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_tortoise_shard', targetName: '玄武魂片', required: 4, current: 0, source: { kind: 'gather', area: { col: 40, row: 70, radius: 8 }, count: 5 }, itemKind: 'crystal' },
      { type: 'kill', targetId: 'hunt_jade_guardian', targetName: '玄武守魂像', required: 1, current: 0 },
    ],
    rewards: { exp: 3000, gold: 250, petReward: 'pet_jade_tortoise', embers: 4 },
    prereqQuests: ['q_kill_gargoyles'],
    level: 22,
    questArea: { col: 40, row: 70, radius: 10 },
    hunts: [
      { huntId: 'hunt_jade_guardian', monsterId: 'stone_golem', name: '玄武守魂像', col: 42, row: 72, hpMul: 4, dmgMul: 1.3, revealAfterPrevious: true },
    ],
    progressKey: 'data.quest.q_pet_jade_tortoise.progress',
  },
  // S5 (slot q_pet_sprite_friend), Brother Aldwin: the light that walks the Weeping Ditch, grave to grave. It is Pell's
  // lantern; the reward is the Lanternwisp (pet_sprite re-dressed, chapter1.md §14), the only Chapter 1 companion (Q3).
  {
    id: 'q_rf_lanternwisp',
    name: '灯魂',
    description: '每夜有一点灯光在泣沟的坟间走。跟着它，看它最后停在哪儿。',
    zone: 'emerald_plains',
    type: 'investigate',
    category: 'side',
    objectives: [
      { type: 'investigate_clue', targetId: 'clue_rf_lantern_1', targetName: '燃着残烛的坟', required: 1, current: 0, location: { col: 78, row: 12, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_rf_lantern_2', targetName: '冷灯边的坟', required: 1, current: 0, location: { col: 92, row: 10, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_rf_lantern_3', targetName: '描过名字的坟', required: 1, current: 0, location: { col: 100, row: 22, radius: 2 } },
      { type: 'investigate_clue', targetId: 'clue_rf_lantern_4', targetName: '灯停下的坟', required: 1, current: 0, location: { col: 86, row: 28, radius: 2 } },
    ],
    // embers: the side default 1 + 2 (chapter1.md §6 S5 / §7).
    rewards: { exp: 220, gold: 50, petReward: 'pet_sprite', embers: 3 },
    level: 3,
    questArea: { col: 88, row: 18, radius: 14 },
    progressKey: 'data.quest.q_rf_lanternwisp.progress',
  },

  // ─── Ley-beast quests (灵兽): each chapter's beasts are met through a story beat ───
  {
    id: 'q_pet_owl',
    name: '月鸮',
    description: '我熄灯那晚，只有一只猫头鹰没飞走，陪了我三十年。前些天狼一嚎，它惊了。顺着落羽找找。它怕灯，不怕你。',
    zone: 'twilight_forest',
    type: 'collect',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_moon_feather', targetName: '银光落羽', required: 4, current: 0, source: { kind: 'gather', area: { col: 86, row: 50, radius: 8 }, count: 5 }, itemKind: 'feather' },
      { type: 'investigate_clue', targetId: 'clue_hw_owl_hollow', targetName: '空心橡树', required: 1, current: 0, location: { col: 80, row: 44, radius: 2 } },
    ],
    rewards: { exp: 240, gold: 120, petReward: 'pet_owl', embers: 4 },
    prereqQuests: ['q_talk_hermit'],
    level: 16,
    questArea: { col: 84, row: 48, radius: 10 },
    progressKey: 'data.quest.q_pet_owl.progress',
  },
  {
    id: 'q_pet_cat',
    name: '影猫',
    description: '有只猫，谁被吊上去，它就在树下蹲一夜。执灯人拿灯一照，把它的影子照碎了，碎片沾在他们的灯绳上。替它找回来。',
    zone: 'twilight_forest',
    type: 'collect',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_shadow_shard', targetName: '猫影碎片', required: 3, current: 0, source: { kind: 'drop', monsters: ['lamp_netter', 'lamp_warden'], chance: 0.6 }, itemKind: 'essence' },
      { type: 'kill', targetId: 'lamp_warden', targetName: '执灯卫', required: 1, current: 0 },
    ],
    rewards: { exp: 260, gold: 150, petReward: 'pet_cat', embers: 4 },
    prereqQuests: ['q_kill_undead'],
    level: 16,
    questArea: { col: 70, row: 50, radius: 10 },
    progressKey: 'data.quest.q_pet_cat.progress',
  },
  {
    id: 'q_pet_dragon',
    name: '熔岩幼龙',
    description: '篡座者倒下后，先王熔炉底下滚出一枚温热的龙蛋。矮人长老说，要孵它，得用山里石魔心口的熔炉余烬重新点火。',
    zone: 'anvil_mountains',
    type: 'collect',
    category: 'side',
    objectives: [
      { type: 'collect', targetId: 'mat_forge_ember', targetName: '熔炉余烬', required: 3, current: 0, source: { kind: 'drop', monsters: ['stone_golem'], chance: 0.4 }, itemKind: 'ash' },
      { type: 'talk', targetId: 'blacksmith_advanced', targetName: '把余烬送进熔炉', required: 1, current: 0 },
    ],
    rewards: { exp: 4200, gold: 320, petReward: 'pet_dragon', embers: 6 },
    prereqQuests: ['q_kill_stone_guardian'],
    level: 28,
    progressKey: 'data.quest.q_pet_dragon.progress',
  },

  // ═══════════════════════════════════════
  // Escort Quests (护送)
  // ═══════════════════════════════════════
  // S6 (slot q_escort_merchant_plains), Brother Aldwin: Old Bern and his barrow of named dead, from (30,40) to the last
  // hallowed ground by the black lake (50,90). The escort look is the slot's (npc_escort_traveling_merchant), re-dressed
  // by the art lane (implementation-plan.md A9); its HP and chip rules are today's (level x 20 + 100 = 200).
  {
    id: 'q_rf_hallowed_ground',
    name: '最后的圣地',
    description: '掘墓人伯恩推着一车有名字的死人去最后的圣地。天黑前入了土，他们才不会自己走。护着他。',
    zone: 'emerald_plains',
    type: 'escort',
    category: 'side',
    objectives: [
      { type: 'escort', targetId: 'escort_rf_bern', targetName: '护送伯恩去最后的圣地', required: 1, current: 0, location: { col: 50, row: 90, radius: 5 } },
    ],
    // chapter1.md §6 S6 [W2]: + 3 stat points for good, once per difficulty.
    rewards: { exp: 350, gold: 60, items: ['c_hp_potion_m'], permanent: { statPoints: 3 } },
    prereqQuests: ['q_rf_gnawed_field'],
    level: 5,
    questArea: { col: 50, row: 90, radius: 8 },
    escortNpc: { name: '掘墓人伯恩', spriteKey: 'npc_escort_traveling_merchant', startCol: 30, startRow: 40, destCol: 50, destRow: 90 },
    reacceptable: true,
    progressKey: 'data.quest.q_rf_hallowed_ground.progress',
  },
  {
    id: 'q_escort_survivor_desert',
    name: '护送幸存者',
    description: '一名探险者在沙漠中迷路，伤势严重。护送他穿越蝎谷到达绿洲营地。途中小心沙漠蝎子和火焰元素。',
    zone: 'scorching_desert',
    type: 'escort',
    category: 'side',
    objectives: [
      { type: 'escort', targetId: 'escort_survivor', targetName: '护送幸存者到绿洲', required: 1, current: 0, location: { col: 45, row: 22, radius: 5 } },
    ],
    rewards: { exp: 4500, gold: 300, items: ['c_hp_potion_l'] },
    prereqQuests: ['q_explore_desert'],
    level: 33,
    questArea: { col: 45, row: 22, radius: 10 },
    escortNpc: { name: '受伤的探险者', spriteKey: 'npc_escort_wounded_explorer', startCol: 64, startRow: 48, destCol: 45, destRow: 22 },
    reacceptable: true,
    progressKey: 'data.quest.q_escort_survivor_desert.progress',
  },

  // ═══════════════════════════════════════
  // Defend Quests (防守)
  // ═══════════════════════════════════════
  {
    id: 'q_defend_camp_forest',
    name: '割绳之夜',
    description: '今晚我割那棵老橡树，上面有九个。九根空绳，林子不会答应。它有什么，就派什么来。守住梯子，守到我割完。',
    zone: 'twilight_forest',
    type: 'defend',
    category: 'side',
    objectives: [
      { type: 'defend_wave', targetId: 'defend_forest_camp', targetName: '守住葛蕾的梯子', required: 3, current: 0 },
    ],
    rewards: { exp: 260, gold: 100, items: ['c_hp_potion_m'], permanent: { statPoints: 3 } },
    prereqQuests: ['q_kill_undead'],
    level: 14,
    questArea: { col: 40, row: 35, radius: 12 },
    defendTarget: {
      name: '葛蕾的梯子', spriteKey: 'decor_defend_campfire', col: 40, row: 35, totalWaves: 3, approachDeg: 315,
      waves: [
        [{ monsterId: 'hanged_one', count: 5 }],
        [{ monsterId: 'fenbound', count: 4 }, { monsterId: 'hanged_one', count: 2 }],
        [{ monsterId: 'hanged_one', count: 4 }, { monsterId: 'fenbound', count: 3 }],
      ],
    },
    reacceptable: true,
    progressKey: 'data.quest.q_defend_camp_forest.progress',
  },
  {
    id: 'q_defend_seal_abyss',
    name: '守护封印',
    description: '深渊封印正在被恶魔军团攻击！你必须击退五波恶魔，保护封印石不被摧毁。一旦封印石破碎，深渊将再次扩张。',
    zone: 'abyss_rift',
    type: 'defend',
    category: 'side',
    objectives: [
      { type: 'defend_wave', targetId: 'defend_abyss_seal', targetName: '击退恶魔浪潮', required: 5, current: 0 },
    ],
    rewards: { exp: 8000, gold: 500, items: ['g_ruby_2'] },
    prereqQuests: ['q_collect_demon_essence'],
    level: 46,
    questArea: { col: 38, row: 58, radius: 10 },
    defendTarget: {
      name: '封印石', spriteKey: 'decor_defend_abyss_seal', col: 38, row: 58, totalWaves: 5,
      waves: [
        [{ monsterId: 'imp', count: 4 }, { monsterId: 'lesser_demon', count: 1 }],
        [{ monsterId: 'imp', count: 3 }, { monsterId: 'lesser_demon', count: 2 }, { monsterId: 'succubus', count: 1 }],
        [{ monsterId: 'lesser_demon', count: 4 }, { monsterId: 'succubus', count: 2 }],
        [{ monsterId: 'imp', count: 3 }, { monsterId: 'lesser_demon', count: 3 }, { monsterId: 'succubus', count: 3 }],
        [{ monsterId: 'lesser_demon', count: 5 }, { monsterId: 'succubus', count: 4 }],
      ],
    },
    reacceptable: true,
    progressKey: 'data.quest.q_defend_seal_abyss.progress',
  },

  // ═══════════════════════════════════════
  // Investigate Quests (调查)
  // ═══════════════════════════════════════
  {
    id: 'q_investigate_ruins_mountains',
    name: '遗迹调查',
    description: '矮人长老希望你调查铁砧山脉中散落的古代遗迹。搜索指定区域，找到四处被隐藏的符文石碑，记录上面的铭文。',
    zone: 'anvil_mountains',
    type: 'investigate',
    category: 'side',
    objectives: [
      { type: 'investigate_clue', targetId: 'clue_rune_1', targetName: '北方符文石碑', required: 1, current: 0, location: { col: 30, row: 15, radius: 5 } },
      { type: 'investigate_clue', targetId: 'clue_rune_2', targetName: '东方符文石碑', required: 1, current: 0, location: { col: 60, row: 30, radius: 5 } },
      { type: 'investigate_clue', targetId: 'clue_rune_3', targetName: '矿洞符文石碑', required: 1, current: 0, location: { col: 35, row: 50, radius: 5 } },
      { type: 'investigate_clue', targetId: 'clue_rune_4', targetName: '山顶符文石碑', required: 1, current: 0, location: { col: 55, row: 65, radius: 5 } },
    ],
    rewards: { exp: 2800, gold: 220, items: ['g_sapphire_2'] },
    prereqQuests: ['q_explore_dwarf_ruins'],
    level: 23,
    questArea: { col: 45, row: 40, radius: 30 },
    clues: [
      { id: 'clue_rune_1', name: '北方符文石碑', col: 30, row: 15 },
      { id: 'clue_rune_2', name: '东方符文石碑', col: 60, row: 30 },
      { id: 'clue_rune_3', name: '矿洞符文石碑', col: 35, row: 50 },
      { id: 'clue_rune_4', name: '山顶符文石碑', col: 55, row: 65 },
    ],
    progressKey: 'data.quest.q_investigate_ruins_mountains.progress',
  },
  {
    id: 'q_investigate_corruption_forest',
    name: '井水',
    description: '磨坊里又有人夜里往水边走。月病是喝出来的。顺着水找三处：灯杆、树根、溪水。看看是什么泡在水里。这块殓布，你带上。',
    zone: 'twilight_forest',
    type: 'investigate',
    category: 'side',
    objectives: [
      { type: 'investigate_clue', targetId: 'clue_hw_root', targetName: '扎进空坟的树根', required: 1, current: 0, location: { col: 20, row: 25, radius: 5 } },
      { type: 'investigate_clue', targetId: 'clue_hw_stream', targetName: '泛银的溪水', required: 1, current: 0, location: { col: 50, row: 40, radius: 5 } },
      { type: 'investigate_clue', targetId: 'clue_hw_lampole', targetName: '沉在水里的灯杆', required: 1, current: 0, location: { col: 15, row: 60, radius: 5 } },
      { type: 'investigate_clue', targetId: 'clue_hw_spring', targetName: '静泉', required: 1, current: 0, location: { col: 30, row: 90, radius: 3 }, labelKey: 'data.questObj.q_investigate_corruption_forest.shroud' },
    ],
    rewards: { exp: 220, gold: 80, permanent: { maxLife: 20 } },
    prereqQuests: ['q_explore_forest'],
    level: 14,
    questArea: { col: 30, row: 40, radius: 25 },
    clues: [
      { id: 'clue_hw_root', name: '扎进空坟的树根', col: 20, row: 25 },
      { id: 'clue_hw_stream', name: '泛银的溪水', col: 50, row: 40 },
      { id: 'clue_hw_lampole', name: '沉在水里的灯杆', col: 15, row: 60 },
      { id: 'clue_hw_spring', name: '静泉', col: 30, row: 90 },
    ],
    progressKey: 'data.quest.q_investigate_corruption_forest.progress',
  },

  // ═══════════════════════════════════════
  // Craft-and-Deliver Quests (制作交付)
  // ═══════════════════════════════════════
  {
    id: 'q_craft_dwarf_weapon',
    name: '锻造矮人战锤',
    description: '矮人长老希望重铸一把传奇战锤。先收集秘银锭和符文碎片，然后在高级铁匠处锻造，最后将成品交给矮人长老。',
    zone: 'anvil_mountains',
    type: 'craft',
    category: 'side',
    objectives: [
      { type: 'craft_collect', targetId: 'mat_dwarf_ingot', targetName: '秘银锭', required: 3, current: 0, source: { kind: 'drop', monsters: ['stone_golem'], chance: 0.4 }, itemKind: 'ingot' },
      { type: 'craft_collect', targetId: 'mat_rune_fragment', targetName: '符文碎片', required: 5, current: 0, source: { kind: 'drop', monsters: ['gargoyle'], chance: 0.5 }, itemKind: 'rune' },
      { type: 'craft_craft', targetId: 'craft_dwarf_hammer', targetName: '在铁匠处锻造战锤', required: 1, current: 0 },
      { type: 'craft_deliver', targetId: 'deliver_dwarf_hammer', targetName: '交付给矮人长老', required: 1, current: 0 },
    ],
    rewards: { exp: 3200, gold: 280, choices: ['weapon'], choiceQuality: 'rare' },
    prereqQuests: ['q_collect_dwarf_relics'],
    level: 26,
    questArea: { col: 45, row: 40, radius: 15 },
    craftPhases: {
      materials: [
        { itemId: 'mat_dwarf_ingot', name: '秘银锭', required: 3 },
        { itemId: 'mat_rune_fragment', name: '符文碎片', required: 5 },
      ],
      craftNpc: 'blacksmith_advanced',
      deliverNpc: 'quest_dwarf',
    },
    progressKey: 'data.quest.q_craft_dwarf_weapon.progress',
  },
  {
    id: 'q_craft_fire_ward',
    name: '制作火焰护符',
    description: '沙漠游牧民需要一枚火焰护符来抵御灼热。先收集净化水囊和蝎毒作为材料，在沙漠商人处制作护符，最后交付给游牧民。',
    zone: 'scorching_desert',
    type: 'craft',
    category: 'side',
    objectives: [
      { type: 'craft_collect', targetId: 'mat_water', targetName: '净化水囊', required: 3, current: 0, source: { kind: 'gather', area: { col: 16, row: 38, radius: 11 }, count: 4 }, itemKind: 'water' },
      { type: 'craft_collect', targetId: 'mat_venom', targetName: '蝎毒', required: 3, current: 0, source: { kind: 'drop', monsters: ['desert_scorpion'], chance: 0.6 }, itemKind: 'venom' },
      { type: 'craft_craft', targetId: 'craft_fire_ward', targetName: '在商人处制作护符', required: 1, current: 0 },
      { type: 'craft_deliver', targetId: 'deliver_fire_ward', targetName: '交付给沙漠游牧民', required: 1, current: 0 },
    ],
    rewards: { exp: 4000, gold: 320, choices: ['jewelry'], choiceQuality: 'rare' },
    prereqQuests: ['q_kill_fire_elementals'],
    level: 34,
    questArea: { col: 40, row: 30, radius: 15 },
    craftPhases: {
      materials: [
        { itemId: 'mat_water', name: '净化水囊', required: 3 },
        { itemId: 'mat_venom', name: '蝎毒', required: 3 },
      ],
      craftNpc: 'merchant_desert',
      deliverNpc: 'quest_nomad',
    },
    progressKey: 'data.quest.q_craft_fire_ward.progress',
  },
];
