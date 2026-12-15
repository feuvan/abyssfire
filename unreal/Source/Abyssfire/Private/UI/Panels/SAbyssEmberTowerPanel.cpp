#include "UI/Panels/SAbyssEmberTowerPanel.h"

#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include <string>
#include <vector>

#include "abyss/data/DataStore.h"
#include "abyss/items/Inventory.h"
#include "abyss/pets/Homestead.h"
#include "abyss/pets/PetSystem.h"
#include "abyss/sim/Commands.h"

#include "Framework/AbyssText.h"
#include "UI/AbyssUiStyle.h"
#include "UI/Widgets/AbyssUiWidgets.h"
#include "World/AbyssLabyrinthPresentationRules.h"

namespace
{
	FString AbyssEmberTower_StageLabel(AbyssLabyrinthPresentationRules::EWingStage Stage, bool bUnlocked)
	{
		if (!bUnlocked || Stage == AbyssLabyrinthPresentationRules::EWingStage::Ruin)
		{
			return TEXT("RUIN");
		}
		if (Stage == AbyssLabyrinthPresentationRules::EWingStage::Restored)
		{
			return TEXT("RESTORED");
		}
		return TEXT("THRIVING");
	}

	FLinearColor AbyssEmberTower_StageColor(AbyssLabyrinthPresentationRules::EWingStage Stage, bool bUnlocked)
	{
		if (!bUnlocked || Stage == AbyssLabyrinthPresentationRules::EWingStage::Ruin)
		{
			return FAbyssUiStyle::Rgb(0x9a8f82);
		}
		if (Stage == AbyssLabyrinthPresentationRules::EWingStage::Restored)
		{
			return FAbyssUiStyle::Rgb(0xffae48);
		}
		return FAbyssUiStyle::Rgb(0xffe074);
	}

	FString AbyssEmberTower_WingFallbackTitle(const std::string& WingId)
	{
		if (WingId == "herb_garden") return TEXT("Herb Garden");
		if (WingId == "pet_house") return TEXT("Caravan Post");
		if (WingId == "gem_workshop") return TEXT("Hearth Forge");
		if (WingId == "training_ground") return TEXT("Training Ground");
		if (WingId == "altar") return TEXT("Heart-Flame Altar");
		if (WingId == "warehouse") return TEXT("Vault Warehouse");
		return AbyssText::ToFString(WingId);
	}

	FString AbyssEmberTower_BlessingFallbackTitle(const std::string& BlessingId)
	{
		if (BlessingId == "fury" || BlessingId == "ember_fury") return TEXT("Fury");
		if (BlessingId == "ward" || BlessingId == "aegis") return TEXT("Ward");
		if (BlessingId == "fortune" || BlessingId == "luck") return TEXT("Fortune");
		return AbyssText::ToFString(BlessingId);
	}

	/** Finds the first gem id in the hero's bag that can currently be combined 3 -> 1 at the Hearth Forge. */
	std::string AbyssEmberTower_FindCombinableGem(const abyss::DataStore& Data, const abyss::Snapshot& Snap, int32 WorkshopLevel)
	{
		if (Snap.inventory == nullptr || WorkshopLevel <= 0)
		{
			return std::string();
		}
		TMap<FString, int32> GemCounts;
		TArray<std::string> GemOrder;
		for (const abyss::ItemInstance& Item : Snap.inventory->Bag())
		{
			const abyss::ItemBaseDef* Base = Data.FindItemBase(Item.baseId);
			if (Base == nullptr || !Base->isGem)
			{
				continue;
			}
			const FString Key = AbyssText::ToFString(Item.baseId);
			int32& Count = GemCounts.FindOrAdd(Key);
			if (Count == 0)
			{
				GemOrder.Add(Item.baseId);
			}
			Count += FMath::Max(1, Item.quantity);
		}
		for (const std::string& GemId : GemOrder)
		{
			const int32 Have = GemCounts.FindRef(AbyssText::ToFString(GemId));
			if (abyss::GemCombineBlockFor(Data, GemId, Have, WorkshopLevel, Snap.hero.level, Snap.hero.gold) == abyss::GemCombineBlock::None)
			{
				return GemId;
			}
		}
		return std::string();
	}

