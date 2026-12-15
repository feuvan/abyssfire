/**
 * Chapter configuration the exporter used to hard-code (implementation-plan.md §2.1 / §2.3): which monster is the
 * chapter's story boss (DECISIONS M7), which quest completes the chapter, the game's final boss and the sealed gate
 * (DECISIONS W7). The exporter checks every id against the exported content, so a stale value fails the export.
 *
 * Phase 0 kept today's (web) values; the content switch (C1) points them at the remake's ids: 1B part 1 (world data)
 * made Lord-Marshal Valdras the story boss (Docs/dark-remake/chapter1.md §11), 1B part 2 (narrative) the quests and the
 * finale: M4 `q_rf_marshal` kills him, M5 `q_rf_last_toll` completes the chapter and plays `cs_rf_finale`.
 *
 * Phase 4 (DECISIONS DR18 [R1]): the single story boss / chapter quest became the `chapters` table (one row per chapter
 * zone) and the single sealed gate the `sealedGates` table with an optional `openWhen`.
 */
import type { RemakeCondition } from './types';

/**
 * DECISIONS DR18 [R1] (chapter2.md §20): one row of the chapter table. The row of the hero's zone (a sub-dungeon reads
 * its parent zone's row) drives M7, the boss wind-up floor, the Q4 questArea fix and the UE dawn rule.
 */
export interface ChapterRow {
  /** The chapter's zone (a zone proper). */
  readonly zone: string;
  /** DECISIONS M7: spawns once per zone visit and not after `notAfterQuestTurnIn` (the quest that kills it). */
  readonly storyBoss: { readonly monsterId: string; readonly notAfterQuestTurnIn: string };
  /** The quest whose turn-in completes the chapter; its `quest_turned_in` trigger plays `chapterFinaleCutscene`. */
  readonly chapterCompleteQuest: string;
  readonly chapterFinaleCutscene: string;
  /**
   * The world flag the UE dawn mood waits for (`<theme>_dawn`). Unset: the closing quest's own flags, else its turn-in
   * (AbyssWorldStateRules::ChapterRowDawn).
   */
  readonly dawnFlag?: string;
}

/**
 * DECISIONS W7 as amended by DR18 [R1]: an exit to `exitTo` stays sealed (it shows `messageKey`) until `openWhen` holds
 * (a K6 condition on world flags and quest states); no `openWhen` = sealed for good. The gate no longer reads
 * `milestone1`, which only hides the Ember Tower.
 */
export interface SealedGateRow {
  readonly exitTo: string;
  readonly messageKey: string;
  readonly openWhen?: RemakeCondition;
}

export interface ChapterConfig {
  /** DR18 [R1]: the chapter table; row 0 is Chapter 1. */
  readonly chapters: readonly ChapterRow[];
  /** The game's final boss (story.json / monster_ai.json `finalBoss`). Unset: the web StoryDirector's FINAL_BOSS. */
  readonly finalBoss?: string;
  /** DECISIONS W7 / DR18: the sealed gates and the toasts they show. */
  readonly sealedGates: readonly SealedGateRow[];
  /**
   * DECISIONS DR3 (saves): beats whose id the remake kept but whose content it rewrote. A save older than `version`
   * (its `contentVersion`) forgets them on load, so they play again (story.json `contentUpgrade`; the core's
   * ApplyContentVersion). `version` is the save content version that brought the rewrite (2: the dark remake).
   */
  readonly contentUpgrade?: { readonly version: number; readonly replayBeats: readonly string[] };
}

export const CHAPTER_CONFIG: ChapterConfig = {
  chapters: [
    // Chapter 1, the Red Field (chapter1.md): M4 kills Valdras, M5 completes the chapter and sets the dawn flag.
    {
      zone: 'emerald_plains',
      storyBoss: { monsterId: 'valdras', notAfterQuestTurnIn: 'q_rf_marshal' },
      chapterCompleteQuest: 'q_rf_last_toll',
      chapterFinaleCutscene: 'cs_rf_finale',
      dawnFlag: 'rf_chapter_dawn',
    },
    // Chapter 2, the Hanging Wood (chapter2.md): M4 kills Volgan, M5 cleanses the Root Barrow and sets hw_chapter_dawn.
    {
      zone: 'twilight_forest',
      storyBoss: { monsterId: 'volgan', notAfterQuestTurnIn: 'q_kill_werewolf_alpha' },
      chapterCompleteQuest: 'q_seal_dark_source',
      chapterFinaleCutscene: 'cs_tf_finale',
      dawnFlag: 'hw_chapter_dawn',
    },
    // Chapter 3, Anvil Mountains (M5 parity): kills Mountain Troll & relights the Anvil Seal.
    {
      zone: 'anvil_mountains',
      storyBoss: { monsterId: 'mountain_troll', notAfterQuestTurnIn: 'q_kill_stone_guardian' },
      chapterCompleteQuest: 'q_kill_stone_guardian',
      chapterFinaleCutscene: 'cs_am_finale',
      dawnFlag: 'am_chapter_dawn',
    },
    // Chapter 4, Scorching Desert (The Salt Pyre): frees Helia & relights the Sun Seal.
    {
      zone: 'scorching_desert',
      storyBoss: { monsterId: 'phoenix', notAfterQuestTurnIn: 'q_seal_fire_rift' },
      chapterCompleteQuest: 'q_seal_fire_rift',
      chapterFinaleCutscene: 'cs_sd_finale',
      dawnFlag: 'sd_chapter_dawn',
    },
    // Chapter 5, Abyss Rift (The Open Wound): returns the Heartflame & ends Ignaroth's thousand-year cage.
    {
      zone: 'abyss_rift',
      storyBoss: { monsterId: 'demon_lord', notAfterQuestTurnIn: 'q_kill_abyss_lord' },
      chapterCompleteQuest: 'q_kill_abyss_lord',
      chapterFinaleCutscene: 'cs_ar_finale',
      dawnFlag: 'ar_chapter_dawn',
    },
  ],
  finalBoss: 'demon_lord',
  // Full 5-act campaign progression gates: each chapter opens on the previous act's dawn flag.
  sealedGates: [
    { exitTo: 'twilight_forest', messageKey: 'zone.exit.sealedChapter2', openWhen: { flag: 'rf_chapter_dawn' } },
    { exitTo: 'anvil_mountains', messageKey: 'zone.exit.sealedChapter3', openWhen: { flag: 'hw_chapter_dawn' } },
    { exitTo: 'scorching_desert', messageKey: 'zone.exit.sealedChapter4', openWhen: { flag: 'am_chapter_dawn' } },
    { exitTo: 'abyss_rift', messageKey: 'zone.exit.sealedChapter5', openWhen: { flag: 'sd_chapter_dawn' } },
  ],
  // The remade prologue (six slides) and the Red Field's chapter card keep their web beat ids.
  contentUpgrade: { version: 2, replayBeats: ['prologue', 'chapter_emerald_plains'] },
};
