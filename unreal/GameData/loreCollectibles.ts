/**
 * Lore collectibles — interactable objects placed throughout zones.
 * Each zone has ≥3 lore objects with distinct visuals and Chinese lore text (≥50 chars).
 * At least half are placed in non-obvious exploration-rewarding locations.
 */

export interface LoreEntry {
  id: string;
  /** Zone map ID. */
  zone: string;
  /** Display name (Chinese). */
  name: string;
  /** Lore text shown on interaction (Chinese, ≥50 chars). */
  text: string;
  /** Tile position. */
  col: number;
  row: number;
  /**
   * Visual sprite type for procedural generation. `echo` (dark remake, chapter1.md §12): a translucent shade frozen in
   * its last pose (UE U1 draws it; until then the prop falls back like any unmapped art id).
   */
  spriteType: 'ancient_tablet' | 'old_scroll' | 'crystal_shard' | 'carved_stone' | 'torn_journal' | 'rune_pillar' | 'echo';
  /** Whether this is in a non-obvious / hidden location. */
  hidden: boolean;
}

// ─── Zone 1: 赤幡原 / The Red Field (dark remake, Docs/dark-remake/chapter1.md §12) ─────────────────
// lore_rf_01..04 keep the four web positions (generator landmarks, margin 2); the three echoes are new landmarks, part
// of the one golden re-baseline (DR4). Text is aftermath, never atrocity (story bible); the catechism quotes Ignaroth's
// own motive.
const emeraldPlainsLore: LoreEntry[] = [
  {
    id: 'lore_rf_01',
    zone: 'emerald_plains',
    name: '元帅的最后军令',
    text: '全军死守赤幡原。退一步者，以叛论处，就地正法。——瓦德拉斯',
    col: 45,
    row: 35,
    // An order nailed to a post; Wave 1 keeps the tablet look.
    spriteType: 'ancient_tablet',
    hidden: false,
  },
  {
    id: 'lore_rf_02',
    zone: 'emerald_plains',
    name: '逃兵的日记',
    text: '开战前三天，元帅让我们挖坑。很多坑。我问给谁挖。军士说：给不肯死守的人。',
    col: 105,
    row: 15,
    spriteType: 'torn_journal',
    hidden: true,
  },
  {
    id: 'lore_rf_03',
    zone: 'emerald_plains',
    name: '封印碎片',
    text: '一块温热的石片，像刚被人握过。纹路和你掌心的烙印一模一样。',
    col: 15,
    row: 108,
    spriteType: 'crystal_shard',
    hidden: true,
  },
  {
    id: 'lore_rf_04',
    zone: 'emerald_plains',
    name: '教会问答石',
    text: '问：圣火为何必须守？答：因世界会冷，人会被忘。',
    col: 85,
    row: 80,
    spriteType: 'carved_stone',
    hidden: false,
  },
  {
    id: 'lore_rf_echo_01',
    zone: 'emerald_plains',
    name: '第七个人',
    text: '一个提灯的影子跪在壕沟边，灯已经灭了：“告诉瑟琳……灯是我弄丢的。”',
    col: 29,
    row: 15,
    spriteType: 'echo',
    hidden: false,
  },
  {
    id: 'lore_rf_echo_02',
    zone: 'emerald_plains',
    name: '桥那边',
    text: '烧断的桥头坐着一家人的影子：“桥着火了。我们就在这边等……等她回来。”',
    col: 38,
    row: 47,
    spriteType: 'echo',
    hidden: false,
  },
  {
    id: 'lore_rf_echo_03',
    zone: 'emerald_plains',
    name: '石台边',
    text: '一个跪着的影子，双手还被反绑：“我只是想回家种地。”',
    col: 20,
    row: 92,
    spriteType: 'echo',
    hidden: false,
  },
];

