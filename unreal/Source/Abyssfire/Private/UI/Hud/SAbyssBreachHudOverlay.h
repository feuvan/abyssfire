// SAbyssBreachHudOverlay: Wave 3 Top-Center Crimson-Violet Breach Storm Tracker.
//
// Visible whenever `Snapshot::breach.active && !Snapshot::cinematic`:
//   * Top-center sleek crimson-violet Breach Storm tracker (auto-clears TargetFrame & BossBar cleanly)
//   * Wave `X / 3` badge with blazing Wave 3 `Breach Herald Champion` callout
//   * Instability Tier `I..III` pill (`breach.hud.instability`)
//   * Smooth 60 FPS countdown progress bar (`timeRemainingMs / totalDurationMs`) + remaining seconds
//   * Hostiles remaining (`breach.hud.enemies`) + live Breach Shards counter with `icon_breach_shard`
#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#include "abyss/sim/Snapshot.h"

#include "UI/Core/AbyssUiContext.h"

class SAbyssBreachHudOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAbyssBreachHudOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext);

	void Sync(const abyss::Snapshot& Snap);
	void MarkDirty() { bVisualDirty = true; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TSharedPtr<FAbyssUiContext> Ctx;
	bool bActive = false;
	bool bVisualDirty = true;
	bool bBossBarVisible = false;
	bool bTargetVisible = false;
	int32 Wave = 1;
	int32 MaxWaves = 3;
	int32 MonstersRemaining = 0;
	int32 InstabilityTier = 1;
	int32 BreachShards = 0;
	double TimeRemainingMs = 0.0;
	double TotalDurationMs = 60000.0;
};
