#include "UI/Hud/SAbyssHudWidgets.h"

#include "Algo/StableSort.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include <utility>
#include <vector>

#include "abyss/data/DataStore.h"
#include "abyss/pets/PetSystem.h"
#include "abyss/quests/QuestSystem.h"

#include "Framework/AbyssPerfProbe.h"
#include "Framework/AbyssText.h"
#include "World/AbyssSubDungeonRules.h"
#include "UI/AbyssUiStyle.h"
#include "UI/Core/AbyssUiDraw.h"
#include "UI/Widgets/AbyssUiWidgets.h"

// =====================================================================================================================
// Combat log (6.10)
// =====================================================================================================================

void SAbyssCombatLog::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	Ctx = InContext;
	bTouch = InContext->IsTouch();
	bExpanded = !bTouch;
	SetVisibility(EVisibility::SelfHitTestInvisible);
	Rebuild();
}

FVector2D SAbyssCombatLog::GetDesignSize() const
{
	if (!bTouch)
	{
		return FVector2D(290.0, 150.0);
	}
	return bExpanded ? FVector2D(470.0, 300.0) : FVector2D(470.0, 120.0);
}

FLinearColor SAbyssCombatLog::TypeColor(abyss::LogType Type) const
{
	switch (Type)
	{
	case abyss::LogType::System: return FAbyssUiStyle::Rgb(0xe8c77a);
	case abyss::LogType::Combat: return FAbyssUiStyle::Rgb(0xff8a72);
	case abyss::LogType::Loot: return FAbyssUiStyle::Rgb(0x7ed36a);
	case abyss::LogType::Info: return FAbyssUiStyle::Rgb(0x7fb6ff);
	case abyss::LogType::Quest: return FAbyssUiStyle::Rgb(0xb8b0a4);
	}
	return FAbyssUiStyle::Rgb(0xb8b0a4);
}

float SAbyssCombatLog::LineAlpha(int32 IndexFromNewest, double Age) const
{
	if (bExpanded)
	{
		return FMath::Max(0.55f, 1.f - IndexFromNewest * 0.07f);
	}
	// collapsed: alpha clamp((12000 - age) / 3000, 0, 1) x [0.95, 0.75, 0.55][i]
	static const float Weights[3] = { 0.95f, 0.75f, 0.55f };
	const float Fade = FMath::Clamp(static_cast<float>((12.0 - Age) / 3.0), 0.f, 1.f);
	return IndexFromNewest < 3 ? Fade * Weights[IndexFromNewest] : 0.f;
}

// AddLine / AddLocalLine / Clear / SetExpanded / SetTouch only mark the log dirty; Tick rebuilds the text blocks once
// (audit F3: a busy combat frame with 6-10 log lines used to rebuild and prepass every block per line).
void SAbyssCombatLog::AddLine(const abyss::LocText& Text, abyss::LogType Type)
{
	FLine Line;
	Line.Loc = Text;
	Line.Type = Type;
	Line.Time = Ctx->Now();
	Buffer.Add(MoveTemp(Line));
	while (Buffer.Num() > 8)
	{
		Buffer.RemoveAt(0);
	}
	bDirty = true;
}

void SAbyssCombatLog::AddLocalLine(const FString& Text, abyss::LogType Type)
{
	FLine Line;
	Line.Resolved = Text;
	Line.Type = Type;
	Line.Time = Ctx->Now();
	Buffer.Add(MoveTemp(Line));
	while (Buffer.Num() > 8)
	{
		Buffer.RemoveAt(0);
	}
	bDirty = true;
}

void SAbyssCombatLog::Clear()
{
	Buffer.Reset();
	bDirty = true;
}

void SAbyssCombatLog::SetExpanded(bool bInExpanded)
{
	if (bExpanded != bInExpanded)
	{
		bExpanded = bInExpanded;
		bStructureDirty = true;
		bDirty = true;
	}
}

void SAbyssCombatLog::SetTouch(bool bInTouch)
{
	if (bTouch != bInTouch)
	{
		bTouch = bInTouch;
		bExpanded = !bTouch;
		bStructureDirty = true;
		bDirty = true;
	}
}

void SAbyssCombatLog::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	// Collapsed (touch): lines older than 12 s disappear; refreshed every 250 ms like the web.
	if (!bExpanded && InCurrentTime >= NextCollapsedRefresh)
	{
		NextCollapsedRefresh = InCurrentTime + 0.25;
		bDirty = true;
	}
	// One rebuild per frame however many lines arrived (audit F3): the sim driver dispatches a tick's EvLog events
	// before Slate ticks, so the lines of this frame are all in the buffer by now and none is shown a frame late.
	// Slate ticks a widget from its paint, after the window's layout prepass of the frame: Rebuild prepasses the tree
	// it builds itself, so the new header and line column are arranged with their sizes in this same frame.
	if (bDirty)
	{
		Rebuild();
	}
}

