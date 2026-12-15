#include "UI/Hud/SAbyssDebugOverlay.h"

#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "RHIStats.h"
#include "RenderTimer.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#include <algorithm>

#include "Camera/AbyssCameraRig.h"
#include "Framework/AbyssGameInstance.h"
#include "Framework/AbyssPerfProbe.h"
#include "Platform/AbyssSettings.h"
#include "UI/AbyssUiStyle.h"
#include "UI/Core/AbyssUiDraw.h"
#include "UI/Widgets/AbyssUiWidgets.h"
#include "Vfx/AbyssVfxSystem.h"

namespace
{
	FString FormatCountCompact(int32 Value)
	{
		if (Value >= 1000000)
		{
			return FString::Printf(TEXT("%.2fM"), static_cast<double>(Value) / 1000000.0);
		}
		if (Value >= 1000)
		{
			return FString::Printf(TEXT("%.1fK"), static_cast<double>(Value) / 1000.0);
		}
		return FString::FromInt(Value);
	}
}

void SAbyssDebugOverlay::Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext)
{
	Ctx = InContext;
	SetVisibility(EVisibility::Collapsed);

	const FAbyssUiStyle& Style = Ctx->Style();
	const FAbyssUiPalette& C = Style.Colors();
	const FSlateFontInfo HeadFont = Style.Body(12.f, true, 1);
	const FSlateFontInfo LineFont = Style.Body(10.5f, false, 1);
	const FSlateFontInfo TagFont = Style.Body(10.f, false, 1);

	const FLinearColor FillColor = FAbyssUiStyle::WithAlpha(FAbyssUiStyle::Rgb(0x0a090e), 0.78f);
	const FLinearColor BorderColor = FAbyssUiStyle::WithAlpha(C.GoldDark, 0.65f);
	const FLinearColor SecondaryColor = C.TextSoft;
	const FLinearColor MutedColor = C.Muted;

	ChildSlot
	[
		SNew(SBox)
		.MinDesiredWidth(286.f)
		.Visibility(EVisibility::HitTestInvisible)
		[
			SNew(SOverlay)
			.Visibility(EVisibility::HitTestInvisible)
			+ SOverlay::Slot()
			[
				SNew(SAbyssCanvas, InContext, [FillColor, BorderColor](FAbyssPainter& P, const FVector2D& LocalSize)
				{
					P.RoundBox(FVector2D::ZeroVector, LocalSize, FillColor, 4.f, BorderColor, 1.f);
				})
				.Visibility(EVisibility::HitTestInvisible)
			]
			+ SOverlay::Slot()
			.Padding(FMargin(8.f, 6.f, 8.f, 6.f))
			[
				SNew(SVerticalBox)
				.Visibility(EVisibility::HitTestInvisible)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.f, 0.f, 0.f, 2.f))
				[
					SNew(SHorizontalBox)
					.Visibility(EVisibility::HitTestInvisible)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SAssignNew(FpsLine, STextBlock)
						.Font(HeadFont)
						.ColorAndOpacity(FSlateColor(C.Good))
						.Text(FText::GetEmpty())
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(8.f, 0.f, 0.f, 0.f))
					[
						SNew(STextBlock)
						.Font(TagFont)
						.ColorAndOpacity(FSlateColor(MutedColor))
						.Text(FText::AsCultureInvariant(TEXT("[`]")))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.f, 1.f, 0.f, 0.f))
				[
					SAssignNew(ThreadLine, STextBlock)
					.Font(LineFont)
					.ColorAndOpacity(FSlateColor(SecondaryColor))
					.Text(FText::GetEmpty())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.f, 1.f, 0.f, 0.f))
				[
					SAssignNew(RenderLine, STextBlock)
					.Font(LineFont)
					.ColorAndOpacity(FSlateColor(SecondaryColor))
					.Text(FText::GetEmpty())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.f, 1.f, 0.f, 0.f))
				[
					SAssignNew(SystemLine, STextBlock)
					.Font(LineFont)
					.ColorAndOpacity(FSlateColor(SecondaryColor))
					.Text(FText::GetEmpty())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.f, 1.f, 0.f, 0.f))
				[
					SAssignNew(BudgetLine, STextBlock)
					.Font(LineFont)
					.ColorAndOpacity(FSlateColor(SecondaryColor))
					.Text(FText::GetEmpty())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.f, 1.f, 0.f, 0.f))
				[
					SAssignNew(WorldLine, STextBlock)
					.Font(LineFont)
					.ColorAndOpacity(FSlateColor(MutedColor))
					.Text(FText::GetEmpty())
				]
			]
		]
	];
}

