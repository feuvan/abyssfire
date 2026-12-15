#include "UI/Hud/SAbyssNotices.h"

#include "Widgets/SNullWidget.h"

#include "abyss/data/DataStore.h"

#include "Framework/AbyssText.h"
#include "UI/AbyssUiStyle.h"
#include "UI/Core/AbyssTextFitRules.h"
#include "UI/Core/AbyssUiDraw.h"
#include "UI/Widgets/AbyssUiWidgets.h"

namespace
{
	/** Fade in / hold / fade out envelope (seconds). */
	float AbyssNotices_Envelope(double T, double In, double Hold, double Out)
	{
		if (T < 0.0)
		{
			return 0.f;
		}
		if (T < In)
		{
			return static_cast<float>(T / In);
		}
		if (T < Hold)
		{
			return 1.f;
		}
		if (T < Hold + Out)
		{
			return static_cast<float>(1.0 - (T - Hold) / Out);
		}
		return 0.f;
	}

	/**
	 * Centre-banner text wraps at this width (U5 text-fit pass): the remake's discoveries are sentences, and in English a
	 * 22 px Cinzel line ran across most of the 1280 px layout ("The driver is still chained to the strongbox. ..." is
	 * ~1080 px), past it on the web's longer lines. A line that fits is drawn exactly as before.
	 */
	constexpr double GAbyssNoticesBannerWrap = 720.0;

	/** Text wrapped at MaxWidth in Font (AbyssTextFitRules::WrapLines over the measured code units). */
	TArray<FString> AbyssNotices_Wrap(const FString& Text, const FSlateFontInfo& Font, double MaxWidth)
	{
		TArray<FString> Out;
		if (Text.IsEmpty())
		{
			return Out;
		}
		const auto CharAt = [&Text](size_t Index) { return static_cast<uint32>(Text[static_cast<int32>(Index)]); };
		const auto Measure = [&Text, &Font](size_t Start, size_t End)
		{
			return FAbyssPainter::Measure(Text.Mid(static_cast<int32>(Start), static_cast<int32>(End - Start)), Font).X;
		};
		for (const AbyssTextFitRules::FLineRange& Line : AbyssTextFitRules::WrapLines(static_cast<size_t>(Text.Len()), MaxWidth, CharAt, Measure))
		{
			Out.Add(Text.Mid(static_cast<int32>(Line.Start), static_cast<int32>(Line.End - Line.Start)));
		}
		return Out;
	}
}

void SAbyssNotices::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	Ctx = InContext;
	SetVisibility(EVisibility::HitTestInvisible);
	ChildSlot
	[
		SNullWidget::NullWidget
	];
}

void SAbyssNotices::Clear()
{
	Loot.Reset();
	Banners.Reset();
	ZoneBanner.Reset();
	LevelUpStart = -100.0;
	DeathStart = DeathEnd = -100.0;
	Toasts.Reset();
	Achievements.Reset();
	bLowHpDanger = false;
	LowHpRatio = 1.f;
	bStoryDecorActive = false;
	StoryDecorName.Reset();
	StoryDecorDesc.Reset();
	StoryDecorLines.Reset();
	StoryDecorChangedAt = -100.0;
}

void SAbyssNotices::SetLowHp(bool bInLowHp, float InHpRatio)
{
	bLowHpDanger = bInLowHp;
	LowHpRatio = FMath::Clamp(InHpRatio, 0.f, 1.f);
}

void SAbyssNotices::SetStoryDecorFocus(const FString& InName, const FString& InDesc)
{
	const bool bHasContent = !InName.IsEmpty() || !InDesc.IsEmpty();
	if (bHasContent)
	{
		if (!bStoryDecorActive || StoryDecorName != InName || StoryDecorDesc != InDesc)
		{
			StoryDecorName = InName;
			StoryDecorDesc = InDesc;
			StoryDecorLines = AbyssNotices_Wrap(InDesc, Ctx->Style().Body(13.f, false, 1), 430.0);
			if (!bStoryDecorActive)
			{
				StoryDecorChangedAt = Ctx->Now();
			}
			bStoryDecorActive = true;
		}
	}
	else if (bStoryDecorActive)
	{
		bStoryDecorActive = false;
		StoryDecorChangedAt = Ctx->Now();
	}
}