void SAbyssCombatLog::Rebuild()
{
	bDirty = false;
	AbyssPerfProbe::Count(AbyssPerfProbe::ECounter::LogRebuilds);
	const FAbyssUiStyle& UiStyle = Ctx->Style();
	const FVector2D Size = GetDesignSize();
	const float FontPx = bTouch ? 19.f : 12.f;
	const int32 Outline = bTouch ? 3 : 2;
	const FSlateFontInfo LineFont = UiStyle.Body(FontPx, false, Outline);
	const double Now = Ctx->Now();
	const bool bFramed = bExpanded;

	// 6.10 / UIScene.updateLogDisplay: the newest line sits at the bottom (framed: y + h - 6; collapsed: the widget's
	// bottom), older ones stack upward by their wrapped height + 1 px, and a line that would cross the top limit (framed:
	// y + 22 under the header) is hidden together with everything older, so no line is ever shown cut. Each line is
	// measured as the STextBlock that shows it (prepassed at this widget's layout scale, wrapped at w - 20): a font
	// measure counts the outline once, but the text layout adds it above and below every row (FSlateTextRun::GetMaxHeight
	// and GetBaseLine; 2 px a row on desktop), which let in a sixth line with room for only its bottom half. The column
	// hangs from the bottom edge under a clip, so a newest line taller than the whole room loses its top, never its bottom.
	const double WrapWidth = FMath::Max(1.0, Size.X - 20.0);
	const double TopInset = bFramed ? 22.0 : 0.0;
	const double BottomInset = bFramed ? 6.0 : 0.0;
	const double Room = FMath::Max(0.0, Size.Y - TopInset - BottomInset);
	const float LayoutScale = GetPrepassLayoutScaleMultiplier();
	const bool bCanMeasure = FSlateApplication::IsInitialized();

	// Build the outer frame + 8 pooled STextBlock slots only when layout/mode changes (not on every combat log line!).
	if (bStructureDirty || !PooledSlots[0].IsValid())
	{
		bStructureDirty = false;
		SAssignNew(Lines, SVerticalBox);
		for (int32 SlotIdx = 0; SlotIdx < 8; ++SlotIdx)
		{
			SAssignNew(PooledSlots[SlotIdx], STextBlock)
				.Font(LineFont)
				.AutoWrapText(false)
				.WrapTextAt(static_cast<float>(WrapWidth))
				.Visibility(EVisibility::Collapsed);
			Lines->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.f, 1.f, 0.f, 0.f))
				[
					PooledSlots[SlotIdx].ToSharedRef()
				];
		}

		const FText Header = Ctx->LocOr("ui.hud.combatLog", TEXT("Combat log"));
		const float HeaderPx = bTouch ? 16.f : 12.f;
		const double HeaderH = FMath::Max(18.0, HeaderPx + 6.0);   // AbyssUi::SectionHeader's height
		const TSharedRef<FAbyssUiContext> Context = Ctx.ToSharedRef();
		const TSharedRef<SWidget> Root =
			SNew(SBox)
			.WidthOverride(static_cast<float>(Size.X))
			.HeightOverride(static_cast<float>(Size.Y))
			.Clipping(EWidgetClipping::ClipToBounds)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SAbyssCanvas, Context, [bFramed](FAbyssPainter& P, const FVector2D& LocalSize)
					{
						if (bFramed)
						{
							P.Frame(FVector2D::ZeroVector, LocalSize, 2, P.Style.Colors().Gold, 0.f, 0.9f);
						}
					})
				]
				+ SOverlay::Slot()
				.VAlign(VAlign_Top)
				.HAlign(HAlign_Left)
				.Padding(FMargin(10.f, static_cast<float>(12.0 - HeaderH * 0.5), 10.f, 0.f))
				[
					SNew(SBox)
					.Visibility(bFramed ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
					[
						AbyssUi::SectionHeader(Context, Header, static_cast<float>(Size.X - 20.0), HeaderPx)
					]
				]
				+ SOverlay::Slot()
				.Padding(FMargin(0.f, static_cast<float>(TopInset), 0.f, 0.f))
				[
					SNew(SBox)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SNew(SConstraintCanvas)
						+ SConstraintCanvas::Slot()
						.Anchors(FAnchors(0.f, 1.f, 1.f, 1.f))
						.Alignment(FVector2D(0.0, 1.0))
						.Offset(FMargin(10.f, -static_cast<float>(BottomInset), 10.f, 0.f))
						.AutoSize(true)
						[
							Lines.ToSharedRef()
						]
					]
				]
			];
		ChildSlot
		[
			Root
		];
	}

	// Update pooled text blocks in-place (zero widget allocations per combat hit/kill).
	struct FShownEntry
	{
		FString Text;
		FLinearColor Color;
		float Alpha = 1.f;
	};
	TArray<FShownEntry, TInlineAllocator<8>> Shown;
	double Used = 0.0;
	const int32 Count = Buffer.Num();
	for (int32 FromNewest = 0; FromNewest < Count; ++FromNewest)
	{
		const FLine& Line = Buffer[Count - 1 - FromNewest];
		const double Age = Now - Line.Time;
		if (!bExpanded && (FromNewest >= 3 || Age >= 12.0))
		{
			continue;
		}
		const FString Text = Line.Resolved.IsEmpty() ? Ctx->LocStr(Line.Loc) : Line.Resolved;
		const double Height = FMath::Max(FontPx + 3.0, static_cast<double>(FMath::CeilToInt(static_cast<float>(FAbyssPainter::Measure(Text, LineFont).X / WrapWidth))) * (FontPx + 3.0));
		if (Shown.Num() > 0 && Used + Height > Room + 0.01)
		{
			break;
		}
		Used += Height + 1.0;
		Shown.Add(FShownEntry{ Text, TypeColor(Line.Type), LineAlpha(FromNewest, Age) });
	}
	const int32 ShownCount = Shown.Num();
	for (int32 SlotIdx = 0; SlotIdx < 8; ++SlotIdx)
	{
		STextBlock* Block = PooledSlots[SlotIdx].Get();
		if (Block == nullptr)
		{
			continue;
		}
		if (SlotIdx < ShownCount)
		{
			const FShownEntry& Entry = Shown[ShownCount - 1 - SlotIdx];
			Block->SetText(FText::AsCultureInvariant(Entry.Text));
			Block->SetFont(LineFont);
			Block->SetColorAndOpacity(FSlateColor(Entry.Color));
			Block->SetRenderOpacity(Entry.Alpha);
			Block->SetVisibility(EVisibility::HitTestInvisible);
		}
		else
		{
			Block->SetVisibility(EVisibility::Collapsed);
		}
	}
	if (bCanMeasure && Lines.IsValid())
	{
		Lines->SlatePrepass(LayoutScale);
	}
}

// =====================================================================================================================
// Quest tracker (6.12)
// =====================================================================================================================

void SAbyssQuestTracker::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	Ctx = InContext;
	bTouch = InContext->IsTouch();
	ChildSlot
	[
		SAssignNew(Content, SBox)
		.Visibility(EVisibility::SelfHitTestInvisible)
	];
}

void SAbyssQuestTracker::SetTouch(bool bInTouch)
{
	if (bTouch != bInTouch)
	{
		bTouch = bInTouch;
		Signature.Reset();
	}
}

