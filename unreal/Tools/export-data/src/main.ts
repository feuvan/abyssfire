/**
 * Exporter driver: runs every table module, writes unreal/Data/*.json (+ index.json) and the golden
 * fixtures, then prints a record-count summary. With --check, writes to a temp dir and reports any
 * difference from the committed files instead.
 *
 * Remake content (unreal/GameData/**, implementation-plan.md §2): run.mjs redirects web content modules to their
 * GameData replacements; this driver checks that every redirect was used and every GameData module was loaded, that
 * every GameData/world.ts override table was applied, gates remake-only fields with REMAKE_SCHEMA and appends a `remake`
 * block to each table (and golden fixture) the remake changed.
 */
import { readFileSync, existsSync, readdirSync } from 'node:fs';
import { resolve, relative, dirname } from 'node:path';
import { setRepoRoot, setRedirects, writeTable, writeText, formatJson, sha256, mulberry32, assert, SCHEMA_VERSION, type Ctx, type TableResult,
  type GoldenFile } from './util';
import { configureRemakeSchema, validateOverrides, checkOverridesApplied, divergedRedirects, sourceCites, noteModules, remakeBlock,
  remakeFiles, withheldSummary } from './remake';

type TableOut = TableResult[] | { tables: TableResult[]; golden: GoldenFile[] };

