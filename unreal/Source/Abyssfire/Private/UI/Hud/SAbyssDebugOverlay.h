// SAbyssDebugOverlay: lightweight runtime FPS, thread/GPU timing, render, memory, camera and simulation telemetry HUD.
// Toggled via Settings -> Gameplay -> Perf & Debug (`) or via the global ` (Tilde/Backtick, macOS-friendly) / F3
// hotkeys. Completely collapsed with zero per-frame work when disabled.
#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#include "abyss/sim/Snapshot.h"

#include "Framework/AbyssTypes.h"
#include "UI/Core/AbyssUiContext.h"

class AAbyssCameraRig;
class STextBlock;

class SAbyssDebugOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAbyssDebugOverlay) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FAbyssUiContext>& InContext);

	void Sync(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame);
	void Reset();

private:
	static constexpr int32 RingCapacity = 120;

	void RefreshLines(const abyss::Snapshot& Snap, const FAbyssFrameInfo& Frame);
	AAbyssCameraRig* ResolveCameraRig();

	TSharedPtr<FAbyssUiContext> Ctx;
	TSharedPtr<STextBlock> FpsLine;
	TSharedPtr<STextBlock> ThreadLine;
	TSharedPtr<STextBlock> RenderLine;
	TSharedPtr<STextBlock> SystemLine;
	TSharedPtr<STextBlock> BudgetLine;
	TSharedPtr<STextBlock> WorldLine;

	TWeakObjectPtr<AAbyssCameraRig> CachedCameraRig;

	double FrameMsRing[RingCapacity] = {};
	int32 RingHead = 0;
	int32 RingCount = 0;

	double SmoothGameMs = 0.0;
	double SmoothRenderMs = 0.0;
	double SmoothGpuMs = 0.0;
	bool bHasThreadSample = false;

	double NextRefreshTime = -1.0;
	bool bWasShown = false;
};