// ─── Zone 2: Twilight Forest (暮色森林) ────────────────────────────────
const twilightForestLore: LoreEntry[] = [
  {
    id: 'lore_tf_01',
    zone: 'twilight_forest',
    name: '树灵遗刻',
    text: '这棵古树的树皮上刻着树灵族的文字："暮色森林的永夜并非自然现象。数百年前，一位强大的巫师为了追求永生，将自己与森林的生命之树融为一体，却意外释放了黑暗能量，让整片森林永坠暮光。"',
    col: 50,
    row: 65,
    spriteType: 'carved_stone',
    hidden: false,
  },
  {
    id: 'lore_tf_02',
    zone: 'twilight_forest',
    name: '符文石柱',
    text: '一根覆满苔藓的符文石柱，散发着幽暗的光芒。石柱上的符文记载："封印暗影的关键在于森林深处的三座祭坛。当三座祭坛同时点亮时，黑暗将被驱散，森林将重现光明。"然而祭坛的位置已被刻意抹去。',
    col: 109,
    row: 24,
    spriteType: 'rune_pillar',
    hidden: true,
  },
  {
    id: 'lore_tf_03',
    zone: 'twilight_forest',
    name: '亡灵手札',
    text: '一本被黑暗能量侵蚀的手札："我是最后一个目睹森林变化的人类。暗影织者并非天生的恶物——她曾是守护森林的精灵，被黑暗力量腐化后变成了如今的模样。也许，净化她才是拯救森林的真正方法。"',
    // 4A dry run (chapter2.md §12, §14, DECISIONS DR19): moved from (25,105) into the Dark Lantern's camp (a generator
    // landmark). The spec's (96,58) is open camp ground on the raw grid but under the camp's corner torch / barrel on the
    // built one (W11 blockers); (97,59) is the nearest tile a hero can stand on.
    col: 97,
    row: 59,
    spriteType: 'old_scroll',
    hidden: true,
  },
  {
    id: 'lore_tf_04',
    zone: 'twilight_forest',
    name: '月光碎片',
    text: '一块在暮色中散发着银白光芒的碎片。传说这是远古月亮女神留下的遗物，能够驱散黑暗。碎片表面映射出森林曾经的模样——阳光穿透茂密的树叶，鸟儿在枝头歌唱，一片生机盎然。',
    col: 80,
    row: 89,
    spriteType: 'crystal_shard',
    hidden: false,
  },
  // The Hanging Wood's three echoes (chapter2.md §12): new landmarks of the zone's one golden re-baseline (4A dry run,
  // DECISIONS DR19). Name and text are the strings of i18n/ch2World.ts. Their spriteType 'echo' is withheld until the art
  // lane authors their MI_AF_Echo figures (Art/Export/manifest.json; PresentationTests' echo-look test requires figures
  // for every echo lore): until then they are plain carved stones. spriteType is not a generator input, so the flip is
  // golden-neutral.
  {
    id: 'lore_hw_echo_01',
    zone: 'twilight_forest',
    name: '她指的那棵树',
    text: '一个双手被反绑的影子仰着头：“他们问我拜的是哪棵树。我指给他们看了。”',
    col: 27,
    row: 9,
    spriteType: 'carved_stone',
    hidden: false,
  },
  {
    id: 'lore_hw_echo_02',
    zone: 'twilight_forest',
    name: '举灯的人',
    text: '一个影子把灯举到一张不在那儿的脸前：“灯照着，就不算黑。灯照着，就不算错。”',
    col: 57,
    row: 28,
    spriteType: 'carved_stone',
    hidden: false,
  },
  {
    id: 'lore_hw_echo_03',
    zone: 'twilight_forest',
    name: '别吃',
    text: '一个跪着的影子，一只手平伸着，停在狼头的高度：“别吃，沃尔甘。……别吃。”',
    col: 76,
    row: 84,
    spriteType: 'carved_stone',
    hidden: false,
  },
];

