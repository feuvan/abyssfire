#include "abyss/base/Platform.h"

#include "JsonReader.h"

namespace abyss::dataload {
namespace {

// Fills a per-enum array from {enumName: value}. Every enum value must be present: a missing key would silently keep a
// zero entry (dodge distance 0, an all-zero hit profile), so it is reported as an error with the JSON path.
template <class E, class T, size_t N>
void ReadKeyed(const JNode& obj, std::array<T, N>& out, T (*read)(const JNode&)) {
  std::array<bool, N> seen{};
  for (const auto& [k, n] : obj.SelfMembers()) {
    E e{};
    if (!ParseEnum(k, e)) {
      n.Error("unknown key '" + k + "'");
      continue;
    }
    out[EnumIndex(e)] = read(n);
    seen[EnumIndex(e)] = true;
  }
  if (!obj.Exists()) return;  // SelfMembers already reported the missing table
  for (size_t i = 0; i < N; ++i) {
    if (!seen[i]) obj.Error("missing key '" + std::string(EnumName(static_cast<E>(i))) + "'");
  }
}

// A [a, b] number pair; a wrong length is an error (never a silent default).
bool ReadNumPair(const JNode& n, std::string_view key, double& a, double& b) {
  const std::vector<double> v = n.NumList(key);
  if (v.size() != 2) {
    n.Child(key).Error("expected [a, b]");
    return false;
  }
  a = v[0];
  b = v[1];
  return true;
}
bool ReadIntPair(const JNode& n, std::string_view key, int32_t& a, int32_t& b) {
  const std::vector<int32_t> v = n.IntList(key);
  if (v.size() != 2) {
    n.Child(key).Error("expected [a, b]");
    return false;
  }
  a = v[0];
  b = v[1];
  return true;
}

double ReadNum(const JNode& n) { return n.AsNum(); }
uint32_t ReadColor(const JNode& n) { return n.AsColor(); }

AnimConfigDef ReadAnimConfig(const JNode& n) {
  AnimConfigDef a;
  a.idleBobAmount = n.Num("idleBobAmount");
  a.idleBobSpeed = n.Num("idleBobSpeed");
  a.idleScalePulse = n.Num("idleScalePulse");
  a.idleSwayX = n.Num("idleSwayX");
  a.walkBobAmount = n.Num("walkBobAmount");
  a.walkBobSpeed = n.Num("walkBobSpeed");
  a.walkTilt = n.Num("walkTilt");
  a.walkSquash = n.Num("walkSquash");
  a.attackLunge = n.Num("attackLunge");
  a.attackDuration = n.Num("attackDuration");
  a.attackSquash = n.Num("attackSquash");
  a.attackWindup = n.Num("attackWindup");
  a.attackShake = n.Bool("attackShake");
  a.attackContact = n.Num("attackContact");
  a.castLean = n.Num("castLean");
  a.castDuration = n.Num("castDuration");
  a.castGlow = n.Bool("castGlow");
  a.dodgeDuration = n.Num("dodgeDuration");
  a.hurtKnockback = n.Num("hurtKnockback");
  a.hurtDuration = n.Num("hurtDuration");
  a.hurtFlash = n.Bool("hurtFlash");
  a.deathStyle = n.Str("deathStyle");
  a.deathDuration = n.Num("deathDuration");
  a.idleFrameRate = n.Num("idleFrameRate");
  a.walkFrameRate = n.Num("walkFrameRate");
  a.attackFrameRate = n.Num("attackFrameRate");
  a.castFrameRate = n.Num("castFrameRate");
  a.hurtFrameRate = n.Num("hurtFrameRate");
  a.dodgeFrameRate = n.Num("dodgeFrameRate");
  a.deathFrameRate = n.Num("deathFrameRate");
  return a;
}

RigContactDef ReadRigContact(const JNode& n) {
  RigContactDef c;
  c.attackFrames = n.Int("attackFrames");
  c.attackFps = n.Num("attackFps");
  c.contactFrame = n.Int("contactFrame");
  c.contactMsAtSpeed1 = n.Num("contactMsAtSpeed1");
  c.frameContactMs = n.Num("frameContactMs");
  if (n.Has("castReleaseMs")) {
    c.hasCastReleaseMs = true;
    c.castReleaseMs = n.Num("castReleaseMs");
  }
  c.fullSpeedBelowIntervalMs = n.Num("fullSpeedBelowIntervalMs");
  return c;
}

HitProfileDef ReadHitProfile(const JNode& n) {
  HitProfileDef p;
  p.targetStopMs = n.Num("targetStopMs");
  p.attackerStopMs = n.Num("attackerStopMs");
  p.flashMs = n.Num("flashMs");
  p.recoil = n.Num("recoil");
  p.shakeMs = n.Num("shakeMs");
  p.shakeIntensity = n.Num("shakeIntensity");
  p.sparks = n.Int("sparks");
  p.ringRadius = n.Num("ringRadius");
  return p;
}

}  // namespace

void LoadCombatInputFile(const JNode& r, CombatTables& out) {
  CombatInputDef& c = out.input;
  c.inputBufferMs = r.Num("inputBufferMs");
  const JNode d = r.Child("dodge");
  c.dodgeCooldownMs = d.Num("cooldownMs");
  c.dodgeInvulnerabilityMs = d.Num("invulnerabilityMs");
  ReadKeyed<ClassId>(d.Child("distanceTiles"), c.dodgeDistanceTiles, &ReadNum);
  c.dodgeStepTiles = d.Num("stepTiles");
  c.dodgeMinTiles = d.Num("minTiles");
  ReadNumPair(d, "defaultDirection", c.dodgeDefaultDirX, c.dodgeDefaultDirY);
  const JNode g = r.Child("gamepad");
  c.gamepadDodgeButton = g.Int("dodgeButton");
  c.gamepadTargetCycleButton = g.Int("targetCycleButton");
  c.gamepadSkillButtons = g.IntList("skillButtons");
  c.targetCycleRangeTiles = r.Num("targetCycleRangeTiles");
  c.monsterSwingScanRadiusTiles = r.Num("monsterSwingScanRadiusTiles");
  c.monsterMeleeReachMul = r.Child("monsterMeleeReach").Num("mul");
  c.monsterMeleeReachAdd = r.Child("monsterMeleeReach").Num("add");
  c.monsterRangedThreshold = r.Num("monsterRangedThreshold");
  c.monsterProjectileMsPerPx = r.Child("monsterProjectileMs").Num("msPerPx");
  c.monsterProjectileMinMs = r.Child("monsterProjectileMs").Num("minMs");
  c.monsterProjectileMaxMs = r.Child("monsterProjectileMs").Num("maxMs");
  c.combatStateOffDebounceMs = r.Num("combatStateOffDebounceMs");
  c.monsterRespawnMs = r.Num("monsterRespawnMs");
  c.holdMoveRepathMs = r.Num("holdMoveRepathMs");
}

void LoadProjectileTimingFile(const JNode& r, CombatTables& out) {
  ProjectileTimingTable& p = out.projectiles;
  p.isoTileWidthPx = r.Child("isoPx").Num("tileWidth");
  p.isoTileHeightPx = r.Child("isoPx").Num("tileHeight");
  p.pxPerTileProjectile = r.Child("portPxPerTile").Num("projectileAndArrow");
  p.pxPerTileVfx = r.Child("portPxPerTile").Num("vfxSize");
  p.chestHeightPx = r.Num("chestHeightPx");
  p.monsterProjectileMsPerPx = r.Child("monsterProjectile").Num("msPerPx");
  p.monsterProjectileMinMs = r.Child("monsterProjectile").Num("minMs");
  p.monsterProjectileMaxMs = r.Child("monsterProjectile").Num("maxMs");
  for (const auto& [k, n] : r.Members("heroBeats")) {
    ClassId c{};
    if (!ParseEnum(k, c)) {
      n.Error("unknown class");
      continue;
    }
    p.heroContactMsAtSpeed1[EnumIndex(c)] = n.Num("contactMsAtSpeed1");
    p.heroCastReleaseMs[EnumIndex(c)] = n.Num("castReleaseMs");
  }
  // skillProjectiles / skillArrowDelay / skillAoeDelayMs duplicate classes.json derived fields (cross-checked).
}

void LoadAnimTimingFile(const JNode& r, CombatTables& out) {
  AnimTimingTable& a = out.anim;
  a.transitions.clear();
  ReadKeyed<AnimRig>(r.Child("presets"), a.presets, &ReadAnimConfig);
  ReadKeyed<AnimRig>(r.Child("contact"), a.contact, &ReadRigContact);
  a.fallbackPreset = r.Enum<AnimRig>("fallbackPreset");
  a.castPhaseCharge = r.Child("castPhases").Num("charge");
  a.castPhaseRelease = r.Child("castPhases").Num("release");
  a.castPhaseRecover = r.Child("castPhases").Num("recover");
  a.attackWindupOfContact = r.Child("attackPhases").Num("windupOfContact");
  a.attackStrikeOfContact = r.Child("attackPhases").Num("strikeOfContact");
  a.attackRecoverMinMs = r.Child("attackPhases").Num("recoverMinMs");
  a.attackSpeedIntervalFactor = r.Child("attackSpeedScale").Num("intervalFactor");
  a.attackSpeedScaleMin = r.Child("attackSpeedScale").Num("min");
  a.attackSpeedScaleMax = r.Child("attackSpeedScale").Num("max");
  for (const auto& [k, n] : r.Members("transitionsMs")) {
    const size_t arrow = k.find("->");
    if (arrow == std::string::npos) {
      n.Error("transition key must be 'from->to'");
      continue;
    }
    a.transitions.push_back(AnimTransition{k.substr(0, arrow), k.substr(arrow + 2), n.AsNum()});
  }
  a.transitionDefaultMs = r.Num("transitionDefaultMs");
  // heroSheet / monsterSheet / legacyImpactDelay are 2D-sheet facts kept for reference only.
}

void LoadHitFeedbackFile(const JNode& r, CombatTables& out) {
  HitFeedbackTable& h = out.hitFeedback;
  ReadKeyed<HitWeight>(r.Child("profiles"), h.profiles, &ReadHitProfile);
  h.heavyRatio = r.Child("classify").Num("heavyRatio");
  h.normalRatio = r.Child("classify").Num("normalRatio");
  h.monsterHitAttackerStopFactor = r.Num("monsterHitAttackerStopFactor");
  h.eliteKillSlowMoDurationMs = r.Child("eliteKillSlowMotion").Num("durationMs");
  h.eliteKillSlowMoTimeScale = r.Child("eliteKillSlowMotion").Num("timeScale");
  ReadKeyed<ClassId>(r.Child("classImpactColors"), h.classImpactColors, &ReadColor);
  h.fallbackImpactColor = r.Color("fallbackImpactColor");
  const JNode aoe = r.Child("aoeHitShake");
  h.aoeHitShakeDurationMs = aoe.Num("durationMs");
  h.aoeHitShakeBase = aoe.Num("base");
  h.aoeHitShakePerHit = aoe.Num("perHit");
  const JNode ph = r.Child("playerHitShake");
  h.playerHitShakeCritMs = ph.Child("crit").Num("durationMs");
  h.playerHitShakeCritIntensity = ph.Child("crit").Num("intensity");
  const JNode ni = ph.Child("normal").Child("intensity");
  h.playerHitShakePerRatio = ni.Num("perRatio");
  h.playerHitShakeMin = ni.Num("min");
  h.playerHitShakeMax = ni.Num("max");
  const JNode nd = ph.Child("normal").Child("durationMs");
  h.playerHitShakeMsBase = nd.Num("base");
  h.playerHitShakeMsPerRatio = nd.Num("perRatio");
  h.playerHitShakeMsMin = nd.Num("min");
  h.playerHitShakeMsMax = nd.Num("max");
  h.shakeThrottleMs = r.Num("shakeThrottleMs");
  // Skill-authored FxEngine shakes (combat-feel 11.5); skill ids are checked in DataStore::Finalize.
  const JNode ss = r.Child("skillShakes");
  h.skillShakeThrottleMs = ss.Num("throttleMs");
  h.skillShakes.clear();
  for (const auto& [id, n] : ss.Members("skills")) {
    SkillShakeDef d;
    d.skillId = id;
    d.durationMs = n.Num("durationMs");
    d.intensity = n.Num("intensity");
    d.delayMs = n.Num("delayMs");
    d.at = n.Enum<SkillShakeAnchor>("at");
    if (!(d.durationMs > 0) || !(d.intensity > 0) || d.delayMs < 0) {
      n.Error("expected durationMs > 0, intensity > 0, delayMs >= 0");
    }
    h.skillShakes.push_back(std::move(d));
  }
  h.painTintColor = r.Child("painTint").Color("color");
  h.painTintMs = r.Child("painTint").Num("durationMs");
  const JNode v = r.Child("lowHpVignette");
  h.lowHpBelowRatio = v.Num("belowHpRatio");
  h.lowHpStrengthBase = v.Child("strength").Num("base");
  h.lowHpStrengthPerSeverity = v.Child("strength").Num("perSeverity");
  h.lowHpPulse = v.Child("strength").Num("pulse");
  h.lowHpPulseRate = v.Child("strength").Num("pulseRate");
  h.lowHpRadiusBase = v.Child("radius").Num("base");
  h.lowHpRadiusPerSeverity = v.Child("radius").Num("perSeverity");
}

void LoadEliteAffixesFile(const JNode& r, CombatTables& out) {
  EliteAffixTable& e = out.eliteAffixes;
  for (size_t i = 0; i < e.defs.size(); ++i) {  // a type the file does not define keeps its own type (never rolled)
    e.defs[i] = EliteAffixDef();
    e.defs[i].type = static_cast<EliteAffixType>(i);
  }
  e.order = r.EnumList<EliteAffixType>("order");
  for (const auto& [k, n] : r.Members("definitions")) {
    EliteAffixType t{};
    if (!ParseEnum(k, t)) {
      n.Error("unknown elite affix");
      continue;
    }
    // Every key known (dark remake K3 adds the optional onDeath / riseAgain / families; a misspelt one would be lost).
    for (const auto& [key, child] : n.SelfMembers(true)) {
      static constexpr std::string_view kKnown[] = {
          "type", "name", "nameEn", "damageMult", "speedMult", "hpMult", "defenseMult", "extraFireDamage",
          "teleportCooldownMs", "curseAuraRadius", "curseAuraReduction", "lifestealFraction", "freezeChance", "vfxColor",
          "lootQualityBonus", "onDeath", "riseAgain", "families"};
      bool known = false;
      for (std::string_view kk : kKnown) known = known || kk == key;
      if (!known) child.Error("unknown elite affix field '" + key + "'");
    }
    EliteAffixDef& d = e.defs[EnumIndex(t)];
    d.type = n.Enum<EliteAffixType>("type");
    if (d.type != t) n.Child("type").Error("differs from its key");
    d.name = n.Str("name");
    d.nameEn = n.Str("nameEn", "");
    d.damageMult = n.Num("damageMult");
    d.speedMult = n.Num("speedMult");
    d.hpMult = n.Num("hpMult");
    d.defenseMult = n.Num("defenseMult");
    d.extraFireDamage = n.Num("extraFireDamage");
    d.teleportCooldownMs = n.Num("teleportCooldownMs");
    d.curseAuraRadius = n.Num("curseAuraRadius");
    d.curseAuraReduction = n.Num("curseAuraReduction");
    d.lifestealFraction = n.Num("lifestealFraction");
    d.freezeChance = n.Num("freezeChance");
    d.vfxColor = n.Color("vfxColor");
    d.lootQualityBonus = n.Num("lootQualityBonus");
    // Dark remake K3 (implementation-plan.md 3 K3, monsters.md 3).
    if (n.Has("onDeath")) d.onDeath = ReadMonsterOnDeath(n.Child("onDeath"));
    if (n.Has("riseAgain")) d.riseAgain = ReadMonsterRiseAgain(n.Child("riseAgain"));
    d.families = n.StrList("families", true);
    for (const std::string& f : d.families) {
      if (f.empty()) n.Child("families").Error("an empty family id");
    }
  }
  for (EliteAffixType t : e.order) {
    bool defined = false;
    for (const auto& [k, n] : r.Members("definitions")) defined = defined || k == EnumName(t);
    if (!defined) r.Child("order").Error("affix '" + std::string(EnumName(t)) + "' has no definition");
  }
  e.zoneCounts.clear();
  for (const auto& [k, n] : r.Members("zoneAffixCounts")) {
    const std::vector<int32_t> mm = r.Child("zoneAffixCounts").IntList(k);
    if (mm.size() != 2) {
      n.Error("expected [min, max]");
      continue;
    }
    e.zoneCounts.push_back(ZoneAffixCount{k, mm[0], mm[1]});
  }
  ReadIntPair(r, "defaultAffixCount", e.defaultCountMin, e.defaultCountMax);
  e.freezeChanceCap = r.Child("stacking").Num("freezeChanceCap");
  const JNode rt = r.Child("runtime");
  ReadNumPair(rt, "teleportWindowDistSq", e.teleportWindowDistSqMin, e.teleportWindowDistSqMax);
  ReadNumPair(rt, "teleportOffset", e.teleportOffsetMin, e.teleportOffsetMax);
  e.curseBuffDurationMs = rt.Child("curseAura").Num("buffDurationMs");
  e.curseLogIntervalMs = rt.Child("curseAura").Num("logIntervalMs");
  e.curseTag = rt.Child("curseAura").Str("tag");
  e.frozenOnHitStatus = rt.Child("frozenOnHit").Enum<StatusType>("status");
  e.frozenOnHitValue = rt.Child("frozenOnHit").Num("value");
  e.frozenOnHitDurationMs = rt.Child("frozenOnHit").Num("durationMs");
}

void LoadDifficultyFile(const JNode& r, CombatTables& out) {
  DifficultyTable& d = out.difficulty;
  for (const auto& [k, n] : r.Members("monsterMultipliers")) {
    Difficulty df{};
    if (!ParseEnum(k, df)) {
      n.Error("unknown difficulty");
      continue;
    }
    DifficultyDef& x = d.defs[EnumIndex(df)];
    x.hpMul = n.Num("hp");
    x.damageMul = n.Num("damage");
    x.defenseMul = n.Num("defense");
    x.expMul = n.Num("exp");
  }
  for (const auto& [k, n] : r.Members("lootMods")) {
    Difficulty df{};
    if (!ParseEnum(k, df)) {
      n.Error("unknown difficulty");
      continue;
    }
    DifficultyDef& x = d.defs[EnumIndex(df)];
    x.lootLevelBonus = n.Int("levelBonus");
    x.lootQualityBonus = n.Num("qualityBonus");
    x.lootExtraAffixes = n.Int("extraAffixes");
  }
  d.unlockBossId = r.Child("unlock").Str("bossId");
  d.unlockZoneId = r.Child("unlock").Str("zoneId");
}

void LoadSoulEchoFile(const JNode& r, CombatTables& out) {
  SoulEchoDef& s = out.soulEcho;
  s.minLevel = r.Int("minLevel");
  ReadKeyed<Difficulty>(r.Child("goldShare"), s.goldShare, &ReadNum);
  ReadKeyed<Difficulty>(r.Child("expShare"), s.expShare, &ReadNum);
  s.claimRangeTiles = r.Num("claimRangeTiles");
}

namespace {

WeaponArchetypeDef ReadWeaponArchetype(const JNode& n) {
  WeaponArchetypeDef a;
  a.id = n.Enum<WeaponArchetypeId>("id");
  a.ranged = n.Bool("ranged");
  a.offhand = n.Bool("offhand");
  a.rangeTiles = n.Num("rangeTiles");
  a.arcDeg = n.Num("arcDeg");
  a.attackSpeedMs = n.Num("attackSpeedMs");
  a.primaryStat = n.Enum<PrimaryStat>("primaryStat");
  a.poiseRating = n.Num("poiseRating");
  const std::vector<double> cm = n.NumList("comboMultipliers");
  if (cm.size() == 3) {
    a.comboMultipliers = {cm[0], cm[1], cm[2]};
  } else {
    n.Child("comboMultipliers").Error("expected [m1, m2, m3]");
  }
  a.finisher = n.Enum<WeaponFinisherKind>("finisher");
  a.finisherArcDeg = n.Num("finisherArcDeg");
  a.finisherRangeBonus = n.Num("finisherRangeBonus");
  a.lungeTiles = n.Num("lungeTiles");
  a.projectileSpeedTilesPerSec = n.Num("projectileSpeedTilesPerSec");
  a.blockMitigation = n.Num("blockMitigation");
  a.blockArcDeg = n.Num("blockArcDeg");
  return a;
}

}  // namespace

void LoadCombat3AFile(const JNode& r, CombatTables& out) {
  Combat3ADef& c = out.action3a;
  c = Combat3ADef{};
  c.loaded = true;
  c.comboChainWindowMs = r.Num("comboChainWindowMs");
  c.meleeLungeTiles = r.Num("meleeLungeTiles");
  c.bowFinisherHalfWidth = r.Num("bowFinisherHalfWidth");
  c.staffFinisherSplashRadius = r.Num("staffFinisherSplashRadius");
  c.basicProjectileRadius = r.Num("basicProjectileRadius");
  const JNode p = r.Child("parry");
  c.parry.windowMs = p.Num("windowMs");
  c.parry.cooldownMs = p.Num("cooldownMs");
  c.parry.poiseDamage = p.Num("poiseDamage");
  c.parry.spiritGain = p.Num("spiritGain");
  c.parry.riposteDurationMs = p.Num("riposteDurationMs");
  c.parry.riposteDamageBonus = p.Num("riposteDamageBonus");
  c.parry.reflectSpeedMul = p.Num("reflectSpeedMul");
  c.parry.reflectDamageMul = p.Num("reflectDamageMul");
  const JNode h = r.Child("heavyAttack");
  c.heavy.maxChargeMs = h.Num("maxChargeMs");
  c.heavy.minDamageMul = h.Num("minDamageMul");
  c.heavy.maxDamageMul = h.Num("maxDamageMul");
  c.heavy.minPoiseMul = h.Num("minPoiseMul");
  c.heavy.maxPoiseMul = h.Num("maxPoiseMul");
  c.heavy.shieldGuardMitigation = h.Num("shieldGuardMitigation");
  c.heavy.shieldGuardArcDeg = h.Num("shieldGuardArcDeg");
  c.heavy.passiveShieldBlockChance = h.Num("passiveShieldBlockChance");
  c.heavy.passiveShieldBlockMitigation = h.Num("passiveShieldBlockMitigation");
  const JNode d = r.Child("dodgeRoll");
  c.dodgeRoll.durationMs = d.Num("durationMs");
  c.dodgeRoll.perfectWindowMs = d.Num("perfectWindowMs");
  c.dodgeRoll.slowMoDurationMs = d.Num("slowMoDurationMs");
  c.dodgeRoll.slowMoTimeScale = d.Num("slowMoTimeScale");
  c.dodgeRoll.perfectSpiritGain = d.Num("perfectSpiritGain");
  c.dodgeRoll.perfectCdrMs = d.Num("perfectCdrMs");
  const JNode ph = r.Child("physics");
  c.physics.separationRadiusTiles = ph.Num("separationRadiusTiles");
  c.physics.knockbackBaseTiles = ph.Num("knockbackBaseTiles");
  c.physics.heavyKnockbackTiles = ph.Num("heavyKnockbackTiles");
  c.physics.wallSlamDamageBonus = ph.Num("wallSlamDamageBonus");
  c.physics.wallSlamPoiseBonus = ph.Num("wallSlamPoiseBonus");
  const JNode po = r.Child("poise");
  c.poise.baseMonsterPoise = po.Num("baseMonsterPoise");
  c.poise.elitePoiseMul = po.Num("elitePoiseMul");
  c.poise.bossPoiseMul = po.Num("bossPoiseMul");
  c.poise.staggerDurationMs = po.Num("staggerDurationMs");
  c.poise.regenDelayMs = po.Num("regenDelayMs");
  c.poise.regenPerSecPct = po.Num("regenPerSecPct");
  c.poise.executionRangeTiles = po.Num("executionRangeTiles");
  c.poise.executionDamageMul = po.Num("executionDamageMul");
  c.poise.executionBossDamageMul = po.Num("executionBossDamageMul");
  c.poise.executionHealPct = po.Num("executionHealPct");
  c.poise.executionSpiritGain = po.Num("executionSpiritGain");
  const JNode aw = r.Child("awakening");
  c.awakening.durationMs = aw.Num("durationMs");
  c.awakening.aoeRadius = aw.Num("aoeRadius");
  c.awakening.aoeDamageMul = aw.Num("aoeDamageMul");
  c.awakening.warriorShockwaveRange = aw.Num("warriorShockwaveRange");
  c.awakening.warriorShockwaveArcDeg = aw.Num("warriorShockwaveArcDeg");
  c.awakening.warriorLeechPct = aw.Num("warriorLeechPct");
  c.awakening.mageCooldownRateMul = aw.Num("mageCooldownRateMul");
  c.awakening.mageSplitCount = aw.Int("mageSplitCount");
  c.awakening.mageSplitSpreadDeg = aw.Num("mageSplitSpreadDeg");
  c.awakening.rogueSpeedBonus = aw.Num("rogueSpeedBonus");
  c.awakening.rogueEchoDamageMul = aw.Num("rogueEchoDamageMul");
  const JNode ch = r.Child("chemistry");
  c.chemistry.shatterDamageMul = ch.Num("shatterDamageMul");
  c.chemistry.shatterRadius = ch.Num("shatterRadius");
  c.chemistry.detonateDamageMul = ch.Num("detonateDamageMul");
  c.chemistry.detonateRadius = ch.Num("detonateRadius");
  c.chemistry.overloadDamageMul = ch.Num("overloadDamageMul");
  c.chemistry.overloadRadius = ch.Num("overloadRadius");
  c.chemistry.overloadStunMs = ch.Num("overloadStunMs");
  c.chemistry.barrelExplosionRadius = ch.Num("barrelExplosionRadius");
  c.chemistry.barrelDamageBase = ch.Num("barrelDamageBase");
  c.chemistry.barrelDamagePerLevel = ch.Num("barrelDamagePerLevel");
  const JNode mp = r.Child("skillMorphs");
  c.morph.unlockRank = mp.Int("unlockRank");
  c.morph.branchADamageMul = mp.Num("branchADamageMul");
  c.morph.branchARadiusMul = mp.Num("branchARadiusMul");
  c.morph.branchAPoiseMul = mp.Num("branchAPoiseMul");
  c.morph.branchBCooldownMul = mp.Num("branchBCooldownMul");
  c.morph.branchBManaMul = mp.Num("branchBManaMul");
  c.morph.branchBPoiseMul = mp.Num("branchBPoiseMul");
  const JNode rs = r.Child("respec");
  c.respec.baseGoldCost = rs.Int("baseGoldCost");
  c.respec.goldPerLevel = rs.Int("goldPerLevel");
  ReadKeyed<WeaponArchetypeId>(r.Child("weaponArchetypes"), c.archetypes, &ReadWeaponArchetype);
}

}  // namespace abyss::dataload