	/** Finds an idle owned pet eligible for Caravan Post expedition. */
	std::string AbyssEmberTower_FindIdlePet(const abyss::Snapshot& Snap)
	{
		if (Snap.pets == nullptr || Snap.homestead == nullptr)
		{
			return std::string();
		}
		const std::string ActivePet = Snap.pet.present ? Snap.pet.petId : std::string();
		for (const abyss::PetInstance& Owned : Snap.pets->Owned())
		{
			if (Owned.petId != ActivePet && !Snap.homestead->IsPetAway(Owned.petId))
			{
				return Owned.petId;
			}
		}
		return std::string();
	}
}

void SAbyssEmberTowerPanel::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	Ctx = InContext;
	OnClose = InArgs._OnClose;

	ChildSlot
	[
		SNew(SAbyssPanelFrame, InContext)
		.Size(DesignSize())
		.Title(InContext->LocOr("ui.emberTower.title", TEXT("Ember Tower")))
		.Accent(FAbyssUiStyle::Rgb(0xe89238))
		.OnClose(FSimpleDelegate::CreateLambda([this]()
		{
			OnClose.ExecuteIfBound();
		}))
		[
			SAssignNew(ContentHost, SBox)
		]
	];
	if (const abyss::Snapshot* Snap = Ctx->GetSnapshot())
	{
		Refresh(*Snap);
	}
}

static uint64 AbyssEmberTower_StateHash(const abyss::Snapshot& Snap, bool bDying)
{
	uint64 H = 14695981039346656037ull;
	auto Mix = [&H](uint64 V)
	{
		H ^= V;
		H *= 1099511628211ull;
	};
	const abyss::HomesteadSnapshot& Home = Snap.homesteadView;
	Mix(bDying ? 1ull : 0ull);
	Mix(Home.towerUnlocked ? 1ull : 0ull);
	Mix(Home.inTower ? 1ull : 0ull);
	Mix(static_cast<uint64>(Home.embers));
	Mix(static_cast<uint64>(Snap.hero.gold));
	Mix(static_cast<uint64>(Home.wings.size()));
	for (const abyss::HomesteadWingView& W : Home.wings)
	{
		Mix(W.unlocked ? 1ull : 0ull);
		Mix(static_cast<uint64>(W.level));
		Mix(W.canUpgrade ? 1ull : 0ull);
	}
	Mix(static_cast<uint64>(Home.gardenStock));
	Mix(Home.expeditionComplete ? 1ull : 0ull);
	Mix(Home.expeditionActive ? 1ull : 0ull);
	Mix(static_cast<uint64>(FMath::CeilToInt(Home.expeditionRemainingMs / 1000.0)));
	Mix(Home.blessingActive ? 1ull : 0ull);
	Mix(static_cast<uint64>(FMath::CeilToInt(Home.blessingRemainingMs / 1000.0)));
	Mix(static_cast<uint64>(Snap.labyrinth.deepestFloor));
	Mix(static_cast<uint64>(Snap.labyrinth.bestStreak));
	Mix(static_cast<uint64>(Snap.labyrinth.totalRuns));
	Mix(Snap.labyrinth.active ? 1ull : 0ull);
	return H;
}

bool SAbyssEmberTowerPanel::MaybeRefresh(const abyss::Snapshot& Snap, double Now)
{
	if (!bDirty && LastRefreshTime >= 0.0 && (Now - LastRefreshTime) < 0.35)
	{
		return false;
	}
	const uint64 Hash = AbyssEmberTower_StateHash(Snap, Ctx->IsHeroDying());
	if (!bDirty && bHasStateHash && Hash == LastStateHash)
	{
		LastRefreshTime = Now;
		return false;
	}
	Refresh(Snap);
	LastStateHash = Hash;
	bHasStateHash = true;
	LastRefreshTime = Now;
	bDirty = false;
	return true;
}

void SAbyssEmberTowerPanel::Refresh(const abyss::Snapshot& Snap)
{
	if (ContentHost.IsValid())
	{
		ContentHost->SetContent(BuildContent(Snap));
		LastStateHash = AbyssEmberTower_StateHash(Snap, Ctx->IsHeroDying());
		bHasStateHash = true;
	}
}

