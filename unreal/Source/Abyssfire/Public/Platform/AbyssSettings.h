// Device-level user settings (DECISIONS U9; save-ui-input.md 3.8 / 9; ue58-platform.md 10.5): one settings.json next to
// the save slots. Character-level toggles (auto-combat, auto-loot, difficulty) stay in the save (core).
// The file is read / written with the core's JSON (abyss/base/Json.h); unknown or malformed fields fall back to their
// defaults one by one (web parity: each localStorage field was validated by type).
#pragma once

#include "CoreMinimal.h"

#include <string>
#include <string_view>

#include "abyss/base/Enums.h"

/** Graphics quality as chosen by the user (U9). Auto resolves with AbyssPlatform::ResolveQualityTier. */
enum class EAbyssQualitySetting : uint8
{
	Auto,
	Low,
	Balanced,
	High,
	Epic,
};

/** The resolved render tier (ue58-platform.md 6.8: low / balanced / high / epic desktop next-gen). */
enum class EAbyssQualityTier : uint8
{
	Low,
	Balanced,
	High,
	Epic,
};

/** Control layout (save-ui-input.md 5.7.1): Auto = touch on iOS / Android, keyboard + mouse elsewhere. */
enum class EAbyssControlLayout : uint8
{
	Auto,
	Desktop,
	Touch,
};

struct ABYSSFIRE_API FAbyssUserSettings
{
	/** UI language; default zh-CN regardless of the OS language (web parity, src/i18n/index.ts:14-15). */
	abyss::LocaleId Locale = abyss::LocaleId::ZhCN;
	/** Volumes 0..1 (A3 defaults: music 0.6, SFX 0.8). */
	float MasterVolume = 1.0f;
	float MusicVolume = 0.6f;
	float SfxVolume = 0.8f;
	EAbyssQualitySetting Quality = EAbyssQualitySetting::Auto;
	EAbyssControlLayout ControlLayout = EAbyssControlLayout::Auto;
	/** Touch controls: size multiplier (0.75..1.5) and opacity (0.3..1). */
	float TouchControlScale = 1.0f;
	float TouchControlOpacity = 1.0f;
	bool bCameraShake = true;
	bool bDamageNumbers = true;
	/** Mouse Click/Hold-to-Move primary control scheme (true = Diablo/PoE-style LMB move + smart attack/interact, Shift+LMB force-stand attack, seamless hybrid WASD; false = LMB free-aim attack + WASD move). */
	bool bClassicClickToMove = true;
	/** Optional Auto-Combat chase: when false (default), AUTO attacks/casts only enemies already in reach and never pulls the hero away from manual positioning. */
	bool bAutoCombatChase = false;
	/** Show runtime FPS, frame-time, thread/GPU, memory, and world debug overlay (also toggled via F3). */
	bool bShowDebugHud = false;
	/** Preferred camera zoom multiplier (0.65..2.35; default 1.30 gives a wider ARPG tactical view). */
	float CameraZoom = 1.30f;
	/**
	 * Brightness 0.5..1.5 (dark remake U1; settings.json video.brightness): an exposure bias of log2(brightness) EV on the
	 * zone's post-process (AAbyssZoneActor::SetUserExposureEv), the dark chapter's answer to too dark a screen.
	 */
	float Brightness = 1.0f;

	/** Clamps every field into its valid range. */
	void Sanitize();

	std::string ToJson() const;
	/** Parses settings.json. Returns false only when the text is not a JSON object (Out is then left at defaults). */
	static bool FromJson(std::string_view Json, FAbyssUserSettings& Out);

	bool operator==(const FAbyssUserSettings& Other) const = default;
};

ABYSSFIRE_API const TCHAR* LexToString(EAbyssQualitySetting Value);
ABYSSFIRE_API const TCHAR* LexToString(EAbyssQualityTier Value);
ABYSSFIRE_API const TCHAR* LexToString(EAbyssControlLayout Value);