void SAbyssNotices::AddLootNotice(const std::string& BaseId, abyss::ItemQuality Quality, int32 Quantity, const FString& DisplayName)
{
	// 6.13: newest at the anchor, max 4 (oldest dropped), 3200 ms then a 400 ms fade.
	FLootNotice Notice;
	Notice.Item.baseId = BaseId;
	Notice.Item.quality = Quality;
	Notice.Item.quantity = 1;
	Notice.Label = Quantity > 1 ? FString::Printf(TEXT("%s x%d"), *DisplayName, Quantity) : DisplayName;
	Notice.Color = Ctx->Style().QualityColor(Quality);
	Notice.Start = Ctx->Now();
	Loot.Insert(MoveTemp(Notice), 0);
	if (Loot.Num() > 4)
	{
		Loot.SetNum(4);
	}
}

void SAbyssNotices::ShowBanner(abyss::BannerKind Kind, const abyss::LocText& Title, const abyss::LocText& Subtitle, int32 LevelMin, int32 LevelMax)
{
	const double Now = Ctx->Now();
	FBanner Banner;
	Banner.Kind = Kind;
	Banner.Title = Title.Empty() ? FString() : Ctx->LocStr(Title);
	Banner.Subtitle = Subtitle.Empty() ? FString() : Ctx->LocStr(Subtitle);
	Banner.Start = Now;
	switch (Kind)
	{
	case abyss::BannerKind::Zone:
		// zone name + "Lv.{min}-{max}": fade in 800, hold to 3000, fade out 800
		Banner.Subtitle = FString::Printf(TEXT("Lv.%d-%d"), LevelMin, LevelMax);
		Banner.Duration = 3.8;
		ZoneBanner = Banner;
		return;
	case abyss::BannerKind::Death:
		ShowDeath(true);
		return;
	case abyss::BannerKind::Toast:
		ShowToast(FText::AsCultureInvariant(Banner.Title), Ctx->Style().Colors().Good);
		return;
	case abyss::BannerKind::LevelUp:
		return;   // EvLevelUp drives the level-up banner
	case abyss::BannerKind::Achievement:
		ShowToast(FText::AsCultureInvariant(Banner.Title), Ctx->Style().Colors().GoldBright);
		return;
	case abyss::BannerKind::QuestComplete:
		Banner.Duration = 4.1;   // in 500, hold 3000, out 600
		Banner.TitleLines = AbyssNotices_Wrap(Banner.Title, Ctx->Style().Body(18.f, true, 3), GAbyssNoticesBannerWrap);
		Banner.SubtitleLines = AbyssNotices_Wrap(Banner.Subtitle, Ctx->Style().Body(14.f, false, 2), GAbyssNoticesBannerWrap);
		break;
	case abyss::BannerKind::Discovery:
	case abyss::BannerKind::ComingSoon:
		Banner.Duration = 3.6;
		Banner.TitleLines = AbyssNotices_Wrap(Banner.Title, Ctx->Style().Title(22.f, true, 3), GAbyssNoticesBannerWrap);
		Banner.SubtitleLines = AbyssNotices_Wrap(Banner.Subtitle, Ctx->Style().Body(14.f, false, 2), GAbyssNoticesBannerWrap);
		break;
	}
	// Every queued banner carries its lines (PaintBanners binds them by reference: no copy per paint). A title always
	// has a row (an empty one draws nothing, as before); a subtitle only when it has text.
	if (Banner.TitleLines.Num() == 0)
	{
		Banner.TitleLines.Add(Banner.Title);
	}
	if (Banner.SubtitleLines.Num() == 0 && !Banner.Subtitle.IsEmpty())
	{
		Banner.SubtitleLines.Add(Banner.Subtitle);
	}
	// queue: a banner starts when the previous one ends
	if (Banners.Num() > 0)
	{
		const FBanner& Last = Banners.Last();
		Banner.Start = FMath::Max(Now, Last.Start + Last.Duration);
	}
	Banners.Add(MoveTemp(Banner));
}

