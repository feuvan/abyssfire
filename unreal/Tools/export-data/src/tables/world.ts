/**
 * World tables: npcs, dialogue_trees, shops, lore, achievements, random_events, zone_moods,
 * world_constants, homestead, abyss_run, render_quality.
 */
import { NPCDefinitions } from '../../../../../src/data/npcs';
import { DialogueTrees } from '../../../../../src/data/dialogueTrees';
import { MiniBossDialogues } from '../../../../../src/data/miniBosses';
import { LoreByZone, AllLoreEntries } from '../../../../../src/data/loreCollectibles';
import * as AchievementMod from '../../../../../src/systems/AchievementSystem';
import { DEFAULT_RANDOM_EVENT_CONFIG, RANDOM_EVENT_DEFS, ZONE_EVENT_DATA } from '../../../../../src/systems/RandomEventSystem';
import { ZONE_MOODS, ZONE_PALETTES } from '../../../../../src/graphics/ZonePalette';
import * as WeatherMod from '../../../../../src/systems/WeatherSystem';
import * as LightingMod from '../../../../../src/systems/LightingSystem';
import { CAMP_THEMES } from '../../../../../src/data/camp-themes';
import * as ZoneSceneMod from '../../../../../src/scenes/ZoneScene';
import { ZONE_CAMERA_ZOOM } from '../../../../../src/scenes/ZoneScene';
import * as Homestead from '../../../../../src/data/homestead';
import * as EmberTowerMod from '../../../../../src/systems/EmberTower';
import { BOONS, BOON_RARITY_WEIGHT, CURSES, FLOOR_THEMES, TIER_BASE_LEVEL, TIER_LEVEL_STEP } from '../../../../../src/data/abyssRun';
import * as RenderQualityMod from '../../../../../src/rendering/RenderQuality';
import { GAME_WIDTH, GAME_HEIGHT, TILE_WIDTH, TILE_HEIGHT } from '../../../../../src/config';
import { getItemBase } from '../../../../../src/data/items/bases';
import { AllMaps } from '../../../../../src/data/maps';
import type { DialogueTree } from '../../../../../src/data/types';
import { CHAPTER_CONFIG } from '../../../../GameData/config';
import { EPIC_RENDER_QUALITY } from '../../../../GameData/combat3a';
import { LABYRINTH_2_CONFIG } from '../../../../GameData/labyrinth2';
import { BREACH_INCURSION_CONFIG } from '../../../../GameData/breach3';
import { assert, assertSource, plain, type TableResult } from '../util';
import { noteConfig, overrideById, overrideEntries, requireTableFeature, withholdRemakeFields } from '../remake';
import { AllQuests } from '../../../../../src/data/quests/all_quests';
import { cleanseFlagsOf, flagsSetByQuests, storyBossOfZone, subDungeons } from '../subdungeons';
import { MonstersByZone, getMonsterDef } from '../../../../../src/data/monsters';

const ZS = 'src/scenes/ZoneScene.ts';
const exp = <T>(mod: unknown, name: string): T => {
  const v = (mod as Record<string, unknown>)[`__expose_${name}`];
  assert(v !== undefined, `exposed binding ${name} missing`);
  return v as T;
};

/**
 * Wares the port does not sell (dropped from shops.json and npcs.json shopItems; listed in shops.json port.removedWares):
 * I4 removes the town-portal scroll (the portal is free); I2: every item drops identified, so no ID scrolls in
 * milestone 1. The item bases stay in item_bases.json (old data / later milestones).
 */
const REMOVED_WARES: Record<string, string> = { c_tp_scroll: 'I4', c_id_scroll: 'I2' };

/**
 * FIX loot Q12 (loot-items-inventory.md 12.7 / 19; world-map-nav.md 13 wandering_merchant): the event's merchantItems
 * are not item bases (`iron_sword`, `hp_potion`, ...), so the web opened an empty shop. The port maps every listed id to
 * a real base of that zone's tier (maps.json levelRange); priceMultiplier stays unused (W10 parity).
 */
const WANDERING_MERCHANT_IDS: Record<string, Record<string, string>> = {
  emerald_plains: { iron_sword: 'w_short_sword', leather_armor: 'a_leather_armor', hp_potion: 'c_hp_potion_s', mp_potion: 'c_mp_potion_s' },
  twilight_forest: { steel_sword: 'w_broad_sword', chain_armor: 'a_chain_mail', hp_potion: 'c_hp_potion_m', mp_potion: 'c_mp_potion_m' },
  anvil_mountains: { mithril_sword: 'w_claymore', plate_armor: 'a_plate_armor', hp_potion: 'c_hp_potion_m', mp_potion: 'c_mp_potion_m' },
  scorching_desert: { desert_blade: 'w_flamberge', desert_armor: 'a_dragon_armor', hp_potion: 'c_hp_potion_l', mp_potion: 'c_mp_potion_m' },
  abyss_rift: { abyssal_blade: 'w_demon_blade', demon_armor: 'a_demon_armor', hp_potion: 'c_hp_potion_l', mp_potion: 'c_mp_potion_m' },
};

// ── K6 NPC lines and visibility (LoadQuests.cpp ReadWorldCondition / LoadNpcsFile; world/WorldState.cpp) ──

const QUEST_GATES = ['notStarted', 'active', 'completed', 'open', 'turnedIn', 'notTurnedIn'];
type Leaf = { kind: 'flag' | 'notFlag' | 'quest'; id: string; state?: string };
type Condition = { all: Leaf[]; any: Leaf[] };