TSharedRef<SWidget> SAbyssEmberTowerPanel::BuildContent(const abyss::Snapshot& Snap)
{
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const abyss::HomesteadSnapshot& Home = Snap.homesteadView;
	const bool bDying = Ctx->IsHeroDying();

	TSharedRef<SVerticalBox> Root = SNew(SVerticalBox);

	// ---- Top Sanctuary Status & Enter / Leave Bar ----
	{
		TSharedRef<SHorizontalBox> TopRow = SNew(SHorizontalBox);
		TopRow->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.f, 0.f, 14.f, 0.f))
			[
				SNew(SAbyssCardFrame, Ctx.ToSharedRef())
				.Accent(FAbyssUiStyle::Rgb(0xff9830))
				.Padding(FMargin(10.f, 5.f))
				.Kind(2)
				[
					AbyssUi::Label(*Ctx,
						Ctx->LocArgsOr("ui.emberTower.embers", TEXT("Embers: {embers}"), { FAbyssUiContext::Arg("embers", Home.embers) }),
						13.f, FAbyssUiStyle::Rgb(0xffbe52), true, 1)
				]
			];
		TopRow->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.f, 0.f, 14.f, 0.f))
			[
				SNew(SAbyssCardFrame, Ctx.ToSharedRef())
				.Accent(C.Gold)
				.Padding(FMargin(10.f, 5.f))
				.Kind(2)
				[
					AbyssUi::Label(*Ctx, FText::AsCultureInvariant(FString::Printf(TEXT("Gold: %s"), *FAbyssUiContext::Int(Snap.hero.gold))),
						13.f, C.GoldBright, true, 1)
				]
			];
		TopRow->AddSlot().FillWidth(1.f)[SNullWidget::NullWidget];

		const FText TravelLabel = Home.inTower
			? Ctx->LocOr("ui.emberTower.leave", TEXT("Return to Field"))
			: Ctx->LocOr("ui.emberTower.enter", TEXT("Enter Ember Tower"));
		const bool bCanTravel = !bDying && (Home.inTower || Home.towerUnlocked);
		TopRow->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SAbyssButton, Ctx.ToSharedRef())
				.Text(TravelLabel)
				.Kind(Home.inTower ? EAbyssButtonKind::Secondary : EAbyssButtonKind::Primary)
				.FontPx(12.f)
				.Width(178.f)
				.Height(30.f)
				.IsEnabled(bCanTravel)
				.OnClicked_Lambda([this, bInTower = Home.inTower]()
				{
					if (bInTower)
					{
						Ctx->Submit(abyss::CmdLeaveEmberTower{});
					}
					else
					{
						Ctx->Submit(abyss::CmdEnterEmberTower{});
					}
					bDirty = true;
					OnClose.ExecuteIfBound();
				})
			];

		Root->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 10.f))
			[
				TopRow
			];
	}

	if (!Home.inTower && Home.towerUnlocked)
	{
		Root->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
			[
				SNew(SAbyssCardFrame, Ctx.ToSharedRef())
				.Accent(FAbyssUiStyle::Rgb(0xd8a248))
				.Padding(FMargin(10.f, 6.f))
				.Kind(2)
				[
					AbyssUi::Label(*Ctx,
						Ctx->LocOr("ui.emberTower.enterRequired", TEXT("Enter the Ember Tower first to upgrade wings, harvest, send expeditions, or claim blessings.")),
						11.f, FAbyssUiStyle::Rgb(0xffd27a), true, 1)
				]
			];
	}

	// ---- Main Split: Left = 6 Wings + Actions, Right = Abyss Labyrinth 2.0 Rift Gate ----
	TSharedRef<SHorizontalBox> Split = SNew(SHorizontalBox);

	// Left: 6 Wings (2x3 grid) + Wing Actions bar
	{
		TSharedRef<SVerticalBox> LeftCol = SNew(SVerticalBox);
		TSharedRef<SVerticalBox> WingsGrid = SNew(SVerticalBox);

		const int32 WingCount = static_cast<int32>(Home.wings.size());
		for (int32 RowIdx = 0; RowIdx < WingCount; RowIdx += 2)
		{
			TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
			Row->AddSlot()
				.FillWidth(1.f)
				.Padding(FMargin(0.f, 0.f, 6.f, 0.f))
				[
					BuildWingCard(Snap, Home.wings[static_cast<size_t>(RowIdx)])
				];
			if (RowIdx + 1 < WingCount)
			{
				Row->AddSlot()
					.FillWidth(1.f)
					.Padding(FMargin(6.f, 0.f, 0.f, 0.f))
					[
						BuildWingCard(Snap, Home.wings[static_cast<size_t>(RowIdx + 1)])
					];
			}
			else
			{
				Row->AddSlot().FillWidth(1.f)[SNullWidget::NullWidget];
			}
			WingsGrid->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
				[
					Row
				];
		}

		LeftCol->AddSlot()
			.FillHeight(1.f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					WingsGrid
				]
			];

		LeftCol->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 6.f, 0.f, 0.f))
			[
				BuildWingActionsBar(Snap)
			];

		Split->AddSlot()
			.FillWidth(1.f)
			.Padding(FMargin(0.f, 0.f, 12.f, 0.f))
			[
				LeftCol
			];
	}

	// Right: Prominent Abyss Labyrinth 2.0 Rift Gate Entry Card
	Split->AddSlot()
		.AutoWidth()
		[
			SNew(SBox)
			.WidthOverride(268.f)
			[
				BuildLabyrinthCard(Snap)
			]
		];

	Root->AddSlot()
		.FillHeight(1.f)
		[
			Split
		];

	return Root;
}

