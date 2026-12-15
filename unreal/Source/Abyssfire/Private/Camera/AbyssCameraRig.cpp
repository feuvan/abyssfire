#include "Camera/AbyssCameraRig.h"

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

#include "abyss/data/MapData.h"

#include "UI/Hud/AbyssHudRules.h"
#include "World/AbyssArtManifest.h"
#include "World/AbyssWorldTypes.h"

static TAutoConsoleVariable<float> CVarAbyssShakeScale(
	TEXT("abyss.ShakeScale"),
	1.0f,
	TEXT("Global camera-shake feel scale (combat-feel.md 11.5): 1 = web parity peak amplitude, 0 = off."),
	ECVF_Default);

namespace AbyssCameraRigPrivate
{
	constexpr float ReferenceAspect = 16.f / 9.f;
	constexpr float ZoomNotchRatio = 0.91f;     // multiplicative zoom per wheel notch (~9% per notch)
	constexpr float ZoomSmoothingSec = 0.08f;
	constexpr float OrbitSmoothingSec = 0.09f;
	constexpr float OrbitResetSmoothingSec = 0.22f;
	constexpr float AimLeadSmoothingSec = 0.18f;
	constexpr float MaxAimLeadCm = 45.f;
	constexpr float ResponsiveFollowLagCapSec = 0.075f;
	constexpr float BossFramingZoom = 1.08f;
	constexpr float BossFramingSmoothingSec = 0.45f;
	constexpr float ExpandedZoomMin = 0.65f;
	constexpr float DefaultZoomFactor = 1.30f;  // higher & wider tactical ARPG default framing
	constexpr float ExpandedZoomMax = 2.35f;    // high overhead tactical view (~31+ tiles wide)
	constexpr float CloseZoomPitchDeg = -34.f;
	constexpr float FarZoomPitchDeg = -58.f;    // steeper overhead elevation when zoomed high
	constexpr float CloseZoomFovHDeg = 40.f;
	constexpr float FarZoomFovHDeg = 38.f;
	constexpr float SoftFollowSec = 0.6f;       // after a story focus the camera glides back
	constexpr float SoftFollowLagSec = 0.35f;
	constexpr float ShakeDecayRate = 4.f;       // exp(-4 t / duration): ~2 % of the peak at the end (C9)
	constexpr double ShakeThrottleSec = 0.1;    // VFXManager: a shake < 100 ms after the last accepted one is ignored

	float SmoothStep01(float T)
	{
		const float X = FMath::Clamp(T, 0.f, 1.f);
		return X * X * (3.f - 2.f * X);
	}
}

AAbyssCameraRig::AAbyssCameraRig()
{
	PrimaryActorTick.bCanEverTick = false;
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SceneRoot);
	Camera->bUsePawnControlRotation = false;
	Camera->bConstrainAspectRatio = false;
	Camera->SetFieldOfView(FovHDeg);
	Camera->PostProcessBlendWeight = 0.f;   // the zone's unbound post-process component owns the look
	ShakeRandom.Initialize(0x4A5B1E);
}

