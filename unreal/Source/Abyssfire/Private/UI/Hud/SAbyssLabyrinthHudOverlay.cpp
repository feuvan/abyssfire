#include "UI/Hud/SAbyssLabyrinthHudOverlay.h"

#include "Framework/Application/SlateApplication.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include "abyss/sim/Commands.h"

#include "Framework/AbyssText.h"
#include "UI/AbyssUiStyle.h"
#include "UI/Core/AbyssUiDraw.h"
#include "UI/Widgets/AbyssUiWidgets.h"

namespace
{
	FLinearColor AbyssLabHud_PatronColor(abyss::LabyrinthPatron Patron)
	{
		switch (Patron)
		{
		case abyss::LabyrinthPatron::Ember:  return FAbyssUiStyle::Rgb(0xff7228);
		case abyss::LabyrinthPatron::Frost:  return FAbyssUiStyle::Rgb(0x42ccff);
		case abyss::LabyrinthPatron::Breach:
		default:                             return FAbyssUiStyle::Rgb(0xb054ff);
		}
	}

	const char* AbyssLabHud_PatronKey(abyss::LabyrinthPatron Patron)
	{
		switch (Patron)
		{
		case abyss::LabyrinthPatron::Ember:  return "ui.labyrinth.patron.ember";
		case abyss::LabyrinthPatron::Frost:  return "ui.labyrinth.patron.frost";
		case abyss::LabyrinthPatron::Breach:
		default:                             return "ui.labyrinth.patron.breach";
		}
	}

	/** Hoverable icon badge for an active Labyrinth Boon or Cursed Modifier pill. */
	class SAbyssLabTooltipBadge : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAbyssLabTooltipBadge) {}
			SLATE_ARGUMENT(FText, Title)
			SLATE_ARGUMENT(FText, Subtitle)
			SLATE_ARGUMENT(FText, Body)
			SLATE_ARGUMENT(FLinearColor, Accent)
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
		{
			Ctx = InContext;
			Title = InArgs._Title;
			Subtitle = InArgs._Subtitle;
			Body = InArgs._Body;
			Accent = InArgs._Accent;
			ChildSlot[InArgs._Content.Widget];
		}

		virtual ~SAbyssLabTooltipBadge() override
		{
			if (Ctx.IsValid())
			{
				Ctx->HideTooltip(this);
			}
		}

		virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			SCompoundWidget::OnMouseEnter(MyGeometry, MouseEvent);
			if (!Ctx.IsValid() || MouseEvent.IsTouchEvent() || Ctx->IsTouch())
			{
				return;
			}
			const TSharedRef<FAbyssUiContext> CtxRef = Ctx.ToSharedRef();
			const FAbyssUiPalette& C = CtxRef->Style().Colors();
			TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
			Box->AddSlot()
				.AutoHeight()
				[
					AbyssUi::Label(*CtxRef, Title, 13.f, Accent, true, 1, 240.f)
				];
			if (!Subtitle.IsEmpty())
			{
				Box->AddSlot()
					.AutoHeight()
					.Padding(FMargin(0.f, 2.f, 0.f, 0.f))
					[
						AbyssUi::Label(*CtxRef, Subtitle, 10.f, C.GoldBright, true, 1, 240.f)
					];
			}
			if (!Body.IsEmpty())
			{
				Box->AddSlot()
					.AutoHeight()
					.Padding(FMargin(0.f, 4.f, 0.f, 0.f))
					[
						AbyssUi::Label(*CtxRef, Body, 11.f, C.Parchment, false, 1, 240.f)
					];
			}
			TSharedRef<SWidget> Tip = SNew(SAbyssCardFrame, CtxRef)
				.Accent(Accent)
				.Padding(FMargin(10.f, 8.f))
				.Kind(1)
				[
					Box
				];
			CtxRef->ShowTooltip(Tip, FVector2D(MouseEvent.GetScreenSpacePosition()), this);
		}

		virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override
		{
			SCompoundWidget::OnMouseLeave(MouseEvent);
			if (Ctx.IsValid())
			{
				Ctx->HideTooltip(this);
			}
		}

	private:
		TSharedPtr<FAbyssUiContext> Ctx;
		FText Title;
		FText Subtitle;
		FText Body;
		FLinearColor Accent = FLinearColor::White;
	};

	std::string AbyssLabHud_Signature(const abyss::LabyrinthSnapshot& Lab)
	{
		std::string Sig = std::to_string(Lab.floor) + "|"
			+ (Lab.cursed ? "1" : "0") + "|"
			+ (Lab.wardenFloor ? "1" : "0") + "|"
			+ Lab.curseId + "|"
			+ std::to_string(Lab.enemiesRemaining) + "/" + std::to_string(Lab.enemiesTotal) + "|"
			+ std::to_string(Lab.bankedRunEmbers) + "|"
			+ (Lab.floorCleared ? "1" : "0") + "|"
			+ (Lab.boonDraftOpen ? "1" : "0") + "|"
			+ (Lab.canDescend ? "1" : "0") + "|"
			+ (Lab.canExtract ? "1" : "0") + "|";
		for (const abyss::LabyrinthActiveBoonView& B : Lab.activeBoons)
		{
			Sig += B.boonId + "#" + std::to_string(B.rank) + ",";
		}
		return Sig;
	}
}