TSharedRef<SWidget> SAbyssEmberTowerPanel::BuildWingCard(const abyss::Snapshot& Snap, const abyss::HomesteadWingView& Wing)
{
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const abyss::DataStore* Data = Ctx->GetData();
	const bool bDying = Ctx->IsHeroDying();

	const AbyssLabyrinthPresentationRules::EWingStage Stage = Wing.unlocked
		? AbyssLabyrinthPresentationRules::WingStageFromLevel(Wing.level)
		: AbyssLabyrinthPresentationRules::EWingStage::Ruin;
	const FLinearColor StageColor = AbyssEmberTower_StageColor(Stage, Wing.unlocked);
	const FString StageTag = AbyssEmberTower_StageLabel(Stage, Wing.unlocked);

	FString WingName = Ctx->HasKey(Wing.nameKey) ? Ctx->LocStr(Wing.nameKey) : AbyssEmberTower_WingFallbackTitle(Wing.id);
	if (WingName == AbyssText::ToFString(Wing.nameKey))
	{
		WingName = AbyssEmberTower_WingFallbackTitle(Wing.id);
	}

	const bool bMaxed = Wing.maxLevel > 0 && Wing.level >= Wing.maxLevel;
	const FText LevelText = Wing.unlocked
		? Ctx->LocArgsOr("ui.emberTower.wingLevel", TEXT("Lv.{level}/{max}"),
			{ FAbyssUiContext::Arg("level", Wing.level), FAbyssUiContext::Arg("max", Wing.maxLevel) })
		: Ctx->LocOr("ui.emberTower.wingLocked", TEXT("Locked"));

	TSharedRef<SVerticalBox> Card = SNew(SVerticalBox);
	Card->AddSlot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				AbyssUi::Label(*Ctx, FText::AsCultureInvariant(WingName), 13.f, Wing.unlocked ? C.Parchment : C.Muted, true, 1)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				AbyssUi::Label(*Ctx, FText::AsCultureInvariant(StageTag), 10.f, StageColor, true, 1)
			]
		];

	Card->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 2.f, 0.f, 4.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				AbyssUi::Label(*Ctx, LevelText, 11.f, Wing.unlocked ? C.GoldBright : C.Dim, true, 1)
			]
			+ SHorizontalBox::Slot().FillWidth(1.f)[SNullWidget::NullWidget]
		];

	// Brief bonus hint from BuildingDef
	if (Data != nullptr)
	{
		if (const abyss::BuildingDef* Def = Data->Homestead().FindBuilding(Wing.id))
		{
			if (!Def->bonusPerLevel.empty() && Wing.level > 0)
			{
				const abyss::StatValue& Sv = Def->bonusPerLevel[0];
				FString BonusText;
				const std::string StatKey = "homestead.stat." + std::string(abyss::EnumName(Sv.stat));
				if (Ctx->HasKey(StatKey))
				{
					BonusText = Ctx->LocArgs(StatKey, { FAbyssUiContext::Arg("v", FAbyssUiContext::Num(Sv.value * Wing.level)) }).ToString();
				}
				else
				{
					BonusText = FString::Printf(TEXT("%s %s"),
						*Ctx->StatValue(Sv.stat, Sv.value * Wing.level), *Ctx->StatLabel(Sv.stat));
				}
				Card->AddSlot()
					.AutoHeight()
					.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
					[
						AbyssUi::Label(*Ctx, FText::AsCultureInvariant(BonusText), 10.f, C.Good, false, 1)
					];
			}
		}
	}

	// Upgrade button
	FText UpgradeLabel = FText::FromString(TEXT("MAX"));
	if (!Wing.unlocked)
	{
		UpgradeLabel = Ctx->LocOr("ui.emberTower.wingLocked", TEXT("Locked"));
	}
	else if (!bMaxed)
	{
		UpgradeLabel = Ctx->LocArgsOr("ui.emberTower.upgrade", TEXT("Upgrade ({gold}G / {embers}E)"),
			{ FAbyssUiContext::Arg("gold", Wing.upgradeGoldCost), FAbyssUiContext::Arg("embers", Wing.upgradeEmberCost) });
	}
	const std::string BuildingId = Wing.id;
	const bool bInTower = Snap.homesteadView.inTower;
	Card->AddSlot()
		.AutoHeight()
		[
			SNew(SAbyssButton, Ctx.ToSharedRef())
			.Text(UpgradeLabel)
			.Kind((bInTower && Wing.canUpgrade) ? EAbyssButtonKind::Primary : EAbyssButtonKind::Secondary)
			.FontPx(11.f)
			.Height(26.f)
			.IsEnabled(!bDying && bInTower && Wing.canUpgrade && !bMaxed)
			.OnClicked_Lambda([this, BuildingId]()
			{
				Ctx->Submit(abyss::CmdHomesteadUpgrade{ BuildingId });
				bDirty = true;
			})
		];

	return SNew(SAbyssCardFrame, Ctx.ToSharedRef())
		.Accent(StageColor)
		.Padding(FMargin(9.f, 7.f))
		.Kind(2)
		[
			Card
		];
}