/** A condition's shape (the loader's rules): known keys, at least one, `state` with `quest`, `any` leaves of one kind. */
export function readCondition(c: unknown, where: string): Condition {
  assert(c && typeof c === 'object' && !Array.isArray(c), `${where}: expected a condition object`);
  const o = c as Record<string, unknown>;
  const leafOf = (n: Record<string, unknown>, at: string, known: string[]): Leaf[] => {
    for (const k of Object.keys(n)) assert(known.includes(k), `${at}: unknown condition field '${k}'`);
    assert(!('state' in n) || 'quest' in n, `${at}.state: state without a quest`);
    const out: Leaf[] = [];
    for (const kind of ['flag', 'notFlag', 'quest'] as const) {
      if (!(kind in n)) continue;
      assert(typeof n[kind] === 'string' && n[kind] !== '', `${at}.${kind}: an empty id`);
      if (kind === 'quest') {
        assert(typeof n.state === 'string' && QUEST_GATES.includes(n.state as string),
          `${at}.state: a quest condition needs its state (${QUEST_GATES.join(' | ')})`);
      }
      out.push({ kind, id: n[kind] as string, state: kind === 'quest' ? n.state as string : undefined });
    }
    return out;
  };
  const all = leafOf(Object.fromEntries(Object.entries(o).filter(([k]) => k !== 'any')), where, ['flag', 'notFlag', 'quest', 'state']);
  const any: Leaf[] = [];
  if (o.any !== undefined) {
    assert(Array.isArray(o.any) && o.any.length > 0, `${where}.any: an empty or malformed list (omit it)`);
    (o.any as unknown[]).forEach((e, i) => {
      assert(e && typeof e === 'object' && !Array.isArray(e), `${where}.any[${i}]: expected a leaf object`);
      const leaves = leafOf(e as Record<string, unknown>, `${where}.any[${i}]`, ['flag', 'notFlag', 'quest', 'state']);
      assert(leaves.length === 1, `${where}.any[${i}]: a leaf names exactly one of flag / notFlag / quest`);
      any.push(leaves[0]);
    });
  }
  assert(all.length + any.length > 0, `${where}: an empty condition (omit it)`);
  return { all, any };
}

/**
 * W7 / DECISIONS DR18 [R1] (LoadWorld.cpp -> WorldConstants::sealedGates; DataStore::Finalize): GameData/config.ts
 * `sealedGates` as world_constants.json writes them. Each closes a zone proper, once; its openWhen is a K6 condition
 * (readCondition) naming known quests (a flag no quest sets never opens it: a warning).
 */
function sealedGates(): Record<string, unknown>[] {
  requireTableFeature('config.chapters', 'world_constants.json sealedGates');
  noteConfig(['world_constants.json'], 'sealedGates');
  const questIds = new Set((AllQuests as unknown as QuestLike[]).map(q => q.id));
  const setters = flagsSetByQuests(AllQuests as unknown as QuestLike[]);
  const seen = new Set<string>();
  return CHAPTER_CONFIG.sealedGates.map((g, i) => {
    const where = `GameData/config.ts sealedGates[${i}]`;
    assert((AllMaps as Record<string, unknown>)[g.exitTo] !== undefined, `${where}.exitTo: unknown zone '${g.exitTo}'`);
    assert(!seen.has(g.exitTo), `${where}.exitTo: a second gate to '${g.exitTo}'`);
    seen.add(g.exitTo);
    assert(typeof g.messageKey === 'string' && g.messageKey !== '', `${where}.messageKey: empty`);
    if (g.openWhen !== undefined) {
      const cond = readCondition(g.openWhen, `${where}.openWhen`);
      for (const l of [...cond.all, ...cond.any]) {
        if (l.kind === 'quest') assert(questIds.has(l.id), `${where}.openWhen: unknown quest '${l.id}'`);
        else if (!setters.has(l.id)) console.warn(`  warning: ${where}.openWhen: no quest sets flag '${l.id}' (setsFlags)`);
      }
    }
    // Row 0's toast is the exporter's port string (i18n.ts PORT_STRINGS); later rows' toasts are remake strings in
    // GameData/i18n (Chapter 2's east road: ch2World.ts, DECISIONS DR19).
    const portString = g.messageKey === 'zone.exit.sealedChapter2';
    return { exitTo: g.exitTo, messageKey: g.messageKey, ...(g.openWhen !== undefined ? { openWhen: plain(g.openWhen) } : {}),
      decision: portString ? 'W7, DR18 (port string, i18n PORT_STRINGS)' : 'W7, DR18, DR19 (remake string, GameData/i18n)' };
  });
}

type QuestLike = { id: string; prereqQuests?: string[]; setsFlags?: string[]; reacceptable?: boolean;
  objectives: { type: string; targetId: string }[]; craftPhases?: { craftNpc: string; deliverNpc: string } };
type NpcLike = { id: string; quests?: string[]; dialogueTreeId?: string | null; lines?: unknown; visibleWhen?: unknown };
type QuestStatusLike = 'active' | 'completed' | 'turned_in' | 'failed';
type Tri = 'T' | 'F' | 'U';

/** QuestGateHolds (WorldState.cpp). */
function gateHolds(gate: string, hasRecord: boolean, status: QuestStatusLike): boolean {
  switch (gate) {
    case 'notStarted': return !hasRecord;
    case 'active': return hasRecord && status === 'active';
    case 'completed': return hasRecord && status === 'completed';
    case 'open': return hasRecord && (status === 'active' || status === 'completed');
    case 'turnedIn': return hasRecord && status === 'turned_in';
    case 'notTurnedIn': return !(hasRecord && status === 'turned_in');
  }
  return false;
}

/**
 * The visibility validator (WorldState.cpp CheckNpcVisibility, mirrored): every NPC with a visibleWhen against every
 * quest that needs it (it lists the quest; a talk objective or the craft phases name it). While quest Q is offered (no
 * record; a reacceptable one also offered again after failing) / active / completed, its prerequisites (transitively)
 * are turned in, the quests after it have no record, a flag is set when a prerequisite sets it, unset when no quest or
 * only Q / later quests set it, else unknown; the condition must hold for sure. A giver hidden for sure whenever Q is
 * offered, with no other NPC (visible for sure then) listing Q or owning a dialogue tree whose questTrigger names Q, is
 * an error (Q could never be accepted). Returns [message, offerOnly].
 */
