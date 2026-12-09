// Platform helpers: touch / desktop layout, quality tier selection, screen sleep (ue58-platform.md 6.8, 8.3, 13).
#pragma once

#include "CoreMinimal.h"

#include "Platform/AbyssSettings.h"

namespace AbyssPlatform
{
	/** iOS / Android build. */
	ABYSSFIRE_API bool IsMobilePlatform();

	/**
	 * Touch layout? Setting Desktop / Touch forces it; Auto = mobile platform, or a desktop run with -faketouches
	 * (mouse produces touch events) or -abysstouch (force the touch layout for testing).
	 */
	ABYSSFIRE_API bool ResolveTouchMode(EAbyssControlLayout Layout);

	/**
	 * The render tier (ue58-platform.md 6.8). Explicit setting wins; else the console variable abyss.Quality (0/1/2/3,
	 * set by device profiles on mobile or -abyssquality=<0|1|2|3|low|balanced|high|epic>); else on mobile Balanced;
	 * else on Apple Silicon Mac or high-end desktop (>= 8 cores & >= 16 GB RAM) Epic; else the web rule on the default
	 * window: <= 4 cores or <= 4 GB -> Low; pixel budget > 5M -> Low; DPI >= 2 and <= 3.7M -> High; else Balanced.
	 */
	ABYSSFIRE_API EAbyssQualityTier ResolveQualityTier(EAbyssQualitySetting Setting);

	/** abyss.RenderScale override (0 = automatic per tier: 3D resolution height cap 720 / 1080 / 1440 px). */
	ABYSSFIRE_API float GetRenderScaleOverride();

	/** Keeps the screen awake during gameplay (ue58-platform.md 13). */
	ABYSSFIRE_API void SetScreenSaverAllowed(bool bAllowed);

	/**
	 * Non-shipping game runs (-game, packaged Development): hides the engine's on-screen message block ("Preparing
	 * Shaders (N)", map warnings, AddOnScreenDebugMessage, the "'DisableAllScreenMessages' to suppress" hint) with the
	 * engine's own DisableAllScreenMessages command. The editor (PIE) keeps it; -abyssscreenmessages keeps it in a game
	 * run, and the console command EnableAllScreenMessages brings it back at run time. Call once GEngine exists.
	 */
	ABYSSFIRE_API void ApplyScreenMessagePolicy();
}
