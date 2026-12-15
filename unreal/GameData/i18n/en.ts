/**
 * Remake strings, en. Same keys as ./zh-CN.ts (the export fails otherwise); see that file for the merge rules.
 */
import { CH1_NPC_STRINGS } from './ch1Npcs';
import { CH1_QUEST_STRINGS } from './ch1Quests';
import { CH1_STORY_STRINGS } from './ch1Story';
import { CH1_WORLD_STRINGS, localeColumn } from './ch1World';
import { CH2_NPC_STRINGS } from './ch2Npcs';
import { CH2_QUEST_STRINGS } from './ch2Quests';
import { CH2_STORY_STRINGS } from './ch2Story';
import { CH2_WORLD_STRINGS } from './ch2World';
import { CH3_DARK_STRINGS } from './ch3Dark';
import { CH4_DARK_STRINGS } from './ch4Dark';
import { CH5_DARK_STRINGS } from './ch5Dark';
import { COMBAT_3A_STRINGS } from './combat3aStrings';
import { WAVE2_STRINGS } from './wave2Strings';
import { WAVE3_STRINGS } from './wave3Strings';
import { IMMERSIVE_STRINGS } from './immersiveStrings';

const en: Readonly<Record<string, string>> = {
  ...localeColumn(CH1_WORLD_STRINGS, 1),
  ...localeColumn(CH1_QUEST_STRINGS, 1),
  ...localeColumn(CH1_NPC_STRINGS, 1),
  ...localeColumn(CH1_STORY_STRINGS, 1),
  ...localeColumn(CH2_WORLD_STRINGS, 1),
  ...localeColumn(CH2_QUEST_STRINGS, 1),
  ...localeColumn(CH2_NPC_STRINGS, 1),
  ...localeColumn(CH2_STORY_STRINGS, 1),
  ...localeColumn(CH3_DARK_STRINGS, 1),
  ...localeColumn(CH4_DARK_STRINGS, 1),
  ...localeColumn(CH5_DARK_STRINGS, 1),
  ...localeColumn(COMBAT_3A_STRINGS, 1),
  ...localeColumn(WAVE2_STRINGS, 1),
  ...localeColumn(WAVE3_STRINGS, 1),
  ...localeColumn(IMMERSIVE_STRINGS, 1),
};

export default en;
