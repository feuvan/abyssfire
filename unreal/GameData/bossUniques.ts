/**
 * Wave 2 Bespoke Boss Uniques: 6 signature legendaries with active 3A combat procs,
 * linked to their specific boss loot tables (first-kill guaranteed on Ch1 bosses,
 * repeatable drops on Labyrinth Wardens).
 *
 * Merged into unreal/Data/legendaries.json by export-data/src/tables/items.ts.
 */
import type { ItemAffix } from '@web/data/types';

export interface BossUniqueDef {
  id: string;
  baseId: string;
  name: string;
  nameEn: string;
  icon: string;
  procId: string;
  sourceBoss: string;
  dungeonExclusive: boolean;
  bossExclusive: boolean;
  fixedAffixes: ItemAffix[];
  specialEffect: string;
  specialEffectValue: number;
  specialEffectDescription: string;
}

export interface BossUniqueDropEntry {
  bossId: string;
  legendaryId: string;
  dropChance: number;
  guaranteedFirstKill: boolean;
  requiresCursed?: boolean;
  minFloor?: number;
}

export const BOSS_UNIQUES: readonly BossUniqueDef[] = [
  {
    id: 'leg_valdras_emberbrand',
    baseId: 'w_broad_sword',
    name: '瓦德拉斯的余烬烙刃',
    nameEn: "Valdras's Emberbrand",
    icon: 'icon_unique_valdras_emberbrand',
    procId: 'emberbrand_wave',
    sourceBoss: 'valdras',
    dungeonExclusive: false,
    bossExclusive: true,
    fixedAffixes: [
      { affixId: 'leg_valdras_eb_dmg', name: '余烬锋芒', stat: 'damage', value: 26 },
      { affixId: 'leg_valdras_eb_fire', name: '灼热烙印', stat: 'fireDamage', value: 18 },
      { affixId: 'leg_valdras_eb_str', name: '十字军之力', stat: 'str', value: 12 },
      { affixId: 'leg_valdras_eb_crit', name: '烈火斩击', stat: 'critRate', value: 8 },
    ],
    specialEffect: 'emberbrand_wave',
    specialEffectValue: 135,
    specialEffectDescription: '连击第3段与蓄力重击释放烈焰火浪，并留下燃烧地表',
  },
  {
    id: 'leg_valdras_oathshield',
    baseId: 'w_iron_shield',
    name: '瓦德拉斯的誓言之盾',
    nameEn: "Valdras's Oathshield",
    icon: 'icon_unique_valdras_oathshield',
    procId: 'oath_counter',
    sourceBoss: 'valdras',
    dungeonExclusive: false,
    bossExclusive: true,
    fixedAffixes: [
      { affixId: 'leg_valdras_os_def', name: '誓言铁壁', stat: 'defense', value: 24 },
      { affixId: 'leg_valdras_os_hp', name: '不灭军旗', stat: 'maxHp', value: 120 },
      { affixId: 'leg_valdras_os_vit', name: '铁血体魄', stat: 'vit', value: 14 },
      { affixId: 'leg_valdras_os_fres', name: '余烬庇护', stat: 'fireResist', value: 22 },
    ],
    specialEffect: 'oath_counter',
    specialEffectValue: 180,
    specialEffectDescription: '精准弹反与盾牌格挡触发誓言烙印火环，造成180%武器与防御之和的火焰伤害',
  },
  {
    id: 'leg_corpseherd_bell',
    baseId: 'w_arcane_staff',
    name: '尸牧婆的招魂铜铃',
    nameEn: "Corpseherd's Tollbell",
    icon: 'icon_unique_corpseherd_bell',
    procId: 'bell_toll_echo',
    sourceBoss: 'miniboss_corpseherd',
    dungeonExclusive: false,
    bossExclusive: true,
    fixedAffixes: [
      { affixId: 'leg_ch_bell_dmg', name: '裂隙回响', stat: 'damage', value: 22 },
      { affixId: 'leg_ch_bell_int', name: '亡语灵智', stat: 'int', value: 16 },
      { affixId: 'leg_ch_bell_spi', name: '引魂祷言', stat: 'spi', value: 12 },
      { affixId: 'leg_ch_bell_cdr', name: '余音绕梁', stat: 'cooldownReduction', value: 12 },
    ],
    specialEffect: 'bell_toll_echo',
    specialEffectValue: 120,
    specialEffectDescription: '暴击与处决敲响裂隙紫钟波（3.5格减速与奥术回响），并对感电目标触发过载',
  },
  {
    id: 'leg_pitwarden_spade',
    baseId: 'w_battle_axe',
    name: '掘坑官的断刃壕铲',
    nameEn: "Pitwarden's Trenchspade",
    icon: 'icon_unique_pitwarden_spade',
    procId: 'grave_cleave',
    sourceBoss: 'sub_pitwarden',
    dungeonExclusive: false,
    bossExclusive: true,
    fixedAffixes: [
      { affixId: 'leg_pw_spade_dmg', name: '掘墓重劈', stat: 'damage', value: 30 },
      { affixId: 'leg_pw_spade_str', name: '铁锹巨力', stat: 'str', value: 14 },
      { affixId: 'leg_pw_spade_cdmg', name: '碎骨崩裂', stat: 'critDamage', value: 35 },
      { affixId: 'leg_pw_spade_kb', name: '沉重震退', stat: 'knockback', value: 20 },
    ],
    specialEffect: 'grave_cleave',
    specialEffectValue: 150,
    specialEffectDescription: '击杀与处决引发墓穴裂隙爆发，造成范围物理重创并附加+50%破势',
  },
  {
    id: 'leg_warden_abyssbow',
    baseId: 'w_war_bow',
    name: '渊狱典狱官的裂隙长弓',
    nameEn: "Warden's Abyssbow",
    icon: 'icon_unique_warden_abyssbow',
    procId: 'abyss_volley',
    sourceBoss: 'labyrinth_warden',
    dungeonExclusive: true,
    bossExclusive: true,
    fixedAffixes: [
      { affixId: 'leg_wd_bow_dmg', name: '裂隙箭镞', stat: 'damage', value: 38 },
      { affixId: 'leg_wd_bow_dex', name: '虚空迅捷', stat: 'dex', value: 20 },
      { affixId: 'leg_wd_bow_crit', name: '精准狙杀', stat: 'critRate', value: 12 },
      { affixId: 'leg_wd_bow_aspd', name: '连珠箭雨', stat: 'attackSpeed', value: 14 },
    ],
    specialEffect: 'abyss_volley',
    specialEffectValue: 95,
    specialEffectDescription: '渊闪或连击第3段齐射3支穿透裂隙箭矢',
  },
  {
    id: 'leg_warden_ashring',
    baseId: 'j_gold_ring',
    name: '诅咒典狱官的烬凰指环',
    nameEn: "Warden's Ash-Phoenix Band",
    icon: 'icon_unique_warden_ashring',
    procId: 'ash_phoenix_pulse',
    sourceBoss: 'labyrinth_cursed_warden',
    dungeonExclusive: true,
    bossExclusive: true,
    fixedAffixes: [
      { affixId: 'leg_wd_ring_all', name: '烬凰赐福', stat: 'allStats', value: 10 },
      { affixId: 'leg_wd_ring_hp', name: '涅槃余火', stat: 'maxHpPercent', value: 14 },
      { affixId: 'leg_wd_ring_dmg', name: '烈焰冠冕', stat: 'damagePercent', value: 15 },
      { affixId: 'leg_wd_ring_mf', name: '渊火寻珍', stat: 'magicFind', value: 35 },
    ],
    specialEffect: 'ash_phoenix_pulse',
    specialEffectValue: 25,
    specialEffectDescription: '开启觉醒或抵挡致命一击时爆发金烬凤凰冲击，恢复25%最大生命并重置翻滚冷却',
  },
  {
    id: 'leg_volgan_moonfang',
    baseId: 'w_battle_axe',
    name: '沃尔甘的蚀月断链斧',
    nameEn: "Volgan's Eclipse Moonfang",
    icon: 'icon_unique_volgan_moonfang',
    procId: 'eclipse_howl',
    sourceBoss: 'volgan',
    dungeonExclusive: false,
    bossExclusive: true,
    fixedAffixes: [
      { affixId: 'leg_volgan_mf_dmg', name: '噬月裂锋', stat: 'damage', value: 42 },
      { affixId: 'leg_volgan_mf_str', name: '断链兽力', stat: 'str', value: 18 },
      { affixId: 'leg_volgan_mf_aspd', name: '月蚀狂奔', stat: 'attackSpeed', value: 12 },
      { affixId: 'leg_volgan_mf_crit', name: '狼牙撕裂', stat: 'critRate', value: 10 },
    ],
    specialEffect: 'eclipse_howl',
    specialEffectValue: 145,
    specialEffectDescription: '处决或命中蓄力重击释放蚀月黯银新星（奥术范围伤害），并获得+25%攻速与移速持续5秒',
  },
  {
    id: 'leg_cantor_lantern',
    baseId: 'w_arcane_staff',
    name: '绳林领唱的黯钟提灯杖',
    nameEn: "Cantor's Choir Lantern",
    icon: 'icon_unique_cantor_lantern',
    procId: 'cantor_choir_ring',
    sourceBoss: 'miniboss_cantor',
    dungeonExclusive: false,
    bossExclusive: true,
    fixedAffixes: [
      { affixId: 'leg_cantor_lt_dmg', name: '黯灯余辉', stat: 'damage', value: 36 },
      { affixId: 'leg_cantor_lt_int', name: '绳林领唱', stat: 'int', value: 20 },
      { affixId: 'leg_cantor_lt_spi', name: '止声颂祷', stat: 'spi', value: 15 },
      { affixId: 'leg_cantor_lt_cdr', name: '回响钟环', stat: 'cooldownReduction', value: 14 },
    ],
    specialEffect: 'cantor_choir_ring',
    specialEffectValue: 130,
    specialEffectDescription: '精准弹反或连击第3段投射绳林合唱光环，造成奥术暗影伤害并施加冰缓减速',
  },
];