function npcVisibilityIssues(npcs: Record<string, NpcLike>, quests: readonly QuestLike[],
  trees: Record<string, DialogueTree>): [string, boolean][] {
  const byId = new Map(quests.map(q => [q.id, q]));
  const before = (id: string, out: Set<string>) => {
    for (const p of byId.get(id)?.prereqQuests ?? []) if (p !== id && !out.has(p)) { out.add(p); before(p, out); }
    return out;
  };
  const after = (id: string, out: Set<string>) => {
    for (const q of quests) if (q.id !== id && (q.prereqQuests ?? []).includes(id) && !out.has(q.id)) { out.add(q.id); after(q.id, out); }
    return out;
  };
  const issues: [string, boolean][] = [];
  for (const npc of Object.values(npcs)) {
    if (npc.visibleWhen === undefined) continue;
    const cond = readCondition(npc.visibleWhen, `npcs.${npc.id}.visibleWhen`);
    for (const q of quests) {
      const giver = (npc.quests ?? []).includes(q.id);
      const talk = q.objectives.some(o => o.type === 'talk' && o.targetId === npc.id);
      const craft = !!q.craftPhases && (q.craftPhases.craftNpc === npc.id || q.craftPhases.deliverNpc === npc.id);
      if (!giver && !talk && !craft) continue;
      const pre = before(q.id, new Set()), post = after(q.id, new Set());
      type Phase = 'offered' | 'offered again after failing' | 'active' | 'completed';
      const evalAt = (phase: Phase, c: Condition = cond): Tri => {
        const flag = (f: string): Tri => {
          let other = false, unknown = false;
          for (const s of quests) {
            // K7 (WorldState.cpp WsFlagState): a flag a quest sets by cleansing (a clear_area objective) is set while
            // that quest is open - for the quest itself: unset before it was ever accepted, set once completed, unknown
            // while active or offered again after failing.
            const turnIn = (s.setsFlags ?? []).includes(f), cleanse = cleanseFlagsOf(s).includes(f);
            if (!turnIn && !cleanse) continue;
            if (pre.has(s.id)) return 'T';
            if (cleanse && s.id === q.id) {
              if (phase === 'completed') return 'T';
              if (phase === 'active' || phase === 'offered again after failing') unknown = true;
              continue;
            }
            if (s.id !== q.id && !post.has(s.id)) other = true;
          }
          return other || unknown ? 'U' : 'F';
        };
        const leaf = (l: Leaf): Tri => {
          if (l.kind === 'flag') return flag(l.id);
          if (l.kind === 'notFlag') { const t = flag(l.id); return t === 'T' ? 'F' : t === 'F' ? 'T' : 'U'; }
          const b = (v: boolean): Tri => (v ? 'T' : 'F');
          if (l.id === q.id) {
            if (phase === 'offered') return b(gateHolds(l.state!, false, 'active'));
            return b(gateHolds(l.state!, true, phase === 'offered again after failing' ? 'failed' : phase));
          }
          if (pre.has(l.id)) return b(gateHolds(l.state!, true, 'turned_in'));
          if (post.has(l.id)) return b(gateHolds(l.state!, false, 'active'));
          return 'U';
        };
        let all: Tri = 'T';
        for (const l of c.all) { const t = leaf(l); if (t === 'F') return 'F'; if (t === 'U') all = 'U'; }
        if (!c.any.length) return all;
        let any: Tri = 'F';
        for (const l of c.any) { const t = leaf(l); if (t === 'T') { any = 'T'; break; } if (t === 'U') any = 'U'; }
        if (any === 'F') return 'F';
        return all === 'T' && any === 'T' ? 'T' : 'U';
      };
      const need = (phase: Phase, what: string, offerOnly: boolean): boolean => {
        if (evalAt(phase) === 'T') return false;
        issues.push([`npcs.${npc.id}.visibleWhen could hide '${npc.id}' while quest '${q.id}' is ${phase} and needs it (${what})`, offerOnly]);
        return true;
      };
      // WsOtherOfferRoute: another NPC lists Q or owns a tree with a questTrigger of Q, and is visible for sure.
      const otherRoute = (phase: Phase): boolean => Object.values(npcs).some(n => {
        if (n.id === npc.id) return false;
        const tree = n.dialogueTreeId ? trees[n.dialogueTreeId] : undefined;
        const offers = (n.quests ?? []).includes(q.id) ||
          (!!tree && Object.values(tree.nodes).some(node => (node.choices ?? []).some(c => c.questTrigger === q.id)));
        return offers && (n.visibleWhen === undefined || evalAt(phase, readCondition(n.visibleWhen, `npcs.${n.id}.visibleWhen`)) === 'T');
      });
      const offer = (phase: Phase): boolean => {
        const t = evalAt(phase);
        if (t === 'T') return false;
        if (t === 'U' || otherRoute(phase)) return need(phase, 'giver', true);
        issues.push([`npcs.${npc.id}.visibleWhen hides '${npc.id}' whenever quest '${q.id}' is ${phase} and nothing else offers it: the quest can never be accepted (giver)`, false]);
        return true;
      };
      if (giver && !need('active', 'giver', false) && !need('completed', 'giver', false) && !offer('offered') && q.reacceptable) {
        offer('offered again after failing');
      }
      if (talk) need('active', 'talk', false);
      if (craft) need('active', 'craft', false);
    }
  }
  return issues;
}

/**
 * K6 NPC fields (LoadQuests.cpp LoadNpcsFile, DataStore::Finalize): `lines` a non-empty list of {key (non-empty), when?};
 * conditions well formed and naming known quests (a flag no quest sets warns); no NPC may hide while an open quest needs
 * it, nor a giver for sure whenever its quest is offered with no other route to it (errors; could hide while the quest
 * is only offered: a warning). The line keys meet the i18n parity check (they are strings in npcs.json).
 */