/**
 * Remake-only features the C++ core can read (feature ids: REMAKE_FIELDS / REMAKE_VALUES in remake.ts). A remake field
 * whose feature is missing here is withheld from unreal/Data (a remake-only value fails the export), so content can be
 * authored before the core package that parses it lands: each core package (K1-K7) adds its features in the change
 * that teaches the loaders to read them. Phase 0: none.
 *
 * K1 content hooks (implementation-plan.md §3, package 1A): quest `progressKey` (LoadQuests.cpp → QuestCardState
 * progress lines), `rewards.choiceLabels` (one key per choice slot → QuestCardEntry::choiceLabels), `defendTarget.waves`
 * / `approachDeg` (MonsterSystem::SpawnDefendWave), map `subDungeonEntrances[].sealed` / `sealedTextKey` (the sealed
 * entrance toast, ZoneRuntime) and the cutscene focus step `anim` (StoryDirector → EvPlayAnim).
 *
 * 1B review fixes: the story trigger `whileQuest` (LoadQuests.cpp → StoryTriggerDef::whileQuest; StoryDirector fires a
 * monster_killed beat only while that quest is open).
 *
 * 1B part 1 (Chapter 1 world data): map `presentationTheme` and `regions` (LoadWorld.cpp → MapDef::presentationTheme /
 * regions, mood themes of zone_moods.json; DataStore checks them; UE U1 resolves art, terrain, camp kit and the region
 * blend from them).
 *
 * K2 monster abilities (package 2A): monster `abilities` (LoadMonsters.cpp → MonsterDef::abilities, shapes checked here
 * first by tables/monsters.ts; CombatSystem runs them), `damageType` (→ MonsterDef::damageType: monster swings, bolts and
 * abilities stop being physical-only) and `hitCapHeroMaxHpPct` (→ MonsterDef::hitCapHeroMaxHpPct, the per-difficulty
 * hit cap). The ability kinds raise / summon / buff / call stay value-gated (REMAKE_VALUES) until K3 / K5.
 *
 * K3 on-death effects and corpses (package 2B): monster `family` (→ MonsterDef::family: corpse entries, the elite affix
 * `families` roll restriction), `onDeath` (→ MonsterDef::onDeath, CombatSystem's on-death effects), `corpse`
 * (→ MonsterDef::corpse: the corpse registry, consume), `riseAgain` (→ MonsterDef::riseAgain: the Unburied rise), map
 * `corpseSeeds` (LoadWorld.cpp → MapDef::corpseSeeds), and the ability kinds raise / summon (value gates lifted: they
 * run). Elite affix `onDeath` / `riseAgain` / `families` and the `unburied` affix type are checked by tables/combat.ts
 * (an override table, no record gate). Still withheld: every other Wave 2 / 3 feature; buff / call stay value-gated
 * until K5.
 *
 * K4 boss phases and arenas (package 2C): monster `phases` (LoadMonsters.cpp → MonsterDef::phases, rows checked here
 * first by tables/monsters.ts; MonsterSystem::TickPhases enters them, ticks the arenas, stands the phase summons up and
 * resolves Feed).
 *
 * K5 packs, morale, kite and block (package 2D): monster `packAggro`, `kite`, `block`, `morale`, `aura` (LoadMonsters.cpp
 * → MonsterDef; checked here first by tables/monsters.ts; MonsterSystem's pack alarm, Flee, kite step, shield wall and
 * auras, CombatSystem's block), map `spawns[].mix` / `leader` (LoadWorld.cpp → MapSpawnDef; checked by tables/maps.ts;
 * SpawnZonePopulation spawns the mix as one pack), and the ability kinds buff / call (value gates lifted: they run as casts
 * between swings).
 *
 * K6 status, permanent rewards, world flags, NPC lines and spawn variants (package 2E): quest `setsFlags` (LoadQuests.cpp →
 * QuestDef::setsFlags; set on the turn-in, saved `worldFlags`) and `rewards.permanent` (→ QuestPermanentRewardDef; once
 * per quest and difficulty, saved `permanentRewards`), map `spawns[].variants` (LoadWorld.cpp → MapSpawnVariantDef;
 * MonsterSystem's spawn and respawn), NPC `lines` / `visibleWhen` (LoadQuests.cpp → NpcDef; DataStore's visibility
 * validator, mirrored in tables/world.ts), all checked here first by tables/quests.ts, maps.ts and world.ts; and two
 * override-table features (remake.ts REMAKE_TABLE_FEATURES): `status.ashnumb` (the `statusEffects` row, tables/combat.ts,
 * and the `ashnumb` value on monster statuses) and `events.ambushChampion` (random_events.json zones.<zone>
 * .ambushChampion, tables/world.ts; RandomEventSystem's champion pack).
 *
 * 2F review: `events.ambushVariants` (random_events.json zones.<zone>.ambushVariants and ambushChampion.notFlag,
 * tables/world.ts; RandomEventSystem picks the ambush list and the champion draw by world flag). The ability fields the
 * review added inside `abilities[]` (an optional clip for a hazard / call, `dash`, a status-only dmgMul 0) ride on
 * `monster.abilities` (checked by tables/monsters.ts; the core reads them in the same change).
 *
 * K7 sub-dungeon travel and the cleanse (package 3A): a quest objective's `zone` (LoadQuests.cpp ->
 * QuestObjectiveDef::zone: the guide's way there, its nodes / marks / explore spot in that zone), the `clear_area`
 * objective with `maxRemaining` / `after` (QuestWorld::CheckClearArea: the sub-dungeon's cleansedFlag, EvAreaCleansed),
 * a hand-authored sub-dungeon's map (`tiles`, `collisions`, `decorations`, the presentation fields and the K5 / K6 / K7
 * spawn fields: LoadWorld.cpp -> SubDungeonDef::map, the zone ZoneRuntime enters) and its `cleansedFlag`, and the map
 * spawn `dormant` block (MonsterSystem: no patrol, the wake range, the Rise on waking). Shapes are checked first by
 * tables/quests.ts (checkK7Quest) and tables/maps.ts (checkSubDungeon).
 *
 * 3B review: a sub-dungeon spawn's `guard` (LoadWorld.cpp -> MapSpawnDef::guard; MonsterSystem::
 * SpawnSubDungeonMiniBoss: the guardian joins that entry's pack). Checked by tables/maps.ts (checkSubDungeon).
 *
 * Stage H: a map spawn's `at` (LoadWorld.cpp -> MapSpawnDef::pos, with the entry's col / row kept as
 * MapSpawnDef::generatorAnchor: MapGen reads the anchor, so a pack moves without the golden map). A generated map only,
 * a walkable tile of the generated map outside every camp's safe radius; checked by tables/maps.ts.
 *
 * Phase 4, package 4K (chapter2.md §20; DECISIONS DR18): `config.chapters` - GameData/config.ts `chapters` (monster_ai.json
 * port.chapters -> MonsterAiDef::chapters, read per zone by DataStore::FindChapter) and `sealedGates` with `openWhen`
 * (world_constants.json sealedGates -> WorldConstants::sealedGates; ZoneRuntime::RefreshExitSeals); `monster.tether` - a
 * monster's base tether in phase 0 (LoadMonsters.cpp -> MonsterDef::tether); `setPiece.when` - a set piece shown by
 * world flags (LoadSetPieces.cpp -> SetPieceDef::when; world/SetPieces.h SetPieceShownNow). Checked by tables/monsters.ts,
 * tables/world.ts and tables/setpieces.ts.
 */