void SAbyssNotices::ShowLevelUp(int32 Level)
{
	LevelUpStart = Ctx->Now();
	LevelUpLevel = Level;
}

void SAbyssNotices::ShowDeath(bool bShow)
{
	const double Now = Ctx->Now();
	if (bShow)
	{
		DeathStart = Now;
		DeathEnd = -100.0;
	}
	else if (DeathStart > 0.0 && DeathEnd < DeathStart)
	{
		DeathEnd = Now;
	}
}

void SAbyssNotices::ShowToast(const FText& Text, const FLinearColor& Color)
{
	if (Text.IsEmpty())
	{
		return;
	}
	FToast Toast;
	Toast.Text = Text.ToString();
	Toast.Color = Color;
	Toast.Start = Ctx->Now();
	Toasts.Add(MoveTemp(Toast));
	if (Toasts.Num() > 4)
	{
		Toasts.RemoveAt(0);
	}
}

void SAbyssNotices::ShowAchievement(const std::string& AchievementId)
{
	const abyss::DataStore* Data = Ctx->GetData();
	const abyss::AchievementDef* Def = Data ? Data->Quests().FindAchievement(AchievementId) : nullptr;
	FAchievementToast Toast;
	const FString Name = Ctx->NameOr("data.achievement." + AchievementId + ".name", Def ? Def->name : AchievementId);
	Toast.Title = Ctx->LocArgsOrStr("ui.achievement.toastUnlock", TEXT("Achievement unlocked: {name}"), { FAbyssUiContext::Arg("name", Name) });
	if (Def != nullptr)
	{
		// FIX Q17: localized description / title / stat label.
		FString Detail = Ctx->NameOr("data.achievement." + AchievementId + ".desc", Def->description);
		if (Def->hasReward)
		{
			Detail += FString::Printf(TEXT("  |  %s+%s"), *Ctx->StatLabel(Def->rewardStat), *FAbyssUiContext::Num(Def->rewardValue));
		}
		if (!Def->title.empty())
		{
			const FString Title = Ctx->NameOr("data.achievement." + AchievementId + ".title", Def->title);
			Detail += TEXT("  ") + Ctx->LocArgsOrStr("ui.achievement.toastTitle", TEXT("Title: {title}"), { FAbyssUiContext::Arg("title", Title) });
		}
		Toast.Detail = Detail;
	}
	Achievements.Add(MoveTemp(Toast));
}

// =====================================================================================================================
// Paint
// =====================================================================================================================

int32 SAbyssNotices::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const double Now = Ctx->Now();
	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, InWidgetStyle, Ctx->Style());
	const FVector2D Size(AllottedGeometry.GetLocalSize());
	PaintLowHpVignette(P, Size, Now);
	PaintStoryDecorPlaque(P, Size, Now);
	PaintLoot(P, Size, Now);
	PaintBanners(P, Size, Now);
	PaintToasts(P, Size, Now);
	PaintAchievement(P, Size, Now);
	return P.Layer;
}