void SAbyssLabyrinthHudOverlay::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	Ctx = InContext;
	SetVisibility(EVisibility::Collapsed);

	ChildSlot
	[
		SNew(SConstraintCanvas)
		.Visibility(EVisibility::SelfHitTestInvisible)
		// Top-left Run Status Banner + Active Boons strip (below DodgePlate & Buffs, zero overlap with BossBar/Minimap)
		+ SConstraintCanvas::Slot()
		.Anchors(FAnchors(0.f, 0.f))
		.Offset(FMargin(12.f, 82.f, 0.f, 0.f))
		.Alignment(FVector2D(0.0, 0.0))
		.AutoSize(true)
		[
			SAssignNew(StatusHost, SBox)
		]
		// Bottom-center Floor-Clear Descent / Extract Controls (above skill bar)
		+ SConstraintCanvas::Slot()
		.Anchors(FAnchors(0.5f, 1.f))
		.Offset(FMargin(0.f, -148.f, 0.f, 0.f))
		.Alignment(FVector2D(0.5, 1.0))
		.AutoSize(true)
		[
			SAssignNew(ClearControlsHost, SBox)
		]
	];
}

SAbyssLabyrinthHudOverlay::~SAbyssLabyrinthHudOverlay()
{
	if (Ctx.IsValid())
	{
		Ctx->HideTooltip(this);
	}
}

void SAbyssLabyrinthHudOverlay::Sync(const abyss::Snapshot& Snap)
{
	const abyss::LabyrinthSnapshot& Lab = Snap.labyrinth;
	if (!Lab.active)
	{
		if (bActive)
		{
			bActive = false;
			LastSignature.clear();
			SetVisibility(EVisibility::Collapsed);
			if (StatusHost.IsValid())
			{
				StatusHost->SetContent(SNullWidget::NullWidget);
			}
			if (ClearControlsHost.IsValid())
			{
				ClearControlsHost->SetContent(SNullWidget::NullWidget);
			}
		}
		return;
	}

	const std::string Sig = AbyssLabHud_Signature(Lab);
	if (!bActive || Sig != LastSignature)
	{
		bActive = true;
		LastSignature = Sig;
		SetVisibility(EVisibility::SelfHitTestInvisible);
		if (StatusHost.IsValid())
		{
			StatusHost->SetContent(BuildStatusCard(Lab));
		}
		const bool bShowClearControls = Lab.floorCleared && !Lab.boonDraftOpen && (Lab.canDescend || Lab.canExtract);
		if (ClearControlsHost.IsValid())
		{
			ClearControlsHost->SetContent(bShowClearControls ? BuildFloorClearControls(Lab) : SNullWidget::NullWidget);
		}
	}
}