export const REMAKE_SCHEMA: readonly string[] = [
  'quest.progressKey', 'quest.choiceLabels', 'quest.choiceFlags', 'quest.defendWaves', 'quest.defendApproach',
  'map.sealedEntrances', 'map.presentationTheme', 'map.regions',
  'map.spawnAt',
  'story.focusAnim',
  'story.triggerWhileQuest',
  'monster.abilities', 'monster.damageType', 'monster.hitCap',
  'monster.family', 'monster.onDeath', 'monster.corpse', 'monster.riseAgain', 'monster.abilityRaise', 'monster.abilitySummon',
  'map.corpseSeeds',
  'monster.phases',
  'monster.packAggro', 'monster.kite', 'monster.block', 'monster.morale', 'monster.aura', 'monster.abilityBuff',
  'monster.abilityCall', 'map.spawnMix',
  'quest.setsFlags', 'quest.permanentRewards', 'map.spawnVariants', 'npc.lines', 'npc.visibleWhen', 'status.ashnumb',
  'events.ambushChampion', 'quest.huntAbilities',
  'events.ambushVariants',
  'quest.objectiveZone', 'quest.clearArea', 'subDungeon.map', 'subDungeon.cleansedFlag', 'map.spawnDormant',
  'subDungeon.spawnGuard',
  // Phase 4 (package 4K, chapter2.md §20; DECISIONS DR18): [R1] the chapter table and the sealed gates, [R6] a monster's
  // base tether, [R5] a set piece's `when`.
  'config.chapters', 'monster.tether', 'setPiece.when',
];

export interface RunOptions {
  repoRoot: string;
  outRoot: string;
  check: boolean;
  committedRoot: string;
  /** unreal/GameData/redirects.json as run.mjs loaded it, and the web paths its plugin redirected during this run. */
  redirects: { file: string; modules: Readonly<Record<string, string>>; snapshots: Readonly<Record<string, string>>;
    hits: ReadonlySet<string> };
  /** The unreal/GameData modules Vite loaded during this run (run.mjs `load` hook). */
  gameDataLoaded: ReadonlySet<string>;
}

const GAMEDATA = 'unreal/GameData';
/**
 * GameData modules that hold only types (erased at load: `import type`), so the export never loads them. Every other
 * GameData module must be loaded, and these may not export a value (a value would need loading to take effect).
 */
const TYPE_ONLY_MODULES = ['unreal/GameData/types.ts', 'unreal/GameData/story/types.ts', 'unreal/GameData/autopilot/types.ts'];

/** Self-test: every redirect target exists and every redirected web path was loaded (a stale entry fails the export). */
function checkRedirects(opts: RunOptions): void {
  const { file, modules, hits } = opts.redirects;
  for (const [web, gd] of Object.entries(modules)) {
    assert(existsSync(resolve(opts.repoRoot, gd)), `${file}: stale redirect ${web} -> ${gd}: the target does not exist`);
    assert(hits.has(web), `${file}: stale redirect ${web} -> ${gd}: no module imported ${web} during the export ` +
      '(the web module is no longer used, or the entry is a typo); remove or fix the entry');
  }
}

/**
 * Self-test: every unreal/GameData module was loaded by the export. A module nothing loads is content that silently does
 * not ship — a redirects.json entry was dropped (the web module is exported instead) or a new module was never wired
 * (no redirect, no exporter table).
 */