void SAbyssDebugOverlay::Reset()
{
	RingHead = 0;
	RingCount = 0;
	SmoothGameMs = 0.0;
	SmoothRenderMs = 0.0;
	SmoothGpuMs = 0.0;
	bHasThreadSample = false;
	NextRefreshTime = -1.0;
	CachedCameraRig.Reset();
}

void SAbyssDebugOverlay::Sync(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame)
{
	const UAbyssGameInstance* GameInstance = Ctx.IsValid() ? Ctx->GetGameInstance() : nullptr;
	const bool bEnabled = GameInstance != nullptr && GameInstance->GetUserSettings().bShowDebugHud;
	if (!bEnabled)
	{
		if (bWasShown)
		{
			SetVisibility(EVisibility::Collapsed);
			bWasShown = false;
		}
		return;
	}

	if (!bWasShown)
	{
		Reset();
		SetVisibility(EVisibility::HitTestInvisible);
		bWasShown = true;
	}

	const double FrameMs = FMath::Clamp(Frame.RealDeltaMs, 0.1, 1000.0);
	FrameMsRing[RingHead] = FrameMs;
	RingHead = (RingHead + 1) % RingCapacity;
	RingCount = FMath::Min(RingCount + 1, RingCapacity);

	const double GameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
	const double RenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	const double GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
	if (!bHasThreadSample)
	{
		SmoothGameMs = GameMs;
		SmoothRenderMs = RenderMs;
		SmoothGpuMs = GpuMs;
		bHasThreadSample = true;
	}
	else
	{
		constexpr double Alpha = 0.15;
		SmoothGameMs += (GameMs - SmoothGameMs) * Alpha;
		SmoothRenderMs += (RenderMs - SmoothRenderMs) * Alpha;
		SmoothGpuMs += (GpuMs - SmoothGpuMs) * Alpha;
	}

	const double Now = Ctx->Now();
	if (NextRefreshTime < 0.0 || Now >= NextRefreshTime)
	{
		RefreshLines(Snap, Frame);
		NextRefreshTime = Now + 0.25;
	}
}

AAbyssCameraRig* SAbyssDebugOverlay::ResolveCameraRig()
{
	if (AAbyssCameraRig* Existing = CachedCameraRig.Get())
	{
		return Existing;
	}
	const UAbyssGameInstance* GameInstance = Ctx.IsValid() ? Ctx->GetGameInstance() : nullptr;
	UWorld* World = GameInstance != nullptr ? GameInstance->GetWorld() : nullptr;
	if (World == nullptr)
	{
		return nullptr;
	}
	TActorIterator<AAbyssCameraRig> It(World);
	if (It)
	{
		CachedCameraRig = *It;
		return *It;
	}
	return nullptr;
}

