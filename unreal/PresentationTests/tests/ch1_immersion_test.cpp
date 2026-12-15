#include "doctest/doctest.h"

#include "World/AbyssChapter1PresentationRules.h"

namespace Ch1 = AbyssChapter1PresentationRules;

TEST_SUITE("ch1_immersion")
{
	TEST_CASE("Chapter 1 mood resolver maps all 5 profiles and falls back safely")
	{
		CHECK(Ch1::ResolveMoodByKey("march") == Ch1::EChapter1MoodProfile::MarchAshDusk);
		CHECK(Ch1::ResolveMoodByKey("breach_rim") == Ch1::EChapter1MoodProfile::MarchBreachRim);
		CHECK(Ch1::ResolveMoodByKey("march_dawn") == Ch1::EChapter1MoodProfile::MarchDawn);
		CHECK(Ch1::ResolveMoodByKey("pit") == Ch1::EChapter1MoodProfile::PitDark);
		CHECK(Ch1::ResolveMoodByKey("pit_cleansed") == Ch1::EChapter1MoodProfile::PitCleansed);
		CHECK(Ch1::ResolveMoodByKey("hangwood") == Ch1::EChapter1MoodProfile::Default);

		CHECK(Ch1::ResolveChapter1MoodProfile("emerald_plains", false, false) == Ch1::EChapter1MoodProfile::MarchAshDusk);
		CHECK(Ch1::ResolveChapter1MoodProfile("emerald_plains", false, true) == Ch1::EChapter1MoodProfile::MarchBreachRim);
		CHECK(Ch1::ResolveChapter1MoodProfile("emerald_plains", true, false) == Ch1::EChapter1MoodProfile::MarchDawn);
		CHECK(Ch1::ResolveChapter1MoodProfile("sub_rf_pit", false, false) == Ch1::EChapter1MoodProfile::PitDark);
		CHECK(Ch1::ResolveChapter1MoodProfile("sub_rf_pit", true, false) == Ch1::EChapter1MoodProfile::PitCleansed);
		CHECK(Ch1::ResolveChapter1MoodProfile("twilight_forest", false, false) == Ch1::EChapter1MoodProfile::Default);
	}

	TEST_CASE("Chapter 1 atmosphere profiles stay within crisp fog ceilings and warm dawn contrast")
	{
		const Ch1::EChapter1MoodProfile Profiles[] = {
			Ch1::EChapter1MoodProfile::MarchAshDusk,
			Ch1::EChapter1MoodProfile::MarchBreachRim,
			Ch1::EChapter1MoodProfile::MarchDawn,
			Ch1::EChapter1MoodProfile::PitDark,
			Ch1::EChapter1MoodProfile::PitCleansed,
		};
		for (const Ch1::EChapter1MoodProfile P : Profiles)
		{
			const Ch1::FChapter1AtmosphereProfile Atmo = Ch1::EvaluateChapter1Atmosphere(P);
			CHECK(Atmo.Profile == P);
			CHECK_FALSE(Atmo.MoodKey.empty());
			CHECK(Atmo.FogDensity > 0.f);
			CHECK(Atmo.FogDensity <= Ch1::MaxChapter1FogDensity);
			CHECK(Atmo.FogMaxOpacity > 0.f);
			CHECK(Atmo.FogMaxOpacity <= Ch1::MaxChapter1FogOpacity);
			CHECK(Atmo.VolumetricScatteringDistribution <= Ch1::MaxChapter1ScatteringDistribution);
			CHECK(Atmo.VolumetricExtinctionScale <= Ch1::MaxChapter1ExtinctionScale);
			CHECK(Atmo.VolumetricEmissiveRgb[0] <= Ch1::MaxChapter1VolumetricEmissive);
			CHECK(Atmo.VolumetricEmissiveRgb[1] <= Ch1::MaxChapter1VolumetricEmissive);
			CHECK(Atmo.VolumetricEmissiveRgb[2] <= Ch1::MaxChapter1VolumetricEmissive);
			CHECK(Atmo.SkyIntensity > 0.25f);
		}

		// Outdoor march uses SkyAtmosphere; subterranean Pit disables SkyAtmosphere.
		CHECK(Ch1::EvaluateChapter1Atmosphere(Ch1::EChapter1MoodProfile::MarchAshDusk).bEnableSkyAtmosphere);
		CHECK(Ch1::EvaluateChapter1Atmosphere(Ch1::EChapter1MoodProfile::MarchDawn).bEnableSkyAtmosphere);
		CHECK_FALSE(Ch1::EvaluateChapter1Atmosphere(Ch1::EChapter1MoodProfile::PitDark).bEnableSkyAtmosphere);
		CHECK_FALSE(Ch1::EvaluateChapter1Atmosphere(Ch1::EChapter1MoodProfile::PitCleansed).bEnableSkyAtmosphere);

		// Dawn is brighter and cleaner than Ash Dusk.
		const auto Dusk = Ch1::EvaluateChapter1Atmosphere(Ch1::EChapter1MoodProfile::MarchAshDusk);
		const auto Dawn = Ch1::EvaluateChapter1Atmosphere(Ch1::EChapter1MoodProfile::MarchDawn);
		CHECK(Dawn.KeyLightIntensityScale > Dusk.KeyLightIntensityScale);
		CHECK(Dawn.SkyIntensity > Dusk.SkyIntensity);
		CHECK(Dawn.FogDensity < Dusk.FogDensity);
	}

	TEST_CASE("Burn Pit awakening beacon and camp hearths obey <= 145 cd ceiling and organic flicker")
	{
		CHECK(Ch1::BurnPitBeaconCd <= Ch1::HardCandelaCeiling);
		CHECK(Ch1::KnellwatchHearthCd <= Ch1::HardCandelaCeiling);
		CHECK(Ch1::CrowmarketHearthCd <= Ch1::HardCandelaCeiling);

		const Ch1::FHearthBeaconSpec Beacon = Ch1::BurnPitAwakeningBeacon();
		CHECK(Beacon.Col == doctest::Approx(19.0));
		CHECK(Beacon.Row == doctest::Approx(10.0));
		CHECK(Beacon.IntensityCd > 0.f);
		CHECK(Beacon.IntensityCd <= Ch1::HardCandelaCeiling);

		float MinFlicker = 10.f;
		float MaxFlicker = 0.f;
		for (int i = 0; i < 400; ++i)
		{
			const float F = Ch1::EvaluateHearthFlicker(static_cast<double>(i) * 0.037, 0.7);
			CHECK(F >= 0.90f);
			CHECK(F <= 1.10f);
			if (F < MinFlicker) MinFlicker = F;
			if (F > MaxFlicker) MaxFlicker = F;
		}
		CHECK(MaxFlicker - MinFlicker > 0.08f);
	}

	TEST_CASE("Ambient-adaptive hero selection rim softens in calm exploration and sharpens in combat")
	{
		const Ch1::FHeroRimSpec Calm = Ch1::EvaluateHeroRim(false, false);
		const Ch1::FHeroRimSpec Combat = Ch1::EvaluateHeroRim(true, false);
		const Ch1::FHeroRimSpec Occluded = Ch1::EvaluateHeroRim(false, true);

		CHECK(Calm.Px720 < Combat.Px720);
		CHECK(Calm.Px720 == doctest::Approx(1.15f));
		CHECK(Combat.Px720 == doctest::Approx(1.85f));
		CHECK(Occluded.Px720 == doctest::Approx(1.85f));
		CHECK(Calm.Rgb == 0xD8C2A2u);
		CHECK(Combat.Rgb == 0xF4E4C8u);
	}
}
