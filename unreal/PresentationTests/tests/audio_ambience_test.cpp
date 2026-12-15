// U7 ambience (Source/Abyssfire/Private/Audio/AbyssAmbienceRules.h) on the committed audio manifest and the real map
// data: the bed by presentation theme, the Breach Rim region bed, the Gnawed Field layer, the emitters' spots and their
// distance attenuation.
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "doctest/doctest.h"

#include "abyss/base/Enums.h"
#include "abyss/data/DataStore.h"
#include "abyss/data/QuestData.h"

#include "Audio/AbyssAmbienceRules.h"
#include "audio_test_data.h"

namespace
{
	using namespace AbyssAmbienceRules;

	const AmbienceTables& Tables()
	{
		static const AmbienceTables T = Parse(audio_test::Manifest().Get("ambience"));
		return T;
	}

	const Emitter& EmitterById(std::string_view Id)
	{
		for (const Emitter& E : Tables().emitters)
		{
			if (E.id == Id)
			{
				return E;
			}
		}
		static const Emitter None;
		FAIL("no emitter " << std::string(Id));
		return None;
	}

	std::string Bed(std::string_view ZoneId, std::string_view ThemeName)
	{
		const abyss::JsonValue& Amb = audio_test::Manifest().Get("ambience");
		if (const abyss::JsonValue* Zone = Amb.Get("zones").Find(ZoneId))
		{
			return std::string(Zone->AsString());
		}
		if (const abyss::JsonValue* Theme = Amb.Get("themes").Find(ThemeName))
		{
			return std::string(Theme->AsString());
		}
		return {};
	}
}

