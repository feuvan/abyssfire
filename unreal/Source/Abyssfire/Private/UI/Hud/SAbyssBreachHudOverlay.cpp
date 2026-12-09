#include "UI/Hud/SAbyssBreachHudOverlay.h"

#include "UI/AbyssUiStyle.h"
#include "UI/Core/AbyssUiDraw.h"

namespace
{
	FString AbyssBreachHud_RomanTier(int32 Tier)
	{
		switch (FMath::Clamp(Tier, 1, 3))
		{
		case 1: return TEXT("I");
		case 2: return TEXT("II");
		default: return TEXT("III");
		}
	}

	FLinearColor AbyssBreachHud_TierColor(int32 Tier)
	{
		switch (FMath::Clamp(Tier, 1, 3))
		{
		case 1: return FAbyssUiStyle::Rgb(0xc068ff);
		case 2: return FAbyssUiStyle::Rgb(0xe8489c);
		default: return FAbyssUiStyle::Rgb(0xff3864);
		}
	}
}

void SAbyssBreachHudOverlay::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	Ctx = InContext;
	SetVisibility(EVisibility::Collapsed);
}

void SAbyssBreachHudOverlay::Sync(const abyss::Snapshot& Snap)
{
	const bool bShow = Snap.breach.active && !Snap.cinematic;
	if (!bShow)
	{
		if (bActive)
		{
			bActive = false;
			SetVisibility(EVisibility::Collapsed);
		}
		return;
	}
	if (!bActive)
	{
		bActive = true;
		SetVisibility(EVisibility::HitTestInvisible);
	}
	bVisualDirty = false;
	bBossBarVisible = Snap.bossBar.show;
	bTargetVisible = (Snap.hero.target != abyss::kNoEntity || Snap.hero.indicator != abyss::kNoEntity);
	Wave = FMath::Max(1, Snap.breach.wave);
	MaxWaves = FMath::Max(1, Snap.breach.maxWaves);
	MonstersRemaining = FMath::Max(0, Snap.breach.monstersRemaining);
	InstabilityTier = FMath::Clamp(Snap.breach.instabilityTier, 1, 3);
	BreachShards = FMath::Max(0, Snap.breach.breachShards);
	TimeRemainingMs = FMath::Max(0.0, Snap.breach.timeRemainingMs);
	TotalDurationMs = FMath::Max(1.0, Snap.breach.totalDurationMs);
}

