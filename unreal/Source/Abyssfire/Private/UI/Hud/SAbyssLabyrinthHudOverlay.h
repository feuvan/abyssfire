// SAbyssLabyrinthHudOverlay: Wave 2 Active Abyss Labyrinth 2.0 Run HUD + Floor-Clear Descent/Extract Controls.
//
// * Top-left run status card (visible while `Snapshot::labyrinth.active`):
//   - Floor indicator (`Floor X` / `Warden Floor · Floor X`)
//   - Active Cursed Modifier badge with hover tooltip
//   - Enemies Remaining & Banked Run Embers
//   - Active Boons icon strip (`icon_boon_*`) with Patron border, rank badge, and hover tooltips
// * Bottom-center floor-clear controls (visible when floor cleared & boon draft closed):
//   - Standard Descent (`CmdLabyrinthDescend{false}`)
//   - Cursed Descent (+40% Embers / +60% MF / Heroic Boon, `CmdLabyrinthDescend{true}`)
//   - Extract to Ember Tower (`CmdLabyrinthExtract{}`)
#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#include <string>

#include "abyss/sim/Snapshot.h"

#include "UI/Core/AbyssUiContext.h"

class SBox;

class SAbyssLabyrinthHudOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAbyssLabyrinthHudOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext);
	virtual ~SAbyssLabyrinthHudOverlay() override;

	void Sync(const abyss::Snapshot& Snap);
	void MarkDirty() { LastSignature.clear(); }

private:
	TSharedRef<SWidget> BuildStatusCard(const abyss::LabyrinthSnapshot& Lab);
	TSharedRef<SWidget> BuildBoonIconBadge(const abyss::LabyrinthActiveBoonView& Boon);
	TSharedRef<SWidget> BuildFloorClearControls(const abyss::LabyrinthSnapshot& Lab);

	TSharedPtr<FAbyssUiContext> Ctx;
	TSharedPtr<SBox> StatusHost;
	TSharedPtr<SBox> ClearControlsHost;
	std::string LastSignature;
	bool bActive = false;
};
