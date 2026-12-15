/**
 * K7 helpers shared by the tables (implementation-plan.md §3 K7; MapData.h SubDungeonDef, QuestData.h
 * QuestObjectiveDef): the sub-dungeons as the remake types them, which of them are hand-authored (the ones the core
 * enters), and the world flags a quest sets by cleansing one (a `clear_area` objective sets its sub-dungeon's
 * `cleansedFlag` while the quest is open - WorldState.cpp WsCleanses).
 */
import { AllSubDungeons } from '../../../../src/data/subDungeons';
import type { SubDungeonMapData } from '../../../GameData/types';
import { CHAPTER_CONFIG, type ChapterRow } from '../../../GameData/config';

export const subDungeons = (): Readonly<Record<string, SubDungeonMapData>> =>
  AllSubDungeons as unknown as Record<string, SubDungeonMapData>;

/** A sub-dungeon with `tiles` is hand-authored: the zone the hero enters (SubDungeonDef::hasMap). */
export const isHandAuthored = (sd: SubDungeonMapData | undefined): boolean => !!sd && sd.tiles !== undefined;

type ObjectiveLike = { type: string; targetId: string };

/** The world flags `q` sets by cleansing (its clear_area objectives' sub-dungeons' cleansedFlag). */
export function cleanseFlagsOf(q: { objectives: readonly ObjectiveLike[] }): string[] {
  const all = subDungeons();
  return q.objectives.filter(o => o.type === 'clear_area').map(o => all[o.targetId]?.cleansedFlag)
    .filter((f): f is string => typeof f === 'string' && f !== '');
}

/** Every world flag some quest sets: by `setsFlags` on its turn-in (K6), `rewards.choiceFlags` (M4), or by cleansing (K7). */
export function flagsSetByQuests(quests: readonly { setsFlags?: string[]; rewards?: { choiceFlags?: string[] }; objectives: readonly ObjectiveLike[] }[]): Set<string> {
  return new Set(quests.flatMap(q => [
    ...(q.setsFlags ?? []),
    ...(q.rewards?.choiceFlags ?? []).filter(f => f !== ''),
    ...cleanseFlagsOf(q),
  ]));
}

/**
 * DECISIONS DR18 [R1] (DataStore::FindChapter): the chapter row of a zone; a sub-dungeon reads its parent zone's row.
 * undefined: the zone belongs to no chapter.
 */
export function chapterOfZone(zoneId: string): ChapterRow | undefined {
  const own = CHAPTER_CONFIG.chapters.find(r => r.zone === zoneId);
  if (own) return own;
  const parent = (subDungeons()[zoneId] as { parentZone?: string } | undefined)?.parentZone;
  return parent ? CHAPTER_CONFIG.chapters.find(r => r.zone === parent) : undefined;
}

/** The story boss of the zone's chapter row ('' = none). */
export const storyBossOfZone = (zoneId: string): string => chapterOfZone(zoneId)?.storyBoss.monsterId ?? '';