function checkK6Npcs(npcs: Record<string, NpcLike>, quests: readonly QuestLike[],
  trees: Record<string, DialogueTree>): void {
  const questIds = new Set(quests.map(q => q.id));
  const setters = flagsSetByQuests(quests);  // setsFlags (K6) or a cleanse (K7)
  const checkCond = (c: unknown, where: string) => {
    const cond = readCondition(c, where);
    for (const l of [...cond.all, ...cond.any]) {
      if (l.kind === 'quest') assert(questIds.has(l.id), `${where}: unknown quest '${l.id}'`);
      else if (!setters.has(l.id)) console.warn(`  warning: ${where}: no quest sets flag '${l.id}' (setsFlags)`);
    }
  };
  for (const npc of Object.values(npcs)) {
    const where = `npcs.${npc.id}`;
    if (npc.lines !== undefined) {
      assert(Array.isArray(npc.lines) && npc.lines.length > 0, `${where}.lines: an empty or malformed list (omit it)`);
      (npc.lines as Record<string, unknown>[]).forEach((l, i) => {
        assert(l && typeof l === 'object', `${where}.lines[${i}]: expected {key, when?}`);
        for (const k of Object.keys(l)) assert(['key', 'when'].includes(k), `${where}.lines[${i}]: unknown field '${k}'`);
        assert(typeof l.key === 'string' && l.key !== '', `${where}.lines[${i}].key: an empty key`);
        if (l.when !== undefined) checkCond(l.when, `${where}.lines[${i}].when`);
      });
    }
    if (npc.visibleWhen !== undefined) checkCond(npc.visibleWhen, `${where}.visibleWhen`);
  }
  for (const [msg, offerOnly] of npcVisibilityIssues(npcs, quests, trees)) {
    if (offerOnly) console.warn(`  warning: ${msg} (the quest is not offered there meanwhile)`);
    else assert(false, msg);
  }
}

// ── K6 ambush champion packs (LoadWorld.cpp LoadRandomEventsFile; MapData.h AmbushChampionDef) ──
const CHAMPION_MAX_MEMBERS = 20;
function checkAmbushChampion(zone: string, c: Record<string, unknown>): void {
  const where = `random_events.json zones.${zone}.ambushChampion`;
  requireTableFeature('events.ambushChampion', where);
  for (const k of Object.keys(c)) assert(['chance', 'mix', 'leader', 'sharedAffix', 'leaderLoot', 'notFlag'].includes(k), `${where}: unknown field '${k}'`);
  if (c.notFlag !== undefined) {  // 2F review
    requireTableFeature('events.ambushVariants', `${where}.notFlag`);
    assert(typeof c.notFlag === 'string' && c.notFlag !== '', `${where}.notFlag: an empty flag id`);
    warnUnsetFlag(c.notFlag as string, `${where}.notFlag`);
  }
  assert(typeof c.chance === 'number' && c.chance > 0 && c.chance <= 1, `${where}.chance: expected 0 < chance <= 1`);
  assert(Array.isArray(c.mix) && c.mix.length > 0, `${where}.mix: a champion pack needs members`);
  const storyBoss = storyBossOfZone(zone);  // DR18 [R1]: the zone's chapter row
  let total = 0;
  (c.mix as Record<string, unknown>[]).forEach((e, i) => {
    for (const k of Object.keys(e)) assert(['monsterId', 'count'].includes(k), `${where}.mix[${i}]: unknown field '${k}'`);
    assert(Number.isInteger(e.count) && (e.count as number) >= 1, `${where}.mix[${i}].count: an integer >= 1`);
    const id = e.monsterId as string;
    const known = typeof id === 'string' && !!((MonstersByZone[zone] ?? []).find(m => m.id === id) ?? getMonsterDef(id));
    assert(known, `${where}.mix[${i}].monsterId: unknown monster '${id}'`);
    assert(id !== storyBoss, `${where}.mix[${i}].monsterId: the story boss is never an ambush member`);
    total += e.count as number;
  });
  assert(total <= CHAMPION_MAX_MEMBERS, `${where}.mix: ${total} members (at most ${CHAMPION_MAX_MEMBERS})`);
  if (c.leader !== undefined) {
    assert((c.mix as { monsterId: string }[]).some(e => e.monsterId === c.leader), `${where}.leader: '${c.leader}' is not a member of the pack`);
  }
  assert(c.sharedAffix === undefined || typeof c.sharedAffix === 'boolean', `${where}.sharedAffix: a boolean`);
  if (c.leaderLoot !== undefined) {
    assert(c.leaderLoot === 'magic' || c.leaderLoot === 'rare', `${where}.leaderLoot: expected magic | rare`);
    assert(c.leader !== undefined, `${where}.leaderLoot: a guaranteed leader drop needs a leader`);
  }
}

// ── 2F review: ambush variants (LoadWorld.cpp; MapData.h ZoneEventDataDef::ambushVariants) ──
/** DataStore::Finalize's warning: a flag no quest sets (setsFlags) never holds. */
function warnUnsetFlag(flag: string, where: string): void {
  const set = flagsSetByQuests(AllQuests as unknown as QuestLike[]).has(flag);
  if (!set) console.warn(`  warning: ${where}: no quest sets flag '${flag}' (setsFlags)`);
}
function checkAmbushVariants(zone: string, list: unknown): void {
  const where = `random_events.json zones.${zone}.ambushVariants`;
  requireTableFeature('events.ambushVariants', where);
  assert(Array.isArray(list), `${where}: expected an array`);
  const storyBoss = storyBossOfZone(zone);  // DR18 [R1]
  (list as Record<string, unknown>[]).forEach((v, i) => {
    for (const k of Object.keys(v)) assert(['whenFlag', 'monsters'].includes(k), `${where}[${i}]: unknown field '${k}'`);
    assert(typeof v.whenFlag === 'string' && v.whenFlag !== '', `${where}[${i}].whenFlag: an empty flag id`);
    assert(Array.isArray(v.monsters) && v.monsters.length > 0, `${where}[${i}].monsters: an ambush variant names its monsters`);
    for (const id of v.monsters as string[]) {
      const known = typeof id === 'string' && !!((MonstersByZone[zone] ?? []).find(m => m.id === id) ?? getMonsterDef(id));
      assert(known, `${where}[${i}].monsters: unknown monster '${id}'`);
      assert(id !== storyBoss, `${where}[${i}].monsters: the story boss is never an ambush member`);
    }
    warnUnsetFlag(v.whenFlag as string, `${where}[${i}].whenFlag`);
  });
}