TEST_SUITE("audio")
{
	TEST_CASE("ambience tables parse from the manifest")
	{
		const AmbienceTables& T = Tables();
		REQUIRE(T.loaded);
		REQUIRE(T.regions.size() == 1);
		const AreaLoop& Rim = T.regions[0];
		CHECK(Rim.id == "breach_rim");
		CHECK(Rim.asset == "SW_AMB_BreachRim");
		CHECK(Rim.zone == "emerald_plains");
		CHECK(Rim.replacesBed);
		CHECK(Rim.area.col == 15.0);
		CHECK(Rim.area.row == 95.0);
		CHECK(Rim.area.radius == 16.0);
		CHECK(Rim.area.exitRadius == 17.0);
		CHECK(Rim.when.monsterAlive.empty());  // always: the breach stays open
		REQUIRE(T.layers.size() == 1);
		const AreaLoop& Ring = T.layers[0];
		CHECK(Ring.id == "gnawed_field_ringing");
		CHECK(Ring.asset == "SW_AMB_GnawedFieldRinging");
		CHECK_FALSE(Ring.replacesBed);
		CHECK(Ring.when.monsterAlive == "hunt_hungerbell");
		CHECK(Ring.when.untilFlag == "rf_hungerbell_silenced");   // Wave 2 (2G stage H): replaces the `while`
		CHECK(Rim.when.untilFlag.empty());
		CHECK(Ring.fadeInSec == 4.0);
		CHECK(Ring.fadeOutSec == 6.0);
		const Emitter& Knock = EmitterById("ashwheat_knock");
		CHECK(Knock.assets.size() == 3);
		CHECK(Knock.innerTiles == 2.0);
		CHECK(Knock.falloffTiles == 8.0);
		CHECK(Knock.hasArea);
		CHECK(Knock.areaCol == 40.0);
		CHECK(Knock.areaRow == 52.0);
		const Emitter& Hearth = EmitterById("knellwatch_hearth");
		CHECK(Hearth.campSlot == "campfire");
		CHECK(Hearth.camp == 1);
		CHECK(Hearth.hasAnchor);
		// Every loop is a looping ambience asset.
		const abyss::JsonValue& Assets = audio_test::Manifest().Get("assets");
		std::vector<std::string> Names{ Rim.asset, Ring.asset };
		for (const Emitter& E : T.emitters)
		{
			Names.insert(Names.end(), E.assets.begin(), E.assets.end());
		}
		for (const std::string& Name : Names)
		{
			CHECK_MESSAGE(Assets.Get(Name).Get("loop").AsBool(false), Name);
			CHECK_MESSAGE(Assets.Get(Name).Get("kind").AsString() == "ambience", Name);
		}
	}

	TEST_CASE("the bed follows the presentation theme")
	{
		const abyss::DataStore& Data = audio_test::Data();
		const abyss::MapDef* Plains = Data.FindMap("emerald_plains");
		const abyss::MapDef* Tower = Data.FindMap("ember_tower");
		REQUIRE(Plains != nullptr);
		REQUIRE(Tower != nullptr);
		CHECK(BedThemeName(Plains, "plains") == "march");
		CHECK(BedThemeName(Tower, "plains") == "plains");
		CHECK(BedThemeName(nullptr, "abyss") == "abyss");  // labyrinth floors: no map def
		CHECK(Bed("emerald_plains", BedThemeName(Plains, "plains")) == "SW_AMB_March");
		// Immersive v0.40: Ember Tower sanctuary & Chapters 2-5 each have dedicated biome ambience beds.
		CHECK(Bed("ember_tower", BedThemeName(Tower, "plains")) == "SW_AMB_EmberTowerHearth");
		CHECK(Bed("a_march_zone", "march") == "SW_AMB_March");
		CHECK(Bed("twilight_forest", "forest") == "SW_AMB_HangwoodRopes");
		CHECK(Bed("anvil_mountains", "mountain") == "SW_AMB_AnvilBlizzardForge");
		CHECK(Bed("scorching_desert", "desert") == "SW_AMB_SaltPyreWind");
		CHECK(Bed("abyss_rift", "abyss") == "SW_AMB_AbyssWound");
		CHECK(Bed("unmapped_zone", "unknown_theme").empty());
	}

	TEST_CASE("emitter attenuation: full inside, linear to silence")
	{
		CHECK(EmitterGain(0.0, 2.0, 8.0) == 1.0);
		CHECK(EmitterGain(2.0, 2.0, 8.0) == 1.0);
		CHECK(EmitterGain(6.0, 2.0, 8.0) == doctest::Approx(0.5));
		CHECK(EmitterGain(9.0, 2.0, 8.0) == doctest::Approx(0.125));
		CHECK(EmitterGain(10.0, 2.0, 8.0) == 0.0);
		CHECK(EmitterGain(30.0, 2.0, 8.0) == 0.0);
		CHECK(EmitterGain(1.0, 1.5, 0.0) == 1.0);
		CHECK(EmitterGain(1.6, 1.5, 0.0) == 0.0);
		CHECK(Distance(15.0, 15.0, 18.0, 19.0) == doctest::Approx(5.0));
	}

	TEST_CASE("emitter spots: set pieces first, then the placement")
	{
		const abyss::MapDef* Plains = audio_test::Data().FindMap("emerald_plains");
		REQUIRE(Plains != nullptr);
		std::vector<Spot> Spots;
		const Emitter& Knock = EmitterById("ashwheat_knock");
		CHECK(EmitterSpots(Knock, {}, Plains, Spots) == SpotSource::AreaCentre);
		REQUIRE(Spots.size() == 1);
		CHECK(Spots[0].col == 40.0);
		CHECK(Spots[0].row == 52.0);
		CHECK(Spots[0].asset == "SW_AMB_AshwheatKnock_01");
		const std::vector<std::pair<double, double>> Doors{ { 37.4, 53.0 }, { 42.2, 54.6 }, { 43.4, 50.8 }, { 41.0, 49.0 } };
		CHECK(EmitterSpots(Knock, Doors, Plains, Spots) == SpotSource::SetPieces);
		REQUIRE(Spots.size() == 4);
		CHECK(Spots[0].asset == "SW_AMB_AshwheatKnock_01");
		CHECK(Spots[1].asset == "SW_AMB_AshwheatKnock_02");
		CHECK(Spots[2].asset == "SW_AMB_AshwheatKnock_03");
		CHECK(Spots[3].asset == "SW_AMB_AshwheatKnock_01");
		CHECK(Spots[1].col == 42.2);
		// The hearth: camp 1's campfire slot (abyss::CampProps on the real map), the manifest's anchor without a map.
		const Emitter& Hearth = EmitterById("knellwatch_hearth");
		CHECK(EmitterSpots(Hearth, {}, Plains, Spots) == SpotSource::CampSlot);
		REQUIRE(Spots.size() == 1);
		CHECK(Spots[0].col == doctest::Approx(Hearth.anchorCol));
		CHECK(Spots[0].row == doctest::Approx(Hearth.anchorRow));
		CHECK(EmitterSpots(Hearth, {}, nullptr, Spots) == SpotSource::Anchor);
		Emitter Bare;
		Bare.assets = { "A" };
		CHECK(EmitterSpots(Bare, {}, Plains, Spots) == SpotSource::None);
		CHECK(Spots.empty());
	}

	TEST_CASE("the region bed and the layer: geometry, conditions, crossfade weights")
	{
		const AreaLoop& Rim = Tables().regions[0];
		const AreaLoop& Ring = Tables().layers[0];
		AbyssAudioData::CircleTracker Tracker;
		const std::vector<AbyssAudioData::TileCircle> Circles = Areas(Tables().regions);
		Tracker.Update(Circles, AbyssAudioData::TileOf(15.0, 112.0));  // 17 tiles: outside
		CHECK_FALSE(Tracker.IsInside(0));
		Tracker.Update(Circles, AbyssAudioData::TileOf(15.0, 111.0));  // 16: inside
		CHECK(Tracker.IsInside(0));
		Tracker.Update(Circles, AbyssAudioData::TileOf(15.0, 112.0));  // 17: stays
		CHECK(Tracker.IsInside(0));
		Tracker.Update(Circles, AbyssAudioData::TileOf(15.0, 113.0));  // 18: leaves
		CHECK_FALSE(Tracker.IsInside(0));
		// Wave 2: the layer rings until M2's turn-in sets rf_hungerbell_silenced, whether the Hungerbell lives or not (its
		// untilFlag replaces Wave 1's `while`); the region bed holds always.
		std::vector<std::string> Alive{ "hunt_hungerbell" };
		std::vector<std::string> Flags;
		const auto IsAlive = [&Alive](std::string_view Id) { return AbyssAudioData::Contains(Alive, Id); };
		const auto HasFlag = [&Flags](std::string_view Id) { return AbyssAudioData::Contains(Flags, Id); };
		CHECK(AbyssAudioData::Holds(Ring.when, IsAlive, HasFlag));
		Alive.clear();
		CHECK(AbyssAudioData::Holds(Ring.when, IsAlive, HasFlag));   // the hunt is dead, the field still rings
		Flags.push_back("rf_hungerbell_silenced");
		CHECK_FALSE(AbyssAudioData::Holds(Ring.when, IsAlive, HasFlag));
		Alive.push_back("hunt_hungerbell");
		CHECK_FALSE(AbyssAudioData::Holds(Ring.when, IsAlive, HasFlag));   // silenced, even with a Hungerbell about
		CHECK(AbyssAudioData::Holds(Rim.when, IsAlive, HasFlag));
		// The flag is the one M2 sets (a real quest's setsFlags).
		const abyss::QuestDef* M2 = audio_test::Data().FindQuest("q_rf_gnawed_field");
		REQUIRE(M2 != nullptr);
		CHECK(AbyssAudioData::Contains(M2->setsFlags, Ring.when.untilFlag));
		// Without flags (the two-argument form) an untilFlag row holds; a row without one keeps the monster rule.
		Alive.clear();
		CHECK(AbyssAudioData::Holds(Ring.when, IsAlive));
		AbyssAudioData::WhileCondition W1 = Ring.when;
		W1.untilFlag.clear();
		CHECK_FALSE(AbyssAudioData::Holds(W1, IsAlive, HasFlag));
		Alive.push_back("hunt_hungerbell");
		CHECK(AbyssAudioData::Holds(W1, IsAlive, HasFlag));
		const abyss::JsonValue Row = audio_test::Json(R"({"while": {"monsterAlive": "m"}, "untilFlag": "f"})");
		const AbyssAudioData::WhileCondition Parsed = AbyssAudioData::ReadWhile(Row);
		CHECK(Parsed.monsterAlive == "m");
		CHECK(Parsed.untilFlag == "f");
		CHECK(AbyssAudioData::ReadWhile(audio_test::Json("{}")).untilFlag.empty());
		// Crossfade weights: in over fadeInSec, out over fadeOutSec.
		double W = 0.0;
		for (int I = 0; I < 30; ++I)
		{
			W = AbyssAudioData::Ramp(W, true, Rim.fadeInSec, Rim.fadeOutSec, 0.05);
		}
		CHECK(W == doctest::Approx(0.5));
		for (int I = 0; I < 40; ++I)
		{
			W = AbyssAudioData::Ramp(W, true, Rim.fadeInSec, Rim.fadeOutSec, 0.05);
		}
		CHECK(W == 1.0);
		W = AbyssAudioData::Ramp(W, false, Ring.fadeInSec, Ring.fadeOutSec, 3.0);
		CHECK(W == doctest::Approx(0.5));
		CHECK(AbyssAudioData::Ramp(0.2, false, 1.0, 0.0, 0.01) == 0.0);
		CHECK(AbyssAudioData::Ramp(0.2, true, 0.0, 1.0, 0.01) == 1.0);
	}

	TEST_CASE("Immersive v0.40 real footstep banks & physiological low-HP / bullet-time audio sculpting")
	{
		using namespace AbyssAmbienceRules;
		// Real surface banks (zero pitch-shifted grass/dirt hacks).
		CHECK(std::string_view(FootstepForTileAndTheme("plains", "water", false).surfaceBank) == "water");
		CHECK(std::string_view(FootstepForTileAndTheme("mountain", "grass", false).surfaceBank) == "snow");
		CHECK(std::string_view(FootstepForTileAndTheme("desert", "dirt", false).surfaceBank) == "sand");
		CHECK(std::string_view(FootstepForTileAndTheme("abyss", "dirt", false).surfaceBank) == "ash");
		CHECK(std::string_view(FootstepForTileAndTheme("sanctuary", "camp", false).surfaceBank) == "wood");
		CHECK(std::string_view(FootstepForTileAndTheme("plains", "stone", true).surfaceBank) == "stone");
		CHECK(FootstepForTileAndTheme("plains", "stone", true).bSpatialReverb);

		// Physiological low-HP & bullet-time acoustic mix.
		const PhysiologicalAudioMix Healthy = EvaluatePhysiologicalAudio(0.85f, false, true);
		CHECK(Healthy.worldLpfHz == doctest::Approx(20000.f));
		CHECK_FALSE(Healthy.bHeartbeatActive);
		CHECK(Healthy.heartbeatGain == doctest::Approx(0.f));

		const PhysiologicalAudioMix BulletTime = EvaluatePhysiologicalAudio(0.85f, true, true);
		CHECK(BulletTime.worldLpfHz == doctest::Approx(1200.f));
		CHECK_FALSE(BulletTime.bHeartbeatActive);

		const PhysiologicalAudioMix Critical = EvaluatePhysiologicalAudio(0.08f, false, true);
		CHECK(Critical.bHeartbeatActive);
		CHECK(Critical.worldLpfHz == doctest::Approx(950.f));
		CHECK(Critical.heartbeatGain == doctest::Approx(0.68f));
		CHECK(Critical.heartbeatPitch == doctest::Approx(1.42f));

		const PhysiologicalAudioMix Dead = EvaluatePhysiologicalAudio(0.0f, false, false);
		CHECK_FALSE(Dead.bHeartbeatActive);
		CHECK(Dead.worldLpfHz == doctest::Approx(1800.f));
	}

	TEST_CASE("deterministic ZoneGrid DDA wall occlusion and distance rolloff")
	{
		using namespace AbyssAmbienceRules;

		abyss::ZoneGrid Grid(24, 24);
		for (int32_t R = 0; R < 24; ++R)
		{
			for (int32_t C = 0; C < 24; ++C)
			{
				Grid.SetTile(C, R, abyss::TileType::Grass);
			}
		}

		// 1. Clear line of sight within 3 tiles: full gain, 20 kHz LPF, 0 walls.
		const FSpatialAcousticsResult NearClear = EvaluateZoneGridAcoustics(&Grid, 2.0, 10.0, 4.5, 10.0, 18.0, false);
		CHECK(NearClear.occludingWalls == 0);
		CHECK(NearClear.lpfHz == doctest::Approx(20000.f));
		CHECK(NearClear.gainMul == doctest::Approx(1.0f));

		// 2. Water / Stone tiles do NOT occlude audio; distance attenuates monotonically from 3 to 18 tiles.
		Grid.SetTile(5, 10, abyss::TileType::Water);
		Grid.SetTile(6, 10, abyss::TileType::Stone);
		const FSpatialAcousticsResult MidClear = EvaluateZoneGridAcoustics(&Grid, 2.0, 10.0, 9.0, 10.0, 18.0, false);
		const FSpatialAcousticsResult FarClear = EvaluateZoneGridAcoustics(&Grid, 2.0, 10.0, 15.0, 10.0, 18.0, false);
		const FSpatialAcousticsResult BeyondMax = EvaluateZoneGridAcoustics(&Grid, 2.0, 10.0, 22.0, 10.0, 18.0, false);
		CHECK(MidClear.occludingWalls == 0);
		CHECK(MidClear.gainMul < NearClear.gainMul);
		CHECK(FarClear.gainMul < MidClear.gainMul);
		CHECK(FarClear.gainMul > 0.f);
		CHECK(BeyondMax.gainMul == doctest::Approx(0.f));

		// 3. Single solid Wall tile muffles to 2600 Hz and 0.68x gain (distance <= 3 tiles).
		Grid.SetTile(3, 10, abyss::TileType::Wall);
		const FSpatialAcousticsResult OneWall = EvaluateZoneGridAcoustics(&Grid, 2.0, 10.0, 4.5, 10.0, 18.0, false);
		CHECK(OneWall.occludingWalls == 1);
		CHECK(OneWall.lpfHz == doctest::Approx(2600.f));
		CHECK(OneWall.gainMul == doctest::Approx(0.68f));

		// 4. Indoor sub-dungeon tightens stone wall absorption (2600 * 0.88 = 2288 Hz).
		const FSpatialAcousticsResult OneWallIndoor = EvaluateZoneGridAcoustics(&Grid, 2.0, 10.0, 4.5, 10.0, 18.0, true);
		CHECK(OneWallIndoor.occludingWalls == 1);
		CHECK(OneWallIndoor.lpfHz == doctest::Approx(2600.f * 0.88f));

		// 5. Two walls (Wall + CampWall) -> 1350 Hz / 0.46x; three+ walls -> 800 Hz / 0.32x.
		Grid.SetTile(4, 10, abyss::TileType::CampWall);
		const FSpatialAcousticsResult TwoWalls = EvaluateZoneGridAcoustics(&Grid, 2.0, 10.0, 5.0, 10.0, 18.0, false);
		CHECK(TwoWalls.occludingWalls == 2);
		CHECK(TwoWalls.lpfHz == doctest::Approx(1350.f));
		CHECK(TwoWalls.gainMul == doctest::Approx(0.46f));

		Grid.SetTile(5, 10, abyss::TileType::Wall);
		const FSpatialAcousticsResult ThreeWalls = EvaluateZoneGridAcoustics(&Grid, 2.0, 10.0, 6.0, 10.0, 18.0, false);
		CHECK(ThreeWalls.occludingWalls == 3);
		CHECK(ThreeWalls.lpfHz == doctest::Approx(800.f));
		CHECK(ThreeWalls.gainMul < TwoWalls.gainMul);

		// 6. Source resting directly on a wall edge tile does not self-occlude when no wall sits strictly between hero and source.
		Grid.SetTile(12, 12, abyss::TileType::Wall);
		const FSpatialAcousticsResult EdgeSource = EvaluateZoneGridAcoustics(&Grid, 10.0, 12.0, 12.0, 12.0, 18.0, false);
		CHECK(EdgeSource.occludingWalls == 0);
	}
}
