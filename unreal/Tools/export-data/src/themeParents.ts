/**
 * terrain_styles.json `themeParents` (presentation theme -> parent theme; GameData/world.ts
 * REMAKE_OVERRIDES.themeParents): the checks the export runs, kept free of imports so
 * scripts/theme_parents_test.mjs can load this file with Node alone.
 *
 * - both ends are known themes (terrain styles),
 * - no chain loops,
 * - a chain names at most MAX_THEME_CHAIN themes, the theme itself included (the UE module walks no further:
 *   AbyssThemeRules::MaxThemeChain; a longer chain would be cut there and only reported at the zone build),
 * - the table equals the Blender kit's (unreal/Art/blender/kit/theme.py THEMES[...]["parent"], plus its
 *   PARENTS_PENDING_DATA table): the art ships its `<id>@<theme>` variants along the kit's chain, the game looks them up
 *   along this one. Phase 4 (DECISIONS DR18 [R7]): a theme the data gives a parent that the kit file does not list at all
 *   is not a mismatch but an asset handoff (the art lane adds its THEMES row; kitThemeHandoffs); a theme the kit lists
 *   with another parent (or none) still fails.
 * - Phase 4 [R7]: both ends are known themes - a terrain style or a presentation / mood theme the core knows (MapTheme,
 *   abyss/base/Enums.h) - and every chain reaches a theme with a terrain style (the ground the UE terrain and the minimap
 *   fall back to along the parents: AbyssMinimapRules::StyleChain).
 */

/** AbyssThemeRules::MaxThemeChain (Source/Abyssfire/Private/World/AbyssThemeRules.h). */
export const MAX_THEME_CHAIN = 8;

/** The kit's theme module, from the repo root. */
export const KIT_THEME_FILE = 'unreal/Art/blender/kit/theme.py';

/** The problems of a parent table, one sentence each (empty: valid). `where` prefixes each entry's name. */
export function themeParentProblems(parents: Readonly<Record<string, unknown>>, known: ReadonlySet<string>, where: string,
  styled: ReadonlySet<string> = known): string[] {
  const problems: string[] = [];
  for (const [theme, parent] of Object.entries(parents)) {
    const at = `${where}.${theme}`;
    if (typeof parent !== 'string' || parent === '') {
      problems.push(`${at}: the parent must be a theme name`);
      continue;
    }
    if (!known.has(theme)) problems.push(`${at}: '${theme}' is not a terrain style (terrain_styles.json themes)`);
    if (!known.has(parent)) problems.push(`${at}: parent '${parent}' is not a terrain style (terrain_styles.json themes)`);
    const chain = [theme];
    let looped = false;
    for (let t: unknown = parent; typeof t === 'string' && t !== ''; t = parents[t]) {
      if (chain.includes(t)) {
        problems.push(`${at}: the parent chain loops at '${t}' (${chain.join(' -> ')} -> ${t})`);
        looped = true;
        break;
      }
      chain.push(t);
    }
    if (!looped && !chain.some(t => styled.has(t))) {
      problems.push(`${at}: no theme of its chain (${chain.join(' -> ')}) has a terrain style (terrain_styles.json themes)`);
    }
    if (!looped && chain.length > MAX_THEME_CHAIN) {
      problems.push(`${at}: the parent chain names ${chain.length} themes (${chain.join(' -> ')}); the game walks ` +
        `${MAX_THEME_CHAIN} at the most (AbyssThemeRules::MaxThemeChain)`);
    }
  }
  return problems;
}

/**
 * theme -> parent as kit/theme.py's THEMES literal states it. The module is plain data (`"<theme>": {` at one
 * indent level, `"parent": "<theme>",` inside); a THEMES block this reader cannot find is an error, not an empty table.
 */
export function kitThemeParents(source: string): { themes: string[]; parents: Record<string, string> } {
  const lines = source.split(/\r?\n/);
  const start = lines.findIndex(l => /^THEMES\b.*=\s*\{\s*$/.test(l));
  if (start < 0) throw new Error(`${KIT_THEME_FILE}: no 'THEMES = {' block (the exporter reads the kit's theme parents from it)`);
  const themes: string[] = [];
  const parents: Record<string, string> = {};
  let current: string | undefined;
  let closed = false;
  for (let i = start + 1; i < lines.length; i++) {
    const line = lines[i];
    if (/^\}/.test(line)) { closed = true; break; }
    const head = /^ {4}"([A-Za-z0-9_]+)":\s*\{/.exec(line);
    if (head) {
      current = head[1];
      themes.push(current);
      continue;
    }
    const parent = /^\s+"parent":\s*"([A-Za-z0-9_]+)"/.exec(line);
    if (parent) {
      if (current === undefined) throw new Error(`${KIT_THEME_FILE}:${i + 1}: a "parent" outside a theme`);
      if (current in parents) throw new Error(`${KIT_THEME_FILE}:${i + 1}: theme '${current}' has two parents`);
      parents[current] = parent[1];
    }
  }
  if (!closed || themes.length === 0) throw new Error(`${KIT_THEME_FILE}: the THEMES block could not be read`);
  // The parents the art keeps out of THEMES until the data has them (one line: `PARENTS_PENDING_DATA: ... = {"theme":
  // "parent", ...}`); a theme with a parent in both places is an error.
  const pending = lines.find(l => /^PARENTS_PENDING_DATA\b/.test(l));
  if (pending !== undefined) {
    const body = /=\s*\{(.*)\}\s*(#.*)?$/.exec(pending);
    if (!body) throw new Error(`${KIT_THEME_FILE}: PARENTS_PENDING_DATA is not a one-line {"theme": "parent", ...} table`);
    for (const m of body[1].matchAll(/"([A-Za-z0-9_]+)"\s*:\s*"([A-Za-z0-9_]+)"/g)) {
      if (m[1] in parents) throw new Error(`${KIT_THEME_FILE}: theme '${m[1]}' has a parent in THEMES and in PARENTS_PENDING_DATA`);
      parents[m[1]] = m[2];
    }
  }
  return { themes, parents };
}

/**
 * Phase 4 (DECISIONS DR18 [R7]): the data's themes with a parent that the kit file does not list at all (no THEMES row):
 * the art for them does not exist yet, so the parent is recorded as an asset handoff instead of failing the export.
 */
export function kitThemeHandoffs(data: Readonly<Record<string, unknown>>, kitThemes: readonly string[]): string[] {
  return Object.keys(data).filter(t => !kitThemes.includes(t)).sort();
}

/** The differences between the data's table and the kit's (empty: they agree). */
export function kitParentMismatches(data: Readonly<Record<string, unknown>>, kit: Readonly<Record<string, string>>,
  kitThemes?: readonly string[]): string[] {
  const problems: string[] = [];
  const handoff = new Set(kitThemes ? kitThemeHandoffs(data, kitThemes) : []);
  for (const theme of [...new Set([...Object.keys(data), ...Object.keys(kit)])].sort()) {
    if (handoff.has(theme) && !(theme in kit)) continue;  // absent from the kit file: an asset handoff (kitThemeHandoffs)
    const a = data[theme];
    const b = kit[theme];
    if (a === b) continue;
    problems.push(`theme '${theme}': terrain_styles.json themeParents says ${a === undefined ? 'no parent' : `'${String(a)}'`}, ` +
      `${KIT_THEME_FILE} says ${b === undefined ? 'no parent' : `'${b}'`}`);
  }
  return problems;
}