void SAbyssNotices::PaintLowHpVignette(FAbyssPainter& P, const FVector2D& Size, double Now) const
{
	if (!bLowHpDanger || Size.X <= 0.0 || Size.Y <= 0.0)
	{
		return;
	}
	// Breathing crimson edge danger vignette proportional to missing health (zero cost when healthy).
	const float Severity = FMath::Clamp((0.30f - LowHpRatio) / 0.25f, 0.25f, 1.f);
	const float Pulse = 0.55f + 0.45f * FMath::Sin(static_cast<float>(Now) * 5.2f);
	const float MaxAlpha = (0.14f + 0.18f * Severity) * Pulse;
	const double BandX = FMath::Clamp(Size.X * 0.065, 36.0, 96.0);
	const double BandY = FMath::Clamp(Size.Y * 0.085, 32.0, 88.0);
	const int32 Steps = 4;
	for (int32 i = 0; i < Steps; ++i)
	{
		const float Frac = 1.f - static_cast<float>(i) / static_cast<float>(Steps);
		const FLinearColor Col(0.68f, 0.04f, 0.05f, MaxAlpha * Frac * Frac);
		const double StripX = BandX / Steps;
		const double StripY = BandY / Steps;
		const double OffX = StripX * i;
		const double OffY = StripY * i;
		P.Box(FVector2D(OffX, 0.0), FVector2D(StripX, Size.Y), Col);
		P.Box(FVector2D(Size.X - OffX - StripX, 0.0), FVector2D(StripX, Size.Y), Col);
		P.Box(FVector2D(OffX + StripX, OffY), FVector2D(FMath::Max(0.0, Size.X - 2.0 * (OffX + StripX)), StripY), Col);
		P.Box(FVector2D(OffX + StripX, Size.Y - OffY - StripY), FVector2D(FMath::Max(0.0, Size.X - 2.0 * (OffX + StripX)), StripY), Col);
	}
}

void SAbyssNotices::PaintStoryDecorPlaque(FAbyssPainter& P, const FVector2D& Size, double Now) const
{
	if (StoryDecorName.IsEmpty() && StoryDecorDesc.IsEmpty())
	{
		return;
	}
	const double Elapsed = Now - StoryDecorChangedAt;
	float Alpha = 0.f;
	if (bStoryDecorActive)
	{
		Alpha = AbyssEase::Clamp01(static_cast<float>(Elapsed / 0.25));
	}
	else
	{
		Alpha = 1.f - AbyssEase::Clamp01(static_cast<float>(Elapsed / 0.30));
	}
	if (Alpha <= 0.01f)
	{
		return;
	}
	const double LineH = 18.0;
	const double BoxW = 468.0;
	const double BoxH = 38.0 + FMath::Max(1, StoryDecorLines.Num()) * LineH + 10.0;
	const FVector2D Pos(Size.X * 0.5 - BoxW * 0.5, Size.Y - 148.0 - BoxH);
	FAbyssPainter Faded = P;
	Faded.Tint = P.Tint * FLinearColor(1.f, 1.f, 1.f, Alpha);
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	Faded.Frame(Pos, FVector2D(BoxW, BoxH), 2, C.Gold, 0.f, 0.90f);
	if (!StoryDecorName.IsEmpty())
	{
		Faded.TextCentered(FVector2D(Pos.X + BoxW * 0.5, Pos.Y + 18.0), StoryDecorName, Ctx->Style().Title(14.f, true, 2), C.GoldBright);
	}
	const FSlateFontInfo DescFont = Ctx->Style().Body(13.f, false, 1);
	for (int32 i = 0; i < StoryDecorLines.Num(); ++i)
	{
		Faded.TextCentered(FVector2D(Pos.X + BoxW * 0.5, Pos.Y + 38.0 + i * LineH), StoryDecorLines[i], DescFont, C.Parchment);
	}
	P.Layer = Faded.Layer;
}