void SAbyssQuestTracker::Refresh(const abyss::Snapshot& Snap, bool bForce)
{
	const abyss::DataStore* Data = Ctx->GetData();
	if (Data == nullptr || Snap.quests == nullptr)
	{
		Content->SetContent(SNullWidget::NullWidget);
		Signature.Reset();
		return;
	}
	const abyss::QuestSystem& Quests = *Snap.quests;
	const std::string& Guided = Quests.Tracked();
	const std::string& Zone = Snap.zone.mapId;
	const FAbyssUiPalette& C = Ctx->Style().Colors();

	// getActiveQuests (active + completed), ranked guided / this zone / other, then stably main before side and
	// unfinished before completed (QuestTrackerHUD.ts:144-176).
	struct FRanked
	{
		const abyss::QuestDef* Def = nullptr;
		const abyss::QuestProgress* Progress = nullptr;
		int32 Rank = 2;
	};
	TArray<FRanked> Ranked;
	for (const std::pair<const abyss::QuestDef*, const abyss::QuestProgress*>& Open : Quests.OpenQuests())
	{
		if (Open.first == nullptr || Open.second == nullptr)
		{
			continue;
		}
		FRanked Entry;
		Entry.Def = Open.first;
		Entry.Progress = Open.second;
		// "This zone" (AbyssSubDungeonRules::QuestInMap): the quest's zone is the map, or the parent zone while inside a
		// sub-dungeon, or one of its objectives is done here (S7 is the surface's quest; its kill and explore are the Pit's).
		bool bObjectiveHere = false;
		for (const abyss::QuestObjectiveDef& Objective : Open.first->objectives)
		{
			bObjectiveHere = bObjectiveHere || (!Objective.zone.empty() && Objective.zone == Zone);
		}
		const bool bHere = AbyssSubDungeonRules::QuestInMap(Open.first->zone, Zone, Snap.zone.subDungeon.inside,
			Snap.zone.subDungeon.parentZone, bObjectiveHere);
		Entry.Rank = Open.first->id == Guided ? 0 : (bHere ? 1 : 2);
		Ranked.Add(Entry);
	}
	Algo::StableSortBy(Ranked, [](const FRanked& Entry) { return Entry.Rank; });
	Algo::StableSort(Ranked, [](const FRanked& A, const FRanked& B)
	{
		const bool bMainA = A.Def->category == abyss::QuestCategory::Main;
		const bool bMainB = B.Def->category == abyss::QuestCategory::Main;
		if (bMainA != bMainB)
		{
			return bMainA;
		}
		const bool bDoneA = A.Progress->status == abyss::QuestStatus::Completed;
		const bool bDoneB = B.Progress->status == abyss::QuestStatus::Completed;
		return !bDoneA && bDoneB;
	});

	TArray<FEntry> Entries;
	FString NewSignature;
	for (const FRanked& Item : Ranked)
	{
		const abyss::QuestDef& Def = *Item.Def;
		const abyss::QuestProgress& Progress = *Item.Progress;
		FEntry Entry;
		Entry.QuestId = Def.id;
		Entry.bCompleted = Progress.status == abyss::QuestStatus::Completed;
		Entry.bMain = Def.category == abyss::QuestCategory::Main;
		Entry.bGuided = Def.id == Guided;
		const FString TagText = Entry.bMain ? Ctx->LocOrStr("ui.questTracker.mainTag", TEXT("[Main]")) : Ctx->LocOrStr("ui.questTracker.sideTag", TEXT("[Side]"));
		Entry.Title = FString::Printf(TEXT("%s%s %s%s"), Entry.bGuided ? TEXT("\x25B6 ") : TEXT(""), *TagText, *Ctx->QuestName(Def),
			Entry.bCompleted ? TEXT(" \x2713") : TEXT(""));
		Entry.TitleColor = Entry.bCompleted ? FAbyssUiStyle::Rgb(0xf1c40f) : (Entry.bMain ? FAbyssUiStyle::Rgb(0xe8c252) : FAbyssUiStyle::Rgb(0xa89060));
		int32 Done = 0;
		FString ObjectiveSignature;
		for (size_t Index = 0; Index < Def.objectives.size(); ++Index)
		{
			const abyss::QuestObjectiveDef& Objective = Def.objectives[Index];
			const int32 Current = Index < Progress.objectives.size() ? Progress.objectives[Index] : 0;
			const bool bDone = Current >= Objective.required;
			Done += bDone ? 1 : 0;
			// Wave 3 close-out: a clear_area objective reads "N left" while the hero is in its sub-dungeon
			// (AbyssSubDungeonRules::ClearAreaLeft; a locale without the string keeps the plain count).
			int32 Left = -1;
			if (Objective.type == abyss::ObjectiveType::ClearArea)
			{
				const abyss::SubDungeonView& Sub = Snap.zone.subDungeon;
				Left = AbyssSubDungeonRules::ClearAreaLeft(Sub.inside && Sub.id == Objective.targetId, bDone, Sub.cleansed, Sub.hostiles,
					Objective.maxRemaining, Sub.guardianAlive);
			}
			const FString LeftTemplate = Left > 0 ? Ctx->LocOrStr(AbyssSubDungeonRules::ClearAreaLeftKey, TEXT("")) : FString();
			const FString ProgressText = AbyssText::ToFString(AbyssSubDungeonRules::ObjectiveProgressText(Current, Objective.required, Left,
				AbyssText::ToStd(LeftTemplate)));
			ObjectiveSignature += FString::Printf(TEXT("%d:%s,"), bDone ? 1 : 0, *ProgressText);
			FObjectiveLine Line;
			Line.Text = FString::Printf(TEXT("%s %s %s"), *Ctx->ObjectiveTypeLabel(Objective, Def.type),
				*Ctx->ObjectiveTargetLabel(Def, static_cast<int32>(Index)), bDone ? TEXT("\x2713") : *ProgressText);
			Line.bDone = bDone;
			Line.Icon = Ctx->QuestObjectiveIcon(Objective);
			Entry.Objectives.Add(MoveTemp(Line));
		}
		if (Entry.bCompleted)
		{
			Entry.Summary = Ctx->LocOrStr("sys.tracker.completed", TEXT("Completed - return to the NPC"));
			Entry.SummaryColor = FAbyssUiStyle::Rgb(0xf1c40f);
		}
		else if (Def.objectives.size() == 1)
		{
			const abyss::QuestObjectiveDef& Objective = Def.objectives[0];
			const int32 Current = Progress.objectives.empty() ? 0 : Progress.objectives[0];
			Entry.Summary = FString::Printf(TEXT("%s %d/%d"), *Ctx->ObjectiveTypeLabel(Objective, Def.type), FMath::Min(Current, Objective.required),
				Objective.required);
			Entry.SummaryColor = FAbyssUiStyle::Rgb(0xaaaaaa);
		}
		else
		{
			Entry.Summary = Ctx->LocArgsOrStr("sys.tracker.doneCount", TEXT("{done}/{total} done"),
				{ FAbyssUiContext::Arg("done", Done), FAbyssUiContext::Arg("total", static_cast<int64>(Def.objectives.size())) });
			Entry.SummaryColor = FAbyssUiStyle::Rgb(0xaaaaaa);
		}
		NewSignature += FString::Printf(TEXT("%s|%d|%s|%s\n"), *AbyssText::ToFString(Def.id), Entry.bCompleted ? 1 : 0, *Entry.Summary,
			*ObjectiveSignature);
		Entries.Add(MoveTemp(Entry));
	}
	TArray<FString> Expanded = ExpandedQuests.Array();
	Expanded.Sort();
	NewSignature += TEXT("|E:") + FString::Join(Expanded, TEXT(",")) + TEXT("|G:") + AbyssText::ToFString(Guided) + (bTouch ? TEXT("|T") : TEXT(""));
	if (!bForce && NewSignature == Signature)
	{
		return;
	}
	Signature = NewSignature;

	if (Entries.Num() == 0)
	{
		Content->SetContent(SNullWidget::NullWidget);
		return;
	}
	const float Width = GetWidth();
	// The lines wrap inside the frame's 9 px side padding (they used to wrap at Width - 6, so a title or objective that
	// needed the last 12 px ran past the frame; U5 text-fit pass, e.g. "[Side] Bounty: Harke the Oathless" on desktop).
	const float ContentW = Width - 18.f;
	const float TitlePx = bTouch ? 19.f : 12.f;
	const float SummaryPx = bTouch ? 16.f : 10.f;
	const float ObjectivePx = bTouch ? 14.f : 9.f;
	const int32 MaxVisible = bTouch ? 3 : 5;
	const TSharedRef<FAbyssUiContext> Context = Ctx.ToSharedRef();
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 0.f, 0.f, 3.f))
		[
			SNew(STextBlock)
			.Text(Ctx->LocOr("ui.questTracker.header", TEXT("Quests")))
			.Font(Ctx->Style().Font(EAbyssFontFace::Title, bTouch ? 18.f : 12.f, true, 1))
			.ColorAndOpacity(FSlateColor(C.Heading))
		];
	for (int32 Index = 0; Index < Entries.Num() && Index < MaxVisible; ++Index)
	{
		const FEntry& Entry = Entries[Index];
		const FString QuestKey = AbyssText::ToFString(Entry.QuestId);
		const bool bExpanded = ExpandedQuests.Contains(QuestKey);
		const std::string QuestId = Entry.QuestId;
		TSharedRef<SVerticalBox> Lines = SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::AsCultureInvariant(Entry.Title))
				.Font(Ctx->Style().Body(TitlePx, true, 2))
				.ColorAndOpacity(FSlateColor(Entry.TitleColor))
				.AutoWrapText(false)
				.WrapTextAt(ContentW)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(FText::AsCultureInvariant(Entry.Summary))
				.Font(Ctx->Style().Body(SummaryPx, false, 2))
				.ColorAndOpacity(FSlateColor(Entry.SummaryColor))
			];
		if (bExpanded)
		{
			// Objective lines indented under the title (the web's four leading spaces); a collect objective shows its
			// quest-item icon (16 px) before the text.
			const float Indent = bTouch ? 16.f : 12.f;
			const float IconPx = 16.f;
			for (const FObjectiveLine& Objective : Entry.Objectives)
			{
				const FLinearColor LineColor = Objective.bDone ? FAbyssUiStyle::Rgb(0x66aa66) : FAbyssUiStyle::Rgb(0x888888);
				TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
				if (Objective.Icon != nullptr)
				{
					Row->AddSlot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.f, 0.f, 3.f, 0.f))
						[
							AbyssUi::Icon(Context, Objective.Icon, IconPx, Objective.bDone ? FLinearColor(1.f, 1.f, 1.f, 0.75f) : FLinearColor::White)
						];
				}
				Row->AddSlot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::AsCultureInvariant(Objective.Text))
						.Font(Ctx->Style().Body(ObjectivePx, false, 1))
						.ColorAndOpacity(FSlateColor(LineColor))
						.AutoWrapText(false)
						.WrapTextAt(ContentW - Indent - (Objective.Icon != nullptr ? IconPx + 3.f : 0.f))
					];
				Lines->AddSlot()
					.AutoHeight()
					.Padding(FMargin(Indent, 0.f, 0.f, 0.f))
					[
						Row
					];
			}
		}
		Box->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 3.f, 0.f, 0.f))
			[
				// A click on the entry pins the guide (setTracked) and toggles the objective lines (6.12).
				SNew(SAbyssHitArea, Context)
				.OnPressed_Lambda([this, Context, QuestId, QuestKey]()
				{
					Context->Submit(abyss::CmdQuestTrack{ QuestId });
					if (ExpandedQuests.Contains(QuestKey))
					{
						ExpandedQuests.Remove(QuestKey);
					}
					else
					{
						ExpandedQuests.Add(QuestKey);
					}
					Signature.Reset();
					if (const abyss::Snapshot* Snapshot = Context->GetSnapshot())
					{
						Refresh(*Snapshot, true);
					}
				})
				[
					Lines
				]
			];
	}
	if (Entries.Num() > MaxVisible)
	{
		Box->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 3.f, 0.f, 0.f))
			[
				SNew(STextBlock)
				.Text(Ctx->LocArgsOr("ui.questTracker.scrollIndicator", TEXT("+{count} more quests"),
					{ FAbyssUiContext::Arg("count", static_cast<int64>(Entries.Num() - MaxVisible)) }))
				.Font(Ctx->Style().Body(SummaryPx, false, 1))
				.ColorAndOpacity(FSlateColor(C.Muted))
			];
	}
	Content->SetContent(
		SNew(SBox)
		.WidthOverride(Width)
		[
			SNew(SAbyssCanvas, Context, [](FAbyssPainter& P, const FVector2D& Size)
			{
				P.Frame(FVector2D::ZeroVector, Size, 2, P.Style.Colors().Gold, 0.f, 0.85f);
			})
			.Padding(FMargin(9.f, 6.f, 9.f, 8.f))
			[
				Box
			]
		]);
}