// ─── Zone 3: Anvil Mountains (铁砧山脉) ────────────────────────────────
const anvilMountainsLore: LoreEntry[] = [
  {
    id: 'lore_am_01',
    zone: 'anvil_mountains',
    name: '矮人铭文',
    text: '这块金属板上刻着精密的矮人铭文："铁砧山脉第七层的大熔炉中，矮人王布鲁恩铸造了传说中的命运之锤。那把锤子据说能够锻造出世间万物，甚至可以重塑灵脉的断裂之处。然而大灾变后，命运之锤就此失踪。"',
    col: 45,
    row: 30,
    spriteType: 'ancient_tablet',
    hidden: false,
  },
  {
    id: 'lore_am_02',
    zone: 'anvil_mountains',
    name: '锻造日志',
    text: '一本矮人锻造大师的日志："第三百二十一日。铁甲守卫的核心已经完成，但我发现一个致命的缺陷——守卫只会执行最后一道命令，无法区分敌友。如果建造者陨落，守卫将永远执行最后的指令……攻击一切。"',
    col: 100,
    row: 40,
    spriteType: 'torn_journal',
    hidden: true,
  },
  {
    id: 'lore_am_03',
    zone: 'anvil_mountains',
    name: '宝石原矿',
    text: '一块蕴含着多种宝石的原矿石。矮人族相信，宝石是大地的眼泪，每一颗都封印着远古的记忆。这块原矿中似乎封存着铁砧山脉建城的画面——数千矮人齐心协力，在山腹中开凿出宏伟的地下都市。',
    col: 20,
    row: 110,
    spriteType: 'crystal_shard',
    hidden: true,
  },
  {
    id: 'lore_am_04',
    zone: 'anvil_mountains',
    name: '石像碑记',
    text: '一尊倒塌的矮人战士石像旁的碑文："献给铁砧山脉最后的守护者们。当石像鬼占据山脉上层时，是他们用生命为平民争取了撤退的时间。愿铁锤与铁砧永远铭记他们的牺牲。——幸存者联盟立"',
    col: 75,
    row: 15,
    spriteType: 'carved_stone',
    hidden: false,
  },
];

// ─── Zone 4: Scorching Desert (灼热沙漠) ──────────────────────────────
const scorchingDesertLore: LoreEntry[] = [
  {
    id: 'lore_sd_01',
    zone: 'scorching_desert',
    name: '沙漠壁画',
    text: '一面被风沙半掩的古老壁画。画面描绘了一个繁荣的沙漠王国——高耸的尖塔、流淌的绿洲、身着华服的贵族。壁画的最后一幅显示大地裂开，火焰从裂缝中喷涌而出，整个王国在一夜之间化为废墟。',
    col: 50,
    row: 25,
    spriteType: 'ancient_tablet',
    hidden: false,
  },
  {
    id: 'lore_sd_02',
    zone: 'scorching_desert',
    name: '祭司卷轴',
    text: '一卷勉强保存完好的羊皮卷轴："火焰裂隙并非天灾，而是人祸。沙漠王国的大祭司为了获得永恒的力量，打破了封印深渊的第四道结界。裂隙从此将地狱之火引入人间，王国灭亡，大祭司则堕落为不死的亡灵。"',
    col: 108,
    row: 60,
    spriteType: 'old_scroll',
    hidden: true,
  },
  {
    id: 'lore_sd_03',
    zone: 'scorching_desert',
    name: '凤凰羽化石',
    text: '一块罕见的凤凰羽化石，至今仍散发着灼热的温度。传说凤凰是火焰裂隙中诞生的神兽，它们既是毁灭的化身，也是重生的象征。沙漠游牧民相信，只要有凤凰存在，这片沙漠就还有希望重现生机。',
    col: 15,
    row: 100,
    spriteType: 'crystal_shard',
    hidden: true,
  },
  {
    id: 'lore_sd_04',
    zone: 'scorching_desert',
    name: '绿洲遗迹碑',
    text: '一座矗立在干涸绿洲边的石碑："此处曾是沙漠王国的皇家花园。清泉从地下涌出，养育了万物。当火焰裂隙撕裂大地后，地下水脉被烧干，花园化为一片焦土。——游牧民历史学者记"',
    col: 90,
    row: 105,
    spriteType: 'carved_stone',
    hidden: false,
  },
];