void SAbyssNotices::PaintLoot(FAbyssPainter& P, const FVector2D& Size, double Now) const
{
	// expire
	Loot.RemoveAll([Now](const FLootNotice& Notice) { return Now - Notice.Start > 3.6; });
	const bool bTouch = Ctx->IsTouch();
	const double Scale = bTouch ? 1.45 : 1.0;
	const FVector2D CardSize(236.0 * Scale, 34.0 * Scale);
	// desktop anchor (1032, 674) on the right edge; touch (388, 572) on the left
	const FVector2D Anchor = bTouch ? FVector2D(388.0, Size.Y - 148.0) : FVector2D(Size.X - 248.0, Size.Y - 46.0);
	for (int32 Index = 0; Index < Loot.Num(); ++Index)
	{
		const FLootNotice& Notice = Loot[Index];
		const double T = Now - Notice.Start;
		// older notices slide up by 40 px in 150 ms when a new one arrives
		const double Rise = 40.0 * Scale * Index;
		const float In = AbyssEase::CubicOut(AbyssEase::Clamp01(static_cast<float>(T / 0.22)));
		const float Out = T > 3.2 ? 1.f - AbyssEase::Clamp01(static_cast<float>((T - 3.2) / 0.4)) : 1.f;
		const float Alpha = In * Out;
		if (Alpha <= 0.f)
		{
			continue;
		}
		const FVector2D Pos = Anchor + FVector2D(24.0 * (1.0 - In), -Rise);
		FAbyssPainter Faded = P;
		Faded.Tint = P.Tint * FLinearColor(1.f, 1.f, 1.f, Alpha);
		Faded.Frame(Pos, CardSize, 1, Notice.Color, 0.f, 0.95f);
		const float SlotSize = static_cast<float>(26.0 * Scale);
		SAbyssItemSlot::PaintItem(Faded, *Ctx, Pos + FVector2D(5.0 * Scale, (CardSize.Y - SlotSize) * 0.5), SlotSize, &Notice.Item, false);
		const FSlateFontInfo Font = Ctx->Style().Body(static_cast<float>(12.0 * Scale), true, 2);
		const FVector2D LabelSize = FAbyssPainter::Measure(Notice.Label, Font);
		const double MaxW = CardSize.X - SlotSize - 18.0 * Scale;
		const double Squeeze = LabelSize.X > MaxW ? MaxW / LabelSize.X : 1.0;
		Faded.TextCentered(Pos + FVector2D(SlotSize + 10.0 * Scale + FMath::Min(LabelSize.X, MaxW) * 0.5, CardSize.Y * 0.5), Notice.Label, Font,
			Notice.Color, static_cast<float>(Squeeze));
		P.Layer = Faded.Layer;
	}
}