// =====================================================================================================================
// Target frame (6.7)
// =====================================================================================================================

void SAbyssTargetFrame::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext, const TSharedRef<FAbyssHudState>& InState)
{
	Ctx = InContext;
	State = InState;
	SetVisibility(EVisibility::HitTestInvisible);
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(280.f)
		.HeightOverride(52.f)
	];
}

int32 SAbyssTargetFrame::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FAbyssHudState& S = *State;
	if (!S.bValid || S.Target == abyss::kNoEntity)
	{
		return LayerId;
	}
	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, InWidgetStyle, Ctx->Style());
	const FVector2D Size = S.bTouch ? FVector2D(260.0, 52.0) : FVector2D(280.0, 44.0);
	const FVector2D Pos((AllottedGeometry.GetLocalSize().X - Size.X) * 0.5, 0.0);
	P.Frame(Pos, Size, 2, FAbyssUiStyle::Rgb(0xc0503c), 0.f, 0.9f);
	const FString Text = S.TargetName.IsEmpty()
		? Ctx->LocOrStr("ui.hud.targetNone", TEXT("Target: none"))
		: Ctx->LocArgsOrStr("ui.hud.target", TEXT("Target: {targetName}"), { FAbyssUiContext::Arg("targetName", S.TargetName) });
	P.TextCentered(Pos + FVector2D(Size.X * 0.5, S.bTouch ? 16.0 : 14.0), Text, Ctx->Style().Body(S.bTouch ? 18.f : 12.f, true, 2),
		S.TargetName.IsEmpty() ? FAbyssUiStyle::Rgb(0x777788) : FAbyssUiStyle::Rgb(0xffb09a));
	const FVector2D BarPos = Pos + FVector2D(18.0, Size.Y - 15.0);
	const float Fraction = S.bTargetFound ? static_cast<float>(S.TargetHp / FMath::Max(1.0, S.TargetMaxHp)) : 0.f;
	P.Bar(BarPos, FVector2D(Size.X - 36.0, 8.0), Fraction, FAbyssUiStyle::Rgb(0xc0281e));
	return P.Layer;
}

// =====================================================================================================================
// Boss bar (6.13)
// =====================================================================================================================

void SAbyssBossBar::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext, const TSharedRef<FAbyssHudState>& InState)
{
	Ctx = InContext;
	State = InState;
	SetVisibility(EVisibility::HitTestInvisible);
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(680.f)
		.HeightOverride(86.f)
	];
}

