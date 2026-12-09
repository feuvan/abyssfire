#include "UI/Panels/SAbyssLabyrinthBoonModal.h"

#include "Widgets/Layout/SBox.h"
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
	struct FAbyssPatronTheme
	{
		FLinearColor Accent;
		FLinearColor Title;
		FLinearColor BgTop;
		FLinearColor BgBottom;
		const char* NameKey;
		const TCHAR* FallbackName;
	};

	FAbyssPatronTheme AbyssBoon_PatronTheme(abyss::LabyrinthPatron Patron)
	{
		switch (Patron)
		{
		case abyss::LabyrinthPatron::Ember:
			return {
				FAbyssUiStyle::Rgb(0xff6a24),
				FAbyssUiStyle::Rgb(0xffd268),
				FAbyssUiStyle::Rgb(0x28120e),
				FAbyssUiStyle::Rgb(0x140908),
				"ui.labyrinth.patron.ember",
				TEXT("Patron of Ember")
			};
		case abyss::LabyrinthPatron::Frost:
			return {
				FAbyssUiStyle::Rgb(0x3ec8ff),
				FAbyssUiStyle::Rgb(0xc0f2ff),
				FAbyssUiStyle::Rgb(0x0d1d2a),
				FAbyssUiStyle::Rgb(0x081018),
				"ui.labyrinth.patron.frost",
				TEXT("Patron of Frost")
			};
		case abyss::LabyrinthPatron::Breach:
		default:
			return {
				FAbyssUiStyle::Rgb(0xa84cff),
				FAbyssUiStyle::Rgb(0xe2bcff),
				FAbyssUiStyle::Rgb(0x1c102b),
				FAbyssUiStyle::Rgb(0x0e0816),
				"ui.labyrinth.patron.breach",
				TEXT("Patron of Breach")
			};
		}
	}

	FLinearColor AbyssBoon_RarityColor(abyss::LabyrinthBoonRarity Rarity)
	{
		switch (Rarity)
		{
		case abyss::LabyrinthBoonRarity::Heroic: return FAbyssUiStyle::Rgb(0xffc238);
		case abyss::LabyrinthBoonRarity::Rare:   return FAbyssUiStyle::Rgb(0x52a8ff);
		case abyss::LabyrinthBoonRarity::Common:
		default:                                 return FAbyssUiStyle::Rgb(0xb2acb8);
		}
	}

	const char* AbyssBoon_RarityKey(abyss::LabyrinthBoonRarity Rarity)
	{
		switch (Rarity)
		{
		case abyss::LabyrinthBoonRarity::Heroic: return "ui.labyrinth.rarity.heroic";
		case abyss::LabyrinthBoonRarity::Rare:   return "ui.labyrinth.rarity.rare";
		case abyss::LabyrinthBoonRarity::Common:
		default:                                 return "ui.labyrinth.rarity.common";
		}
	}

	const TCHAR* AbyssBoon_RarityFallback(abyss::LabyrinthBoonRarity Rarity)
	{
		switch (Rarity)
		{
		case abyss::LabyrinthBoonRarity::Heroic: return TEXT("Heroic");
		case abyss::LabyrinthBoonRarity::Rare:   return TEXT("Rare");
		case abyss::LabyrinthBoonRarity::Common:
		default:                                 return TEXT("Common");
		}
	}

	std::string AbyssBoon_Signature(const abyss::LabyrinthSnapshot& Lab)
	{
		std::string Sig = std::to_string(Lab.floor) + (Lab.cursed ? ":C:" : ":N:");
		for (const abyss::LabyrinthBoonOfferView& O : Lab.boonOffers)
		{
			Sig += O.boonId + "#" + std::to_string(O.nextRank) + ":" + std::to_string(static_cast<int>(O.rarity)) + ";";
		}
		return Sig;
	}
}

void SAbyssLabyrinthBoonModal::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	Ctx = InContext;
	SetVisibility(EVisibility::Collapsed);
	ChildSlot
	[
		SAssignNew(RootHost, SBox)
	];
}

void SAbyssLabyrinthBoonModal::Sync(const abyss::Snapshot& Snap)
{
	const abyss::LabyrinthSnapshot& Lab = Snap.labyrinth;
	const bool bShouldShow = Lab.active && Lab.boonDraftOpen && !Lab.boonOffers.empty();
	if (!bShouldShow)
	{
		if (bVisible)
		{
			bVisible = false;
			LastSignature.clear();
			SetVisibility(EVisibility::Collapsed);
			if (RootHost.IsValid())
			{
				RootHost->SetContent(SNullWidget::NullWidget);
			}
		}
		return;
	}

	const std::string Sig = AbyssBoon_Signature(Lab);
	if (!bVisible || Sig != LastSignature)
	{
		bVisible = true;
		LastSignature = Sig;
		if (RootHost.IsValid())
		{
			RootHost->SetContent(BuildModal(Lab));
		}
		SetVisibility(EVisibility::Visible);
	}
}