TSharedRef<SWidget> SAbyssEmberTowerPanel::BuildWingActionsBar(const abyss::Snapshot& Snap)
{
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const abyss::HomesteadSnapshot& Home = Snap.homesteadView;
	const abyss::DataStore* Data = Ctx->GetData();
	const bool bDying = Ctx->IsHeroDying();

	int32 WorkshopLv = 0;
	int32 AltarLv = 0;
	int32 TrainingGroundLv = 0;
	for (const abyss::HomesteadWingView& W : Home.wings)
	{
		if (W.id == "gem_workshop") WorkshopLv = W.level;
		else if (W.id == "altar") AltarLv = W.level;
		else if (W.id == "training_ground") TrainingGroundLv = W.level;
	}
	const bool bInTower = Home.inTower;

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	// Row 1: Herb Garden Harvest + Hearth Forge Combine + Caravan Post Expedition (Short & Long)
	{
		TSharedRef<SHorizontalBox> Row1 = SNew(SHorizontalBox);

		// Harvest Herb Garden
		const FText HarvestLabel = Ctx->LocArgsOr("ui.emberTower.harvest", TEXT("Harvest Garden ({count})"),
			{ FAbyssUiContext::Arg("count", Home.gardenStock) });
		Row1->AddSlot()
			.FillWidth(1.f)
			.Padding(FMargin(0.f, 0.f, 6.f, 0.f))
			[
				SNew(SAbyssButton, Ctx.ToSharedRef())
				.Text(HarvestLabel)
				.Kind((bInTower && Home.gardenStock > 0) ? EAbyssButtonKind::Success : EAbyssButtonKind::Secondary)
				.FontPx(11.f)
				.Height(28.f)
				.IsEnabled(!bDying && bInTower && Home.gardenStock > 0)
				.OnClicked_Lambda([this]()
				{
					Ctx->Submit(abyss::CmdHomesteadHarvest{});
					bDirty = true;
				})
			];

		// Combine Gems at Hearth Forge
		const std::string GemId = Data != nullptr ? AbyssEmberTower_FindCombinableGem(*Data, Snap, WorkshopLv) : std::string();
		Row1->AddSlot()
			.FillWidth(1.f)
			.Padding(FMargin(0.f, 0.f, 6.f, 0.f))
			[
				SNew(SAbyssButton, Ctx.ToSharedRef())
				.Text(Ctx->LocOr("ui.emberTower.combineGem", TEXT("Combine Gems (3 -> 1)")))
				.Kind((bInTower && !GemId.empty()) ? EAbyssButtonKind::Primary : EAbyssButtonKind::Secondary)
				.FontPx(11.f)
				.Height(28.f)
				.IsEnabled(!bDying && bInTower && !GemId.empty())
				.OnClicked_Lambda([this, GemId]()
				{
					Ctx->Submit(abyss::CmdHomesteadCombineGem{ GemId });
					bDirty = true;
				})
			];

		// Caravan Post Send / Claim Expedition (M1: fixed training_ground check + Short/Long options)
		const std::string IdlePet = AbyssEmberTower_FindIdlePet(Snap);
		const std::string ShortOption = (Data != nullptr && !Data->Homestead().expeditionOptions.empty())
			? Data->Homestead().expeditionOptions[0].id
			: std::string("short");
		const std::string LongOption = (Data != nullptr && Data->Homestead().expeditionOptions.size() > 1)
			? Data->Homestead().expeditionOptions[1].id
			: std::string("long");
		const bool bClaim = Home.expeditionComplete;
		const bool bCanSend = bInTower && !Home.expeditionActive && TrainingGroundLv > 0 && !IdlePet.empty();
		if (bClaim || Home.expeditionActive)
		{
			FText ExpLabel = bClaim
				? Ctx->LocOr("ui.emberTower.claimExpedition", TEXT("Claim Expedition"))
				: FText::AsCultureInvariant(FString::Printf(TEXT("Expedition: %ds"), FMath::Max(1, FMath::CeilToInt(Home.expeditionRemainingMs / 1000.0))));
			Row1->AddSlot()
				.FillWidth(1.f)
				[
					SNew(SAbyssButton, Ctx.ToSharedRef())
					.Text(ExpLabel)
					.Kind((bInTower && bClaim) ? EAbyssButtonKind::Success : EAbyssButtonKind::Secondary)
					.FontPx(11.f)
					.Height(28.f)
					.IsEnabled(!bDying && bInTower && bClaim)
					.OnClicked_Lambda([this]()
					{
						Ctx->Submit(abyss::CmdHomesteadClaimExpedition{});
						bDirty = true;
					})
				];
		}
		else
		{
			Row1->AddSlot()
				.FillWidth(0.55f)
				.Padding(FMargin(0.f, 0.f, 4.f, 0.f))
				[
					SNew(SAbyssButton, Ctx.ToSharedRef())
					.Text(Ctx->LocOr("ui.emberTower.sendShortExpedition", TEXT("Short Expedition")))
					.Kind(bCanSend ? EAbyssButtonKind::Primary : EAbyssButtonKind::Secondary)
					.FontPx(11.f)
					.Height(28.f)
					.IsEnabled(!bDying && bCanSend)
					.OnClicked_Lambda([this, IdlePet, ShortOption]()
					{
						if (!IdlePet.empty())
						{
							Ctx->Submit(abyss::CmdHomesteadSendExpedition{ IdlePet, ShortOption });
							bDirty = true;
						}
					})
				];
			Row1->AddSlot()
				.FillWidth(0.55f)
				[
					SNew(SAbyssButton, Ctx.ToSharedRef())
					.Text(Ctx->LocOr("ui.emberTower.sendLongExpedition", TEXT("Long Expedition")))
					.Kind(bCanSend ? EAbyssButtonKind::Primary : EAbyssButtonKind::Secondary)
					.FontPx(11.f)
					.Height(28.f)
					.IsEnabled(!bDying && bCanSend)
					.OnClicked_Lambda([this, IdlePet, LongOption]()
					{
						if (!IdlePet.empty())
						{
							Ctx->Submit(abyss::CmdHomesteadSendExpedition{ IdlePet, LongOption });
							bDirty = true;
						}
					})
				];
		}

		Box->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 6.f))
			[
				Row1
			];
	}

	// Row 2: Heart-Flame Altar Blessings (with stat summaries & active countdown)
	if (Data != nullptr && !Data->Homestead().blessings.empty())
	{
		const int32 EffAltarLv = FMath::Max(1, AltarLv);
		const int32 Cost = abyss::BlessingCost(EffAltarLv);
		const bool bCanAfford = bInTower && AltarLv > 0 && Home.embers >= Cost && !bDying;
		TSharedRef<SHorizontalBox> BlessRow = SNew(SHorizontalBox);
		BlessRow->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.f, 0.f, 8.f, 0.f))
			[
				AbyssUi::Label(*Ctx,
					Ctx->LocArgsOr("ui.emberTower.buyBlessing", TEXT("Altar Blessing ({cost}E):"), { FAbyssUiContext::Arg("cost", Cost) }),
					11.f, FAbyssUiStyle::Rgb(0xffb858), true, 1)
			];
		for (const abyss::BlessingDef& B : Data->Homestead().blessings)
		{
			const std::string Bid = B.id;
			const bool bIsActive = Home.blessingActive && Home.blessingId == B.id;
			FString BName;
			if (Ctx->HasKey("homestead.blessing." + B.id + ".name"))
			{
				BName = Ctx->LocStr("homestead.blessing." + B.id + ".name");
			}
			else if (Ctx->HasKey("data.homestead.blessing." + B.id + ".name"))
			{
				BName = Ctx->LocStr("data.homestead.blessing." + B.id + ".name");
			}
			else
			{
				BName = AbyssEmberTower_BlessingFallbackTitle(B.id);
			}
			if (bIsActive)
			{
				const int32 SecLeft = FMath::Max(0, FMath::CeilToInt(Home.blessingRemainingMs / 1000.0));
				BName += FString::Printf(TEXT(" \x2713 %dm%02ds"), SecLeft / 60, SecLeft % 60);
			}
			// Build concise stat summary from BlessingStatsFor so players always see what each blessing grants.
			FString StatSummary;
			const abyss::StatBag Bag = abyss::BlessingStatsFor(Data->Homestead(), B.id, EffAltarLv);
			for (size_t Si = 0; Si < abyss::EnumCount<abyss::Stat>(); ++Si)
			{
				const abyss::Stat St = static_cast<abyss::Stat>(Si);
				const double Val = Bag.Get(St);
				if (Val <= 0.0) continue;
				if (!StatSummary.IsEmpty()) StatSummary += TEXT(" \x00B7 ");
				StatSummary += FString::Printf(TEXT("%s %s"), *Ctx->StatValue(St, Val), *Ctx->StatLabel(St));
			}
			TSharedRef<SVerticalBox> BlessCol = SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SAbyssButton, Ctx.ToSharedRef())
					.Text(FText::AsCultureInvariant(BName))
					.Kind(bIsActive ? EAbyssButtonKind::Success : (bCanAfford ? EAbyssButtonKind::Primary : EAbyssButtonKind::Secondary))
					.FontPx(11.f)
					.Height(26.f)
					.IsEnabled(bCanAfford)
					.OnClicked_Lambda([this, Bid]()
					{
						Ctx->Submit(abyss::CmdHomesteadBuyBlessing{ Bid });
						bDirty = true;
					})
				];
			if (!StatSummary.IsEmpty())
			{
				BlessCol->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(FMargin(0.f, 2.f, 0.f, 0.f))
				[
					AbyssUi::Label(*Ctx, FText::AsCultureInvariant(StatSummary), 9.5f, bIsActive ? C.Good : C.TextSoft, false, 1)
				];
			}
			BlessRow->AddSlot()
				.FillWidth(1.f)
				.Padding(FMargin(0.f, 0.f, 4.f, 0.f))
				[
					BlessCol
				];
		}
		Box->AddSlot().AutoHeight()[BlessRow];
	}

	return SNew(SAbyssCardFrame, Ctx.ToSharedRef())
		.Accent(C.GoldDark)
		.Padding(FMargin(9.f, 7.f))
		.Kind(2)
		[
			Box
		];
}