void SAbyssBossBar::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	const FAbyssHudState& S = *State;
	// fade in / out over 400 ms
	const float Target = S.bValid && S.bBossBar ? 1.f : 0.f;
	Alpha = FMath::FInterpConstantTo(Alpha, Target, InDeltaTime, 1.f / 0.4f);
	const float Fraction = FMath::Clamp(static_cast<float>(S.BossHp / FMath::Max(1.0, S.BossMaxHp)), 0.f, 1.f);
	if (FMath::Abs(Fraction - ShownFraction) >= 0.001f)
	{
		ShownFraction = Fraction;
	}
}

int32 SAbyssBossBar::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (Alpha <= 0.f)
	{
		return LayerId;
	}
	FWidgetStyle Faded = InWidgetStyle;
	Faded.BlendColorAndOpacityTint(FLinearColor(1.f, 1.f, 1.f, Alpha));
	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, Faded, Ctx->Style());
	const FAbyssHudState& S = *State;
	const bool bIsVolgan = (S.BossDefId == "volgan");
	const bool bEclipse = bIsVolgan && (S.bBossEclipseActive || S.BossPhase >= 4);
	const FSlateBrush* BossPortrait = nullptr;
	if (bIsVolgan)
	{
		BossPortrait = Ctx->TextureBrush(FName(TEXT("portrait_volgan")), false);
		if (BossPortrait == nullptr && !S.BossArtId.empty())
		{
			BossPortrait = Ctx->Portrait(S.BossArtId);
		}
	}
	const FVector2D Size(540.0, 14.0);
	const double BarCenterX = AllottedGeometry.GetLocalSize().X * 0.5 + (BossPortrait != nullptr ? 28.0 : 0.0);
	const FVector2D Center(BarCenterX, 44.0);
	const FVector2D Pos = Center - Size * 0.5;
	const FLinearColor BorderColor = bEclipse ? FAbyssUiStyle::Rgb(0x9b6eff) : FAbyssUiStyle::Rgb(0xc9a45a);
	const FLinearColor FillColor = bEclipse ? FAbyssUiStyle::Rgb(0x6e24b8) : FAbyssUiStyle::Rgb(0xb3121e);
	const FLinearColor ShineColor = bEclipse ? FAbyssUiStyle::Rgb(0xd0b0ff) : FAbyssUiStyle::Rgb(0xff6a5a);

	// Boss portrait medallion (`portrait_volgan` for Volgan) to the left of the HP bar
	if (BossPortrait != nullptr)
	{
		const double PortraitSz = 56.0;
		const FVector2D PortraitPos(Pos.X - PortraitSz - 14.0, Center.Y - PortraitSz * 0.5);
		P.RoundBox(PortraitPos - FVector2D(3.0, 3.0), FVector2D(PortraitSz + 6.0, PortraitSz + 6.0),
			FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x090710), 0.94f), 6.f, BorderColor, 2.f);
		P.Brush(PortraitPos, FVector2D(PortraitSz, PortraitSz), BossPortrait);
		P.RoundBox(PortraitPos, FVector2D(PortraitSz, PortraitSz), FLinearColor::Transparent, 4.f,
			FAbyssUiStyle::WithAlpha(BorderColor, 0.7f), 1.f);
	}

	// name 18 px serif above, Act/Phase badge at right, epithet 12 px below
	P.TextCentered(Center - FVector2D(0.0, 22.0), S.BossName, Ctx->Style().Serif(18.f, true, 2),
		bEclipse ? FAbyssUiStyle::Rgb(0xe8dcff) : FAbyssUiStyle::Rgb(0xffe2a8));
	if (bIsVolgan || !S.BossPhaseTicks.empty())
	{
		const abyss::DataStore* Data = Ctx->GetData();
		const bool bZh = (Data != nullptr && Data->Strings().Current() != abyss::LocaleId::En);
		FString PhaseBadge;
		FLinearColor BadgeBg = FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x1a1410), 0.9f);
		FLinearColor BadgeBorder = FAbyssUiStyle::Rgb(0xc9a45a);
		FLinearColor BadgeText = FAbyssUiStyle::Rgb(0xffe2a8);
		if (bIsVolgan)
		{
			if (bEclipse)
			{
				PhaseBadge = bZh ? TEXT("\x7B2C\x4E09\x5E55 \x00B7 \x8680\x6708") : TEXT("ACT III \x00B7 ECLIPSE");
				BadgeBg = FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x1b102e), 0.94f);
				BadgeBorder = FAbyssUiStyle::Rgb(0xa47cff);
				BadgeText = FAbyssUiStyle::Rgb(0xefe6ff);
			}
			else if (S.BossPhase >= 1)
			{
				PhaseBadge = bZh ? TEXT("\x7B2C\x4E8C\x5E55 \x00B7 \x65AD\x94FE") : TEXT("ACT II \x00B7 CHAIN BREAK");
				BadgeBg = FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x281210), 0.92f);
				BadgeBorder = FAbyssUiStyle::Rgb(0xe87a38);
				BadgeText = FAbyssUiStyle::Rgb(0xffd2a4);
			}
			else
			{
				PhaseBadge = bZh ? TEXT("\x7B2C\x4E00\x5E55 \x00B7 \x9501\x94FE") : TEXT("ACT I \x00B7 THE CHAIN");
			}
		}
		else
		{
			PhaseBadge = bZh
				? FString::Printf(TEXT("\x9636\x6BB5 %d"), S.BossPhase + 1)
				: FString::Printf(TEXT("PHASE %d"), S.BossPhase + 1);
		}
		const FSlateFontInfo BadgeFont = Ctx->Style().Body(10.f, true, 1);
		const FVector2D BadgeTextSz = FAbyssPainter::Measure(PhaseBadge, BadgeFont);
		const FVector2D BadgeSz(BadgeTextSz.X + 14.0, 18.0);
		const FVector2D BadgePos(Pos.X + Size.X - BadgeSz.X + 4.0, Pos.Y - 25.0);
		P.RoundBox(BadgePos, BadgeSz, BadgeBg, 3.f, BadgeBorder, 1.f);
		P.TextCentered(BadgePos + BadgeSz * 0.5, PhaseBadge, BadgeFont, BadgeText);
	}
	P.Box(Pos - FVector2D(4.0, 4.0), Size + FVector2D(8.0, 8.0), FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x0a0604), 0.9f));
	P.Box(Pos, Size, bEclipse ? FAbyssUiStyle::Rgb(0x160a26) : FAbyssUiStyle::Rgb(0x2a0606));
	const double FillW = Size.X * ShownFraction;
	P.Box(Pos, FVector2D(FillW, Size.Y), FillColor);
	P.Box(Pos, FVector2D(FillW, Size.Y / 3.0), FAbyssUiStyle::WithAlpha(ShineColor, 0.35f));
	P.RoundBox(Pos - FVector2D(4.0, 4.0), Size + FVector2D(8.0, 8.0), FLinearColor::Transparent, 1.f, BorderColor, 2.f);
	P.Diamond(FVector2D(Pos.X - 6.0, Center.Y), 12.f, BorderColor);
	P.Diamond(FVector2D(Pos.X + Size.X + 6.0, Center.Y), 12.f, BorderColor);
	// 2G stage H (K4): a tick per phase threshold of the boss's table, the entered rows dimmed (AbyssHudRules); a boss
	// without a phase table (every boss of Chapters 2-5) has none.
	for (const AbyssHudRules::FPhaseTick& PhaseTick : S.BossPhaseTicks)
	{
		const double X = Pos.X + Size.X * PhaseTick.Fraction;
		const FLinearColor TickColor = FAbyssUiStyle::WithAlpha(PhaseTick.bPassed ? BorderColor
			: FAbyssUiStyle::Rgb(0xffe2a8), AbyssHudRules::TickAlpha(PhaseTick.bPassed));
		P.Box(FVector2D(X - 1.0, Pos.Y - 3.0), FVector2D(2.0, Size.Y + 6.0), TickColor);
		P.Diamond(FVector2D(X, Pos.Y - 6.0), 6.f, TickColor);
	}
	if (!S.BossEpithet.IsEmpty())
	{
		P.TextCentered(Center + FVector2D(0.0, 22.0), S.BossEpithet, Ctx->Style().Serif(12.f, false, 1),
			bEclipse ? FAbyssUiStyle::Rgb(0xc6b4e8) : FAbyssUiStyle::Rgb(0xd9b98a));
	}
	return P.Layer;
}