TSharedRef<SWidget> SAbyssLabyrinthBoonModal::BuildModal(const abyss::LabyrinthSnapshot& Lab)
{
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const TSharedRef<FAbyssUiContext> CtxRef = Ctx.ToSharedRef();

	TSharedRef<SHorizontalBox> CardRow = SNew(SHorizontalBox);
	const int32 Count = static_cast<int32>(Lab.boonOffers.size());
	for (int32 I = 0; I < Count; ++I)
	{
		CardRow->AddSlot()
			.AutoWidth()
			.Padding(FMargin(I == 0 ? 0.f : 18.f, 0.f, 0.f, 0.f))
			[
				BuildBoonCard(Lab.boonOffers[static_cast<size_t>(I)], I)
			];
	}

	FString SubLine = Ctx->LocArgsOrStr("ui.labyrinth.floor", TEXT("Floor {floor}"), { FAbyssUiContext::Arg("floor", Lab.floor) });
	if (Lab.cursed)
	{
		SubLine += TEXT("  \x00B7  ") + Ctx->LocOrStr("ui.labyrinth.cursedTag", TEXT("CURSED"));
	}
	SubLine += TEXT("  \x00B7  [1] / [2] / [3]");

	return SNew(SAbyssBlocker)
		[
			SNew(SOverlay)
			// Dark ceremonial backdrop
			+ SOverlay::Slot()
			[
				SNew(SAbyssCanvas, CtxRef, [](FAbyssPainter& P, const FVector2D& Size)
				{
					P.Box(FVector2D::ZeroVector, Size, FLinearColor(0.02f, 0.015f, 0.035f, 0.80f));
					P.Glow(Size * 0.5, static_cast<float>(FMath::Max(Size.X, Size.Y) * 0.42),
						FLinearColor(0.28f, 0.12f, 0.06f, 0.22f), 8);
				})
			]
			// Centered title + 3 Patron Cards
			+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(FMargin(0.f, 0.f, 0.f, 6.f))
				[
					AbyssUi::TitleLabel(*Ctx, Ctx->LocOr("ui.labyrinth.boonDraftTitle", TEXT("Choose a Run Boon")),
						26.f, C.GoldBright, true, 3)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				.Padding(FMargin(0.f, 0.f, 0.f, 18.f))
				[
					AbyssUi::Label(*Ctx, FText::AsCultureInvariant(SubLine), 13.f,
						Lab.cursed ? FAbyssUiStyle::Rgb(0xf05262) : C.Parchment, true, 2)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Center)
				[
					CardRow
				]
			]
		];
}