TSharedRef<SWidget> SAbyssEmberTowerPanel::BuildLabyrinthCard(const abyss::Snapshot& Snap)
{
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const abyss::LabyrinthSnapshot& Lab = Snap.labyrinth;
	const bool bDying = Ctx->IsHeroDying();
	const bool bCanEnter = Lab.unlocked && !Lab.active && !bDying;

	const FLinearColor RiftViolet = FAbyssUiStyle::Rgb(0x9a42f0);
	const FLinearColor CursedCrimson = FAbyssUiStyle::Rgb(0xe03a48);

	TSharedRef<SVerticalBox> Card = SNew(SVerticalBox);

	Card->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
		[
			AbyssUi::TitleLabel(*Ctx, Ctx->LocOr("ui.emberTower.riftGate", TEXT("Abyss Labyrinth Rift Gate")),
				16.f, FAbyssUiStyle::Rgb(0xe6c8ff), true, 2)
		];

	Card->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 0.f, 0.f, 10.f))
		[
			AbyssUi::Divider(Ctx.ToSharedRef(), 240.f, true)
		];

	// Records block
	{
		TSharedRef<SVerticalBox> Stats = SNew(SVerticalBox);
		const auto AddStat = [&](const TCHAR* Label, int32 Value, const FLinearColor& ValCol)
		{
			Stats->AddSlot()
				.AutoHeight()
				.Padding(FMargin(0.f, 0.f, 0.f, 5.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						AbyssUi::Label(*Ctx, FText::AsCultureInvariant(Label), 12.f, C.TextSoft, false, 1)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						AbyssUi::Label(*Ctx, FText::AsCultureInvariant(FString::Printf(TEXT("%d"), Value)), 13.f, ValCol, true, 1)
					]
				];
		};
		AddStat(TEXT("Deepest Floor"), Lab.deepestFloor, FAbyssUiStyle::Rgb(0xffd25a));
		AddStat(TEXT("Best Streak"), Lab.bestStreak, FAbyssUiStyle::Rgb(0x7ae2ff));
		AddStat(TEXT("Total Runs"), Lab.totalRuns, C.Parchment);

		Card->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 0.f, 0.f, 12.f))
			[
				SNew(SAbyssCardFrame, Ctx.ToSharedRef())
				.Accent(FAbyssUiStyle::Rgb(0x523478))
				.Padding(FMargin(10.f, 8.f))
				.Kind(1)
				[
					Stats
				]
			];
	}

	if (!Lab.unlocked)
	{
		Card->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.f, 4.f, 0.f, 10.f))
			[
				AbyssUi::Label(*Ctx, Ctx->LocOr("ui.labyrinth.locked", TEXT("Complete Chapter 1 to unlock the Abyss Labyrinth")),
					11.f, C.Muted, false, 1, 236.f)
			];
	}

	Card->AddSlot().FillHeight(1.f)[SNullWidget::NullWidget];

	// Enter Standard Labyrinth button
	Card->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
		[
			SNew(SAbyssButton, Ctx.ToSharedRef())
			.Text(Ctx->LocOr("ui.labyrinth.enterNormal", TEXT("Enter Abyss Labyrinth")))
			.Kind(EAbyssButtonKind::Primary)
			.FontPx(13.f)
			.Height(38.f)
			.IsEnabled(bCanEnter)
			.OnClicked_Lambda([this]()
			{
				Ctx->Submit(abyss::CmdLabyrinthEnter{ false });
				OnClose.ExecuteIfBound();
			})
		];

	// Enter Cursed Labyrinth button
	Card->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
		[
			SNew(SAbyssButton, Ctx.ToSharedRef())
			.Text(Ctx->LocOr("ui.labyrinth.enterCursed", TEXT("Enter Cursed Labyrinth")))
			.Kind(EAbyssButtonKind::Danger)
			.FontPx(13.f)
			.Height(38.f)
			.IsEnabled(bCanEnter)
			.OnClicked_Lambda([this]()
			{
				Ctx->Submit(abyss::CmdLabyrinthEnter{ true });
				OnClose.ExecuteIfBound();
			})
		];

	Card->AddSlot()
		.AutoHeight()
		.HAlign(HAlign_Center)
		[
			AbyssUi::Label(*Ctx, FText::AsCultureInvariant(TEXT("+40% Embers \x00B7 +60% MF \x00B7 Heroic Boon")),
				10.f, CursedCrimson, true, 1)
		];

	return SNew(SAbyssCardFrame, Ctx.ToSharedRef())
		.Accent(RiftViolet)
		.Padding(FMargin(14.f, 12.f))
		.Kind(1)
		[
			Card
		];
}