// =====================================================================================================================
// Info plate (6.9), dodge plate (6.8)
// =====================================================================================================================

void SAbyssInfoPlate::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext, const TSharedRef<FAbyssHudState>& InState)
{
	Ctx = InContext;
	State = InState;
	SetVisibility(EVisibility::HitTestInvisible);
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(210.f)
		.HeightOverride(56.f)
	];
}

int32 SAbyssInfoPlate::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FAbyssHudState& S = *State;
	if (!S.bValid)
	{
		return LayerId;
	}
	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, InWidgetStyle, Ctx->Style());
	const FVector2D Size(210.0, S.bTouch ? 56.0 : 46.0);
	P.Frame(FVector2D::ZeroVector, Size, 2, Ctx->Style().Colors().Gold, 0.f, 0.9f);
	P.TextCentered(FVector2D(Size.X * 0.5, 13.0), S.ZoneName, Ctx->Style().Title(S.bTouch ? 15.f : 13.f, true, 2), Ctx->Style().Colors().Parchment);
	// M3: Compact 3-currency HUD strip (Gold + Embers + Breach Shards when > 0)
	const FString Gold = FAbyssUiContext::Int(S.Gold);
	const bool bHasExtra = S.Embers > 0 || S.BreachShards > 0;
	const FSlateFontInfo Font = Ctx->Style().Body(S.bTouch ? 15.f : (bHasExtra ? 11.f : 13.f), true, 2);
	const FVector2D GoldSize = FAbyssPainter::Measure(Gold, Font);
	const double RowY = S.bTouch ? 38.0 : 32.0;
	if (!bHasExtra)
	{
		const double StartX = Size.X * 0.5 - (GoldSize.X + 18.0) * 0.5;
		if (const FSlateBrush* Coin = Ctx->Glyph(TEXT("gold")))
		{
			P.Brush(FVector2D(StartX, RowY - 7.0), FVector2D(14.0, 14.0), Coin);
		}
		else
		{
			P.Circle(FVector2D(StartX + 7.0, RowY), 6.f, FAbyssUiStyle::Rgb(0xe3b44c), FAbyssUiStyle::Rgb(0x8a5a10), 1.f);
		}
		P.Text(FVector2D(StartX + 18.0, RowY - GoldSize.Y * 0.5), Gold, Font, FAbyssUiStyle::Rgb(0xffd35a));
	}
	else
	{
		const FString EmberStr = FString::Printf(TEXT("%d"), S.Embers);
		const FString ShardStr = FString::Printf(TEXT("%d"), S.BreachShards);
		const FVector2D EmberSz = FAbyssPainter::Measure(EmberStr, Font);
		const FVector2D ShardSz = FAbyssPainter::Measure(ShardStr, Font);
		double TotalW = 14.0 + GoldSize.X;
		if (S.Embers > 0) TotalW += 10.0 + 11.0 + EmberSz.X;
		if (S.BreachShards > 0) TotalW += 10.0 + 11.0 + ShardSz.X;
		double CursorX = Size.X * 0.5 - TotalW * 0.5;
		P.Circle(FVector2D(CursorX + 5.0, RowY), 4.5f, FAbyssUiStyle::Rgb(0xe3b44c), FAbyssUiStyle::Rgb(0x8a5a10), 1.f);
		P.Text(FVector2D(CursorX + 12.0, RowY - GoldSize.Y * 0.5), Gold, Font, FAbyssUiStyle::Rgb(0xffd35a));
		CursorX += 14.0 + GoldSize.X;
		if (S.Embers > 0)
		{
			CursorX += 10.0;
			P.Diamond(FVector2D(CursorX + 4.0, RowY), 4.5f, FAbyssUiStyle::Rgb(0xff8c2a));
			P.Text(FVector2D(CursorX + 11.0, RowY - EmberSz.Y * 0.5), EmberStr, Font, FAbyssUiStyle::Rgb(0xffb85c));
			CursorX += 11.0 + EmberSz.X;
		}
		if (S.BreachShards > 0)
		{
			CursorX += 10.0;
			P.Diamond(FVector2D(CursorX + 4.0, RowY), 4.5f, FAbyssUiStyle::Rgb(0xc04aff));
			P.Text(FVector2D(CursorX + 11.0, RowY - ShardSz.Y * 0.5), ShardStr, Font, FAbyssUiStyle::Rgb(0xe0a6ff));
		}
	}
	return P.Layer;
}

void SAbyssDodgePlate::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext, const TSharedRef<FAbyssHudState>& InState)
{
	Ctx = InContext;
	State = InState;
	SetVisibility(EVisibility::HitTestInvisible);
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(158.f)
		.HeightOverride(26.f)
	];
}

int32 SAbyssDodgePlate::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FAbyssHudState& S = *State;
	if (!S.bValid || S.bTouch)
	{
		return LayerId;
	}
	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, InWidgetStyle, Ctx->Style());
	const FVector2D Size(158.0, 26.0);
	P.Frame(FVector2D::ZeroVector, Size, 2, Ctx->Style().Colors().Gold, 0.f, 0.9f);
	const bool bReady = S.DodgeRemainingMs <= 0.0;
	FString Text;
	if (bReady)
	{
		Text = Ctx->LocOrStr("ui.hud.dodgeReady", TEXT("Dodge [SPACE]"));
	}
	else
	{
		Text = Ctx->LocArgsOrStr("ui.hud.dodgeCooldown", TEXT("Dodge {seconds}s"),
			{ FAbyssUiContext::Arg("seconds", FAbyssUiContext::Fixed(S.DodgeRemainingMs / 1000.0, 1)) });
	}
	P.Circle(FVector2D(14.0, Size.Y * 0.5), 4.f, bReady ? FAbyssUiStyle::Rgb(0x9bd7ff) : FAbyssUiStyle::Rgb(0x3a4450));
	const FSlateFontInfo Font = Ctx->Style().Body(11.f, true, 1);
	const FVector2D TextSize = FAbyssPainter::Measure(Text, Font);
	P.Text(FVector2D(26.0, Size.Y * 0.5 - TextSize.Y * 0.5), Text, Font, bReady ? FAbyssUiStyle::Rgb(0x9bd7ff) : FAbyssUiStyle::Rgb(0x778899));
	return P.Layer;
}