void AAbyssCameraRig::Configure(const FAbyssArtShading& Shading, const abyss::WorldConstants* Constants)
{
	HomeYawDeg = Shading.CameraYawDeg;
	BasePitchDeg = Shading.CameraPitchDeg;
	BaseFovHDeg = Shading.CameraFovHDeg;
	DefaultDistance = Shading.CameraDistanceCm;
	FocusZ = Shading.CameraFocusZCm;
	ZoomMin = AbyssCameraRigPrivate::ExpandedZoomMin;
	ZoomMax = AbyssCameraRigPrivate::ExpandedZoomMax;
	if (Constants != nullptr)
	{
		// Expanded 3A action camera range: allow at least 0.60x..1.65x so dynamic pitch-on-zoom & wide tactical overview both shine.
		ZoomMin = FMath::Min(static_cast<float>(Constants->cameraZoomMin), AbyssCameraRigPrivate::ExpandedZoomMin);
		ZoomMax = FMath::Max(static_cast<float>(Constants->cameraZoomMax), AbyssCameraRigPrivate::ExpandedZoomMax);
		FollowLagSec = FMath::Min(static_cast<float>(Constants->cameraFollowLagSec), AbyssCameraRigPrivate::ResponsiveFollowLagCapSec);
		if (!Shading.bValid)
		{
			HomeYawDeg = static_cast<float>(Constants->cameraYawDeg);
			BasePitchDeg = static_cast<float>(Constants->cameraPitchDeg);
			BaseFovHDeg = static_cast<float>(Constants->cameraFovDeg);
		}
		const double HalfFovRad = FMath::DegreesToRadians(static_cast<double>(BaseFovHDeg) * 0.5);
		if (Constants->cameraFramingTilesW > 0.0 && HalfFovRad > 0.0)
		{
			DefaultDistance = static_cast<float>(Constants->cameraFramingTilesW * 100.0 * 0.5 / FMath::Tan(HalfFovRad));
		}
	}
	if (ZoomMin > ZoomMax)
	{
		Swap(ZoomMin, ZoomMax);
	}
	YawDeg = YawTargetDeg = HomeYawDeg;
	bOrbitReturningHome = false;
	PitchDeg = BasePitchDeg;
	FovHDeg = BaseFovHDeg;
	ZoomTarget = ZoomCurrent = FMath::Clamp(AbyssCameraRigPrivate::DefaultZoomFactor, ZoomMin, ZoomMax);
	BossZoomMultiplier = 1.f;
	bBossFraming = false;
	UpdateFov();
}

float AAbyssCameraRig::GetCurrentDistance() const
{
	float Pulse = 1.f;
	if (PulseElapsedSec >= 0.f)
	{
		const float Total = PulseInSec + PulseOutSec;
		if (PulseElapsedSec < PulseInSec && PulseInSec > 0.f)
		{
			Pulse = FMath::Lerp(1.f, PulseScale, AbyssWorldUtil::EaseOutQuad(PulseElapsedSec / PulseInSec));
		}
		else if (PulseElapsedSec < Total && PulseOutSec > 0.f)
		{
			Pulse = FMath::Lerp(PulseScale, 1.f, AbyssWorldUtil::EaseInOutSine((PulseElapsedSec - PulseInSec) / PulseOutSec));
		}
	}
	return DefaultDistance * ZoomCurrent * BossZoomMultiplier * Pulse;
}

FVector AAbyssCameraRig::GetGroundForward() const
{
	const float Yaw = FMath::DegreesToRadians(YawDeg);
	return FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0);
}

FVector AAbyssCameraRig::GetGroundRight() const
{
	const float Yaw = FMath::DegreesToRadians(YawDeg);
	return FVector(-FMath::Sin(Yaw), FMath::Cos(Yaw), 0.0);
}

FVector2D AAbyssCameraRig::ScreenToGroundDirection(const FVector2D& ScreenDir) const
{
	const FVector Ground = GetGroundRight() * ScreenDir.X + GetGroundForward() * ScreenDir.Y;
	const FVector2D Out(Ground.X, Ground.Y);
	return Out.GetSafeNormal() * FMath::Min(1.0, ScreenDir.Size());
}

void AAbyssCameraRig::SnapToFocus(const FVector& HeroFocus)
{
	Focus = HeroFocus;
	bSnapNext = true;
}

void AAbyssCameraRig::AddZoomInput(float Notches)
{
	SetZoomFactor(ZoomTarget * FMath::Pow(AbyssCameraRigPrivate::ZoomNotchRatio, Notches));
}

void AAbyssCameraRig::SetZoomFactor(float DistanceFactor)
{
	ZoomTarget = FMath::Clamp(DistanceFactor, ZoomMin, ZoomMax);
}

void AAbyssCameraRig::SnapZoomFactor(float DistanceFactor)
{
	ZoomTarget = ZoomCurrent = FMath::Clamp(DistanceFactor, ZoomMin, ZoomMax);
}

void AAbyssCameraRig::PulseZoom(float Scale, float InSec, float OutSec)
{
	PulseScale = Scale;
	PulseInSec = FMath::Max(0.f, InSec);
	PulseOutSec = FMath::Max(0.f, OutSec);
	PulseElapsedSec = 0.f;
}