void SAbyssNotices::PaintBanners(FAbyssPainter& P, const FVector2D& Size, double Now) const
{
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const double CenterX = Size.X * 0.5;

	// zone banner at 32 % height: name 28 px Cinzel #c0934a, Lv line 16 px #8a7a5a, two 120 px rules
	if (ZoneBanner.IsSet())
	{
		const double T = Now - ZoneBanner->Start;
		const float Alpha = AbyssNotices_Envelope(T, 0.8, 3.0, 0.8);
		if (T > 3.8)
		{
			ZoneBanner.Reset();
		}
		else if (Alpha > 0.f)
		{
			const double Y = Size.Y * 0.32;
			const FLinearColor Gold = FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xc0934a), Alpha);
			P.TextCentered(FVector2D(CenterX, Y), ZoneBanner->Title, Ctx->Style().Title(28.f, true, 3), Gold);
			P.TextCentered(FVector2D(CenterX, Y + 32.0), ZoneBanner->Subtitle, Ctx->Style().Title(16.f, false, 2),
				FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x8a7a5a), Alpha));
			P.Line(FVector2D(CenterX - 200.0, Y + 16.0), FVector2D(CenterX - 80.0, Y + 16.0), Gold, 1.f);
			P.Line(FVector2D(CenterX + 80.0, Y + 16.0), FVector2D(CenterX + 200.0, Y + 16.0), Gold, 1.f);
		}
	}

	// Immersive v0.40: Gothic ember-gold level-up banner (burnished antique gold + obsidian vignette band + filigree rules
	// + rising golden sparks, elevated cleanly above the hero silhouette at 17.5% viewport height).
	{
		const double T = Now - LevelUpStart;
		if (T >= 0.0 && T < 3.4)
		{
			const float InAlpha = AbyssEase::Clamp01(static_cast<float>(T / 0.28));
			const float Pop = 0.84f + 0.16f * AbyssEase::BackOut(AbyssEase::Clamp01(static_cast<float>(T / 0.42)));
			const float FadeOut = T > 2.65 ? 1.f - AbyssEase::Clamp01(static_cast<float>((T - 2.65) / 0.75)) : 1.f;
			const float Alpha = InAlpha * FadeOut;
			const double Rise = T > 2.65 ? 16.0 * AbyssEase::Clamp01(static_cast<float>((T - 2.65) / 0.75)) : 0.0;
			const double Y = Size.Y * 0.175 - Rise;

			// Soft obsidian gradient backing ribbon (no harsh boxy outline)
			const double BandW = 380.0;
			const FLinearColor BandMid(0.05f, 0.03f, 0.02f, 0.68f * Alpha);
			const FLinearColor BandEdge(0.05f, 0.03f, 0.02f, 0.f);
			P.ColoredQuad(FVector2D(CenterX - BandW * 0.5, Y - 24.0), FVector2D(BandW * 0.5, 96.0), BandEdge, BandMid, BandMid, BandEdge);
			P.ColoredQuad(FVector2D(CenterX, Y - 24.0), FVector2D(BandW * 0.5, 96.0), BandMid, BandEdge, BandEdge, BandMid);

			// Subtle warm crimson-ember halo behind the forged crest
			P.Glow(FVector2D(CenterX, Y + 14.0), 145.f * Pop, FLinearColor(0.85f, 0.34f, 0.12f, 0.16f * Alpha), 10);

			// Antique gold filigree rules with center diamond accents
			const FLinearColor Filigree = FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xc29248), 0.85f * Alpha);
			const double RuleHalf = 158.0 * Pop;
			P.Line(FVector2D(CenterX - RuleHalf, Y - 22.0), FVector2D(CenterX - 12.0, Y - 22.0), Filigree, 1.2f);
			P.Line(FVector2D(CenterX + 12.0, Y - 22.0), FVector2D(CenterX + RuleHalf, Y - 22.0), Filigree, 1.2f);
			P.Diamond(FVector2D(CenterX, Y - 22.0), 6.f, Filigree);

			P.Line(FVector2D(CenterX - RuleHalf * 0.72, Y + 48.0), FVector2D(CenterX + RuleHalf * 0.72, Y + 48.0),
				FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x9a7034), 0.65f * Alpha), 1.f);

			// Rising golden ember sparks (10 deterministic particles drifting upward)
			for (int32 SparkIdx = 0; SparkIdx < 10; ++SparkIdx)
			{
				const double Phase = FMath::Fmod(T * (0.55 + 0.09 * (SparkIdx % 4)) + SparkIdx * 0.17, 1.0);
				const double SpreadX = (static_cast<double>(SparkIdx) - 4.5) * 32.0 + FMath::Sin(T * 3.5 + SparkIdx * 1.3) * 10.0;
				const double SparkY = Y + 46.0 - Phase * 78.0;
				const float SparkAlpha = Alpha * FMath::Sin(static_cast<float>(UE_PI * Phase)) * 0.85f;
				P.Circle(FVector2D(CenterX + SpreadX, SparkY), 1.4f + (SparkIdx % 2) * 0.7f,
					FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xf6cf7c), SparkAlpha));
			}

			// Forged ivory-gold title & burnished antique-gold level line (refined 2px dark shadow, no arcade yellow)
			const FLinearColor TitleShadow = FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x1a0e06), 0.9f * Alpha);
			const FSlateFontInfo TitleFont = Ctx->Style().Font(EAbyssFontFace::Title, 30.f, true, 2, TitleShadow);
			P.TextCentered(FVector2D(CenterX, Y + 4.0), Ctx->LocOrStr("zone.levelUp.text", TEXT("Level Up!")),
				TitleFont, FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xf5dfb0), Alpha), Pop);
			P.TextCentered(FVector2D(CenterX, Y + 34.0),
				Ctx->LocArgsOrStr("zone.levelUp.level", TEXT("Level {level}"), { FAbyssUiContext::Arg("level", LevelUpLevel) }),
				Ctx->Style().Title(17.f, true, 2), FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xcfa258), Alpha));
			P.TextCentered(FVector2D(CenterX, Y + 60.0),
				Ctx->LocOrStr("ui.levelUp.hint", TEXT("[C] Spend Stat Points \x00B7 [K] Upgrade Skills")),
				Ctx->Style().Body(12.f, false, 1), FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xd8ccb6), Alpha * 0.88f));
		}
	}

	// centre banners (quest complete at 22 % height, discovery / coming soon at 30 %), one at a time
	Banners.RemoveAll([Now](const FBanner& Banner) { return Now > Banner.Start + Banner.Duration; });
	if (Banners.Num() > 0)
	{
		const FBanner& Banner = Banners[0];
		const double T = Now - Banner.Start;
		if (T >= 0.0)
		{
			const bool bQuest = Banner.Kind == abyss::BannerKind::QuestComplete;
			const float Alpha = bQuest ? AbyssNotices_Envelope(T, 0.5, 3.5, 0.6) : AbyssNotices_Envelope(T, 0.4, 3.0, 0.6);
			const double Y = Size.Y * (bQuest ? 0.22 : 0.30);
			// Wrapped lines stack downward from today's single-line positions (title rows 24 / 28 px apart, subtitle rows
			// 19 px); a banner whose lines all fit draws exactly as before.
			const TArray<FString>& TitleLines = Banner.TitleLines;         // filled in ShowBanner (never empty)
			const TArray<FString>& SubtitleLines = Banner.SubtitleLines;
			const double SubtitleStep = 19.0;
			if (bQuest)
			{
				const double TitleStep = 24.0;
				const double TitleExtra = TitleStep * FMath::Max(0, TitleLines.Num() - 1);
				P.TextCentered(FVector2D(CenterX, Y), Ctx->LocOrStr("zone.questComplete", TEXT("Quest complete!")), Ctx->Style().Title(26.f, true, 3),
					FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xf1c40f), Alpha));
				for (int32 Line = 0; Line < TitleLines.Num(); ++Line)
				{
					P.TextCentered(FVector2D(CenterX, Y + 32.0 + TitleStep * Line), TitleLines[Line], Ctx->Style().Body(18.f, true, 3),
						FAbyssUiStyle::WithAlpha(C.Parchment, Alpha));
				}
				for (int32 Line = 0; Line < SubtitleLines.Num(); ++Line)
				{
					P.TextCentered(FVector2D(CenterX, Y + 58.0 + TitleExtra + SubtitleStep * Line), SubtitleLines[Line], Ctx->Style().Body(14.f, false, 2),
						FAbyssUiStyle::WithAlpha(C.TextSoft, Alpha));
				}
			}
			else
			{
				const double TitleStep = 28.0;
				const double TitleExtra = TitleStep * FMath::Max(0, TitleLines.Num() - 1);
				const FLinearColor Color = Banner.Kind == abyss::BannerKind::ComingSoon ? C.Heading : FAbyssUiStyle::Rgb(0x9fe0ff);
				P.Divider(FVector2D(CenterX, Y - 22.0), 260.f, true, FAbyssUiStyle::WithAlpha(C.Gold, Alpha));
				for (int32 Line = 0; Line < TitleLines.Num(); ++Line)
				{
					P.TextCentered(FVector2D(CenterX, Y + TitleStep * Line), TitleLines[Line], Ctx->Style().Title(22.f, true, 3),
						FAbyssUiStyle::WithAlpha(Color, Alpha));
				}
				for (int32 Line = 0; Line < SubtitleLines.Num(); ++Line)
				{
					P.TextCentered(FVector2D(CenterX, Y + 28.0 + TitleExtra + SubtitleStep * Line), SubtitleLines[Line], Ctx->Style().Body(14.f, false, 2),
						FAbyssUiStyle::WithAlpha(C.TextSoft, Alpha));
				}
				const double SubtitleH = SubtitleLines.Num() > 0 ? 22.0 + SubtitleStep * (SubtitleLines.Num() - 1) : 0.0;
				P.Divider(FVector2D(CenterX, Y + 22.0 + TitleExtra + SubtitleH), 260.f, false, FAbyssUiStyle::WithAlpha(C.Gold, Alpha));
			}
		}
	}

	// death text (combat-feel 13.3): big centred text, fade in 250 ms, out 250 ms at the respawn
	if (DeathStart > 0.0)
	{
		const double In = AbyssEase::Clamp01(static_cast<float>((Now - DeathStart) / 0.25));
		double Alpha = In;
		if (DeathEnd >= DeathStart)
		{
			Alpha *= 1.0 - AbyssEase::Clamp01(static_cast<float>((Now - DeathEnd) / 0.25));
			if (Now - DeathEnd > 0.25)
			{
				DeathStart = -100.0;
			}
		}
		if (Alpha > 0.0)
		{
			P.TextCentered(FVector2D(CenterX, Size.Y * 0.42), Ctx->LocOrStr("zone.death.text", TEXT("You died")), Ctx->Style().Title(44.f, true, 4),
				FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xd03a2a), static_cast<float>(Alpha)));
		}
	}
}

