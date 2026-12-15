// FAbyssHudState: the HUD's per-frame copy of the snapshot (save-ui-input 6). Filled once per frame by SAbyssHud::Sync and
// read by the HUD widgets while they paint, so no widget keeps snapshot pointers (they are only valid until the next call
// into the GameSim).
#pragma once

#include "CoreMinimal.h"

#include <string>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Types.h"
#include "abyss/hero/Hero.h"
#include "abyss/sim/SimTypes.h"
#include "abyss/sim/Snapshot.h"

#include "UI/Hud/AbyssHudRules.h"

struct FAbyssHudSkillSlot
{
	bool bBound = false;
	int32 SkillIndex = -1;
	std::string SkillId;
	FString Name;
	int32 Level = 0;
	double CooldownRemainingMs = 0.0;
	double CooldownTotalMs = 0.0;
	bool bUsable = false;
	bool bAffordable = false;
	abyss::DamageType DamageType = abyss::DamageType::Physical;
	/** Real time the cooldown ended (ready flash 320 ms). */
	double ReadyFlashTime = -10.0;
	/** Real time until which the skill shows the buffered glow (EvSkillBuffered). */
	double BufferedUntil = -10.0;
};

struct FAbyssHudBuff
{
	/** Status (burn..stun) or buff stat. */
	bool bStatus = true;
	abyss::StatusType Status = abyss::StatusType::Burn;
	abyss::BuffStat Stat = abyss::BuffStat::DamageReduction;
	double RemainingMs = 0.0;
	double DurationMs = 0.0;
	double Value = 0.0;
};

/** Minimap layers (save-ui-input 6.11), refreshed every 250 ms (the web refresh). Tile-space positions. */
struct FAbyssMinimapMarkers
{
	struct FDot
	{
		abyss::Vec2 Pos;
		uint8 Kind = 0;   // monsters: 1 = aggro; NPCs: 1 = turn-in, 2 = available
	};
	struct FArea
	{
		abyss::Vec2 Pos;
		double Radius = 0.0;
		bool bMain = false;
	};
	TArray<FDot> Monsters;
	TArray<FDot> Npcs;
	TArray<abyss::Vec2> Exits;
	TArray<abyss::Vec2> SealedExits;
	TArray<abyss::Vec2> Camps;
	TArray<FArea> QuestAreas;
	TArray<abyss::Vec2> ExplorePoints;
	TArray<abyss::Vec2> Clues;
	TArray<abyss::Vec2> EscortDestinations;
	TArray<abyss::Vec2> EscortNpcs;
	TArray<abyss::Vec2> DefendTargets;
	TArray<abyss::Vec2> GatherNodes;
	/** Wave 3: Breach Fissure markers (Kind 0 = dormant, Kind 1 = active incursion). */
	TArray<FDot> BreachFissures;
	/** M3: Legendary (Kind 0 = orange) & Set (Kind 1 = emerald) ground loot minimap stars. */
	TArray<FDot> LootStars;
	bool bGuide = false;
	abyss::Vec2 Guide;
	bool bGuideTurnIn = false;
	double NextRefresh = 0.0;
};

struct FAbyssHudState
{
	bool bValid = false;
	bool bTouch = false;
	bool bCinematic = false;
	abyss::ClassId Class = abyss::ClassId::Warrior;

	// resources (orb levels animate towards the ratios, dt-correct, save-ui-input Q31)
	double Hp = 0.0, MaxHp = 1.0, Mana = 0.0, MaxMana = 1.0;
	float HpLevel = 1.f, MpLevel = 1.f;
	float WavePhase = 0.f;
	bool bDying = false;
	bool bLowHp = false;

	int32 Level = 1;
	int64 Exp = 0, ExpToNext = 1, Gold = 0;
	int32 Embers = 0, BreachShards = 0;
	int32 FreeStatPoints = 0, FreeSkillPoints = 0;

	double Spirit = 0.0, SpiritMax = 100.0;
	bool bResonating = false;
	double ResonanceRemainingMs = 0.0;
	FLinearColor SpiritColor = FLinearColor(1.f, 0.6f, 0.2f);

	// 3A Action-RPG combat HUD state (Wave 1)
	int32 ComboStep = 0;
	int32 ComboPoints = 0;
	int32 MaxComboPoints = 5;
	int32 ActiveWeaponSet = 0;
	abyss::WeaponArchetypeId WeaponArchetype = abyss::WeaponArchetypeId::Unarmed;
	bool bParrying = false;
	bool bShieldGuarding = false;
	bool bHeavyCharging = false;
	double HeavyChargeRatio = 0.0;
	bool bRiposteReady = false;
	bool bAwakened = false;
	double AwakenedRemainingMs = 0.0;
	abyss::EntityId ExecutableTarget = abyss::kNoEntity;

	FAbyssHudSkillSlot Slots[6];
	FAbyssHudSkillSlot RmbSlot;
	double DodgeRemainingMs = 0.0, DodgeTotalMs = 0.0;
	bool bAutoCombat = false;
	abyss::AutoLootMode AutoLoot = abyss::AutoLootMode::Off;
	abyss::PotionSlotView Potions[2];

	// target frame (save-ui-input 6.7)
	abyss::EntityId Target = abyss::kNoEntity;
	FString TargetName;
	double TargetHp = 0.0, TargetMaxHp = 1.0;
	bool bTargetFound = false;

	// boss bar (6.13); 2G stage H: the K4 phase ticks (AbyssHudRules::BossPhaseTicks, kept while the bar fades out)
	bool bBossBar = false;
	FString BossName, BossEpithet;
	std::string BossDefId;
	std::string BossArtId;
	double BossHp = 0.0, BossMaxHp = 1.0;
	int32 BossPhase = 0;
	bool bBossEclipseActive = false;
	std::vector<AbyssHudRules::FPhaseTick> BossPhaseTicks;

	// town portal channel (W3) and the interact prompt (world 7.4)
	bool bPortaling = false;
	double PortalProgress = 0.0;
	abyss::InteractKind PromptKind = abyss::InteractKind::None;
	/** U6: a SubDungeon prompt's whole label ("Enter The Pit of the Faithful"); built when the prompt appears or moves. */
	FString PromptName;
	abyss::Vec2 PromptNamePos;
	bool bPromptNameKnown = false;

	// statuses / buffs (2G stage H: K6 Ashnumb's stacks for its cell's count)
	uint32 StatusMask = 0;
	int32 AshnumbStacks = 0;
	TArray<FAbyssHudBuff> Buffs;

	// zone / info plate
	std::string MapId;
	FString ZoneName;
	int32 ZoneLevelMin = 1, ZoneLevelMax = 1;

	// pets (desktop medallion, U6)
	bool bHasPets = false;
	std::string ActivePet;
	int32 ActivePetStage = 0;
	bool bActivePetExhausted = false;

	// hero position (minimap centre, world-anchored popups), its tile-space facing (minimap heading wedge) and the live
	// camera yaw (W4: the minimap and world map rotate with it)
	abyss::Vec2 HeroPos;
	abyss::Vec2 HeroFacing{1, 0};
	float CameraYawDeg = 45.f;
	// Immersive v0.40: ambient HUD breathing & dialogue chrome softening
	double CalmSeconds = 0.0;
	float AmbientHudAlpha = 1.f;
	bool bDialogueOpen = false;
	FAbyssMinimapMarkers Minimap;
};
