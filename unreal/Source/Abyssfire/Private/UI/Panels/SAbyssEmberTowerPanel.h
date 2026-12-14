// SAbyssEmberTowerPanel: Wave 2 Ember Tower Meta-Hub & Abyss Labyrinth 2.0 Rift Gate panel (hotkey H + HUD button).
//
// * One-click Enter / Leave Ember Tower sanctuary (`CmdEnterEmberTower` / `CmdLeaveEmberTower`), live Embers & Gold counters.
// * All 6 wings (`herb_garden`, `pet_house`, `gem_workshop`, `training_ground`, `altar`, `warehouse`) with Stage
//   (`Ruin` / `Restored` / `Thriving`), Level, Cost, Upgrade button (`CmdHomesteadUpgrade`), and interactive wing actions:
//   - Harvest Herb Garden (`CmdHomesteadHarvest`)
//   - Combine Gems at Hearth Forge (`CmdHomesteadCombineGem`)
//   - Send / Claim Pet Caravan Expeditions (`CmdHomesteadSendExpedition` / `CmdHomesteadClaimExpedition`)
//   - Buy Heart-Flame Altar Blessings (`CmdHomesteadBuyBlessing`)
// * Prominent "Abyss Labyrinth 2.0" Rift Gate entry card showing Deepest Floor / Best Streak / Total Runs + Standard &
//   Cursed Enter buttons (`CmdLabyrinthEnter`).
#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#include "abyss/sim/Snapshot.h"

#include "UI/Core/AbyssUiContext.h"

class SBox;

class SAbyssEmberTowerPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAbyssEmberTowerPanel) {}
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext);

	void Refresh(const abyss::Snapshot& Snap);
	void MarkDirty() { bDirty = true; }
	bool MaybeRefresh(const abyss::Snapshot& Snap, double Now);

	static FVector2D DesignSize() { return FVector2D(840.0, 560.0); }

private:
	TSharedRef<SWidget> BuildContent(const abyss::Snapshot& Snap);
	TSharedRef<SWidget> BuildWingCard(const abyss::Snapshot& Snap, const abyss::HomesteadWingView& Wing);
	TSharedRef<SWidget> BuildLabyrinthCard(const abyss::Snapshot& Snap);
	TSharedRef<SWidget> BuildWingActionsBar(const abyss::Snapshot& Snap);

	TSharedPtr<FAbyssUiContext> Ctx;
	TSharedPtr<SBox> ContentHost;
	FSimpleDelegate OnClose;
	bool bDirty = true;
	double LastRefreshTime = -1.0;
	uint64 LastStateHash = 0;
	bool bHasStateHash = false;
};
