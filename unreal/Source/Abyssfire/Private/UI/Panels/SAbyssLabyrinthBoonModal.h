// SAbyssLabyrinthBoonModal: Hades-style 3-Card Boon Draft Overlay for Abyss Labyrinth 2.0.
//
// * Auto-displays when `Snapshot::labyrinth.boonDraftOpen` is true and offers are present.
// * Renders 3 Patron-themed vertical cards (Ember = molten gold/crimson, Frost = glacial cyan, Breach = abyssal violet),
//   rarity glow (Common / Rare / Heroic), loaded 256x256 `icon_boon_*` texture, rank badge, localized title & combat
//   synergy description, and click / keyboard `1`/`2`/`3` quick-pick (`CmdLabyrinthPickBoon`).
#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#include <string>

#include "abyss/sim/Snapshot.h"

#include "UI/Core/AbyssUiContext.h"

class SBox;

class SAbyssLabyrinthBoonModal : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAbyssLabyrinthBoonModal) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext);

	/** Syncs visibility and card contents from Snapshot::labyrinth (rebuilds only when the offer changes). */
	void Sync(const abyss::Snapshot& Snap);
	void MarkDirty() { LastSignature.clear(); }
	bool IsDraftVisible() const { return bVisible; }

private:
	TSharedRef<SWidget> BuildModal(const abyss::LabyrinthSnapshot& Lab);
	TSharedRef<SWidget> BuildBoonCard(const abyss::LabyrinthBoonOfferView& Offer, int32 Index);

	TSharedPtr<FAbyssUiContext> Ctx;
	TSharedPtr<SBox> RootHost;
	std::string LastSignature;
	bool bVisible = false;
};