void AAbyssCameraRig::TriggerExecutionDolly()
{
	PulseZoom(0.86f, 0.07f, 0.32f);
}

void AAbyssCameraRig::AddOrbitInput(float DeltaYawDeg)
{
	if (!FMath::IsFinite(DeltaYawDeg) || FMath::IsNearlyZero(DeltaYawDeg))
	{
		return;
	}
	YawTargetDeg = FMath::UnwindDegrees(YawTargetDeg + DeltaYawDeg);
	bOrbitReturningHome = false;
}

void AAbyssCameraRig::SetOrbitYaw(float TargetYawDeg)
{
	if (!FMath::IsFinite(TargetYawDeg))
	{
		return;
	}
	YawTargetDeg = FMath::UnwindDegrees(TargetYawDeg);
	bOrbitReturningHome = false;
}

void AAbyssCameraRig::ResetOrbitToHome()
{
	YawTargetDeg = HomeYawDeg;
	bOrbitReturningHome = true;
}

void AAbyssCameraRig::SetAimLeadOffset(const FVector2D& GroundAimDir, float Strength)
{
	const float Clamped = FMath::Clamp(Strength, 0.f, 1.f);
	if (Clamped <= UE_KINDA_SMALL_NUMBER || GroundAimDir.IsNearlyZero())
	{
		AimLeadTarget = FVector2D::ZeroVector;
		return;
	}
	AimLeadTarget = GroundAimDir.GetSafeNormal() * (AbyssCameraRigPrivate::MaxAimLeadCm * Clamped);
}

void AAbyssCameraRig::AddDirectionalKick(const FVector2D& GroundDir, float AmplitudeCm, float DurationSec)
{
	if (!bShakeEnabled || AmplitudeCm <= 0.f || DurationSec <= 0.f || GroundDir.IsNearlyZero())
	{
		return;
	}
	KickDir = GroundDir.GetSafeNormal();
	KickAmplitudeCm = FMath::Clamp(AmplitudeCm, 0.f, 180.f);
	KickDurationSec = FMath::Clamp(DurationSec, 0.04f, 1.0f);
	KickElapsedSec = 0.f;
}

void AAbyssCameraRig::SetBossFramingActive(bool bActive)
{
	bBossFraming = bActive;
}

void AAbyssCameraRig::SetDialogueFocus(bool bActive, const FVector& HeroWorld, const FVector& NpcWorld)
{
	bDialogueFocusActive = bActive;
	if (bActive)
	{
		DialogueHeroWorld = HeroWorld;
		DialogueNpcWorld = NpcWorld;
	}
}

void AAbyssCameraRig::SetTitleDioramaView(const FVector& FocusWorld, float YawDegIn, float PitchDegIn, float DistanceCmIn, float FovDegIn)
{
	ApplyViewTarget();
	Focus = FocusWorld;
	YawDeg = YawTargetDeg = YawDegIn;
	PitchDeg = PitchDegIn;
	FovHDeg = FovDegIn;
	UpdateFov();
	const FRotator ViewRotation(PitchDeg, YawDeg, 0.f);
	const FVector Forward = ViewRotation.Vector();
	SetActorLocationAndRotation(Focus - Forward * FMath::Max(120.f, DistanceCmIn), ViewRotation);
}

void AAbyssCameraRig::StartShake(float DurationMs, float Intensity, EAbyssShakeSource Source)
{
	if (!bShakeEnabled || DurationMs <= 0.f || Intensity <= 0.f)
	{
		return;
	}
	// M2: Magnitude-override camera shake — a strictly stronger shake (> 1.15x active) overrides a weaker shake.
	if (ShakeDurationSec > 0.f && ShakeElapsedSec < ShakeDurationSec && !(Intensity > ShakeIntensity * 1.15f))
	{
		return;
	}
	// ... and VFXManager drops a shake < 100 ms after its last accepted one. Core shakes passed the core's ShakeThrottle
	// already (sim clock); they still start this window so UE-side VFXManager shakes (legendary drop) respect it.
	if (Source == EAbyssShakeSource::Throttled && RigRealClockSec - LastThrottledShakeSec < AbyssCameraRigPrivate::ShakeThrottleSec)
	{
		return;
	}
	if (Source != EAbyssShakeSource::Direct)
	{
		LastThrottledShakeSec = RigRealClockSec;
	}
	ShakeDurationSec = DurationMs / 1000.f;
	ShakeElapsedSec = 0.f;
	ShakeIntensity = Intensity;
}