// =====================================================================================================================
// Buff row
// =====================================================================================================================

void SAbyssBuffRow::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext, const TSharedRef<FAbyssHudState>& InState)
{
	Ctx = InContext;
	State = InState;
	SetVisibility(TAttribute<EVisibility>::CreateLambda([WeakState = TWeakPtr<FAbyssHudState>(InState)]()
	{
		const TSharedPtr<FAbyssHudState> Pinned = WeakState.Pin();
		if (!Pinned.IsValid() || !Pinned->bValid)
		{
			return EVisibility::Collapsed;
		}
		return (Pinned->StatusMask != 0 || Pinned->Buffs.Num() > 0) ? EVisibility::Visible : EVisibility::HitTestInvisible;
	}));
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(320.f)
		.HeightOverride(28.f)
	];
}

FReply SAbyssBuffRow::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FAbyssHudState& S = *State;
	if (!S.bValid)
	{
		return FReply::Unhandled();
	}
	const FVector2D Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const float Cell = S.bTouch ? 26.f : 22.f;
	const float Step = Cell + 4.f;
	if (Local.Y < 0.0 || Local.Y > Cell + 4.0 || Local.X < 0.0)
	{
		if (HoveredCell != INDEX_NONE)
		{
			HoveredCell = INDEX_NONE;
			Ctx->HideTooltip(this);
		}
		return FReply::Unhandled();
	}
	const int32 Index = static_cast<int32>(Local.X / Step);
	const double Within = FMath::Fmod(Local.X, Step);
	if (Within > Cell)
	{
		if (HoveredCell != INDEX_NONE)
		{
			HoveredCell = INDEX_NONE;
			Ctx->HideTooltip(this);
		}
		return FReply::Unhandled();
	}

	AbyssHudRules::StatusCells(S.StatusMask, S.AshnumbStacks, StatusCells);
	const int32 StatusCount = static_cast<int32>(StatusCells.size());
	const int32 TotalCount = StatusCount + S.Buffs.Num();
	if (Index < 0 || Index >= TotalCount)
	{
		if (HoveredCell != INDEX_NONE)
		{
			HoveredCell = INDEX_NONE;
			Ctx->HideTooltip(this);
		}
		return FReply::Unhandled();
	}

	HoveredCell = Index;
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	FString Title;
	FString Detail;
	FLinearColor Accent = C.GoldBright;
	if (Index < StatusCount)
	{
		const AbyssHudRules::FStatusCell& SC = StatusCells[static_cast<size_t>(Index)];
		const std::string Id(abyss::EnumName(SC.Status));
		Title = Ctx->HasKey("data.statusEffect." + Id) ? Ctx->LocStr("data.statusEffect." + Id)
			: Ctx->NameOr(AbyssHudRules::StatusNameKey(SC.Status), Id);
		if (SC.Stacks > 0)
		{
			Detail = FString::Printf(TEXT("x%d"), SC.Stacks);
		}
		Accent = FAbyssUiStyle::Rgb(SC.Rgb);
	}
	else
	{
		const FAbyssHudBuff& Buff = S.Buffs[Index - StatusCount];
		const bool bDebuff = Buff.Stat == abyss::BuffStat::SlowEffect || Buff.Stat == abyss::BuffStat::Taunted;
		Accent = bDebuff ? FAbyssUiStyle::Rgb(0xa968ff) : C.GoldBright;
		const std::string StatName(abyss::EnumName(Buff.Stat));
		const int32 Pct = FMath::RoundToInt(Buff.Value * 100.0);
		Title = Ctx->LocArgsOrStr("ui.buff.stat." + StatName,
			*FString::Printf(TEXT("%s +%d%%"), *AbyssText::ToFString(StatName), Pct),
			{ FAbyssUiContext::Arg("value", Pct) });
		if (Buff.RemainingMs > 0.0)
		{
			Detail = Ctx->LocArgsOrStr("ui.buff.remaining", TEXT("{seconds}s remaining"),
				{ FAbyssUiContext::Arg("seconds", FAbyssUiContext::Fixed(Buff.RemainingMs / 1000.0, 1)) });
		}
	}

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			AbyssUi::Label(*Ctx, FText::AsCultureInvariant(Title), 12.f, Accent, true, 1, 240.f)
		];
	if (!Detail.IsEmpty())
	{
		Box->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
		[
			AbyssUi::Label(*Ctx, FText::AsCultureInvariant(Detail), 11.f, C.Parchment, false, 1, 240.f)
		];
	}
	TSharedRef<SWidget> Tip = SNew(SAbyssCardFrame, Ctx.ToSharedRef())
		.Accent(Accent)
		.Padding(FMargin(9.f, 6.f))
		.Kind(1)
		[
			Box
		];
	Ctx->ShowTooltip(Tip, FVector2D(MouseEvent.GetScreenSpacePosition()), this);
	return FReply::Unhandled();
}

void SAbyssBuffRow::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseLeave(MouseEvent);
	HoveredCell = INDEX_NONE;
	if (Ctx.IsValid())
	{
		Ctx->HideTooltip(this);
	}
}