TSharedRef<SWidget> SAbyssLabyrinthHudOverlay::BuildStatusCard(const abyss::LabyrinthSnapshot& Lab)
{
	const TSharedRef<FAbyssUiContext> CtxRef = Ctx.ToSharedRef();
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const FLinearColor Accent = Lab.cursed ? FAbyssUiStyle::Rgb(0xe03a48) : FAbyssUiStyle::Rgb(0x9a42f0);

	const FText FloorText = Lab.wardenFloor
		? Ctx->LocArgsOr("ui.labyrinth.wardenFloor", TEXT("Warden Floor \x00B7 Floor {floor}"), { FAbyssUiContext::Arg("floor", Lab.floor) })
		: Ctx->LocArgsOr("ui.labyrinth.floor", TEXT("Floor {floor}"), { FAbyssUiContext::Arg("floor", Lab.floor) });

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	// Title + Cursed Modifier Pill
	{
		TSharedRef<SHorizontalBox> Header = SNew(SHorizontalBox);
		Header->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.f, 0.f, 8.f, 0.f))
			[
				AbyssUi::TitleLabel(*Ctx, FloorText, 14.f, Lab.wardenFloor ? FAbyssUiStyle::Rgb(0xffd25a) : C.Parchment, true, 2)
			];
		if (Lab.cursed)
		{
			const FText CurseName = !Lab.curseNameKey.empty()
				? Ctx->LocOr(Lab.curseNameKey, *AbyssText::ToFString(Lab.curseId))
				: Ctx->LocOr("ui.labyrinth.cursedTag", TEXT("CURSED"));
			const FText CurseDesc = !Lab.curseDescKey.empty()
				? Ctx->LocOr(Lab.curseDescKey, TEXT(""))
				: FText::GetEmpty();
			const FLinearColor Crimson = FAbyssUiStyle::Rgb(0xe43848);
			Header->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SAbyssLabTooltipBadge, CtxRef)
					.Title(CurseName)
					.Subtitle(Ctx->LocOr("ui.labyrinth.cursedTag", TEXT("CURSED")))
					.Body(CurseDesc)
					.Accent(Crimson)
					[
						SNew(SAbyssCardFrame, CtxRef)
						.Accent(Crimson)
						.Padding(FMargin(6.f, 2.f))
						.Kind(2)
						[
							AbyssUi::Label(*Ctx, CurseName, 10.f, FAbyssUiStyle::Rgb(0xff9aa4), true, 1)
						]
					]
				];
		}
		Box->AddSlot().AutoHeight()[Header];
	}

	// Enemies remaining + Banked Run Embers
	{
		const FText EnemiesText = Ctx->LocArgsOr("ui.labyrinth.enemiesLeft", TEXT("Enemies Left: {count}"),
			{ FAbyssUiContext::Arg("count", Lab.enemiesRemaining) });
		const FText EmbersText = Ctx->LocArgsOr("ui.labyrinth.bankedEmbers", TEXT("Run Embers: {embers}"),
			{ FAbyssUiContext::Arg("embers", Lab.bankedRunEmbers) });
		Box->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 4.f, 0.f, 0.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(FMargin(0.f, 0.f, 14.f, 0.f))
				[
					AbyssUi::Label(*Ctx, EnemiesText, 11.f, Lab.enemiesRemaining == 0 ? C.Good : C.TextSoft, true, 1)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					AbyssUi::Label(*Ctx, EmbersText, 11.f, FAbyssUiStyle::Rgb(0xffbe52), true, 1)
				]
			];
	}

	// Active Boons icon strip with hover tooltips
	if (!Lab.activeBoons.empty())
	{
		TSharedRef<SHorizontalBox> Strip = SNew(SHorizontalBox);
		const int32 MaxIcons = FMath::Min(8, static_cast<int32>(Lab.activeBoons.size()));
		for (int32 I = 0; I < MaxIcons; ++I)
		{
			Strip->AddSlot()
				.AutoWidth()
				.Padding(FMargin(I == 0 ? 0.f : 5.f, 0.f, 0.f, 0.f))
				[
					BuildBoonIconBadge(Lab.activeBoons[static_cast<size_t>(I)])
				];
		}
		Box->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 6.f, 0.f, 0.f))
			[
				Strip
			];
	}

	return SNew(SAbyssCardFrame, CtxRef)
		.Accent(Accent)
		.Padding(FMargin(11.f, 8.f))
		.Kind(2)
		[
			Box
		];
}