void AAbyssCameraRig::StopShake()
{
	ShakeDurationSec = 0.f;
	ShakeElapsedSec = 0.f;
	ShakeIntensity = 0.f;
	ShakeOffset = FVector::ZeroVector;
	KickAmplitudeCm = 0.f;
	KickDurationSec = 0.f;
	KickElapsedSec = 0.f;
}

void AAbyssCameraRig::Flash(const FLinearColor& Color, float DurationMs, float Alpha)
{
	if (DurationMs <= 0.f || Alpha <= 0.f)
	{
		return;
	}
	FlashColor = Color;
	FlashAlpha0 = FMath::Clamp(Alpha, 0.f, 1.f);
	FlashDurationSec = DurationMs / 1000.f;
	FlashElapsedSec = 0.f;
}

void AAbyssCameraRig::FadeTo(float TargetAlpha, const FLinearColor& Color, float DurationSec)
{
	BaseFadeFrom = BaseFadeAlpha;
	BaseFadeTarget = FMath::Clamp(TargetAlpha, 0.f, 1.f);
	BaseFadeColor = Color;
	BaseFadeDurationSec = FMath::Max(0.f, DurationSec);
	BaseFadeElapsedSec = 0.f;
	if (BaseFadeDurationSec <= 0.f)
	{
		BaseFadeAlpha = BaseFadeTarget;
	}
}

void AAbyssCameraRig::ClearFades()
{
	BaseFadeAlpha = BaseFadeFrom = BaseFadeTarget = 0.f;
	BaseFadeDurationSec = BaseFadeElapsedSec = 0.f;
	FlashAlpha0 = FlashDurationSec = FlashElapsedSec = 0.f;
	if (bFadeApplied)
	{
		if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
		{
			if (PC->PlayerCameraManager != nullptr)
			{
				PC->PlayerCameraManager->StopCameraFade();
			}
		}
		bFadeApplied = false;
	}
}

void AAbyssCameraRig::BeginStoryFocus(const FVector& Target, float DurationSec)
{
	bStoryFocus = true;
	StoryFrom = Focus;
	StoryTarget = Target;
	StoryDurationSec = FMath::Max(0.f, DurationSec);
	StoryElapsedSec = 0.f;
}

void AAbyssCameraRig::UpdateStoryFocusTarget(const FVector& Target)
{
	StoryTarget = Target;
}

void AAbyssCameraRig::EndStoryFocus()
{
	if (bStoryFocus)
	{
		bStoryFocus = false;
		SoftFollowRemainingSec = AbyssCameraRigPrivate::SoftFollowSec;
	}
}

void AAbyssCameraRig::ApplyViewTarget()
{
	UWorld* GameWorld = GetWorld();
	APlayerController* PC = GameWorld ? GameWorld->GetFirstPlayerController() : nullptr;
	if (PC != nullptr && PC->GetViewTarget() != this)
	{
		PC->SetViewTarget(this);
	}
}

void AAbyssCameraRig::UpdateFov()
{
	float Aspect = AbyssCameraRigPrivate::ReferenceAspect;
	if (const UWorld* GameWorld = GetWorld())
	{
		if (const UGameViewportClient* Viewport = GameWorld->GetGameViewport())
		{
			FVector2D Size;
			Viewport->GetViewportSize(Size);
			if (Size.X > 1.0 && Size.Y > 1.0)
			{
				Aspect = static_cast<float>(Size.X / Size.Y);
			}
		}
	}
	// W1 framing is defined on 16:9: wider screens keep the vertical extent (more ground left / right), narrower ones
	// (4:3 iPads) keep the horizontal extent (more ground up / down).
	const float TanHalfH = FMath::Tan(FMath::DegreesToRadians(FovHDeg * 0.5f));
	const float TanHalfVRef = TanHalfH / AbyssCameraRigPrivate::ReferenceAspect;
	float TanHalf = TanHalfH;
	if (Aspect > AbyssCameraRigPrivate::ReferenceAspect)
	{
		TanHalf = TanHalfVRef * Aspect;
	}
	CurrentFovH = FMath::RadiansToDegrees(2.f * FMath::Atan(TanHalf));
	TanHalfFovY = TanHalf / Aspect;
	if (Camera != nullptr && !FMath::IsNearlyEqual(Camera->FieldOfView, CurrentFovH, 0.01f))
	{
		Camera->SetFieldOfView(CurrentFovH);
	}
}

