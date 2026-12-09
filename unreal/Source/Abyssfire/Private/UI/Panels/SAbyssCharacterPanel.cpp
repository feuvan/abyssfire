#include "UI/Panels/SAbyssCharacterPanel.h"

#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCanvas.h"
#include "Widgets/Text/STextBlock.h"

#include <string>

#include "abyss/combat/Damage.h"
#include "abyss/data/DataStore.h"
#include "abyss/items/Inventory.h"
#include "abyss/sim/Commands.h"
#include "abyss/world/WorldState.h"

#include "Framework/AbyssText.h"
#include "UI/AbyssUiStyle.h"
#include "UI/Widgets/AbyssUiWidgets.h"

namespace
{
	// 7.3 row order (UIScene.toggleCharacter statKeys: str, dex, vit, int, spi, lck)
	constexpr abyss::PrimaryStat GAbyssCharacterStats[6] = {
		abyss::PrimaryStat::Str, abyss::PrimaryStat::Dex, abyss::PrimaryStat::Vit,
		abyss::PrimaryStat::Int, abyss::PrimaryStat::Spi, abyss::PrimaryStat::Lck,
	};

	FName AbyssChar_ArmorTierIconName(abyss::ClassId Cls, int32 Tier)
	{
		const TCHAR* ClassSlug = TEXT("warrior");
		if (Cls == abyss::ClassId::Mage)
		{
			ClassSlug = TEXT("mage");
		}
		else if (Cls == abyss::ClassId::Rogue)
		{
			ClassSlug = TEXT("rogue");
		}
		if (Tier == 2)
		{
			return FName(*FString::Printf(TEXT("icon_armor_%s_t2"), ClassSlug));
		}
		if (Tier >= 3)
		{
			return FName(*FString::Printf(TEXT("icon_armor_%s_t3"), ClassSlug));
		}
		return NAME_None;
	}
}

void SAbyssCharacterPanel::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	SAbyssPanelBase::Construct(SAbyssPanelBase::FArguments(), InContext);
	const TSharedRef<FAbyssUiContext> Context = InContext;
	SetPanelContent(
		SNew(SAbyssPanelFrame, Context)
		.Size(GetDesignSize())
		.Title_Lambda([Context]()
		{
			const abyss::Snapshot* Snap = Context->GetSnapshot();
			const FString ClassName = Snap != nullptr ? Context->ClassName(Snap->hero.cls) : FString();
			return Context->LocArgsOr("ui.character.title", TEXT("Character - {className}"), { FAbyssUiContext::Arg("className", ClassName) });
		})
		.ContentPadding(FMargin(0.f))
		.OnClose_Lambda([this]() { RequestClose(); })
		[
			SAssignNew(Body, SCanvas)
		]);
}