// ─── Zone 5: Abyss Rift (深渊裂隙) ────────────────────────────────────
const abyssRiftLore: LoreEntry[] = [
  {
    id: 'lore_ar_01',
    zone: 'abyss_rift',
    name: '深渊碑文',
    text: '一块被暗紫色能量包裹的石碑："深渊裂隙是连接人间与虚空的通道。远古时代，五位贤者联手设置了五道封印，将深渊之门紧紧关闭。然而，随着岁月流逝和各地灾变，封印已经接连破碎，如今只剩最后一道。"',
    col: 60,
    row: 30,
    spriteType: 'rune_pillar',
    hidden: false,
  },
  {
    id: 'lore_ar_02',
    zone: 'abyss_rift',
    name: '堕落者遗书',
    text: '一封被虚空能量侵蚀的遗书："我是第五位守护者的后裔。我们世代守护着最后的封印，但虚空的腐蚀太过强大。我的同伴一个个堕落成为恶魔的仆从。如果你看到这封信……请替我完成使命，封印深渊之门。——最后的守护者"',
    col: 100,
    row: 25,
    spriteType: 'old_scroll',
    hidden: true,
  },
  {
    id: 'lore_ar_03',
    zone: 'abyss_rift',
    name: '虚空结晶',
    text: '一块散发着不祥紫光的结晶体。触碰它时，你的脑海中闪过破碎的画面：虚空中的魔王注视着人间，无数恶魔在黑暗中等待召唤。结晶似乎在警告你——深渊裂隙的另一端，有着远超想象的恐怖力量。',
    col: 30,
    row: 100,
    spriteType: 'crystal_shard',
    hidden: true,
  },
  {
    id: 'lore_ar_04',
    zone: 'abyss_rift',
    name: '封印残阵',
    text: '一个残破的魔法阵，仍然闪烁着微弱的光芒。这是远古贤者设置的五道封印之一。阵法的中心刻着铭文："以我之血为锁，以我之魂为钥。唯有五阵齐亮，深渊之门方可永封。"阵法已经破碎大半，修复之路遥遥无期。',
    col: 75,
    row: 80,
    spriteType: 'rune_pillar',
    hidden: false,
  },
  {
    id: 'lore_ar_05',
    zone: 'abyss_rift',
    name: '恶魔契约石板',
    text: '一块刻满恶魔文字的石板。虽然大部分无法辨认，但其中一段被翻译过的文字清晰可见："与深渊签订契约者，将获得无尽的力量，代价是灵魂的永恒沉沦。虚空先驱是第一个接受契约的人间生灵，也是魔王最忠实的仆从。"',
    col: 15,
    row: 65,
    spriteType: 'ancient_tablet',
    hidden: true,
  },
];

/** All lore entries indexed by zone. */
export const LoreByZone: Record<string, LoreEntry[]> = {
  emerald_plains: emeraldPlainsLore,
  twilight_forest: twilightForestLore,
  anvil_mountains: anvilMountainsLore,
  scorching_desert: scorchingDesertLore,
  abyss_rift: abyssRiftLore,
};

/** All lore entries as a flat array. */
export const AllLoreEntries: LoreEntry[] = [
  ...emeraldPlainsLore,
  ...twilightForestLore,
  ...anvilMountainsLore,
  ...scorchingDesertLore,
  ...abyssRiftLore,
];

/** Get total lore count per zone. */
export function getLoreCountByZone(zone: string): number {
  return (LoreByZone[zone] ?? []).length;
}