void AAbyssCameraRig::UpdateFades(float RealDeltaSec)
{
	if (BaseFadeDurationSec > 0.f && BaseFadeElapsedSec < BaseFadeDurationSec)
	{
		BaseFadeElapsedSec += RealDeltaSec;
		const float T = FMath::Clamp(BaseFadeElapsedSec / BaseFadeDurationSec, 0.f, 1.f);
		BaseFadeAlpha = FMath::Lerp(BaseFadeFrom, BaseFadeTarget, T);
	}
	float FlashAlpha = 0.f;
	if (FlashDurationSec > 0.f && FlashElapsedSec < FlashDurationSec)
	{
		FlashElapsedSec += RealDeltaSec;
		FlashAlpha = FlashAlpha0 * (1.f - FMath::Clamp(FlashElapsedSec / FlashDurationSec, 0.f, 1.f));
	}
	const float Combined = 1.f - (1.f - BaseFadeAlpha) * (1.f - FlashAlpha);
	UWorld* GameWorld = GetWorld();
	APlayerController* PC = GameWorld ? GameWorld->GetFirstPlayerController() : nullptr;
	APlayerCameraManager* CameraManager = PC ? PC->PlayerCameraManager.Get() : nullptr;
	if (CameraManager == nullptr)
	{
		return;
	}
	if (Combined <= 0.001f)
	{
		if (bFadeApplied)
		{
			CameraManager->StopCameraFade();
			bFadeApplied = false;
		}
		return;
	}
	// Flash over the base fade: colour weighted by each layer's contribution.
	const float FlashShare = Combined > 0.f ? FlashAlpha / Combined : 0.f;
	const FLinearColor Color = FMath::Lerp(BaseFadeColor, FlashColor, FMath::Clamp(FlashShare, 0.f, 1.f));
	CameraManager->SetManualCameraFade(Combined, Color, /*bInFadeAudio*/ false);
	bFadeApplied = true;
}