function checkGameDataLoaded(opts: RunOptions): string[] {
  const all = listFiles(resolve(opts.repoRoot, GAMEDATA)).map(f => `${GAMEDATA}/${f.replace(/\\/g, '/')}`)
    .filter(f => /\.(ts|mts|js|mjs)$/.test(f) && !f.endsWith('.d.ts')).sort();
  for (const t of TYPE_ONLY_MODULES) {
    assert(all.includes(t), `main.ts TYPE_ONLY_MODULES: ${t} does not exist (stale entry)`);
    const value = readFileSync(resolve(opts.repoRoot, t), 'utf8').split('\n')
      .find(l => /^\s*export\s+(?!type\b|interface\b)/.test(l));
    assert(!value, `${t} is listed as type-only (main.ts TYPE_ONLY_MODULES) but exports a value: ${value?.trim()}`);
  }
  const redirectedTo = new Map(Object.entries(opts.redirects.modules).map(([web, gd]) => [gd, web]));
  for (const f of all) {
    if (TYPE_ONLY_MODULES.includes(f) || opts.gameDataLoaded.has(f)) continue;
    assert(false, `GameData module ${f} is never loaded during the export, so its content does not ship: ` + (redirectedTo.has(f)
      ? `nothing imports ${redirectedTo.get(f)} any more (stale redirect)`
      : `add its ${opts.redirects.file} entry (the web module it replaces) or the exporter table that reads it`));
  }
  return all.filter(f => opts.gameDataLoaded.has(f));
}

function listFiles(dir: string, base = dir): string[] {
  if (!existsSync(dir)) return [];
  return readdirSync(dir, { withFileTypes: true }).flatMap(e => {
    const p = resolve(dir, e.name);
    return e.isDirectory() ? listFiles(p, base) : [relative(base, p)];
  });
}

