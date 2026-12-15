// HUD rules of the dark remake's Wave 2 (2G stage H; implementation-plan.md 4 U5 W2, DECISIONS DR16): what SAbyssHud /
// SAbyssBossBar / SAbyssBuffRow draw for the K4 / K6 snapshot fields, decided without the engine so it is unit-tested
// (PresentationTests/tests/hud_test.cpp).
//
// - Boss bar phase ticks (K4, BossBarView::phase / phaseThresholdsPct): one tick per threshold of the boss's phase table
//   at that share of the bar (row order); the rows already entered (index < phase) are dimmed. A threshold outside
//   (0, 100) has no place on the bar and draws nothing. A boss without a phase table (every boss of Chapters 2-5) has no
//   ticks: the bar is today's.
// - The status row (HeroView::statusMask, K6 ashnumbStacks): one cell per status present, in StatusType order (burn,
//   freeze, poison, bleed, slow, stun, then K6's Ashnumb), each in its colour; Ashnumb (#8A8480, AshnumbTint's ash)
//   carries its stack count. The six web statuses keep today's colours and order, so a row without Ashnumb is today's.
//   Keen (the Corpseherd's status-only strike) arrives as a plain Slow: its cell is the Slow cell.
// - The permanent-reward toast (K6 EvPermanentReward): the title is `data.quest.<id>.permanent` when the locale has it
//   (S1: 玛勒的苦药 / Marl's Bitter Draught), else the quest's name; one `ui.permanentReward.<field>` line ("+N" and the
//   stat) per field above 0, in the event's order (max life, stat points, skill points, respec tokens).
//
// - The target frame (6.7): the attack lock always; the C14 auto-pick (the ring indicator) only once a fight is on, so
//   an idle monster near the camp is not announced as a target (IndicatorIsATarget).
//
// Std + AbyssCore public headers only (no CoreMinimal, no UE macros): the module includes it after CoreMinimal.h, the
// macro shim (PresentationTests/shim) compiles it under the UE / Windows / Apple macros.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Types.h"
#include "abyss/monsters/Monster.h"
#include "abyss/sim/Events.h"

namespace AbyssHudRules
{
	// =================================================================================================================
	// Boss bar phase ticks
	// =================================================================================================================

	struct FPhaseTick
	{
		double Fraction = 0.0;   // share of the bar from its left (empty) end: the threshold / 100
		bool bPassed = false;    // the row is entered (dimmed)
		int32_t Row = 0;         // index into the phase table
	};

	/** Alpha of a tick: an upcoming threshold reads, an entered one is dimmed. */
	inline constexpr float UpcomingTickAlpha = 0.95f;
	inline constexpr float PassedTickAlpha = 0.35f;

	inline float TickAlpha(bool bPassed)
	{
		return bPassed ? PassedTickAlpha : UpcomingTickAlpha;
	}

	/** The ticks of a boss bar, into Out (cleared): one per threshold strictly inside (0, 100), in row order. */
	inline void BossPhaseTicks(int32_t Phase, const std::vector<double>& ThresholdsPct, std::vector<FPhaseTick>& Out)
	{
		Out.clear();
		for (std::size_t Row = 0; Row < ThresholdsPct.size(); ++Row)
		{
			const double Pct = ThresholdsPct[Row];
			if (!(Pct > 0.0) || !(Pct < 100.0))
			{
				continue;
			}
			FPhaseTick Tick;
			Tick.Fraction = Pct / 100.0;
			Tick.bPassed = static_cast<int32_t>(Row) < Phase;
			Tick.Row = static_cast<int32_t>(Row);
			Out.push_back(Tick);
		}
	}

	inline std::vector<FPhaseTick> BossPhaseTicks(int32_t Phase, const std::vector<double>& ThresholdsPct)
	{
		std::vector<FPhaseTick> Out;
		BossPhaseTicks(Phase, ThresholdsPct, Out);
		return Out;
	}