void AAbyssCameraRig::UpdateRig(float RealDeltaSec, const FVector& HeroFocus, bool bHasHero)
{
	using namespace AbyssCameraRigPrivate;
	RigRealClockSec += FMath::Max(0.f, RealDeltaSec);
	ApplyViewTarget();

	// ---- focus ----
	if (bStoryFocus)
	{
		StoryElapsedSec += RealDeltaSec;
		const float T = StoryDurationSec > 0.f ? FMath::Clamp(StoryElapsedSec / StoryDurationSec, 0.f, 1.f) : 1.f;
		Focus = FMath::Lerp(StoryFrom, StoryTarget, AbyssWorldUtil::EaseInOutSine(T));
		bSnapNext = false;
	}
	else if (bHasHero)
	{
		if (bSnapNext)
		{
			Focus = HeroFocus;
			bSnapNext = false;
		}
		else
		{
			float Lag = FollowLagSec;
			if (SoftFollowRemainingSec > 0.f)
			{
				SoftFollowRemainingSec -= RealDeltaSec;
				Lag = SoftFollowLagSec;
			}
			Focus = FMath::Lerp(Focus, HeroFocus, AbyssWorldUtil::ExpBlend(RealDeltaSec, Lag));
		}
	}

	// ---- orbit yaw ----
	{
		const float YawDelta = FMath::FindDeltaAngleDegrees(YawDeg, YawTargetDeg);
		if (FMath::Abs(YawDelta) <= 0.02f)
		{
			YawDeg = YawTargetDeg;
			bOrbitReturningHome = false;
		}
		else
		{
			const float OrbitLag = bOrbitReturningHome ? OrbitResetSmoothingSec : OrbitSmoothingSec;
			YawDeg = FMath::UnwindDegrees(YawDeg + YawDelta * AbyssWorldUtil::ExpBlend(RealDeltaSec, OrbitLag));
		}
	}

	// ---- dialogue camera dolly blend (Immersive v0.40) ----
	const float DialogueTargetBlend = (bDialogueFocusActive && !bStoryFocus) ? 1.f : 0.f;
	DialogueBlend = FMath::Lerp(DialogueBlend, DialogueTargetBlend, AbyssWorldUtil::ExpBlend(RealDeltaSec, 0.24f));
	if (DialogueBlend < 0.002f && DialogueTargetBlend <= 0.f)
	{
		DialogueBlend = 0.f;
	}

	// ---- zoom, boss pull-back & dynamic pitch-on-zoom curve ----
	ZoomCurrent = FMath::Lerp(ZoomCurrent, ZoomTarget, AbyssWorldUtil::ExpBlend(RealDeltaSec, ZoomSmoothingSec));
	const float TargetBossZoom = bBossFraming ? BossFramingZoom : 1.f;
	BossZoomMultiplier = FMath::Lerp(BossZoomMultiplier, TargetBossZoom, AbyssWorldUtil::ExpBlend(RealDeltaSec, BossFramingSmoothingSec));
	if (PulseElapsedSec >= 0.f)
	{
		PulseElapsedSec += RealDeltaSec;
		if (PulseElapsedSec >= PulseInSec + PulseOutSec)
		{
			PulseElapsedSec = -1.f;
		}
	}
	// Dynamic pitch & FOV curve:
	//   Zoom in  (1.0 -> 0.65): pitch tilts up from BasePitchDeg (-50) to -34 deg, FOV widens 35 -> 40 deg.
	//   Zoom out (1.0 -> 2.35): pitch elevates from BasePitchDeg (-50) to -58 deg, FOV widens 35 -> 38 deg.
	if (ZoomCurrent <= 1.f)
	{
		const float CloseSpan = FMath::Max(0.05f, 1.f - ZoomMin);
		const float T = SmoothStep01((1.f - ZoomCurrent) / CloseSpan);
		PitchDeg = FMath::Lerp(BasePitchDeg, CloseZoomPitchDeg, T);
		FovHDeg = FMath::Lerp(BaseFovHDeg, FMath::Max(BaseFovHDeg, CloseZoomFovHDeg), T);
	}
	else
	{
		const float FarSpan = FMath::Max(0.05f, ZoomMax - 1.f);
		const float T = SmoothStep01((ZoomCurrent - 1.f) / FarSpan);
		PitchDeg = FMath::Lerp(BasePitchDeg, FarZoomPitchDeg, T);
		FovHDeg = FMath::Lerp(BaseFovHDeg, FMath::Max(BaseFovHDeg, FarZoomFovHDeg), T);
	}
	FVector EffectiveFocus = Focus;
	float Distance = GetCurrentDistance();
	if (DialogueBlend > 0.f)
	{
		const FVector RightAxis = GetGroundRight();
		const AbyssHudRules::FDialogueCameraPlan Plan = AbyssHudRules::EvaluateDialogueCameraPlan(
			DialogueHeroWorld.X, DialogueHeroWorld.Y, DialogueHeroWorld.Z,
			DialogueNpcWorld.X, DialogueNpcWorld.Y, DialogueNpcWorld.Z,
			RightAxis.X, RightAxis.Y);
		const FVector PlanFocus(Plan.FocusX, Plan.FocusY, Plan.FocusZ);
		const float SmoothDialogue = SmoothStep01(DialogueBlend);
		EffectiveFocus = FMath::Lerp(Focus, PlanFocus, SmoothDialogue);
		PitchDeg = FMath::Lerp(PitchDeg, Plan.PitchDeg, SmoothDialogue);
		Distance = FMath::Lerp(Distance, DefaultDistance * Plan.ZoomFactor, SmoothDialogue);
	}
	UpdateFov();

	// ---- cursor aim look-ahead & directional strike kick ----
	const FVector2D EffectiveLeadTarget = bStoryFocus ? FVector2D::ZeroVector : AimLeadTarget;
	AimLeadCurrent = FMath::Lerp(AimLeadCurrent, EffectiveLeadTarget, AbyssWorldUtil::ExpBlend(RealDeltaSec, AimLeadSmoothingSec));
	FVector KickOffset = FVector::ZeroVector;
	const float FeelScale = FMath::Max(0.f, CVarAbyssShakeScale.GetValueOnGameThread());
	if (KickDurationSec > 0.f && KickElapsedSec < KickDurationSec)
	{
		KickElapsedSec += RealDeltaSec;
		if (bShakeEnabled && FeelScale > 0.f)
		{
			const float U = FMath::Clamp(KickElapsedSec / KickDurationSec, 0.f, 1.f);
			// Crisp punch-out in the first 22 % then damped spring settle back to zero.
			const float Envelope = U < 0.22f
				? AbyssWorldUtil::EaseOutQuad(U / 0.22f)
				: FMath::Exp(-4.2f * (U - 0.22f) / 0.78f) * FMath::Cos(PI * 0.5f * (U - 0.22f) / 0.78f);
			const float Mag = KickAmplitudeCm * Envelope * FeelScale;
			KickOffset = FVector(KickDir.X * Mag, KickDir.Y * Mag, 0.0);
		}
		if (KickElapsedSec >= KickDurationSec)
		{
			KickAmplitudeCm = 0.f;
			KickDurationSec = 0.f;
			KickElapsedSec = 0.f;
		}
	}

	// ---- shake: uniform jitter re-randomised every frame, exponential decay ----
	ShakeOffset = FVector::ZeroVector;
	if (ShakeDurationSec > 0.f && ShakeElapsedSec < ShakeDurationSec)
	{
		// The clock runs even when the offset is suppressed (setting off / feel scale 0) so a stale shake never blocks
		// later ones through the no-override rule.
		ShakeElapsedSec += RealDeltaSec;
	}
	if (ShakeDurationSec > 0.f && bShakeEnabled && FeelScale > 0.f)
	{
		const float Decay = FMath::Exp(-ShakeDecayRate * FMath::Min(ShakeElapsedSec, ShakeDurationSec) / ShakeDurationSec);
		// Web: offset within +-I*W (x) / +-I*H (y) at zoom 1.8 and render scale 1 -> I x 3.24 x the visible extent.
		const float VisibleWidth = 2.f * Distance * FMath::Tan(FMath::DegreesToRadians(CurrentFovH * 0.5f));
		const float VisibleHeight = 2.f * Distance * TanHalfFovY;
		const float AmpX = ShakeIntensity * 3.24f * VisibleWidth * Decay * FeelScale;
		const float AmpY = ShakeIntensity * 3.24f * VisibleHeight * Decay * FeelScale;
		const FRotator ViewRotation(PitchDeg, YawDeg, 0.f);
		const FVector Right = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);
		const FVector Up = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Z);
		ShakeOffset = Right * (ShakeRandom.FRandRange(-1.f, 1.f) * AmpX) + Up * (ShakeRandom.FRandRange(-1.f, 1.f) * AmpY);
	}
	if (ShakeDurationSec > 0.f && ShakeElapsedSec >= ShakeDurationSec)
	{
		StopShake();
	}

	// ---- place the camera ----
	const FRotator ViewRotation(PitchDeg, YawDeg, 0.f);
	const FVector Forward = ViewRotation.Vector();
	const FVector Pivot(
		EffectiveFocus.X + AimLeadCurrent.X + KickOffset.X,
		EffectiveFocus.Y + AimLeadCurrent.Y + KickOffset.Y,
		bHasHero || bStoryFocus || DialogueBlend > 0.f ? EffectiveFocus.Z : FocusZ);
	SetActorLocationAndRotation(Pivot - Forward * Distance + ShakeOffset, ViewRotation);

	UpdateFades(RealDeltaSec);
}