TSharedRef<SWidget> SAbyssLabyrinthHudOverlay::BuildBoonIconBadge(const abyss::LabyrinthActiveBoonView& Boon)
{
	const TSharedRef<FAbyssUiContext> CtxRef = Ctx.ToSharedRef();
	const FLinearColor PatronCol = AbyssLabHud_PatronColor(Boon.patron);
	const FSlateBrush* IconBrush = Ctx->BoonIcon(Boon.icon);
	const FText BoonName = Ctx->LocOr(Boon.nameKey, *AbyssText::ToFString(Boon.boonId));
	const FText BoonDesc = Ctx->LocOr(Boon.descKey, TEXT(""));
	const FString RankSub = FString::Printf(TEXT("%s  \x00B7  %s"),
		*Ctx->LocOrStr(AbyssLabHud_PatronKey(Boon.patron), TEXT("Patron")),
		*Ctx->LocArgsOrStr("ui.labyrinth.boonRank", TEXT("Rank {rank}/{max}"),
			{ FAbyssUiContext::Arg("rank", Boon.rank), FAbyssUiContext::Arg("max", Boon.maxRank) }));
	const int32 Rank = Boon.rank;
	const FString Mono = AbyssUi::SkillMonogram(BoonName.ToString());

	return SNew(SAbyssLabTooltipBadge, CtxRef)
		.Title(BoonName)
		.Subtitle(FText::AsCultureInvariant(RankSub))
		.Body(BoonDesc)
		.Accent(PatronCol)
		[
			SNew(SAbyssCanvas, CtxRef, [CtxRef, IconBrush, PatronCol, Rank, Mono](FAbyssPainter& P, const FVector2D& Size)
			{
				P.RoundBox(FVector2D::ZeroVector, Size, FAbyssUiStyle::Rgb(0x0c0b12), 5.f, PatronCol, 1.8f);
				if (IconBrush != nullptr)
				{
					P.Brush(FVector2D(3.0, 3.0), Size - FVector2D(6.0, 6.0), IconBrush);
				}
				else
				{
					P.TextCentered(Size * 0.5, Mono, CtxRef->Style().Body(11.f, true, 1), PatronCol);
				}
				// Rank pip bottom-right
				const FVector2D BadgePos(Size.X - 13.0, Size.Y - 13.0);
				P.RoundBox(BadgePos, FVector2D(12.0, 12.0), FAbyssUiStyle::Rgb(0x100c14), 3.f, PatronCol, 1.f);
				P.TextCentered(BadgePos + FVector2D(6.0, 6.0), FString::Printf(TEXT("%d"), Rank),
					CtxRef->Style().Body(9.f, true, 1), FAbyssUiStyle::Rgb(0xffdc70));
			})
			.Size(FVector2D(36.0, 36.0))
		];
}

TSharedRef<SWidget> SAbyssLabyrinthHudOverlay::BuildFloorClearControls(const abyss::LabyrinthSnapshot& Lab)
{
	const TSharedRef<FAbyssUiContext> CtxRef = Ctx.ToSharedRef();
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const bool bDying = Ctx->IsHeroDying();

	const FText Banner = Ctx->LocArgsOr("ui.labyrinth.floorCleared",
		TEXT("Floor {floor} cleared! Descend deeper or Extract to Ember Tower."),
		{ FAbyssUiContext::Arg("floor", Lab.floor) });

	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
	if (Lab.canDescend)
	{
		Buttons->AddSlot()
			.AutoWidth()
			.Padding(FMargin(0.f, 0.f, 10.f, 0.f))
			[
				SNew(SAbyssButton, CtxRef)
				.Text(Ctx->LocOr("ui.labyrinth.descendNormal", TEXT("Descend (Standard)")))
				.Kind(EAbyssButtonKind::Secondary)
				.FontPx(12.f)
				.Width(178.f)
				.Height(34.f)
				.IsEnabled(!bDying)
				.OnClicked_Lambda([this]()
				{
					Ctx->Submit(abyss::CmdLabyrinthDescend{ false });
				})
			];
		Buttons->AddSlot()
			.AutoWidth()
			.Padding(FMargin(0.f, 0.f, 10.f, 0.f))
			[
				SNew(SAbyssButton, CtxRef)
				.Text(Ctx->LocOr("ui.labyrinth.descendCursed", TEXT("Cursed Descent (+40% Embers / Heroic)")))
				.Kind(EAbyssButtonKind::Danger)
				.FontPx(11.f)
				.Width(272.f)
				.Height(34.f)
				.IsEnabled(!bDying)
				.OnClicked_Lambda([this]()
				{
					Ctx->Submit(abyss::CmdLabyrinthDescend{ true });
				})
			];
	}
	if (Lab.canExtract)
	{
		Buttons->AddSlot()
			.AutoWidth()
			[
				SNew(SAbyssButton, CtxRef)
				.Text(Ctx->LocOr("ui.labyrinth.extract", TEXT("Extract to Ember Tower")))
				.Kind(EAbyssButtonKind::Primary)
				.FontPx(12.f)
				.Width(216.f)
				.Height(34.f)
				.IsEnabled(!bDying)
				.OnClicked_Lambda([this]()
				{
					Ctx->Submit(abyss::CmdLabyrinthExtract{});
				})
			];
	}

	return SNew(SAbyssCardFrame, CtxRef)
		.Accent(FAbyssUiStyle::Rgb(0xffc248))
		.Padding(FMargin(14.f, 10.f))
		.Kind(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
			[
				AbyssUi::Label(*Ctx, Banner, 12.f, C.GoldBright, true, 1)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				Buttons
			]
		];
}