export async function run(opts: RunOptions): Promise<boolean> {
  setRepoRoot(opts.repoRoot);
  setRedirects(opts.redirects.modules);
  configureRemakeSchema(REMAKE_SCHEMA);
  validateOverrides();
  const ctx: Ctx = { repoRoot: opts.repoRoot, outRoot: opts.outRoot, check: opts.check, committedRoot: opts.committedRoot };

  // No web module may make the export depend on Math.random (some draw at load time): pin it.
  const savedRandom = Math.random;
  Math.random = mulberry32(0x5eed);
  const tables: TableResult[] = [];
  const golden: GoldenFile[] = [];
  try {
    const modules = [
      () => import('./tables/skills'),
      () => import('./tables/combat'),
      () => import('./tables/items'),
      () => import('./tables/monsters'),
      () => import('./tables/maps'),
      () => import('./tables/world'),
      () => import('./tables/quests'),
      () => import('./tables/story'),
      () => import('./tables/pets'),
      () => import('./tables/audio'),
      () => import('./tables/ui'),
      () => import('./tables/assets'),
      // The bot's routes check their ids against the content tables above (implementation-plan.md §6).
      () => import('./tables/autopilot'),
      // The UE set-piece layer (implementation-plan.md §4 U4): anchors checked against the maps, quests and lore.
      () => import('./tables/setpieces'),
      // Last: the i18n orphan sweep and key parity read every other exported table (the second argument).
      () => import('./tables/i18n'),
    ];
    for (const load of modules) {
      const mod = await load() as Record<string, unknown>;
      for (const [name, fn] of Object.entries(mod)) {
        if (!name.startsWith('export') || typeof fn !== 'function') continue;
        const out = await (fn as (c: Ctx, t: readonly TableResult[]) => Promise<TableOut> | TableOut)(ctx, tables);
        if (Array.isArray(out)) tables.push(...out);
        else { tables.push(...out.tables); golden.push(...out.golden); }
      }
    }
  } finally {
    Math.random = savedRandom;
  }

  // Remake self-tests and provenance (no-ops while GameData equals the web content).
  checkRedirects(opts);
  const loaded = checkGameDataLoaded(opts);
  checkOverridesApplied();
  const diverged = divergedRedirects(opts.repoRoot, opts.redirects.file, opts.redirects.modules, opts.redirects.snapshots);
  // A file is built from a remade module when its `source` (written) or `deps` (provenance only: modules it reads through
  // web code, e.g. the map generator's landmarks) cites the module's web path.
  const cite = (file: string, refs: readonly string[]) => {
    const cited = Object.fromEntries(Object.entries(diverged).filter(([web]) => refs.some(s => sourceCites(s, web))));
    if (Object.keys(cited).length) noteModules(file, cited);
  };
  for (const t of tables) cite(t.file, [...t.source, ...(t.deps ?? [])]);
  for (const g of golden) cite(g.path, g.deps);
  const written = new Set([...tables.map(t => t.file), ...golden.map(g => g.path)]);
  for (const f of remakeFiles()) assert(written.has(f), `remake record for ${f}, which no table or golden fixture wrote`);
  for (const t of tables) {
    const block = remakeBlock(t.file);
    if (!block) continue;
    assert(!('remake' in t.data), `${t.file}: the table already has a 'remake' key`);
    t.data = { ...t.data, remake: block };
  }
  for (const g of golden) {
    const block = remakeBlock(g.path);
    if (!block) continue;
    const doc = JSON.parse(g.text) as Record<string, unknown>;
    assert(!('remake' in doc), `${g.path}: the fixture already has a 'remake' key`);
    g.text = formatJson({ ...doc, remake: block }) + '\n';
  }

  // Write tables + index.
  const seen = new Set<string>();
  const index: Record<string, unknown>[] = [];
  for (const t of tables.sort((a, b) => (a.file < b.file ? -1 : a.file > b.file ? 1 : 0))) {
    if (seen.has(t.file)) throw new Error(`two tables write ${t.file}`);
    seen.add(t.file);
    const text = writeTable(ctx, t);
    index.push({ file: t.file, counts: t.counts, bytes: new TextEncoder().encode(text).length, sha256: sha256(text) });
  }
  for (const g of golden) writeText(resolve(ctx.outRoot, g.path), g.text);
  const indexText = formatJson({
    schemaVersion: SCHEMA_VERSION,
    source: ['unreal/Tools/export-data'],
    generator: 'node unreal/Tools/export-data/run.mjs',
    files: index,
    golden: golden.map(g => ({ path: g.path, sha256: sha256(g.text) })),
  }) + '\n';
  writeText(resolve(ctx.outRoot, 'Data/index.json'), indexText);

  // Summary.
  console.log(`\nExported ${tables.length} tables to ${relative(opts.repoRoot, resolve(ctx.outRoot, 'Data')) || ctx.outRoot}`);
  for (const t of tables) {
    const counts = Object.entries(t.counts).map(([k, v]) => `${k} ${v}`).join(', ');
    console.log(`  ${t.file.padEnd(26)} ${counts}`);
  }
  console.log(`  + ${golden.length} golden fixtures under CoreTests/golden/`);
  const redirected = Object.keys(opts.redirects.modules).length;
  console.log(`  remake: ${redirected} module(s) redirected to unreal/GameData (${Object.keys(diverged).length} remade), ` +
    `REMAKE_SCHEMA [${REMAKE_SCHEMA.join(', ')}], remake blocks in ${remakeFiles().length ? remakeFiles().join(', ') : 'no file'}`);
  for (const w of withheldSummary()) console.log(`  remake: withheld ${w}`);
  console.log(`  remake: GameData modules loaded: ${loaded.map(f => f.slice(GAMEDATA.length + 1)).join(', ')} ` +
    `(type-only: ${TYPE_ONLY_MODULES.map(f => f.slice(GAMEDATA.length + 1)).join(', ')})`);

  if (!opts.check) return true;
  // --check: compare with the committed tree — every committed Data file (but the hand-written README) and every file in
  // the golden fixture folders the export writes, so a table or fixture the export no longer produces shows up too.
  let same = true;
  const posixPath = (f: string) => f.replace(/\\/g, '/');
  const produced = new Set([...listFiles(resolve(ctx.outRoot, 'Data')).map(f => `Data/${posixPath(f)}`), ...golden.map(g => g.path)]);
  const goldenDirs = [...new Set(golden.map(g => dirname(g.path)))];
  const committed = new Set([
    ...listFiles(resolve(opts.committedRoot, 'Data')).map(f => `Data/${posixPath(f)}`).filter(f => f !== 'Data/README.md'),
    ...goldenDirs.flatMap(d => listFiles(resolve(opts.committedRoot, d)).map(f => `${d}/${posixPath(f)}`)),
  ]);
  for (const f of new Set([...produced, ...committed])) {
    const a = resolve(ctx.outRoot, f);
    const b = resolve(opts.committedRoot, f);
    if (!existsSync(a) || !existsSync(b) || readFileSync(a, 'utf8') !== readFileSync(b, 'utf8')) {
      console.log(`  DIFF ${f}`);
      same = false;
    }
  }
  console.log(same ? 'check: committed data is up to date' : 'check: committed data is STALE — re-run the exporter');
  return same;
}