void SAbyssCharacterPanel::Refresh(const abyss::Snapshot& Snap)
{
	Body->ClearChildren();
	const abyss::DataStore* Data = Ctx->GetData();
	if (Data == nullptr || Snap.inventory == nullptr)
	{
		return;
	}
	const TSharedRef<FAbyssUiContext> Context = Ctx.ToSharedRef();
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const abyss::HeroView& Hero = Snap.hero;
	const int32 Points = Hero.freeStatPoints;
	const bool bDying = Ctx->IsHeroDying();
	const bool bZh = Data->Strings().Current() != abyss::LocaleId::En;
	const abyss::EquipStats Gear = Snap.inventory->GearStats();
	const abyss::EquipStats Merged = FAbyssUiContext::ApproxEquipStats(Snap);

	constexpr double LeftX = 14.0;
	constexpr double LeftW = 286.0;

	// subtitle: Lv + free points (gold when points are available)
	Body->AddSlot().Position(FVector2D(LeftX, 42.0)).Size(FVector2D(LeftW, 20.0))
	[
		SNew(SBox)
		.HAlign(HAlign_Center)
		[
			AbyssUi::Label(*Ctx, Ctx->LocArgsOr("ui.character.subtitle", TEXT("Lv.{level}  Stat Points: {points}"),
				{ FAbyssUiContext::Arg("level", Hero.level), FAbyssUiContext::Arg("points", Points) }), 13.f,
				Points > 0 ? FAbyssUiStyle::Rgb(0xffd98a) : C.TextSoft, Points > 0, 1)
		]
	];

	// six stat rows: pitch 42 from y 70, card 302 x 37
	for (int32 Row = 0; Row < 6; ++Row)
	{
		const abyss::PrimaryStat Stat = GAbyssCharacterStats[Row];
		const std::string Id(abyss::EnumName(Stat));
		const int32 Base = Hero.baseStats.Get(Stat);
		const double Bonus = Gear.Get(abyss::ToStat(Stat));
		FString Value = FAbyssUiContext::Int(Base);
		if (Bonus > 0.0)
		{
			Value += FString::Printf(TEXT(" (+%s)"), *FAbyssUiContext::Num(Bonus));
		}
		const double Y = 70.0 + Row * 42.0;
		Body->AddSlot().Position(FVector2D(LeftX, Y)).Size(FVector2D(LeftW, 37.0))
		[
			SNew(SAbyssCanvas, Context, [](FAbyssPainter& P, const FVector2D& Size)
			{
				P.Card(FVector2D::ZeroVector, Size, P.Style.Colors().Card, FAbyssUiStyle::Rgb(0x3a343f), P.Style.Colors().Gold);
			})
		];
		// U11: the stat's glyph (14 px) beside its name; the label column starts after it.
		Body->AddSlot().Position(FVector2D(LeftX + 10.0, Y + 4.5)).Size(FVector2D(14.0, 14.0))
		[
			AbyssUi::Icon(Context, Ctx->StatGlyph(abyss::ToStat(Stat)), 14.f)
		];
		Body->AddSlot().Position(FVector2D(LeftX + 28.0, Y + 3.0)).Size(FVector2D(162.0, 32.0))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				AbyssUi::Label(*Ctx, FText::AsCultureInvariant(Ctx->NameOr("ui.character.stat." + Id, Id)), 13.f, C.Text, true, 1)
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				AbyssUi::Label(*Ctx, FText::AsCultureInvariant(Ctx->HasKey("ui.character.stat." + Id + ".desc")
					? Ctx->LocStr("ui.character.stat." + Id + ".desc") : FString()), 10.f, C.Muted, false, 1)
			]
		];
		Body->AddSlot().Position(FVector2D(LeftX + 174.0, Y + 8.0)).Size(FVector2D(80.0, 22.0))
		[
			SNew(SBox)
			.HAlign(HAlign_Right)
			[
				AbyssUi::Label(*Ctx, FText::AsCultureInvariant(Value), 14.f, Bonus > 0.0 ? FAbyssUiStyle::Rgb(0x8be9fd) : C.Parchment, true, 1)
			]
		];
		if (Points > 0)
		{
			Body->AddSlot().Position(FVector2D(LeftX + LeftW - 31.0, Y + 5.5)).Size(FVector2D(26.0, 26.0))
			[
				SNew(SAbyssButton, Context)
				.Text(FText::AsCultureInvariant(TEXT("+")))
				.Kind(EAbyssButtonKind::Success)
				.FontPx(15.f)
				.Width(26.f)
				.Height(26.f)
				.IsEnabled(!bDying)
				.OnClicked_Lambda([Context, Stat]() { Context->Submit(abyss::CmdAllocStat{ Stat, 1 }); })
			];
		}
	}

	// combat stats well (real formula numbers, Q19) + 3A Respec button
	Body->AddSlot().Position(FVector2D(LeftX, 330.0)).Size(FVector2D(164.0, 18.0))
	[
		AbyssUi::SectionHeader(Context, Ctx->LocOr("ui.character.derivedHeader", TEXT("Combat Stats")), 164.f)
	];
	{
		const int32 Tokens = Snap.permanentRewards != nullptr ? Snap.permanentRewards->respecTokens : 0;
		const abyss::Combat3ARespecDef& RespecDef = Data->Combat().action3a.respec;
		const int64 GoldCost = static_cast<int64>(RespecDef.baseGoldCost) + static_cast<int64>(Hero.level) * static_cast<int64>(RespecDef.goldPerLevel);
		const FString RespecLabel = Tokens > 0
			? FString::Printf(TEXT("%s (%d)"), bZh ? TEXT("\x6D17\x70B9") : TEXT("Respec"), Tokens)
			: FString::Printf(TEXT("%s (%lldG)"), bZh ? TEXT("\x6D17\x70B9") : TEXT("Respec"), static_cast<long long>(GoldCost));
		Body->AddSlot().Position(FVector2D(LeftX + 170.0, 326.0)).Size(FVector2D(116.0, 24.0))
		[
			SNew(SAbyssButton, Context)
			.Text(FText::AsCultureInvariant(RespecLabel))
			.Kind(EAbyssButtonKind::Ghost)
			.FontPx(11.f)
			.Width(116.f)
			.Height(24.f)
			.IsEnabled(!bDying && (Tokens > 0 || Hero.gold >= GoldCost))
			.OnClicked_Lambda([Context]() { Context->Submit(abyss::CmdRespec{ true, true }); })
		];
	}
	abyss::Combatant HeroCombatant;
	HeroCombatant.stats = Hero.baseStats;
	HeroCombatant.baseDamage = Hero.derived.baseDamage;
	HeroCombatant.defense = Hero.derived.defense;
	HeroCombatant.mana = Hero.mana;
	HeroCombatant.maxHp = Hero.maxHp;
	HeroCombatant.buffs = Snap.heroBuffs;
	HeroCombatant.eq = &Merged;
	HeroCombatant.outgoingMultiplier = Hero.resonating ? 1.0 + Data->Classes().spirit.For(Hero.cls).resonanceDamageBonus : 1.0;
	abyss::DamageRules Rules;
	Rules.formulas = &Data->Classes().formulas;
	Rules.caps = &Data->Classes().buffCaps;
	Rules.skillRules = &Data->Classes().skillRules;
	const abyss::CombatSummary Summary = abyss::SummarizeCombatant(Rules, HeroCombatant);

	FString Attack = FAbyssUiContext::Int(static_cast<int64>(FMath::FloorToDouble(Hero.derived.baseDamage)));
	if (Gear.Get(abyss::Stat::Damage) > 0.0)
	{
		Attack += FString::Printf(TEXT(" (+%s)"), *FAbyssUiContext::Num(Gear.Get(abyss::Stat::Damage)));
	}
	if (Gear.Get(abyss::Stat::DamagePercent) > 0.0)
	{
		Attack += FString::Printf(TEXT(" +%s%%"), *FAbyssUiContext::Num(Gear.Get(abyss::Stat::DamagePercent)));
	}
	FString Defense = FAbyssUiContext::Int(static_cast<int64>(FMath::FloorToDouble(Hero.derived.defense)));
	if (Gear.Get(abyss::Stat::Defense) > 0.0)
	{
		Defense += FString::Printf(TEXT(" (+%s)"), *FAbyssUiContext::Num(Gear.Get(abyss::Stat::Defense)));
	}

	struct FDerivedRow
	{
		FText Label;
		FString Value;
		FLinearColor Color;
		/** U11 glyph id beside the label (hp / mp / atk / def / gold), nullptr = none. */
		const TCHAR* Glyph = nullptr;
	};
	const TArray<FDerivedRow> Rows = {
		{ FText::AsCultureInvariant(Ctx->StatLabel(abyss::Stat::MaxHp)),
			FString::Printf(TEXT("%lld/%lld"), static_cast<long long>(FMath::CeilToDouble(Hero.hp)), static_cast<long long>(FMath::RoundToDouble(Hero.maxHp))),
			FAbyssUiStyle::Rgb(0xff8a72), FAbyssUiContext::StatGlyphId(abyss::Stat::MaxHp) },
		{ FText::AsCultureInvariant(Ctx->StatLabel(abyss::Stat::MaxMana)),
			FString::Printf(TEXT("%lld/%lld"), static_cast<long long>(FMath::CeilToDouble(Hero.mana)), static_cast<long long>(FMath::RoundToDouble(Hero.maxMana))),
			FAbyssUiStyle::Rgb(0x7fb6ff), FAbyssUiContext::StatGlyphId(abyss::Stat::MaxMana) },
		{ Ctx->LocOr("ui.character.computed.attack", TEXT("Attack")), Attack, C.Text, FAbyssUiContext::StatGlyphId(abyss::Stat::Damage) },
		{ Ctx->LocOr("ui.character.computed.hit", TEXT("Basic hit")),
			FString::Printf(TEXT("%d - %d"), Summary.damageMin, Summary.damageMax), C.Text },
		{ Ctx->LocOr("ui.character.computed.defense", TEXT("Defense")), Defense, C.Text, FAbyssUiContext::StatGlyphId(abyss::Stat::Defense) },
		{ Ctx->LocOr("ui.character.computed.critRate", TEXT("Crit Rate")), FAbyssUiContext::Fixed(Summary.critChancePercent, 1) + TEXT("%"), C.Text },
		{ Ctx->LocOr("ui.character.computed.critDamage", TEXT("Crit Damage")),
			FAbyssUiContext::Int(FMath::RoundToInt(Summary.critMultiplier * 100.0)) + TEXT("%"), C.Text },
		{ Ctx->LocOr("ui.character.computed.dodge", TEXT("Dodge")), FAbyssUiContext::Fixed(Summary.dodgeChancePercent, 1) + TEXT("%"), C.Text },
		{ Ctx->LocOr("ui.character.computed.gold", TEXT("Gold")), FAbyssUiContext::Int(Hero.gold) + TEXT("G"), FAbyssUiStyle::Rgb(0xffd35a),
			TEXT("gold") },
	};
	const double WellTop = 354.0;
	const double RowH = 19.0;
	Body->AddSlot().Position(FVector2D(LeftX, WellTop)).Size(FVector2D(LeftW, Rows.Num() * RowH + 12.0))
	[
		SNew(SAbyssCanvas, Context, [](FAbyssPainter& P, const FVector2D& Size)
		{
			P.Well(FVector2D::ZeroVector, Size, 4.f);
		})
	];
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		const double Y = WellTop + 6.0 + Index * RowH;
		Body->AddSlot().Position(FVector2D(LeftX + 10.0, Y + (RowH - 14.0) * 0.5)).Size(FVector2D(14.0, 14.0))
		[
			AbyssUi::Icon(Context, Ctx->Glyph(Rows[Index].Glyph), 14.f)
		];
		Body->AddSlot().Position(FVector2D(LeftX + 28.0, Y)).Size(FVector2D(130.0, RowH))
		[
			AbyssUi::Label(*Ctx, Rows[Index].Label, 12.f, C.TextSoft, false, 1)
		];
		Body->AddSlot().Position(FVector2D(LeftX + 144.0, Y)).Size(FVector2D(132.0, RowH))
		[
			SNew(SBox)
			.HAlign(HAlign_Right)
			[
				AbyssUi::Label(*Ctx, FText::AsCultureInvariant(Rows[Index].Value), 12.f, Rows[Index].Color, true, 1)
			]
		];
	}

	// =================================================================================================================
	// Wave 3: Right Column — Visual Armor Tier Progression & Cosmetic Forge Panel Section
	// =================================================================================================================
	constexpr double DividerX = 310.0;
	constexpr double RightX = 320.0;
	constexpr double RightW = 242.0;

	Body->AddSlot().Position(FVector2D(DividerX, 46.0)).Size(FVector2D(2.0, 492.0))
	[
		SNew(SAbyssCanvas, Context, [](FAbyssPainter& P, const FVector2D& Size)
		{
			P.Box(FVector2D::ZeroVector, FVector2D(1.0, Size.Y), FAbyssUiStyle::WithAlpha(P.Style.Colors().Gold, 0.25f));
		})
	];

	// Section header + Breach Shards balance pill
	Body->AddSlot().Position(FVector2D(RightX, 44.0)).Size(FVector2D(RightW, 18.0))
	[
		AbyssUi::SectionHeader(Context, Ctx->LocOr("armorTier.title", TEXT("Armor Visual Tier")), RightW)
	];

	const int32 Shards = FMath::Max(0, Hero.breachShards);
	const int32 UnlockedTier = FMath::Clamp(Hero.armorUnlockedTier, 1, 3);
	const int32 ActiveTier = FMath::Clamp(Hero.armorVisualTier, 1, 3);
	const int32 CosmeticTier = FMath::Clamp(Hero.armorCosmeticTier, 0, 3);
	const FSlateBrush* ShardBrush = Ctx->TextureBrush(FName(TEXT("icon_breach_shard")), false);

	Body->AddSlot().Position(FVector2D(RightX, 68.0)).Size(FVector2D(RightW, 30.0))
	[
		SNew(SAbyssCanvas, Context, [Shards](FAbyssPainter& P, const FVector2D& Size)
		{
			P.RoundBox(FVector2D::ZeroVector, Size, FLinearColor(0.08f, 0.03f, 0.13f, 0.90f), 5.f,
				Shards > 0 ? FAbyssUiStyle::Rgb(0xc858ff) : FAbyssUiStyle::Rgb(0x524066), 1.2f);
		})
	];
	if (ShardBrush != nullptr)
	{
		Body->AddSlot().Position(FVector2D(RightX + 8.0, 73.0)).Size(FVector2D(20.0, 20.0))
		[
			AbyssUi::Icon(Context, ShardBrush, 20.f)
		];
	}
	Body->AddSlot().Position(FVector2D(RightX + 34.0, 74.0)).Size(FVector2D(RightW - 44.0, 18.0))
	[
		AbyssUi::Label(*Ctx,
			Ctx->LocArgsOr("breach.hud.shards", TEXT("Breach Shards: {shards}"), { FAbyssUiContext::Arg("shards", Shards) }),
			12.5f, FAbyssUiStyle::Rgb(0xe8c4ff), true, 1)
	];

	// 3 Class-tailored Armor Tier Cards (Tier 1, Tier 2, Tier 3)
	struct FArmorTierCardSpec
	{
		int32 Tier = 1;
		int32 ShardCost = 0;
		const char* NameKey = "";
		const TCHAR* NameFallback = TEXT("");
		const char* DescKey = "";
		const TCHAR* DescFallback = TEXT("");
		FLinearColor Accent = FLinearColor::White;
	};
	const FArmorTierCardSpec TierSpecs[3] = {
		{
			1, 0,
			"armorTier.tier1.name", TEXT("Tier 1 · Garrison Harness"),
			"armorTier.tier1.desc", TEXT("Starter and early gear silhouette."),
			FAbyssUiStyle::Rgb(0x9a94a8)
		},
		{
			2, 5,
			"armorTier.tier2.name", TEXT("Tier 2 · Molten Forged Plate"),
			"armorTier.tier2.desc", TEXT("Lv.6+ Rare armor or 5 Breach Shards."),
			FAbyssUiStyle::Rgb(0xff9c38)
		},
		{
			3, 12,
			"armorTier.tier3.name", TEXT("Tier 3 · Sovereign Ember Regalia"),
			"armorTier.tier3.desc", TEXT("Lv.9+ Legendary/Set armor or 12 Shards."),
			FAbyssUiStyle::Rgb(0xffd24c)
		},
	};

	const double CardsTop = 106.0;
	const double CardH = 114.0;
	const double CardGap = 8.0;

	for (int32 Idx = 0; Idx < 3; ++Idx)
	{
		const FArmorTierCardSpec& Spec = TierSpecs[Idx];
		const bool bUnlocked = UnlockedTier >= Spec.Tier;
		const bool bActive = ActiveTier == Spec.Tier;
		const bool bCanUnlock = !bUnlocked && !bDying && Shards >= Spec.ShardCost;
		const double CardY = CardsTop + Idx * (CardH + CardGap);
		const FLinearColor BorderColor = bActive
			? Spec.Accent
			: (bUnlocked ? FAbyssUiStyle::WithAlpha(Spec.Accent, 0.55f) : FAbyssUiStyle::Rgb(0x3a3444));
		const FLinearColor FillColor = bActive
			? FLinearColor(0.11f, 0.075f, 0.055f, 0.94f)
			: (bUnlocked ? FLinearColor(0.07f, 0.06f, 0.09f, 0.90f) : FLinearColor(0.045f, 0.04f, 0.06f, 0.85f));

		Body->AddSlot().Position(FVector2D(RightX, CardY)).Size(FVector2D(RightW, CardH))
		[
			SNew(SAbyssCanvas, Context, [FillColor, BorderColor, bActive](FAbyssPainter& P, const FVector2D& Size)
			{
				P.RoundBox(FVector2D::ZeroVector, Size, FillColor, 6.f, BorderColor, bActive ? 1.8f : 1.1f);
				if (bActive)
				{
					P.Box(FVector2D(10.0, 1.0), FVector2D(Size.X - 20.0, 2.0), BorderColor);
				}
			})
		];

		// 52x52 painterly armor icon (Hero portrait for T1, icon_armor_<class>_t2/t3 for T2/T3)
		const FName TierIconName = AbyssChar_ArmorTierIconName(Hero.cls, Spec.Tier);
		const FSlateBrush* ArmorBrush = !TierIconName.IsNone()
			? Ctx->TextureBrush(TierIconName, false)
			: Ctx->HeroPortrait(Hero.cls);
		if (ArmorBrush == nullptr)
		{
			ArmorBrush = Ctx->HeroPortrait(Hero.cls);
		}
		Body->AddSlot().Position(FVector2D(RightX + 8.0, CardY + 10.0)).Size(FVector2D(52.0, 52.0))
		[
			SNew(SAbyssCanvas, Context, [BorderColor](FAbyssPainter& P, const FVector2D& Size)
			{
				P.RoundBox(FVector2D::ZeroVector, Size, FLinearColor(0.03f, 0.025f, 0.04f, 0.95f), 5.f, BorderColor, 1.2f);
			})
		];
		if (ArmorBrush != nullptr)
		{
			Body->AddSlot().Position(FVector2D(RightX + 10.0, CardY + 12.0)).Size(FVector2D(48.0, 48.0))
			[
				AbyssUi::Icon(Context, ArmorBrush, 48.f)
			];
		}

		// Tier title + status badge
		Body->AddSlot().Position(FVector2D(RightX + 68.0, CardY + 8.0)).Size(FVector2D(RightW - 76.0, 18.0))
		[
			AbyssUi::Label(*Ctx, Ctx->LocOr(Spec.NameKey, Spec.NameFallback), 12.f,
				bUnlocked ? Spec.Accent : C.TextSoft, true, 1, static_cast<float>(RightW - 76.0))
		];

		const FText StatusText = bActive
			? Ctx->LocOr("armorTier.status.active", TEXT("Active Look"))
			: (bUnlocked
				? Ctx->LocOr("armorTier.status.unlocked", TEXT("Unlocked"))
				: Ctx->LocArgsOr("armorTier.status.locked", TEXT("Locked ({shards} Breach Shards)"),
					{ FAbyssUiContext::Arg("shards", Spec.ShardCost) }));
		const FLinearColor StatusCol = bActive
			? FAbyssUiStyle::Rgb(0xffe07c)
			: (bUnlocked ? FAbyssUiStyle::Rgb(0x7ee08c) : FAbyssUiStyle::Rgb(0xc688ff));
		Body->AddSlot().Position(FVector2D(RightX + 68.0, CardY + 26.0)).Size(FVector2D(RightW - 76.0, 16.0))
		[
			AbyssUi::Label(*Ctx, StatusText, 10.5f, StatusCol, true, 1, static_cast<float>(RightW - 76.0))
		];

		// Description or Unlock button
		Body->AddSlot().Position(FVector2D(RightX + 68.0, CardY + 44.0)).Size(FVector2D(RightW - 76.0, 38.0))
		[
			AbyssUi::Label(*Ctx, Ctx->LocOr(Spec.DescKey, Spec.DescFallback), 9.5f, C.Muted, false, 1,
				static_cast<float>(RightW - 76.0))
		];

		if (!bUnlocked && Spec.ShardCost > 0)
		{
			const int32 UnlockTier = Spec.Tier;
			const FText UnlockBtnText = Ctx->LocArgsOr("armorTier.action.unlock",
				TEXT("Unlock Tier {tier} ({shards} Shards)"),
				{ FAbyssUiContext::Arg("tier", UnlockTier), FAbyssUiContext::Arg("shards", Spec.ShardCost) });
			Body->AddSlot().Position(FVector2D(RightX + 8.0, CardY + 84.0)).Size(FVector2D(RightW - 16.0, 23.0))
			[
				SNew(SAbyssButton, Context)
				.Text(UnlockBtnText)
				.Kind(bCanUnlock ? EAbyssButtonKind::Primary : EAbyssButtonKind::Ghost)
				.FontPx(10.5f)
				.Width(static_cast<float>(RightW - 16.0))
				.Height(23.f)
				.IsEnabled(bCanUnlock)
				.OnClicked_Lambda([Context, UnlockTier]() { Context->Submit(abyss::CmdUnlockArmorTier{ UnlockTier }); })
			];
		}
		else if (bUnlocked)
		{
			const int32 EquipTier = Spec.Tier;
			const bool bAlreadyForced = (CosmeticTier == EquipTier);
			const FText EquipBtnText = bAlreadyForced
				? Ctx->LocOr("armorTier.status.active", TEXT("Active Look"))
				: Ctx->LocArgsOr("armorTier.action.equip", TEXT("Use Tier {tier} Look"),
					{ FAbyssUiContext::Arg("tier", EquipTier) });
			Body->AddSlot().Position(FVector2D(RightX + 8.0, CardY + 84.0)).Size(FVector2D(RightW - 16.0, 23.0))
			[
				SNew(SAbyssButton, Context)
				.Text(EquipBtnText)
				.Kind(bActive ? EAbyssButtonKind::Success : EAbyssButtonKind::Ghost)
				.FontPx(10.5f)
				.Width(static_cast<float>(RightW - 16.0))
				.Height(23.f)
				.IsEnabled(!bDying && !bAlreadyForced)
				.OnClicked_Lambda([Context, EquipTier]() { Context->Submit(abyss::CmdSetArmorCosmeticTier{ EquipTier }); })
			];
		}
	}

	// Cosmetic Override Pills Row: Auto | T1 | T2 | T3 -> CmdSetArmorCosmeticTier
	const double OverrideY = 474.0;
	Body->AddSlot().Position(FVector2D(RightX, OverrideY)).Size(FVector2D(RightW, 18.0))
	[
		AbyssUi::SectionHeader(Context, Ctx->LocOr("armorTier.auto", TEXT("Cosmetic Override")), RightW)
	];

	const double PillY = OverrideY + 24.0;
	const double PillGap = 6.0;
	const double PillW = (RightW - 3.0 * PillGap) / 4.0;
	const TCHAR* PillLabels[4] = {
		bZh ? TEXT("\x81EA\x52A8") : TEXT("Auto"),
		TEXT("T1"),
		TEXT("T2"),
		TEXT("T3"),
	};
	for (int32 Pill = 0; Pill < 4; ++Pill)
	{
		const bool bSelected = (CosmeticTier == Pill);
		const bool bAllowed = (Pill == 0) || (Pill <= UnlockedTier);
		const double PillX = RightX + Pill * (PillW + PillGap);
		Body->AddSlot().Position(FVector2D(PillX, PillY)).Size(FVector2D(PillW, 28.0))
		[
			SNew(SAbyssButton, Context)
			.Text(FText::AsCultureInvariant(PillLabels[Pill]))
			.Kind(bSelected ? EAbyssButtonKind::Primary : EAbyssButtonKind::Ghost)
			.FontPx(11.5f)
			.Width(static_cast<float>(PillW))
			.Height(28.f)
			.IsEnabled(!bDying && bAllowed)
			.OnClicked_Lambda([Context, Pill]() { Context->Submit(abyss::CmdSetArmorCosmeticTier{ Pill }); })
		];
	}
}