TSharedRef<SWidget> SAbyssLabyrinthBoonModal::BuildBoonCard(const abyss::LabyrinthBoonOfferView& Offer, int32 Index)
{
	const TSharedRef<FAbyssUiContext> CtxRef = Ctx.ToSharedRef();
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const FAbyssPatronTheme Theme = AbyssBoon_PatronTheme(Offer.patron);
	const FLinearColor RarityCol = AbyssBoon_RarityColor(Offer.rarity);
	const bool bHeroic = Offer.rarity == abyss::LabyrinthBoonRarity::Heroic;

	const FText PatronText = Ctx->LocOr(Theme.NameKey, Theme.FallbackName);
	const FText RarityText = Ctx->LocOr(AbyssBoon_RarityKey(Offer.rarity), AbyssBoon_RarityFallback(Offer.rarity));
	const FText RankText = Ctx->LocArgsOr("ui.labyrinth.boonRank", TEXT("Rank {rank}/{max}"),
		{ FAbyssUiContext::Arg("rank", Offer.nextRank), FAbyssUiContext::Arg("max", Offer.maxRank) });
	const FText TitleText = Ctx->LocOr(Offer.nameKey, *AbyssText::ToFString(Offer.boonId));
	const FText DescText = Ctx->LocOr(Offer.descKey, TEXT(""));
	const FSlateBrush* IconBrush = Ctx->BoonIcon(Offer.icon);
	const FString FallbackMono = AbyssUi::SkillMonogram(TitleText.ToString());

	const FVector2D CardSize(256.0, 384.0);

	TSharedRef<SWidget> CardBody = SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SAbyssCanvas, CtxRef, [Theme, RarityCol, bHeroic](FAbyssPainter& P, const FVector2D& Size)
			{
				// Outer rarity / heroic glow aura
				if (bHeroic)
				{
					P.RoundBox(FVector2D(-4.0, -4.0), Size + FVector2D(8.0, 8.0), FLinearColor::Transparent, 12.f,
						FAbyssUiStyle::WithAlpha(RarityCol, 0.42f), 4.f);
				}
				else
				{
					P.RoundBox(FVector2D(-2.0, -2.0), Size + FVector2D(4.0, 4.0), FLinearColor::Transparent, 10.f,
						FAbyssUiStyle::WithAlpha(Theme.Accent, 0.28f), 2.f);
				}
				// Card body gradient bands
				P.RoundBox(FVector2D::ZeroVector, Size, Theme.BgBottom, 8.f);
				P.RoundBox(FVector2D(2.0, 2.0), FVector2D(Size.X - 4.0, Size.Y * 0.48), Theme.BgTop, 7.f);
				P.Glow(FVector2D(Size.X * 0.5, 112.0), 92.f, FAbyssUiStyle::WithAlpha(Theme.Accent, bHeroic ? 0.34f : 0.22f), 6);
				// Metallic border + top patron accent bar
				P.RoundBox(FVector2D::ZeroVector, Size, FLinearColor::Transparent, 8.f, bHeroic ? RarityCol : Theme.Accent, bHeroic ? 2.5f : 1.8f);
				P.RoundBox(FVector2D(5.0, 5.0), Size - FVector2D(10.0, 10.0), FLinearColor::Transparent, 6.f,
					FAbyssUiStyle::WithAlpha(RarityCol, 0.45f), 1.f);
				P.Box(FVector2D(18.0, 2.0), FVector2D(Size.X - 36.0, 3.0), Theme.Accent);
			})
			.Size(CardSize)
		]
		+ SOverlay::Slot()
		.Padding(FMargin(16.f, 14.f, 16.f, 14.f))
		[
			SNew(SVerticalBox)
			// Patron + Rarity top header
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.VAlign(VAlign_Center)
				[
					AbyssUi::Label(*Ctx, PatronText, 11.f, Theme.Accent, true, 1)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					AbyssUi::Label(*Ctx, RarityText, 11.f, RarityCol, true, 1)
				]
			]
			// 256x256 Boon Icon medallion (rendered at 96x96)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 14.f, 0.f, 10.f))
			[
				SNew(SAbyssCanvas, CtxRef, [CtxRef, IconBrush, Theme, RarityCol, FallbackMono](FAbyssPainter& P, const FVector2D& Size)
				{
					const FVector2D Center = Size * 0.5;
					P.RoundBox(FVector2D::ZeroVector, Size, FAbyssUiStyle::Rgb(0x0b0a10), 10.f, RarityCol, 2.2f);
					if (IconBrush != nullptr)
					{
						P.Brush(FVector2D(5.0, 5.0), Size - FVector2D(10.0, 10.0), IconBrush);
					}
					else
					{
						P.Glow(Center, static_cast<float>(Size.X * 0.42), FAbyssUiStyle::WithAlpha(Theme.Accent, 0.45f), 5);
						P.TextCentered(Center, FallbackMono, CtxRef->Style().Title(28.f, true, 2), Theme.Title);
					}
					P.RoundBox(FVector2D(3.0, 3.0), Size - FVector2D(6.0, 6.0), FLinearColor::Transparent, 8.f,
						FAbyssUiStyle::WithAlpha(Theme.Accent, 0.65f), 1.2f);
				})
				.Size(FVector2D(104.0, 104.0))
			]
			// Rank pill
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 0.f, 0.f, 6.f))
			[
				AbyssUi::Label(*Ctx, RankText, 11.f, C.GoldBright, true, 1)
			]
			// Boon Title
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
			[
				AbyssUi::TitleLabel(*Ctx, TitleText, 16.f, Theme.Title, true, 2)
			]
			// Divider
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
			[
				AbyssUi::Divider(CtxRef, 204.f, true)
			]
			// Combat synergy description
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			[
				AbyssUi::Label(*Ctx, DescText, 12.f, C.Parchment, false, 1, 220.f)
			]
			// Quick-pick button ([1] / [2] / [3])
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.f, 8.f, 0.f, 0.f))
			[
				SNew(SAbyssButton, CtxRef)
				.Text(FText::AsCultureInvariant(FString::Printf(TEXT("[%d]  %s"), Index + 1, *TitleText.ToString())))
				.Kind(bHeroic ? EAbyssButtonKind::Primary : EAbyssButtonKind::Secondary)
				.FontPx(12.f)
				.Height(34.f)
				.OnClicked_Lambda([this, Index]()
				{
					Ctx->Submit(abyss::CmdLabyrinthPickBoon{ Index });
				})
			]
		];

	return SNew(SBox)
		.WidthOverride(static_cast<float>(CardSize.X))
		.HeightOverride(static_cast<float>(CardSize.Y))
		[
			SNew(SAbyssHitArea, CtxRef)
			.OnPressed_Lambda([this, Index]()
			{
				Ctx->Submit(abyss::CmdLabyrinthPickBoon{ Index });
			})
			[
				CardBody
			]
		];
}