	// =================================================================================================================
	// The status row
	// =================================================================================================================

	/** The cell colour of each status (0xRRGGBB, StatusType order). The first six are the web port's (combat-feel 7). */
	inline uint32_t StatusColor(abyss::StatusType Status)
	{
		switch (Status)
		{
		case abyss::StatusType::Burn: return 0xff6633u;
		case abyss::StatusType::Freeze: return 0x66ccffu;
		case abyss::StatusType::Poison: return 0x33cc33u;
		case abyss::StatusType::Bleed: return 0xcc2222u;
		case abyss::StatusType::Slow: return 0x8899ccu;
		case abyss::StatusType::Stun: return 0xffd84au;
		case abyss::StatusType::Ashnumb: return 0x8a8480u;   // AshnumbTint AshColor (vfx_recipes.json dark.materials)
		}
		return 0xffffffu;
	}

	struct FStatusCell
	{
		abyss::StatusType Status = abyss::StatusType::Burn;
		uint32_t Rgb = 0;
		int32_t Stacks = 0;   // > 0: the count drawn on the cell (Ashnumb); 0: none
	};

	inline bool HasStatusBit(uint32_t Mask, abyss::StatusType Status)
	{
		return (Mask & (1u << static_cast<uint32_t>(Status))) != 0u;
	}

	/**
	 * The cells of the status row, into Out (cleared), in StatusType order. Ashnumb shows while its bit is set or the hero
	 * carries stacks (the core sets both; either is enough), with its count (at least 1).
	 */
	inline void StatusCells(uint32_t StatusMask, int32_t AshnumbStacks, std::vector<FStatusCell>& Out)
	{
		Out.clear();
		for (std::size_t Index = 0; Index < abyss::EnumCount<abyss::StatusType>(); ++Index)
		{
			const abyss::StatusType Status = static_cast<abyss::StatusType>(Index);
			const bool bAshnumb = Status == abyss::StatusType::Ashnumb;
			if (!HasStatusBit(StatusMask, Status) && !(bAshnumb && AshnumbStacks > 0))
			{
				continue;
			}
			FStatusCell Cell;
			Cell.Status = Status;
			Cell.Rgb = StatusColor(Status);
			Cell.Stacks = bAshnumb ? (AshnumbStacks > 1 ? AshnumbStacks : 1) : 0;
			Out.push_back(Cell);
		}
	}

	inline std::vector<FStatusCell> StatusCells(uint32_t StatusMask, int32_t AshnumbStacks)
	{
		std::vector<FStatusCell> Out;
		StatusCells(StatusMask, AshnumbStacks, Out);
		return Out;
	}

	/** The status's display-name key (the cell's glyph is its first character): sys.statusEffect.name.<id>. */
	inline std::string StatusNameKey(abyss::StatusType Status)
	{
		return "sys.statusEffect.name." + std::string(abyss::EnumName(Status));
	}

	// =================================================================================================================
	// The permanent-reward toast
	// =================================================================================================================

	struct FRewardLine
	{
		std::string Key;      // ui.permanentReward.<field>: "{n}" is the amount
		int32_t Amount = 0;
	};

	inline constexpr std::string_view RewardLinePrefix = "ui.permanentReward.";
	/** The toast's format: {title} and {rewards} (the lines joined by RewardLineSeparator). */
	inline constexpr std::string_view RewardToastKey = "ui.permanentReward.toast";
	inline constexpr std::string_view RewardLineSeparator = "  ";

	/** The lines of a grant: one per field above 0, in the event's order. */
	inline std::vector<FRewardLine> PermanentRewardLines(const abyss::EvPermanentReward& Event)
	{
		std::vector<FRewardLine> Out;
		const auto Add = [&Out](std::string_view Field, int32_t Amount)
		{
			if (Amount > 0)
			{
				Out.push_back(FRewardLine{ std::string(RewardLinePrefix) + std::string(Field), Amount });
			}
		};
		Add("maxLife", Event.maxLife);
		Add("statPoints", Event.statPoints);
		Add("skillPoints", Event.skillPoints);
		Add("respecTokens", Event.respecTokens);
		return Out;
	}