void SAbyssNotices::PaintToasts(FAbyssPainter& P, const FVector2D& Size, double Now) const
{
	Toasts.RemoveAll([Now](const FToast& Toast) { return Now - Toast.Start > 2.4; });
	double Y = Size.Y * 0.16;
	for (const FToast& Toast : Toasts)
	{
		const double T = Now - Toast.Start;
		const float Alpha = AbyssNotices_Envelope(T, 0.15, 2.0, 0.4);
		if (Alpha <= 0.f)
		{
			continue;
		}
		const FSlateFontInfo Font = Ctx->Style().Body(15.f, true, 2);
		const FVector2D TextSize = FAbyssPainter::Measure(Toast.Text, Font);
		const FVector2D BoxSize(TextSize.X + 36.0, 30.0);
		const FVector2D Pos(Size.X * 0.5 - BoxSize.X * 0.5, Y);
		FAbyssPainter Faded = P;
		Faded.Tint = P.Tint * FLinearColor(1.f, 1.f, 1.f, Alpha);
		Faded.Frame(Pos, BoxSize, 2, Toast.Color, 0.f, 0.92f);
		Faded.TextCentered(Pos + BoxSize * 0.5, Toast.Text, Font, Toast.Color);
		P.Layer = Faded.Layer;
		Y += 36.0;
	}
}

