#include "Platform/AbyssPlatform.h"

#include "Abyssfire.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "GenericPlatform/GenericPlatformApplicationMisc.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// Project console variables (ue58-platform.md 6.8, 14). Device profiles may set them before this module registers
// them (+CVars=abyss.Quality=0 in DefaultDeviceProfiles.ini): the console manager keeps such values.
static TAutoConsoleVariable<int32> CVarAbyssQuality(
	TEXT("abyss.Quality"),
	-1,
	TEXT("Render quality tier override: -1 = settings / automatic, 0 = low, 1 = balanced, 2 = high, 3 = epic."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarAbyssRenderScale(
	TEXT("abyss.RenderScale"),
	0.0f,
	TEXT("3D render scale override (web ?res=): 0 = automatic per quality tier, else 1 / 1.5 / 2."),
	ECVF_Default);

namespace
{
	bool AbyssPlatform_ParseQualityTier(const FString& Text, EAbyssQualityTier& Out)
	{
		if (Text == TEXT("0") || Text.Equals(TEXT("low"), ESearchCase::IgnoreCase))
		{
			Out = EAbyssQualityTier::Low;
			return true;
		}
		if (Text == TEXT("1") || Text.Equals(TEXT("balanced"), ESearchCase::IgnoreCase)
			|| Text.Equals(TEXT("mid"), ESearchCase::IgnoreCase))
		{
			Out = EAbyssQualityTier::Balanced;
			return true;
		}
		if (Text == TEXT("2") || Text.Equals(TEXT("high"), ESearchCase::IgnoreCase))
		{
			Out = EAbyssQualityTier::High;
			return true;
		}
		if (Text == TEXT("3") || Text.Equals(TEXT("epic"), ESearchCase::IgnoreCase))
		{
			Out = EAbyssQualityTier::Epic;
			return true;
		}
		return false;
	}
}

namespace AbyssPlatform
{
	bool IsMobilePlatform()
	{
#if PLATFORM_ANDROID || PLATFORM_IOS
		return true;
#else
		return false;
#endif
	}

	bool ResolveTouchMode(EAbyssControlLayout Layout)
	{
		switch (Layout)
		{
		case EAbyssControlLayout::Desktop:
			return false;
		case EAbyssControlLayout::Touch:
			return true;
		case EAbyssControlLayout::Auto:
			break;
		}
		if (IsMobilePlatform())
		{
			return true;
		}
		const TCHAR* CommandLine = FCommandLine::Get();
		return FParse::Param(CommandLine, TEXT("faketouches")) || FParse::Param(CommandLine, TEXT("abysstouch"));
	}

	EAbyssQualityTier ResolveQualityTier(EAbyssQualitySetting Setting)
	{
		switch (Setting)
		{
		case EAbyssQualitySetting::Low: return EAbyssQualityTier::Low;
		case EAbyssQualitySetting::Balanced: return EAbyssQualityTier::Balanced;
		case EAbyssQualitySetting::High: return EAbyssQualityTier::High;
		case EAbyssQualitySetting::Epic: return EAbyssQualityTier::Epic;
		case EAbyssQualitySetting::Auto: break;
		}

		// Command line (testing) beats the console variable (device profiles / console).
		FString CommandLineValue;
		EAbyssQualityTier Parsed = EAbyssQualityTier::Balanced;
		if (FParse::Value(FCommandLine::Get(), TEXT("abyssquality="), CommandLineValue) && AbyssPlatform_ParseQualityTier(CommandLineValue, Parsed))
		{
			return Parsed;
		}
		const int32 CVarValue = CVarAbyssQuality.GetValueOnGameThread();
		if (CVarValue >= 0)
		{
			if (CVarValue == 0) return EAbyssQualityTier::Low;
			if (CVarValue == 1) return EAbyssQualityTier::Balanced;
			if (CVarValue == 2) return EAbyssQualityTier::High;
			return EAbyssQualityTier::Epic;
		}
		if (IsMobilePlatform())
		{
			// Mobile tiers come from the device profile (abyss.Quality); unknown devices get balanced.
			return EAbyssQualityTier::Balanced;
		}

		// Desktop auto tier: Apple Silicon Mac and high-end desktops (>= 8 cores & >= 16 GB RAM) default to Epic.
		const int32 Cores = FPlatformMisc::NumberOfCores();
		const uint32 MemoryGB = FPlatformMemory::GetConstants().TotalPhysicalGB;
		if (Cores <= 4 || MemoryGB <= 4)
		{
			return EAbyssQualityTier::Low;
		}
#if PLATFORM_MAC
		// UE 5.8 Mac targets Apple Silicon exclusively (M1-M5).
		// Base 7-10 core M1/M2/M3 Macs (non Pro/Max/Ultra) or 8 GB Macs default Auto to High (crisp 4K CSM shadows,
		// SSAO, sharpened TSR, 16x Anisotropy & dark-fantasy grading at 60-120 FPS); Pro/Max/Ultra and M4/M5+ with
		// >= 16 GB default to Epic (Lumen + VSM + TSR 1440p->Retina). Users can still switch any tier in Settings.
		const FString CpuBrand = FPlatformMisc::GetCPUBrand();
		const bool bIsProMaxUltra = CpuBrand.Contains(TEXT("Pro"))
			|| CpuBrand.Contains(TEXT("Max"))
			|| CpuBrand.Contains(TEXT("Ultra"));
		const bool bIsBaseEarlySilicon = !bIsProMaxUltra && (
			CpuBrand.Contains(TEXT("Apple M1"))
			|| CpuBrand.Contains(TEXT("Apple M2"))
			|| CpuBrand.Contains(TEXT("Apple M3")));
		if (MemoryGB >= 16 && !bIsBaseEarlySilicon)
		{
			return EAbyssQualityTier::Epic;
		}
		if (MemoryGB >= 8)
		{
			return EAbyssQualityTier::High;
		}
#else
		if (Cores >= 8 && MemoryGB >= 16)
		{
			return EAbyssQualityTier::Epic;
		}
#endif
		const float DpiScale = FPlatformApplicationMisc::GetDPIScaleFactorAtPoint(0.0f, 0.0f);
		FIntPoint Resolution(1280, 720);
		if (const UGameUserSettings* UserSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
		{
			const FIntPoint Configured = UserSettings->GetScreenResolution();
			if (Configured.X > 0 && Configured.Y > 0)
			{
				Resolution = Configured;
			}
		}
		const double PixelBudget = static_cast<double>(Resolution.X) * static_cast<double>(Resolution.Y)
			* static_cast<double>(DpiScale) * static_cast<double>(DpiScale);
		if (PixelBudget > 5000000.0)
		{
			return EAbyssQualityTier::Low;
		}
		if (DpiScale >= 2.0f && PixelBudget <= 3700000.0)
		{
			return EAbyssQualityTier::High;
		}
		return EAbyssQualityTier::Balanced;
	}

	float GetRenderScaleOverride()
	{
		return FMath::Max(0.0f, CVarAbyssRenderScale.GetValueOnGameThread());
	}

	void SetScreenSaverAllowed(bool bAllowed)
	{
		FPlatformApplicationMisc::ControlScreensaver(bAllowed ? FGenericPlatformApplicationMisc::EScreenSaverAction::Enable
															  : FGenericPlatformApplicationMisc::EScreenSaverAction::Disable);
	}

	void ApplyScreenMessagePolicy()
	{
#if !UE_BUILD_SHIPPING
		// Shipping draws no such block. In an uncooked -game run it shows "Preparing Shaders (N)" whenever shaders compile
		// on demand (Scripts/README.md §3: build_content.sh --shaders fills the cache first), drawn over the game.
		if (GIsEditor || GEngine == nullptr)
		{
			return;
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("abyssscreenmessages")))
		{
			UE_LOG(LogAbyss, Log, TEXT("On-screen engine messages kept (-abyssscreenmessages)"));
			return;
		}
		// The engine's own command (it clears GAreScreenMessagesEnabled for the process and logs "Onscreen
		// warnings/messages are now DISABLED"); no world is needed.
		const bool bHandled = GEngine->Exec(nullptr, TEXT("DisableAllScreenMessages"), *GLog);
		UE_LOG(LogAbyss, Log, TEXT("On-screen engine messages %s (-abyssscreenmessages or the console command EnableAllScreenMessages shows them)"),
			bHandled ? TEXT("hidden") : TEXT("left on: DisableAllScreenMessages not handled by this build"));
#endif
	}
}