int32 SAbyssBuffRow::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FAbyssHudState& S = *State;
	if (!S.bValid)
	{
		return LayerId;
	}
	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, InWidgetStyle, Ctx->Style());
	const float Cell = S.bTouch ? 26.f : 22.f;
	double X = 0.0;
	// statuses (combat-feel 7): colour per status, the status name's first character as the glyph; every StatusType in
	// enum order (2G stage H: K6's Ashnumb after the web's six, with its stack count; AbyssHudRules::StatusCells)
	AbyssHudRules::StatusCells(S.StatusMask, S.AshnumbStacks, StatusCells);
	for (const AbyssHudRules::FStatusCell& StatusCell : StatusCells)
	{
		const std::string Id(abyss::EnumName(StatusCell.Status));
		FString Name = Ctx->NameOr(AbyssHudRules::StatusNameKey(StatusCell.Status), Id);
		if (Ctx->HasKey("data.statusEffect." + Id))
		{
			Name = Ctx->LocStr("data.statusEffect." + Id);
		}
		const FLinearColor Color = FAbyssUiStyle::Rgb(StatusCell.Rgb);
		P.RoundBox(FVector2D(X, 2.0), FVector2D(Cell, Cell), FAbyssUiStyle::Darken(Color, 0.55f), 4.f, Color, 1.5f);
		P.TextCentered(FVector2D(X + Cell * 0.5, 2.0 + Cell * 0.5), Name.Left(1), Ctx->Style().Body(Cell * 0.55f, true, 1), FLinearColor::White);
		if (StatusCell.Stacks > 0)
		{
			const FString Count = FString::FromInt(StatusCell.Stacks);
			const FSlateFontInfo CountFont = Ctx->Style().Body(Cell * 0.42f, true, 1);
			const FVector2D CountSize = FAbyssPainter::Measure(Count, CountFont);
			P.Text(FVector2D(X + Cell - CountSize.X - 1.0, 2.0 + Cell - CountSize.Y + 1.0), Count, CountFont, FLinearColor::White);
		}
		X += Cell + 4.0;
	}
	// buffs: gold frame (bonuses) or violet (taunt / slow), remaining-time sweep
	for (const FAbyssHudBuff& Buff : S.Buffs)
	{
		const bool bDebuff = Buff.Stat == abyss::BuffStat::SlowEffect || Buff.Stat == abyss::BuffStat::Taunted;
		const FLinearColor Color = bDebuff ? FAbyssUiStyle::Rgb(0xa968ff) : Ctx->Style().Colors().GoldBright;
		const FVector2D Pos(X, 2.0);
		const FVector2D Center = Pos + FVector2D(Cell * 0.5, Cell * 0.5);
		P.RoundBox(Pos, FVector2D(Cell, Cell), FAbyssUiStyle::Rgb(0x1a171d), 4.f, Color, 1.5f);
		// glyph: an arrow up for bonuses, down for debuffs; a shield bar for mitigation buffs
		const bool bShield = Buff.Stat == abyss::BuffStat::DamageReduction || Buff.Stat == abyss::BuffStat::DefenseBonus
			|| Buff.Stat == abyss::BuffStat::ManaShield;
		if (bShield)
		{
			TArray<FVector2D> Shield;
			Shield.Add(Center + FVector2D(0.0, -Cell * 0.32));
			Shield.Add(Center + FVector2D(Cell * 0.28, -Cell * 0.2));
			Shield.Add(Center + FVector2D(Cell * 0.2, Cell * 0.12));
			Shield.Add(Center + FVector2D(0.0, Cell * 0.32));
			Shield.Add(Center + FVector2D(-Cell * 0.2, Cell * 0.12));
			Shield.Add(Center + FVector2D(-Cell * 0.28, -Cell * 0.2));
			P.ConvexPolygon(Shield, Color);
		}
		else
		{
			const double Dir = bDebuff ? 1.0 : -1.0;
			TArray<FVector2D> Arrow;
			Arrow.Add(Center + FVector2D(0.0, Dir * Cell * 0.3));
			Arrow.Add(Center + FVector2D(Cell * 0.26, -Dir * Cell * 0.02));
			Arrow.Add(Center + FVector2D(-Cell * 0.26, -Dir * Cell * 0.02));
			P.ConvexPolygon(Arrow, Color);
			P.Box(Center + FVector2D(-Cell * 0.08, bDebuff ? -Cell * 0.3 : 0.0), FVector2D(Cell * 0.16, Cell * 0.3), Color);
		}
		if (Buff.DurationMs > 0.0)
		{
			const float Frac = FMath::Clamp(static_cast<float>(1.0 - Buff.RemainingMs / Buff.DurationMs), 0.f, 1.f);
			if (Frac > 0.f)
			{
				P.SquarePie(Center, Cell * 0.5f - 1.f, -UE_HALF_PI, -UE_HALF_PI + Frac * UE_TWO_PI, FLinearColor(0.f, 0.f, 0.f, 0.55f));
			}
		}
		X += Cell + 4.0;
		if (X > AllottedGeometry.GetLocalSize().X - Cell)
		{
			break;
		}
	}
	return P.Layer;
}

// =====================================================================================================================
// Pet medallion (18.8)
// =====================================================================================================================

void SAbyssPetMedallion::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext, const TSharedRef<FAbyssHudState>& InState)
{
	Ctx = InContext;
	State = InState;
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(34.f)
		.HeightOverride(34.f)
	];
	SetVisibility(TAttribute<EVisibility>::CreateLambda([WeakState = TWeakPtr<FAbyssHudState>(InState)]()
	{
		const TSharedPtr<FAbyssHudState> Pinned = WeakState.Pin();
		return Pinned.IsValid() && Pinned->bValid && Pinned->bHasPets && !Pinned->bTouch ? EVisibility::Visible : EVisibility::Collapsed;
	}));
}

FReply SAbyssPetMedallion::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	Ctx->PlaySound(abyss::SfxId::Click);
	if (IAbyssUiHost* Host = Ctx->GetHost())
	{
		Host->TogglePanel(abyss::PanelId::Pets);
	}
	return FReply::Handled();
}

int32 SAbyssPetMedallion::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FAbyssHudState& S = *State;
	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, InWidgetStyle, Ctx->Style());
	const FVector2D Center(17.0, 17.0);
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	P.Circle(Center + FVector2D(0.0, 1.5), 17.f, FLinearColor(0.f, 0.f, 0.f, 0.5f));
	P.Circle(Center, 16.f, FAbyssUiStyle::Rgb(0x1a171d), IsHovered() ? C.GoldBright : C.Gold, 1.5f);
	if (!S.ActivePet.empty())
	{
		if (const FSlateBrush* Portrait = Ctx->PetPortrait(S.ActivePet))
		{
			P.Brush(Center - FVector2D(13.0, 13.0), FVector2D(26.0, 26.0), Portrait,
				S.bActivePetExhausted ? FLinearColor(0.5f, 0.5f, 0.5f, 1.f) : FLinearColor::White);
		}
		else
		{
			uint32 Color = 0x8fd4ff;
			if (const abyss::DataStore* Data = Ctx->GetData())
			{
				if (const abyss::PetDef* Def = Data->FindPet(S.ActivePet))
				{
					Color = Def->color;
				}
			}
			P.Glow(Center, 13.f, FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(Color), 0.9f), 6);
			P.TextCentered(Center, Ctx->PetName(S.ActivePet, S.ActivePetStage).Left(1), Ctx->Style().Body(13.f, true, 2), FLinearColor::White);
		}
	}
	// "P" badge
	const FString Key = Ctx->KeyHint(EAbyssInputAction::PanelPets);
	const FVector2D Badge(29.0, 29.0);
	P.Circle(Badge, 6.f, FAbyssUiStyle::Rgb(0x2a1a08), C.Gold, 1.f);
	P.TextCentered(Badge, Key.IsEmpty() ? FString(TEXT("P")) : Key.Left(1), Ctx->Style().Body(8.f, true, 0), C.GoldBright);
	return P.Layer;
}