void SAbyssNotices::PaintAchievement(FAbyssPainter& P, const FVector2D& Size, double Now) const
{
	if (Achievements.Num() == 0)
	{
		return;
	}
	FAchievementToast& Toast = Achievements[0];
	if (Toast.Start < 0.0)
	{
		Toast.Start = Now;
	}
	const double T = Now - Toast.Start;
	if (T > 3.8)
	{
		Achievements.RemoveAt(0);
		return;
	}
	// 360x62 at (460, 60 -> 70): in 400 ms Back.easeOut; at 3500 ms out (alpha 0, y -> 40) over 300 ms
	float Alpha = AbyssEase::Clamp01(static_cast<float>(T / 0.4));
	double Y = 60.0 + 10.0 * AbyssEase::BackOut(Alpha);
	if (T > 3.5)
	{
		const float Out = AbyssEase::Clamp01(static_cast<float>((T - 3.5) / 0.3));
		Alpha = 1.f - Out;
		Y = 70.0 - 30.0 * Out;
	}
	const FVector2D BoxSize(360.0, 62.0);
	const FVector2D Pos(Size.X * 0.5 - BoxSize.X * 0.5, Y);
	FAbyssPainter Faded = P;
	Faded.Tint = P.Tint * FLinearColor(1.f, 1.f, 1.f, Alpha);
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	Faded.Frame(Pos, BoxSize, 1, C.GoldBright, 0.f, 0.96f);
	const FVector2D Medal = Pos + FVector2D(31.0, 31.0);
	Faded.Circle(Medal, 20.f, C.GoldDark, C.Gold, 2.f);
	Faded.Star(Medal, 12.f, 5.f, C.GoldBright);
	Faded.Text(Pos + FVector2D(60.0, 10.0), Toast.Title, Ctx->Style().Body(14.f, true, 2), C.GoldBright);
	Faded.Text(Pos + FVector2D(60.0, 34.0), Toast.Detail, Ctx->Style().Body(11.f, false, 1), C.TextSoft);
	P.Layer = Faded.Layer;
}