int32 SAbyssBreachHudOverlay::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (!bActive || !Ctx.IsValid())
	{
		return LayerId;
	}

	const FVector2D LocalSize(AllottedGeometry.GetLocalSize());
	if (LocalSize.X < 300.0 || LocalSize.Y < 160.0)
	{
		return LayerId;
	}

	FAbyssPainter P(AllottedGeometry, OutDrawElements, LayerId, InWidgetStyle, Ctx->Style());
	const FAbyssUiPalette& C = Ctx->Style().Colors();
	const bool bChampionWave = (Wave >= MaxWaves);
	const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(Ctx->Now()) * (bChampionWave ? 5.2f : 3.2f));
	const FLinearColor TierAccent = AbyssBreachHud_TierColor(InstabilityTier);
	const FLinearColor BorderCol = bChampionWave
		? FMath::Lerp(FAbyssUiStyle::Rgb(0xff3864), FAbyssUiStyle::Rgb(0xffc248), 0.35f + 0.35f * Pulse)
		: FMath::Lerp(FAbyssUiStyle::Rgb(0x9a36d8), TierAccent, 0.55f + 0.30f * Pulse);

	const double PanelW = 416.0;
	const double PanelH = bChampionWave ? 104.0 : 88.0;
	// Clear TargetFrame (Y=10..44) and BossBar (Y=48..84) cleanly while staying top-center.
	const double TopY = bBossBarVisible ? 92.0 : (bTargetVisible ? 52.0 : 14.0);
	const FVector2D PanelPos((LocalSize.X - PanelW) * 0.5, TopY);
	const FVector2D PanelSize(PanelW, PanelH);

	// Outer crimson-violet storm glow & dark obsidian plate
	P.RoundBox(PanelPos - FVector2D(3.0, 3.0), PanelSize + FVector2D(6.0, 6.0),
		FAbyssUiStyle::WithAlpha(TierAccent, 0.14f + 0.08f * Pulse), 10.f);
	P.RoundBox(PanelPos, PanelSize, FLinearColor(0.055f, 0.022f, 0.085f, 0.90f), 8.f,
		FAbyssUiStyle::WithAlpha(BorderCol, 0.88f), 1.6f);
	P.RoundBox(PanelPos + FVector2D(2.0, 2.0), PanelSize - FVector2D(4.0, 4.0),
		FLinearColor::Transparent, 6.f, FAbyssUiStyle::WithAlpha(C.Gold, 0.25f), 1.f);

	// Top decorative crimson-violet top accent strip
	P.Box(PanelPos + FVector2D(18.0, 1.0), FVector2D(PanelW - 36.0, 2.0), FAbyssUiStyle::WithAlpha(BorderCol, 0.85f));

	// Left Breach Fissure emblem
	const FVector2D EmblemPos = PanelPos + FVector2D(12.0, 10.0);
	const FVector2D EmblemCenter = EmblemPos + FVector2D(14.0, 14.0);
	P.Circle(EmblemCenter, 14.f, FLinearColor(0.10f, 0.03f, 0.15f, 0.92f), FAbyssUiStyle::WithAlpha(BorderCol, 0.9f), 1.3f);
	if (const FSlateBrush* FissureIcon = Ctx->TextureBrush(FName(TEXT("icon_breach_fissure")), false))
	{
		P.Brush(EmblemPos + FVector2D(2.0, 2.0), FVector2D(24.0, 24.0), FissureIcon, FLinearColor::White);
	}
	else
	{
		P.Diamond(EmblemCenter, 8.f, TierAccent);
	}

	// Row 1: Title + Wave X/3 + Instability Tier I..III pill
	const FSlateFontInfo TitleFont = Ctx->Style().Title(13.f, true, 2);
	const FSlateFontInfo PillFont = Ctx->Style().Body(11.f, true, 1);
	const FString TitleStr = Ctx->LocOrStr("breach.title", TEXT("Breach Fissure Incursion"));
	P.Text(PanelPos + FVector2D(46.0, 9.0), TitleStr, TitleFont, FAbyssUiStyle::Rgb(0xf8e6ff));

	const FString WaveStr = Ctx->LocArgsOrStr("breach.hud.wave", TEXT("Wave {wave}/{max}"),
		{ FAbyssUiContext::Arg("wave", Wave), FAbyssUiContext::Arg("max", MaxWaves) });
	const FString InstStr = Ctx->LocArgsOrStr("breach.hud.instability", TEXT("Breach Instability Tier {tier}"),
		{ FAbyssUiContext::Arg("tier", AbyssBreachHud_RomanTier(InstabilityTier)) });
	const FVector2D InstSize = FAbyssPainter::Measure(InstStr, PillFont);
	const double InstW = InstSize.X + 14.0;
	const FVector2D InstPos(PanelPos.X + PanelW - 12.0 - InstW, PanelPos.Y + 8.0);
	P.RoundBox(InstPos, FVector2D(InstW, 19.0), FAbyssUiStyle::WithAlpha(TierAccent, 0.24f), 4.f,
		FAbyssUiStyle::WithAlpha(TierAccent, 0.85f), 1.f);
	P.TextCentered(InstPos + FVector2D(InstW * 0.5, 9.5), InstStr, PillFont, FAbyssUiStyle::Rgb(0xffe8f4));

	const FVector2D WaveSize = FAbyssPainter::Measure(WaveStr, PillFont);
	const double WaveW = WaveSize.X + 14.0;
	const FVector2D WavePos(InstPos.X - 6.0 - WaveW, PanelPos.Y + 8.0);
	P.RoundBox(WavePos, FVector2D(WaveW, 19.0),
		bChampionWave ? FLinearColor(0.32f, 0.06f, 0.14f, 0.90f) : FLinearColor(0.14f, 0.07f, 0.22f, 0.88f),
		4.f, bChampionWave ? FAbyssUiStyle::Rgb(0xffc248) : FAbyssUiStyle::Rgb(0xc678ff), 1.f);
	P.TextCentered(WavePos + FVector2D(WaveW * 0.5, 9.5), WaveStr, PillFont,
		bChampionWave ? FAbyssUiStyle::Rgb(0xffdf7e) : FAbyssUiStyle::Rgb(0xf0d6ff));

	double CursorY = PanelPos.Y + 32.0;

	// Optional Wave 3 Breach Herald Champion callout banner
	if (bChampionWave)
	{
		const FString ChampStr = Ctx->LocOrStr("breach.hud.championWave", TEXT("Final Wave · Breach Herald Champion"));
		const FSlateFontInfo ChampFont = Ctx->Style().Body(11.5f, true, 2);
		const FVector2D ChampPos(PanelPos.X + 46.0, CursorY - 1.0);
		const FVector2D ChampBox(PanelW - 58.0, 18.0);
		P.RoundBox(ChampPos, ChampBox, FLinearColor(0.30f, 0.05f, 0.12f, 0.72f + 0.16f * Pulse), 4.f,
			FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0xffb848), 0.75f + 0.20f * Pulse), 1.f);
		P.TextCentered(ChampPos + ChampBox * 0.5, ChampStr, ChampFont, FAbyssUiStyle::Rgb(0xffe084));
		CursorY += 21.0;
	}

	// Countdown Progress Bar (smooth crimson-violet fill, shifts urgent red under 15s)
	const double Ratio = FMath::Clamp(TimeRemainingMs / TotalDurationMs, 0.0, 1.0);
	const double SecLeft = TimeRemainingMs / 1000.0;
	const bool bUrgent = SecLeft <= 15.0;
	const FVector2D BarPos(PanelPos.X + 14.0, CursorY + 2.0);
	const FVector2D BarSize(PanelW - 28.0, 14.0);
	P.RoundBox(BarPos, BarSize, FLinearColor(0.02f, 0.01f, 0.04f, 0.92f), 4.f,
		FAbyssUiStyle::WithAlpha(BorderCol, 0.55f), 1.f);
	if (Ratio > 0.005)
	{
		const double FillW = FMath::Max(6.0, (BarSize.X - 4.0) * Ratio);
		const FLinearColor FillCol = bUrgent
			? FMath::Lerp(FAbyssUiStyle::Rgb(0xe82848), FAbyssUiStyle::Rgb(0xff7848), Pulse)
			: FMath::Lerp(FAbyssUiStyle::Rgb(0x9b36e0), FAbyssUiStyle::Rgb(0xf03888), 0.55f);
		P.RoundBox(BarPos + FVector2D(2.0, 2.0), FVector2D(FillW, BarSize.Y - 4.0), FillCol, 3.f);
		// Subtle highlight band along the upper half of the bar
		P.Box(BarPos + FVector2D(3.0, 2.5), FVector2D(FMath::Max(2.0, FillW - 2.0), 3.0), FLinearColor(1.f, 0.85f, 0.95f, 0.28f));
	}
	const FString TimerStr = Ctx->LocArgsOrStr("breach.hud.timer", TEXT("Time Left: {sec}s"),
		{ FAbyssUiContext::Arg("sec", static_cast<int64>(FMath::CeilToInt(static_cast<float>(SecLeft)))) });
	const FSlateFontInfo BarFont = Ctx->Style().Body(10.5f, true, 2);
	P.TextCentered(BarPos + BarSize * 0.5, TimerStr, BarFont, bUrgent ? FAbyssUiStyle::Rgb(0xffe0a8) : FLinearColor::White);

	// Bottom row: Hostiles Remaining (left) + Breach Shards Counter with icon_breach_shard (right)
	const double FooterY = BarPos.Y + BarSize.Y + 6.0;
	const FSlateFontInfo StatFont = Ctx->Style().Body(11.5f, true, 1);
	const FString EnemiesStr = Ctx->LocArgsOrStr("breach.hud.enemies", TEXT("Hostiles Left: {count}"),
		{ FAbyssUiContext::Arg("count", MonstersRemaining) });
	P.Text(FVector2D(PanelPos.X + 16.0, FooterY), EnemiesStr, StatFont, FAbyssUiStyle::Rgb(0xffb8cc));

	const FString ShardsStr = Ctx->LocArgsOrStr("breach.hud.shards", TEXT("Breach Shards: {shards}"),
		{ FAbyssUiContext::Arg("shards", BreachShards) });
	const FVector2D ShardsSize = FAbyssPainter::Measure(ShardsStr, StatFont);
	const double ShardsRightX = PanelPos.X + PanelW - 16.0;
	P.Text(FVector2D(ShardsRightX - ShardsSize.X, FooterY), ShardsStr, StatFont, FAbyssUiStyle::Rgb(0xe4b4ff));
	if (const FSlateBrush* ShardIcon = Ctx->TextureBrush(FName(TEXT("icon_breach_shard")), false))
	{
		P.Brush(FVector2D(ShardsRightX - ShardsSize.X - 20.0, FooterY - 1.5), FVector2D(16.0, 16.0), ShardIcon, FLinearColor::White);
	}

	return P.Layer;
}