function treeIdOf(tree: DialogueTree | undefined): string | null {
  if (!tree) return null;
  const id = Object.entries(DialogueTrees).find(([, t]) => t === tree)?.[0];
  assert(id, 'NPC dialogue tree not registered in DialogueTrees');
  return id;
}

export function exportWorld(): TableResult[] {
  // ── npcs.json ──
  const npcs: Record<string, unknown> = {};
  for (const [id, npc] of Object.entries(NPCDefinitions)) {
    const { dialogueTree, ...rest } = npc;
    const out: Record<string, unknown> = { ...withholdRemakeFields('npc', plain(rest), `npcs.${id}`), dialogueTreeId: treeIdOf(dialogueTree),
      nameKey: `data.npc.${id}.name` };
    if (npc.shopItems) out.shopItems = npc.shopItems.filter(item => !REMOVED_WARES[item]);
    npcs[id] = out;
  }

  checkK6Npcs(npcs as Record<string, NpcLike>, AllQuests as unknown as QuestLike[],
    DialogueTrees);

  // ── dialogue_trees.json ──
  const trees: Record<string, unknown> = {};
  for (const [id, t] of Object.entries(DialogueTrees)) trees[id] = { kind: 'npc', ...plain(t) };
  for (const [id, t] of Object.entries(MiniBossDialogues)) {
    assert(!(id in trees), `dialogue tree id clash ${id}`);
    trees[id] = { kind: 'miniBoss', ...plain(t) };
  }
  let nodeCount = 0;
  for (const t of Object.values(trees) as { nodes: Record<string, unknown>; startNodeId: string }[]) {
    assert(t.nodes[t.startNodeId], 'dialogue start node missing');
    nodeCount += Object.keys(t.nodes).length;
  }

  // ── shops.json ──
  const shops: Record<string, string[]> = {};
  const removedWares: { npcId: string; itemId: string; decision: string }[] = [];
  for (const [id, npc] of Object.entries(NPCDefinitions)) {
    if (!npc.shopItems) continue;
    for (const item of npc.shopItems) assert(getItemBase(item), `shop ${id} sells unknown item ${item}`);
    shops[id] = npc.shopItems.filter(item => {
      const decision = REMOVED_WARES[item];
      if (decision) removedWares.push({ npcId: id, itemId: item, decision });
      return !decision;
    });
  }
  for (const item of Object.keys(REMOVED_WARES)) assert(removedWares.some(r => r.itemId === item), `REMOVED_WARES: nobody sells ${item}`);
  // RandomEventSystem ZONE_EVENT_DATA, with the remake's per-zone pools (GameData/world.ts) — feeds both files.
  const zoneEvents = overrideEntries('randomEvents', ['random_events.json', 'shops.json'], ZONE_EVENT_DATA);
  for (const [zone, z] of Object.entries(zoneEvents)) {
    // DataStore::Finalize: a row names a zone proper. K7: no random event rolls inside a sub-dungeon, so a row for one
    // would never be read.
    assert(!subDungeons()[zone], `random_events.json zones.${zone}: a sub-dungeon rolls no random event (drop the row)`);
    assert(AllMaps[zone], `random_events.json zones.${zone}: unknown zone`);
    const champion = (z as { ambushChampion?: Record<string, unknown> }).ambushChampion;
    if (champion !== undefined) checkAmbushChampion(zone, champion);  // K6
    const variants = (z as { ambushVariants?: unknown }).ambushVariants;
    if (variants !== undefined) checkAmbushVariants(zone, variants);  // 2F review
  }
  const eventMerchant: Record<string, unknown> = {};
  for (const [zone, z] of Object.entries(zoneEvents)) {
    const idMap = WANDERING_MERCHANT_IDS[zone] ?? {};
    const unknownItemIds = z.merchantItems.filter(i => !getItemBase(i));
    for (const id of unknownItemIds) assert(idMap[id], `WANDERING_MERCHANT_IDS: ${zone} does not map ${id}`);
    for (const [from, to] of Object.entries(idMap)) {
      assert(z.merchantItems.includes(from), `WANDERING_MERCHANT_IDS: ${zone} maps ${from}, which it does not sell`);
      assert(getItemBase(to) && !REMOVED_WARES[to], `WANDERING_MERCHANT_IDS: ${zone}.${from} -> unknown or removed base ${to}`);
    }
    eventMerchant[zone] = { items: [...z.merchantItems], unknownItemIds, idMap: { ...idMap } };
  }
  for (const zone of Object.keys(WANDERING_MERCHANT_IDS)) assert(zoneEvents[zone], `WANDERING_MERCHANT_IDS: unknown zone ${zone}`);

  // ── lore.json / achievements.json ──
  const achievements = overrideById('achievements', ['achievements.json'],
    exp<{ id: string }[]>(AchievementMod, 'ACHIEVEMENTS'));

  assertSource('src/data/homestead.ts', 'return Math.max(6, 16 - 2 * level);', 'return level <= 0 ? 0 : 4 + 4 * level;',
    'if (rng() < 0.12 + 0.03 * level) return LEY_FRUIT_ID;', 'const hp = rng() < 0.6;');

  // ── random_events.json ──
  assertSource('src/systems/RandomEventSystem.ts', 'private readonly TRIGGER_MOVE_THRESHOLD = 3;');

  // ── zone_moods.json ── (each web table with the remake's entries from GameData/world.ts)
  const moodsOut = ['zone_moods.json'];
  const zoneMoods = overrideEntries('zoneMoods.moods', moodsOut, ZONE_MOODS);
  const zoneMoodTables = {
    themeByZone: overrideEntries('zoneMoods.themeByZone', moodsOut, exp<Record<string, string>>(LightingMod, 'ZONE_THEME_BY_ID')),
    palettes: overrideEntries('zoneMoods.palettes', moodsOut, ZONE_PALETTES),
    weather: overrideEntries('zoneMoods.weather', moodsOut, exp<Record<string, unknown>>(WeatherMod, 'ZONE_WEATHER')),
    weatherByTheme: overrideEntries('zoneMoods.weatherByTheme', moodsOut, exp<Record<string, string>>(WeatherMod, 'THEME_WEATHER')),
    campThemes: overrideEntries('zoneMoods.campThemes', moodsOut, CAMP_THEMES),
    // DECISIONS P14 (art pass): the UE ExponentialHeightFog per mood (the web had no fog; its haze becomes the fog).
    fog: overrideEntries('zoneMoods.fog', moodsOut, {
      plains: { color: 0xf2e8cc, maxOpacity: 0.22, density: 0.85 },
      forest: { color: 0x8c86c8, maxOpacity: 0.32, density: 1.1 },
      mountain: { color: 0xcedcee, maxOpacity: 0.3, density: 1.0 },
      desert: { color: 0xffdea6, maxOpacity: 0.26, density: 0.9 },
      abyss: { color: 0x6e2a40, maxOpacity: 0.35, density: 1.2 },
    }),
    // DECISIONS R18 override (dark remake): a mood's fake-light scale in place of the formula. No web entries.
    lightScale: overrideEntries('zoneMoods.lightScale', moodsOut, {} as Record<string, number>),
    // The weather a mood brings where it blends in over a zone (dark remake: the dawn mood, mood regions). No web entries.
    moodWeather: overrideEntries('zoneMoods.moodWeather', moodsOut, {} as Record<string, unknown>),
    // The monsters' wind-up body tint under a mood (dark remake DR5); moods without a row keep the web port's
    // #FFC4B0 / #FF7A5C (UE AbyssThemeRules::WindupTintFor). No web entries.
    windupTint: overrideEntries('zoneMoods.windupTint', moodsOut, {} as Record<string, { normal: number; elite: number }>),
  };
  // Every mood-keyed table names a mood; every zone's mood theme, map presentation theme and mood region exists
  // (LoadWorld.cpp parses all of them as MapTheme; DataStore re-checks the map side).
  for (const [table, rows] of [['themeByZone', Object.fromEntries(Object.values(zoneMoodTables.themeByZone).map(t => [t, 1]))],
    ['fog', zoneMoodTables.fog], ['lightScale', zoneMoodTables.lightScale], ['moodWeather', zoneMoodTables.moodWeather],
    ['windupTint', zoneMoodTables.windupTint], ['weatherByTheme', zoneMoodTables.weatherByTheme]] as const) {
    for (const theme of Object.keys(rows)) assert(zoneMoods[theme], `zone_moods.json ${table}: '${theme}' is not a mood`);
  }
  for (const [theme, v] of Object.entries(zoneMoodTables.lightScale)) {
    assert(v > 0 && v <= 1, `zone_moods.json port.lightScale.${theme}: ${v} is not in (0, 1]`);
  }
  for (const [theme, row] of Object.entries(zoneMoodTables.windupTint)) {
    for (const key of ['normal', 'elite'] as const) {
      const c = row[key];
      assert(Number.isInteger(c) && c >= 0 && c <= 0xffffff, `zone_moods.json port.windupTint.${theme}.${key}: ${c} is not a 0xRRGGBB colour`);
    }
  }
  for (const [theme, zone] of Object.entries(zoneMoodTables.weatherByTheme)) {
    assert(zoneMoodTables.weather[zone] !== undefined, `zone_moods.json weatherByTheme.${theme}: zone '${zone}' has no weather`);
  }
  for (const m of Object.values(AllMaps) as { id: string; presentationTheme?: string; regions?: { id: string; mood: string }[] }[]) {
    if (m.presentationTheme) assert(zoneMoods[m.presentationTheme], `maps.${m.id}.presentationTheme '${m.presentationTheme}' is not a mood`);
    for (const r of m.regions ?? []) assert(zoneMoods[r.mood], `maps.${m.id}.regions.${r.id}: mood '${r.mood}' is not a mood`);
  }
  assertSource(ZS, 'emerald_plains: 0x88cc88,', 'twilight_forest: 0x66aa66,', 'anvil_mountains: 0x998888,',
    'scorching_desert: 0xffaa44,', 'abyss_rift: 0xff6622,', 'const tint = tints[this.currentMapId] || 0xccccaa;',
    'radius: 80, color: 0xffeedd, intensity: 0.4,', 'y: pos.y - 8, radius: 120, color: 0xff8800, intensity: 0.85, flicker: true,',
    'y: pos.y - 40, radius: 70, color: 0xff6600, intensity: 0.65, flicker: true,');

  // ── world_constants.json ──
  for (const gate of CHAPTER_CONFIG.sealedGates) {
    assert(AllMaps[gate.exitTo] && Object.values(AllMaps).some(m => m.exits.some(e => e.targetMap === gate.exitTo)),
      `GameData/config.ts sealedGates: no exit leads to '${gate.exitTo}'`);
  }
  assertSource(ZS, 'if (dSq < 2.25) {', 'this.mapData.safeZoneRadius ?? 9,', 'this.cameras.main.fadeIn(400);',
    'this.time.delayedCall(1100, () => {', 'this.time.delayedCall(1500, () => {',
    'if (subEntrance && distanceSq(this.player.tileCol, this.player.tileRow, subEntrance.col, subEntrance.row) <= 9) {',
    'const nearbyMonsters = this.monsterGrid.queryRadius(this.player.tileCol, this.player.tileRow, 10);',
    'if (npc && npc.isNearPlayer(this.player.tileCol, this.player.tileRow, 3)) {', 'if (dSq < 3.24 && dSq < bestDist) {',
    'if (hiddenChest && distanceSq(this.player.tileCol, this.player.tileRow, hiddenChest.col, hiddenChest.row) <= 4) {');

  const rq = {
    profiles: {
      ...(plain(exp<Record<string, unknown>>(RenderQualityMod, 'PROFILES')) as Record<string, unknown>),
      epic: plain(EPIC_RENDER_QUALITY.profile),
    },
    resolutionScale: {
      ...(plain(exp<Record<string, number>>(RenderQualityMod, 'RESOLUTION_BY_QUALITY')) as Record<string, number>),
      epic: EPIC_RENDER_QUALITY.resolutionScale,
    },
    selection: { lowPixelBudget: 5_000_000, highMaxPixelBudget: 3_700_000, highMinDpr: 2, constrainedCores: 4, constrainedMemoryGb: 4 },
    clampResolution: { step: 0.5, min: 1, max: 2 },
  };
  assertSource('src/rendering/RenderQuality.ts', 'pixelBudget > 5_000_000', 'env.devicePixelRatio >= 2 && pixelBudget <= 3_700_000',
    'env.hardwareConcurrency <= 4', 'env.deviceMemory <= 4', 'return Math.max(1, Math.min(2, Math.round(value * 2) / 2));');

  return [
    {
      file: 'npcs.json',
      source: ['src/data/npcs.ts', 'src/data/dialogueTrees.ts'],
      data: { npcs, keyOrderMatters: 'questGiverOf tie-break' },
      counts: { npcs: Object.keys(npcs).length },
    },
    {
      file: 'dialogue_trees.json',
      source: ['src/data/dialogueTrees.ts', 'src/data/miniBosses.ts'],
      data: { trees },
      counts: { trees: Object.keys(trees).length, nodes: nodeCount },
    },
    {
      file: 'shops.json',
      source: ['src/data/npcs.ts', 'src/systems/RandomEventSystem.ts'],
      data: { shops, wanderingMerchant: eventMerchant, port: { removedWares, wanderingMerchantIdMap: 'loot Q12 FIX' } },
      counts: { shops: Object.keys(shops).length },
    },
    {
      file: 'lore.json',
      source: ['src/data/loreCollectibles.ts'],
      data: { byZone: plain(LoreByZone), pickupRangeSq: 4, i18n: { name: 'data.lore.<id>.name', text: 'data.lore.<id>.text' } },
      counts: { entries: AllLoreEntries.length },
    },
    {
      file: 'achievements.json',
      source: ['src/systems/AchievementSystem.ts'],
      data: { achievements: plain(achievements), port: { killCounting: 'one count per kill', exploreAll: 'distinct zones', decision: 'Q2' } },
      counts: { achievements: achievements.length },
    },
    {
      file: 'random_events.json',
      source: ['src/systems/RandomEventSystem.ts'],
      data: {
        config: plain(DEFAULT_RANDOM_EVENT_CONFIG),
        triggerMoveThresholdTiles: 3,
        defs: plain(RANDOM_EVENT_DEFS),
        zones: plain(zoneEvents),
        port: { resetMoveCounterAfterEveryRoll: true, decision: 'W6' },
        i18n: { message: 'sys.event.msg.<type>', rescue: 'sys.event.rescue.<zone>', puzzle: 'sys.event.puzzle.<zone>.{prompt,solution,reward}' },
      },
      counts: { types: RANDOM_EVENT_DEFS.length, zones: Object.keys(zoneEvents).length },
    },
    {
      file: 'zone_moods.json',
      source: ['src/graphics/ZonePalette.ts', 'src/systems/WeatherSystem.ts', 'src/systems/LightingSystem.ts', 'src/data/camp-themes.ts', ZS],
      data: {
        themeByZone: plain(zoneMoodTables.themeByZone),
        moods: plain(zoneMoods),
        palettes: plain(zoneMoodTables.palettes),
        weather: plain(zoneMoodTables.weather),
        weatherByTheme: plain(zoneMoodTables.weatherByTheme),
        ambientDustTint: { emerald_plains: 0x88cc88, twilight_forest: 0x66aa66, anvil_mountains: 0x998888, scorching_desert: 0xffaa44, abyss_rift: 0xff6622, fallback: 0xccccaa },
        lights: {
          hero: { radiusPx: 80, color: 0xffeedd, intensity: 0.4 },
          campfire: { radiusPx: 120, color: 0xff8800, intensity: 0.85, flicker: true, heightPx: 8 },
          torch: { radiusPx: 70, color: 0xff6600, intensity: 0.65, flicker: true, heightPx: 40 },
        },
        campThemes: plain(zoneMoodTables.campThemes),
        // DECISIONS P14 (art pass): the UE ExponentialHeightFog per mood (the web had no fog; its haze becomes the fog).
        // Colours are 0xRRGGBB sRGB like every colour here; maxOpacity is FogMaxOpacity; density is the look-dev
        // extinction, opacity 1 - 2^(-density x metres / 10) past the start (UE FogDensity = density / ln 2 x abyss.FogScale,
        // the ln 2 of UE's line integral). Start = camera distance + 1 m and height falloff 0.2 are code constants.
        port: {
          fog: plain(zoneMoodTables.fog),
          decision: 'P14 (art pass)',
          // Dark remake (GameData/world.ts): R18 light-scale overrides, the weather a mood brings and the monsters' wind-up
          // tint (DR5), by mood theme.
          ...(Object.keys(zoneMoodTables.lightScale).length ? { lightScale: plain(zoneMoodTables.lightScale) } : {}),
          ...(Object.keys(zoneMoodTables.moodWeather).length ? { moodWeather: plain(zoneMoodTables.moodWeather) } : {}),
          ...(Object.keys(zoneMoodTables.windupTint).length ? { windupTint: plain(zoneMoodTables.windupTint) } : {}),
        },
      },
      counts: { themes: Object.keys(zoneMoods).length },
    },
    {
      file: 'world_constants.json',
      source: [ZS, 'src/config.ts', 'src/systems/MapGenerator.ts'],
      data: {
        tile: { widthPx: TILE_WIDTH, heightPx: TILE_HEIGHT, portUnitsPerTile: 100, decision: 'S4' },
        designResolution: [GAME_WIDTH, GAME_HEIGHT],
        webCameraZoom: ZONE_CAMERA_ZOOM,
        // W1 (art pass): framingTiles[0] across the horizontal FOV at the focus sets the default distance
        // (13.4 x 50 / tan(17.5 deg) = 2125 cm, hero ~150 px feet-to-plume at 720p); heroPx720 / defaultDistanceCm document it.
        camera: { yawDeg: 45, pitchDeg: -50, fovDeg: 35, framingTiles: [13.4, 10.4], heroPx720: 150, defaultDistanceCm: 2125,
          zoomRange: [0.75, 1.25], followLagSec: 0.12, decision: 'W1 (art pass)' },
        heroSpeed: { moveSpeed: 120, pxPerTile: 36, rampMs: 90, stopMs: 60, clickStartsInstantly: true, decision: 'S5' },
        holdMoveRepathMs: exp<number>(ZoneSceneMod, 'HOLD_MOVE_REPATH_MS'),
        exitRadiusSq: 2.25,
        exitArmDistance: Math.sqrt(6),
        exitArmDistanceSq: 6, // W8 strict distSq > 6 (Math.sqrt(6) ** 2 is 5.999999999999999)
        exitArmNote: 'W8: an exit fires only after the hero was > sqrt(6) tiles from it since entering the zone',
        campfire: {
          radiusTiles: exp<number>(ZoneSceneMod, 'CAMPFIRE_RECOVERY_RADIUS'),
          hpMul: exp<number>(ZoneSceneMod, 'CAMPFIRE_HP_REGEN_MULTIPLIER'),
          mpMul: exp<number>(ZoneSceneMod, 'CAMPFIRE_MANA_REGEN_MULTIPLIER'),
        },
        safeZoneRadiusDefault: 9,
        hiddenAreaExploreRadius: 10,
        escortCatchUpTiles: exp<number>(ZoneSceneMod, 'ESCORT_CATCH_UP_TILES'),
        townPortal: { channelMs: 1500, cancelOnMove: true, cancelOnDamageFraction: 0.1, destination: 'nearest camp', decision: 'W3, U10' },
        deathRespawnMs: 1100,
        zoneFadeInMs: 400,
        interact: { lootRadiusSq: 4, hiddenChestRadiusSq: 4, puzzleRadiusSq: 4, npcRange: 3, npcPickRadiusSq: 3.24, entranceRadiusSq: 9, touchTalkRange: 2.5,
          walkThenAct: true, decision: 'W8, Q6' },
        tallDecorBlocks: { decision: 'W5', note: 'trees, boulders, tents, walls, wells, statues block walking; small decor does not' },
        // W7 / DR18 [R1]: sealed while openWhen does not hold (none = for good); milestone1 no longer seals any exit.
        sealedGates: sealedGates(),
      },
      counts: { constants: 20 },
    },
    {
      file: 'homestead.json',
      source: ['src/data/homestead.ts', 'src/systems/EmberTower.ts'],
      data: {
        towerZoneId: Homestead.TOWER_ZONE_ID,
        towerUnlockQuest: Homestead.TOWER_UNLOCK_QUEST,
        leyFruitId: Homestead.LEY_FRUIT_ID,
        buildings: plain(Homestead.BUILDINGS),
        gemCombineCount: Homestead.GEM_COMBINE_COUNT,
        expeditionOptions: plain(Homestead.EXPEDITION_OPTIONS),
        blessings: plain(Homestead.BLESSINGS),
        blessingDurationMs: Homestead.BLESSING_DURATION_MS,
        embers: {
          killElite: Homestead.embersForKill({ elite: true }, 0), killMiniBoss: Homestead.embersForKill({ isMiniBoss: true }, 0),
          killAffixedPerAffix: Homestead.embersForKill({}, 1), killPlain: Homestead.embersForKill({}, 0),
          questMain: Homestead.embersForQuest({ category: 'main', rewards: {} }), questSide: Homestead.embersForQuest({ category: 'side', rewards: {} }),
        },
        garden: {
          intervalByLevel: [0, 1, 2, 3, 4, 5, 6].map(l => Homestead.gardenInterval(l)),
          capacityByLevel: [0, 1, 2, 3, 4, 5, 6].map(l => Homestead.gardenCapacity(l)),
          interval: { base: 16, perLevel: -2, min: 6 }, capacity: { base: 4, perLevel: 4, zeroAtLevel0: true },
          yield: { leyFruitBase: 0.12, leyFruitPerLevel: 0.03, hpShare: 0.6 },
        },
        // EmberTower.retroGrantPets (called on every zone create): a turned-in quest grants its story beat's ley-beast
        // when the pet is missing (a save that landed between the beat's trigger and its end lost the grantPet).
        storyPets: plain(exp<{ quest: string; petId: string }[]>(EmberTowerMod, 'STORY_PETS')),
        port: { towerHiddenInMilestone1: true, decision: 'Q3' },
      },
      counts: { buildings: Homestead.BUILDINGS.length, storyPets: exp<unknown[]>(EmberTowerMod, 'STORY_PETS').length },
    },
    {
      file: 'abyss_run.json',
      source: ['src/data/abyssRun.ts'],
      data: {
        boons: plain(BOONS),
        boonRarityWeight: plain(BOON_RARITY_WEIGHT),
        curses: plain(CURSES),
        floorThemes: plain(overrideById('abyssRun.floorThemes', ['abyss_run.json'], FLOOR_THEMES as unknown as { id: string }[])),
        tierBaseLevel: TIER_BASE_LEVEL,
        tierLevelStep: TIER_LEVEL_STEP,
      },
      counts: { boons: BOONS.length, curses: CURSES.length, floorThemes: FLOOR_THEMES.length },
    },
    {
      file: 'labyrinth_2.json',
      source: ['unreal/GameData/labyrinth2.ts'],
      data: plain(LABYRINTH_2_CONFIG) as Record<string, unknown>,
      counts: { boons: LABYRINTH_2_CONFIG.boons.length, curses: LABYRINTH_2_CONFIG.curses.length },
    },
    {
      file: 'breach_incursions.json',
      source: ['unreal/GameData/breach3.ts'],
      data: plain(BREACH_INCURSION_CONFIG) as unknown as Record<string, unknown>,
      counts: {
        zones: BREACH_INCURSION_CONFIG.zones.length,
        fissures: BREACH_INCURSION_CONFIG.zones.reduce((n, z) => n + z.fissures.length, 0),
      },
    },
    {
      file: 'render_quality.json',
      source: ['src/rendering/RenderQuality.ts'],
      data: rq,
      counts: { profiles: Object.keys(rq.profiles).length },
    },
  ];
}