void SAbyssDebugOverlay::RefreshLines(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame)
{
	// 1) FPS / 1% Low / average frame time
	double SumMs = 0.0;
	double Sorted[RingCapacity];
	const int32 Count = FMath::Max(1, RingCount);
	for (int32 i = 0; i < RingCount; ++i)
	{
		const double Sample = FrameMsRing[i];
		SumMs += Sample;
		Sorted[i] = Sample;
	}
	if (RingCount == 0)
	{
		Sorted[0] = 16.67;
		SumMs = 16.67;
	}
	std::sort(Sorted, Sorted + Count);
	const double AvgMs = SumMs / static_cast<double>(Count);
	const int32 P99Index = FMath::Clamp(FMath::FloorToInt(static_cast<double>(Count) * 0.99), 0, Count - 1);
	const double P99Ms = FMath::Max(0.1, Sorted[P99Index]);

	const double AvgFps = 1000.0 / FMath::Max(0.1, AvgMs);
	const double Low1Fps = 1000.0 / P99Ms;

	const FLinearColor FpsColor = AvgFps >= 55.0
		? FAbyssUiStyle::Rgb(0x6ee798)
		: (AvgFps >= 35.0 ? FAbyssUiStyle::Rgb(0xf6c453) : FAbyssUiStyle::Rgb(0xf87171));
	FpsLine->SetColorAndOpacity(FSlateColor(FpsColor));
	FpsLine->SetText(FText::AsCultureInvariant(FString::Printf(
		TEXT("FPS %d  ·  1%% Low %d  ·  %.1f ms"),
		FMath::RoundToInt(AvgFps),
		FMath::RoundToInt(Low1Fps),
		AvgMs)));

	// 2) Game / Render / GPU thread times
	const auto FormatMs = [](double Ms) -> FString
	{
		return Ms > 0.01 ? FString::Printf(TEXT("%.1f ms"), Ms) : FString(TEXT("--"));
	};
	ThreadLine->SetText(FText::AsCultureInvariant(FString::Printf(
		TEXT("GT %s  ·  RT %s  ·  GPU %s"),
		*FormatMs(SmoothGameMs),
		*FormatMs(SmoothRenderMs),
		*FormatMs(SmoothGpuMs))));

	// 3) Draw calls / Primitives + Quality Tier + Viewport + ScreenPercentage
	const UAbyssGameInstance* GameInstance = Ctx->GetGameInstance();
	const TCHAR* TierStr = GameInstance != nullptr ? LexToString(GameInstance->GetQualityTier()) : TEXT("?");
	FIntPoint ViewSize = FIntPoint::ZeroValue;
	if (GEngine != nullptr && GEngine->GameViewport != nullptr && GEngine->GameViewport->Viewport != nullptr)
	{
		ViewSize = GEngine->GameViewport->Viewport->GetSizeXY();
	}
	int32 ScreenPct = 100;
	if (const IConsoleVariable* CVarSp = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
	{
		ScreenPct = FMath::RoundToInt(CVarSp->GetFloat());
	}
	const int32 DrawCalls = GNumDrawCallsRHI[0];
	const int32 Primitives = GNumPrimitivesDrawnRHI[0];
	if (DrawCalls > 0 || Primitives > 0)
	{
		RenderLine->SetText(FText::AsCultureInvariant(FString::Printf(
			TEXT("Draw %d  ·  Tris %s  |  %s · %dx%d (%d%%)"),
			DrawCalls,
			*FormatCountCompact(Primitives),
			TierStr,
			ViewSize.X,
			ViewSize.Y,
			ScreenPct)));
	}
	else
	{
		RenderLine->SetText(FText::AsCultureInvariant(FString::Printf(
			TEXT("Tier %s  ·  %dx%d  ·  Scale %d%%"),
			TierStr,
			ViewSize.X,
			ViewSize.Y,
			ScreenPct)));
	}

	// 4) Physical RAM + Camera telemetry
	const FPlatformMemoryStats MemStats = FPlatformMemory::GetStats();
	const double UsedMb = static_cast<double>(MemStats.UsedPhysical) / (1024.0 * 1024.0);
	if (const AAbyssCameraRig* Rig = ResolveCameraRig())
	{
		SystemLine->SetText(FText::AsCultureInvariant(FString::Printf(
			TEXT("RAM %.0f MB  |  Zoom %.2fx  Yaw %.0f°  Pitch %.0f°"),
			UsedMb,
			Rig->GetZoomFactor(),
			Rig->GetYawDegrees(),
			Rig->GetPitchDegrees())));
	}
	else
	{
		SystemLine->SetText(FText::AsCultureInvariant(FString::Printf(
			TEXT("RAM %.0f MB"), UsedMb)));
	}

	// 4b) Streaming Texture Pool + ISM Debris Batches + Input-to-Dispatch Latency (p50/p95)
	int32 TexPoolMb = 0;
	if (const IConsoleVariable* CVarPool = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.PoolSize")))
	{
		TexPoolMb = CVarPool->GetInt();
	}
	int32 DebrisBatches = 0;
	int32 DebrisChunks = 0;
	if (GameInstance != nullptr)
	{
		if (const UAbyssVfxSystem* Vfx = UAbyssVfxSystem::Get(GameInstance->GetWorld()))
		{
			DebrisBatches = Vfx->GetActiveDebrisDrawCallCount();
			DebrisChunks = Vfx->GetActiveDebrisChunkCount();
		}
	}
	const AbyssSmoothnessRules::FInputLatencySummary InLat = AbyssPerfProbe::GetInputLatencySummary();
	const FString LatText = InLat.Count > 0
		? FString::Printf(TEXT("%.1f/%.1f ms"), InLat.P50Ms, InLat.P95Ms)
		: FString(TEXT("--"));
	BudgetLine->SetText(FText::AsCultureInvariant(FString::Printf(
		TEXT("TexPool %d MB  ·  Debris %db/%dc  ·  InLat %s"),
		TexPoolMb,
		DebrisBatches,
		DebrisChunks,
		*LatText)));

	// 5) Zone / Hero tile pos / Entity counts / Sim steps
	int32 AliveMonsters = 0;
	for (const abyss::MonsterView& M : Snap.monsters)
	{
		if (M.alive)
		{
			++AliveMonsters;
		}
	}
	const FString MapId = UTF8_TO_TCHAR(Snap.zone.mapId.c_str());
	WorldLine->SetText(FText::AsCultureInvariant(FString::Printf(
		TEXT("%s (%.1f, %.1f)  ·  Mon %d/%d  Proj %d  Step %d%s"),
		*MapId,
		Snap.hero.pos.x,
		Snap.hero.pos.y,
		AliveMonsters,
		static_cast<int32>(Snap.monsters.size()),
		static_cast<int32>(Snap.projectiles.size()),
		Frame.StepsThisFrame,
		Frame.bFrozen ? TEXT(" [PAUSE]") : TEXT(""))));
}