	/** The toast's title key: the quest's `permanent` name when the locale has it (HasKey), else its name. */
	template <class HasKeyFn>
	std::string PermanentRewardTitleKey(std::string_view QuestId, HasKeyFn&& HasKey)
	{
		std::string Permanent = "data.quest." + std::string(QuestId) + ".permanent";
		if (HasKey(std::string_view(Permanent)))
		{
			return Permanent;
		}
		return "data.quest." + std::string(QuestId) + ".name";
	}

	/** Whether a grant shows a toast at all (a grant of nothing - which the loader refuses - shows none). */
	inline bool ShowsRewardToast(const abyss::EvPermanentReward& Event)
	{
		return !Event.questId.empty() && !PermanentRewardLines(Event).empty();
	}
	// =================================================================================================================
	// Target frame (save-ui-input 6.7)
	// =================================================================================================================

	/**
	 * Whether the frame may name the ring indicator's monster when the hero holds no attack lock. The indicator is the
	 * C14 auto-pick, the nearest living monster within 8 tiles, fight or no fight: on arrival at Knellwatch a footman
	 * idling at the palisade was "Target: Risen Footman" (first Mac run) although nothing was fighting. The frame shows
	 * the auto-pick only once a fight is on: the hero is in combat (a monster attacks, or the lock's target lives), or
	 * that monster has turned on the hero (it chases, attacks, winds up) or runs from the fight. An idle, patrolling or
	 * returning monster is not a target yet. The ground ring and the rim keep following the indicator (C14: they mark
	 * whom an attack key would hit).
	 */
	inline bool IndicatorIsATarget(bool bHeroInCombat, abyss::MonsterState State, bool bWindingUp)
	{
		return bHeroInCombat || bWindingUp || State == abyss::MonsterState::Chase || State == abyss::MonsterState::Attack
			|| State == abyss::MonsterState::Flee;
	}

	/** The monster the target frame names: the attack lock always, else the indicator under IndicatorIsATarget. */
	inline abyss::EntityId TargetFrameEntity(abyss::EntityId Lock, abyss::EntityId Indicator, bool bIndicatorIsATarget)
	{
		if (Lock != abyss::kNoEntity)
		{
			return Lock;
		}
		return bIndicatorIsATarget ? Indicator : abyss::kNoEntity;
	}

	/** True when the special boss bar already represents this target, so the generic top target frame hides to avoid duplication. */
	inline bool ShouldSuppressTargetFrameForBossBar(bool bBossBarVisible, abyss::EntityId BossMonster, abyss::EntityId TargetEntity)
	{
		return bBossBarVisible && TargetEntity != abyss::kNoEntity && TargetEntity == BossMonster;
	}

	// =================================================================================================================
	// Immersive v0.40: Zero-clutter combat log, unified top-center bar layout, HUD breathing, dialogue camera framing
	// =================================================================================================================

	inline constexpr float Clamp01(float Value)
	{
		return Value < 0.f ? 0.f : (Value > 1.f ? 1.f : Value);
	}

	/** Desktop and touch both default to the frameless auto-fading combat feed; hotkey [L] opens the full history drawer. */
	inline constexpr bool CombatLogDefaultExpanded(bool /*bTouch*/)
	{
		return false;
	}