export const BOSS_UNIQUE_DROPS: readonly BossUniqueDropEntry[] = [
  { bossId: 'valdras', legendaryId: 'leg_valdras_emberbrand', dropChance: 0.35, guaranteedFirstKill: true },
  { bossId: 'valdras', legendaryId: 'leg_valdras_oathshield', dropChance: 0.35, guaranteedFirstKill: true },
  { bossId: 'miniboss_corpseherd', legendaryId: 'leg_corpseherd_bell', dropChance: 0.40, guaranteedFirstKill: true },
  { bossId: 'sub_pitwarden', legendaryId: 'leg_pitwarden_spade', dropChance: 0.40, guaranteedFirstKill: true },
  { bossId: 'labyrinth_warden', legendaryId: 'leg_warden_abyssbow', dropChance: 0.45, guaranteedFirstKill: false, minFloor: 3 },
  { bossId: 'labyrinth_cursed_warden', legendaryId: 'leg_warden_ashring', dropChance: 0.50, guaranteedFirstKill: false, requiresCursed: true, minFloor: 3 },
  { bossId: 'volgan', legendaryId: 'leg_volgan_moonfang', dropChance: 0.40, guaranteedFirstKill: true },
  { bossId: 'miniboss_cantor', legendaryId: 'leg_cantor_lantern', dropChance: 0.45, guaranteedFirstKill: true },
];