	/**
	 * Line alpha for the combat log feed:
	 * - Expanded drawer: up to 8 lines with gentle age taper (>= 0.55).
	 * - Collapsed desktop toast feed: 3 newest lines stay crisp for 4.0 s then fade out cleanly by 6.0 s.
	 * - Collapsed touch feed: 3 newest lines over 12.0 s (preserving touch readability).
	 */
	inline float CombatLogLineAlpha(bool bExpanded, bool bTouch, int32_t IndexFromNewest, double AgeSec)
	{
		if (IndexFromNewest < 0)
		{
			return 0.f;
		}
		if (bExpanded)
		{
			const float Taper = 1.f - static_cast<float>(IndexFromNewest) * 0.07f;
			return Taper < 0.55f ? 0.55f : Taper;
		}
		if (IndexFromNewest >= 3)
		{
			return 0.f;
		}
		static constexpr float Weights[3] = { 0.95f, 0.78f, 0.58f };
		const double TotalSec = bTouch ? 12.0 : 6.0;
		const double FadeSpanSec = bTouch ? 3.0 : 2.0;
		const float Fade = Clamp01(static_cast<float>((TotalSec - AgeSec) / FadeSpanSec));
		return Fade * Weights[IndexFromNewest];
	}

	struct FTopCenterBarLayout
	{
		float BossBarY = 12.f;
		float TargetFrameY = 10.f;
	};

	/**
	 * Unified top-center bar placement (720p design coordinates):
	 * - Boss active: BossBar claims top-center at Y = 12 (no empty 48 px gap); if targeting a non-boss add, TargetFrame
	 *   docks neatly underneath at Y = 86 without colliding with the BossBar's epithet.
	 * - Normal combat: TargetFrame sits cleanly at Y = 10.
	 */
	inline FTopCenterBarLayout EvaluateTopCenterBarLayout(bool bBossBarVisible, bool bTargetVisible)
	{
		FTopCenterBarLayout Out;
		Out.BossBarY = 12.f;
		Out.TargetFrameY = (bBossBarVisible && bTargetVisible) ? 86.f : 10.f;
		return Out;
	}

	/**
	 * Ambient HUD breathing for peripheral chrome (DodgePlate, InfoPlate, etc.):
	 * - Active dialogue / quest card: dims cleanly to 0.18 so the zoomed-in 3D conversation takes center stage.
	 * - In combat or recent activity (< 6 s): crisp 1.00.
	 * - Calm exploration (> 6 s idle out-of-combat): gently recedes to 0.52 over 2 s.
	 */
	inline float EvaluateAmbientHudAlpha(bool bInCombat, double CalmSec, bool bDialogueOpen)
	{
		if (bDialogueOpen)
		{
			return 0.18f;
		}
		if (bInCombat || CalmSec <= 6.0)
		{
			return 1.f;
		}
		const float T = Clamp01(static_cast<float>((CalmSec - 6.0) / 2.0));
		return 1.f - 0.48f * T;
	}

	struct FDialogueCameraPlan
	{
		double FocusX = 0.0;
		double FocusY = 0.0;
		double FocusZ = 0.0;
		float ZoomFactor = 0.72f;
		float PitchDeg = -36.f;
	};

	/**
	 * Computes an intimate 3D dialogue camera focus between Hero and NPC, shifted slightly along camera ground-right
	 * so both characters stand clearly framed on the left/center while the dialogue panel docks on the lower-right.
	 */
	inline FDialogueCameraPlan EvaluateDialogueCameraPlan(
		double HeroX, double HeroY, double HeroZ,
		double NpcX, double NpcY, double NpcZ,
		double CamRightX, double CamRightY)
	{
		constexpr double NpcWeight = 0.58;
		constexpr double RightLeadCm = 52.0;
		FDialogueCameraPlan Plan;
		Plan.FocusX = HeroX + (NpcX - HeroX) * NpcWeight + CamRightX * RightLeadCm;
		Plan.FocusY = HeroY + (NpcY - HeroY) * NpcWeight + CamRightY * RightLeadCm;
		Plan.FocusZ = HeroZ + (NpcZ - HeroZ) * NpcWeight + 18.0;
		Plan.ZoomFactor = 0.72f;
		Plan.PitchDeg = -36.f;
		return Plan;
	}
}
