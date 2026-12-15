// AbyssAmbienceRules: the remake's ambience beyond the zone bed (U7; manifest `ambience`, AU2 dark_ambience.py).
//
// * Bed: the zone row (`zones`), else the theme row (`themes`) of the map's presentation theme when it has one (the
//   dark remake's `march`), else of its generator theme (today's rule for every other zone).
// * Region beds (`regions`): inside the region (geometry and hysteresis of AbyssAudioData) the region's loop fades in
//   over fadeInSec and, with `replacesBed`, the bed fades out by the same weight (a crossfade); leaving reverses it
//   over fadeOutSec. Layers (`layers`): a loop over the bed inside the area while `while` holds.
// * Emitters (`emitters`): looping point sources; one asset per spot (spot i plays assets[i % n]); spots come from the
//   set pieces (UAbyssAudioSystem::SetZoneEmitterSpots), else the placement: the camp slot's centre (`campSlot` of
//   camp `camp`, 1-based, via abyss::CampProps), the `anchor` tile, or the `area` centre (one spot). Volume: full
//   within innerTiles of the hero, then linear in amplitude to silence at innerTiles + falloffTiles.
//
// Pure helper (std + AbyssCore public headers only); tested in PresentationTests/tests/audio_ambience_test.cpp.
#pragma once

#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "abyss/base/Enums.h"
#include "abyss/base/Json.h"
#include "abyss/data/MapData.h"
#include "abyss/world/Grid.h"
#include "abyss/world/MapGen.h"

#include "Audio/AbyssAudioDataRules.h"
#include "World/AbyssThemeRules.h"

namespace AbyssAmbienceRules
{
	/** A region bed or a layer: a loop played inside an area of a zone. */
	struct AreaLoop
	{
		std::string id;
		std::string asset;
		std::string zone;
		AbyssAudioData::TileCircle area;
		AbyssAudioData::WhileCondition when;
		bool replacesBed = false;
		double fadeInSec = 3.0;
		double fadeOutSec = 3.0;
	};

	struct Emitter
	{
		std::string id;
		std::vector<std::string> assets;
		double innerTiles = 1.0;
		double falloffTiles = 6.0;
		std::string zone;
		std::string campSlot;  // camp prop type ("campfire"), with camp (1-based)
		int camp = 0;
		bool hasAnchor = false;
		double anchorCol = 0.0;
		double anchorRow = 0.0;
		bool hasArea = false;
		double areaCol = 0.0;
		double areaRow = 0.0;
	};

	struct AmbienceTables
	{
		std::vector<AreaLoop> regions;
		std::vector<AreaLoop> layers;
		std::vector<Emitter> emitters;
		bool loaded = false;
	};

	inline AreaLoop ReadAreaLoop(const std::string& Id, const abyss::JsonValue& Row, bool bRegion)
	{
		using namespace AbyssAudioData;
		AreaLoop Out;
		Out.id = Id;
		Out.asset = Str(Row.Get("asset"));
		Out.zone = Str(Row.Get("zone"));
		Out.area = ReadCircle(Row);
		Out.when = ReadWhile(Row);
		Out.replacesBed = bRegion && Row.Get("replacesBed").AsBool(false);
		Out.fadeInSec = Num(Row.Get("fadeInSec"), 3.0);
		Out.fadeOutSec = Num(Row.Get("fadeOutSec"), 3.0);
		return Out;
	}

	inline AmbienceTables Parse(const abyss::JsonValue& Ambience)
	{
		using namespace AbyssAudioData;
		AmbienceTables Out;
		if (!Ambience.IsObject())
		{
			return Out;
		}
		for (const abyss::JsonMember& Row : Ambience.Get("regions").Members())
		{
			AreaLoop Loop = ReadAreaLoop(Row.key, Row.value, /*bRegion*/ true);
			if (!Loop.asset.empty() && Loop.area.radius > 0.0)
			{
				Out.regions.push_back(std::move(Loop));
			}
		}
		for (const abyss::JsonMember& Row : Ambience.Get("layers").Members())
		{
			AreaLoop Loop = ReadAreaLoop(Row.key, Row.value, /*bRegion*/ false);
			if (!Loop.asset.empty() && Loop.area.radius > 0.0)
			{
				Out.layers.push_back(std::move(Loop));
			}
		}
		for (const abyss::JsonMember& Row : Ambience.Get("emitters").Members())
		{
			Emitter E;
			E.id = Row.key;
			E.assets = Strings(Row.value.Get("assets"));
			const abyss::JsonValue& Att = Row.value.Get("attenuation");
			E.innerTiles = Num(Att.Get("innerTiles"), 1.0);
			E.falloffTiles = Num(Att.Get("falloffTiles"), 6.0);
			const abyss::JsonValue& Place = Row.value.Get("placement");
			E.zone = Str(Place.Get("zone"));
			E.campSlot = Str(Place.Get("campSlot"));
			E.camp = Place.Get("camp").AsInt(0);
			if (Place.Get("anchor").IsObject())
			{
				E.hasAnchor = true;
				E.anchorCol = Num(Place.Get("anchor").Get("col"), 0.0);
				E.anchorRow = Num(Place.Get("anchor").Get("row"), 0.0);
			}
			if (Place.Get("area").IsObject())
			{
				E.hasArea = true;
				E.areaCol = Num(Place.Get("area").Get("col"), 0.0);
				E.areaRow = Num(Place.Get("area").Get("row"), 0.0);
			}
			if (!E.assets.empty())
			{
				Out.emitters.push_back(std::move(E));
			}
		}
		Out.loaded = true;
		return Out;
	}

	inline std::vector<AbyssAudioData::TileCircle> Areas(const std::vector<AreaLoop>& Loops)
	{
		std::vector<AbyssAudioData::TileCircle> Out;
		Out.reserve(Loops.size());
		for (const AreaLoop& Loop : Loops)
		{
			Out.push_back(Loop.area);
		}
		return Out;
	}

	/** The theme name the bed table is keyed by: the map's presentation theme when it has one, else its theme. */
	inline std::string_view BedThemeName(const abyss::MapDef* Map, std::string_view SnapshotTheme)
	{
		if (Map != nullptr && Map->hasPresentationTheme)
		{
			return abyss::EnumName(Map->presentationTheme);
		}
		return SnapshotTheme;
	}

	/**
	 * The theme names the bed table is tried with, nearest first (dark remake Wave 3): the presentation theme and its
	 * parents (AbyssThemeRules::ThemeChain over terrain_styles.json themeParents: the Pit has no bed of its own and
	 * keeps the march's), else the map's theme alone.
	 */
	inline std::vector<std::string> BedThemeNames(const abyss::MapDef* Map, std::string_view SnapshotTheme,
		const abyss::JsonValue* TerrainStyles)
	{
		if (Map != nullptr && Map->hasPresentationTheme)
		{
			return AbyssThemeRules::ThemeChain(TerrainStyles, abyss::EnumName(Map->presentationTheme));
		}
		return std::vector<std::string>{ std::string(SnapshotTheme) };
	}

	/** Emitter volume for the hero's distance (tiles): 1 within inner, linear to 0 at inner + falloff. */
	inline double EmitterGain(double DistanceTiles, double InnerTiles, double FalloffTiles)
	{
		if (DistanceTiles <= InnerTiles)
		{
			return 1.0;
		}
		if (FalloffTiles <= 0.0 || DistanceTiles >= InnerTiles + FalloffTiles)
		{
			return 0.0;
		}
		return 1.0 - (DistanceTiles - InnerTiles) / FalloffTiles;
	}

	struct Spot
	{
		double col = 0.0;
		double row = 0.0;
		std::string asset;
	};

	enum class SpotSource : unsigned char
	{
		None,
		SetPieces,  // spots handed over by the set-piece layer
		CampSlot,
		Anchor,
		AreaCentre,
	};

	/**
	 * Where an emitter plays in a map: the set pieces' spots (one per spot), else the placement. Map may be null (no
	 * camp lookup). Out: the spots with their asset (spot i plays assets[i % n]).
	 */
	inline SpotSource EmitterSpots(const Emitter& E, const std::vector<std::pair<double, double>>& SetPieceSpots,
		const abyss::MapDef* Map, std::vector<Spot>& Out)
	{
		Out.clear();
		if (E.assets.empty())
		{
			return SpotSource::None;
		}
		if (!SetPieceSpots.empty())
		{
			for (std::size_t I = 0; I < SetPieceSpots.size(); ++I)
			{
				Out.push_back(Spot{ SetPieceSpots[I].first, SetPieceSpots[I].second, E.assets[I % E.assets.size()] });
			}
			return SpotSource::SetPieces;
		}
		if (!E.campSlot.empty() && E.camp > 0 && Map != nullptr)
		{
			for (const abyss::CampProp& Prop : abyss::CampProps(*Map))
			{
				if (Prop.campIndex == E.camp - 1 && Prop.type == E.campSlot)
				{
					Out.push_back(Spot{ Prop.centre.x, Prop.centre.y, E.assets[0] });
					return SpotSource::CampSlot;
				}
			}
		}
		if (E.hasAnchor)
		{
			Out.push_back(Spot{ E.anchorCol, E.anchorRow, E.assets[0] });
			return SpotSource::Anchor;
		}
		if (E.hasArea)
		{
			Out.push_back(Spot{ E.areaCol, E.areaRow, E.assets[0] });
			return SpotSource::AreaCentre;
		}
		return SpotSource::None;
	}

	inline double Distance(double Col0, double Row0, double Col1, double Row1)
	{
		const double Dc = Col1 - Col0;
		const double Dr = Row1 - Row0;
		return std::sqrt(Dc * Dc + Dr * Dr);
	}

	// ---- M4.1 Spatial acoustics & biome-aware footsteps ------------------------------------------------------------

	enum class AcousticProfile : unsigned char
	{
		OpenExterior,
		ForestCanopy,
		SubterraneanCrypt,
	};

	struct AcousticSpec
	{
		AcousticProfile profile = AcousticProfile::OpenExterior;
		float reverbSendMin = 0.12f;
		float reverbSendMax = 0.22f;
		float lpfRadiusMin = 700.f;
		float lpfRadiusMax = 2400.f;
		float lpfFreqAtMax = 2800.f;
		float ambiencePitch = 1.0f;
		float ambienceLpfHz = 18000.f;
	};

	inline AcousticSpec AcousticSpecForZone(std::string_view MapId, std::string_view ThemeName,
		bool bInSubDungeon, bool bInLabyrinth)
	{
		if (bInSubDungeon || bInLabyrinth || MapId.rfind("sub_", 0) == 0 || ThemeName == "labyrinth")
		{
			return AcousticSpec{
				AcousticProfile::SubterraneanCrypt, 0.48f, 0.78f, 600.f, 2100.f, 2200.f, 0.78f, 2600.f
			};
		}
		if (ThemeName == "abyss" || MapId == "abyss_rift")
		{
			return AcousticSpec{
				AcousticProfile::SubterraneanCrypt, 0.42f, 0.68f, 650.f, 2300.f, 2500.f, 0.86f, 3400.f
			};
		}
		if (ThemeName == "forest" || ThemeName == "hangwood" || MapId == "twilight_forest")
		{
			return AcousticSpec{
				AcousticProfile::ForestCanopy, 0.25f, 0.42f, 700.f, 2400.f, 2800.f, 0.92f, 5500.f
			};
		}
		if (ThemeName == "mountain" || MapId == "anvil_mountains")
		{
			return AcousticSpec{
				AcousticProfile::OpenExterior, 0.30f, 0.52f, 750.f, 2600.f, 3000.f, 0.84f, 4800.f
			};
		}
		if (ThemeName == "desert" || MapId == "scorching_desert")
		{
			return AcousticSpec{
				AcousticProfile::OpenExterior, 0.14f, 0.24f, 750.f, 2600.f, 3200.f, 1.14f, 7200.f
			};
		}
		return AcousticSpec{};
	}

	struct FootstepSpec
	{
		const char* surfaceBank = "grass";
		float pitchMul = 1.0f;
		float gainMul = 1.0f;
		bool bSpatialReverb = false;
	};

	inline FootstepSpec FootstepForTileAndTheme(std::string_view ThemeName, std::string_view TileName,
		bool bInSubDungeon)
	{
		if (TileName == "water")
		{
			return FootstepSpec{ "water", 1.0f, 0.94f, bInSubDungeon };
		}
		if (TileName == "wood")
		{
			return FootstepSpec{ "wood", 1.0f, 0.96f, bInSubDungeon };
		}
		if (bInSubDungeon || TileName == "stone" || TileName == "wall")
		{
			return FootstepSpec{ "stone", bInSubDungeon ? 0.94f : 1.0f, bInSubDungeon ? 1.05f : 1.0f, bInSubDungeon };
		}
		if (ThemeName == "sanctuary" && (TileName == "camp" || TileName == "dirt"))
		{
			return FootstepSpec{ "wood", 1.0f, 0.92f, false };
		}
		if (ThemeName == "mountain")
		{
			// Immersive v0.40: genuine synthesized snow-crunch bank.
			return FootstepSpec{ "snow", 1.0f, 0.94f, false };
		}
		if (ThemeName == "desert")
		{
			// Immersive v0.40: genuine synthesized dry desert sand bank.
			return FootstepSpec{ "sand", 1.0f, 0.88f, false };
		}
		if (ThemeName == "abyss")
		{
			// Immersive v0.40: genuine synthesized scorched ash / obsidian grit bank.
			return FootstepSpec{ "ash", 1.0f, 0.96f, true };
		}
		if (TileName == "dirt" || TileName == "camp" || TileName == "campWall")
		{
			return FootstepSpec{ "dirt", 1.0f, 1.0f, false };
		}
		return FootstepSpec{ "grass", 1.0f, 1.0f, false };
	}

	// ---- Immersive v0.40: Physiological Low-HP & Bullet-Time Acoustic Sculpting ------------------------------------

	struct PhysiologicalAudioMix
	{
		float worldLpfHz = 20000.f;
		float heartbeatGain = 0.f;
		float heartbeatPitch = 1.f;
		bool bHeartbeatActive = false;
	};

	/**
	 * Evaluates dynamic low-pass muffling & anatomical heartbeat gain/tempo:
	 * - Below 28% HP (while alive): world audio smoothly low-passes down toward 950 Hz and heartbeat rises to 0.68 gain
	 *   while accelerating tempo from 1.0x (60 BPM) up to 1.42x (~85 BPM).
	 * - During Parry / Perfect-Dodge bullet-time (bBulletTime): crisp dramatic LPF sweep down to 1200 Hz.
	 */
	inline PhysiologicalAudioMix EvaluatePhysiologicalAudio(float HpRatio, bool bBulletTime, bool bAlive)
	{
		PhysiologicalAudioMix Out;
		if (!bAlive)
		{
			Out.worldLpfHz = 1800.f;
			return Out;
		}
		const float ClampedHp = HpRatio < 0.f ? 0.f : (HpRatio > 1.f ? 1.f : HpRatio);
		float LpfHz = 20000.f;
		if (ClampedHp < 0.28f)
		{
			const float Severity = (0.28f - ClampedHp) / 0.20f;
			const float T = Severity > 1.f ? 1.f : Severity;
			LpfHz = 4800.f - (4800.f - 950.f) * T;
			Out.heartbeatGain = 0.14f + 0.54f * T;
			Out.heartbeatPitch = 1.0f + 0.42f * T;
			Out.bHeartbeatActive = true;
		}
		if (bBulletTime && LpfHz > 1200.f)
		{
			LpfHz = 1200.f;
		}
		Out.worldLpfHz = LpfHz;
		return Out;
	}

	// ---- Track 5 (v0.41): Deterministic ZoneGrid DDA Wall Occlusion & Distance Attenuation -------------------------

	struct FSpatialAcousticsResult
	{
		float gainMul = 1.f;
		float lpfHz = 20000.f;
		int occludingWalls = 0;
		float distanceTiles = 0.f;
	};

	inline bool IsAcousticallySolidTile(abyss::TileType Tile)
	{
		return Tile == abyss::TileType::Wall || Tile == abyss::TileType::CampWall;
	}

	/**
	 * Deterministic 2D grid DDA acoustic raymarch between hero and sound source in tile space.
	 * Because zone meshes are NoCollision, UE physics occlusion traces are disabled and this pure grid DDA provides
	 * exact wall-muffling LPF + distance attenuation across outdoor maps, camps, sub-dungeons, and Labyrinth walls.
	 */
	template <typename WallPred>
	inline FSpatialAcousticsResult EvaluateGridSpatialAcoustics(
		double HeroCol, double HeroRow, double SrcCol, double SrcRow,
		double MaxHearTiles, bool bIndoorSubDungeon, WallPred&& IsWallTile)
	{
		FSpatialAcousticsResult Out;
		const double Dx = SrcCol - HeroCol;
		const double Dy = SrcRow - HeroRow;
		const double Dist = std::sqrt(Dx * Dx + Dy * Dy);
		Out.distanceTiles = static_cast<float>(Dist);

		constexpr double InnerTiles = 3.0;
		const double OuterTiles = MaxHearTiles > InnerTiles + 1.0 ? MaxHearTiles : (InnerTiles + 1.0);
		float DistGain = 1.f;
		if (Dist >= OuterTiles)
		{
			DistGain = 0.f;
		}
		else if (Dist > InnerTiles)
		{
			const double U = (Dist - InnerTiles) / (OuterTiles - InnerTiles);
			DistGain = static_cast<float>((1.0 - U) / (1.0 + 1.25 * U));
		}

		// Amanatides & Woo 2D DDA over integer cells (shift +0.5 so tile c spans [c, c+1) matching RoundToTile).
		const double X0 = HeroCol + 0.5;
		const double Y0 = HeroRow + 0.5;
		const double X1 = SrcCol + 0.5;
		const double Y1 = SrcRow + 0.5;
		int C = static_cast<int>(std::floor(X0));
		int R = static_cast<int>(std::floor(Y0));
		const int EndC = static_cast<int>(std::floor(X1));
		const int EndR = static_cast<int>(std::floor(Y1));

		int Walls = 0;
		if (C != EndC || R != EndR)
		{
			const double RayDx = X1 - X0;
			const double RayDy = Y1 - Y0;
			const int StepX = RayDx > 0.0 ? 1 : (RayDx < 0.0 ? -1 : 0);
			const int StepY = RayDy > 0.0 ? 1 : (RayDy < 0.0 ? -1 : 0);

			const double InvDx = std::fabs(RayDx) > 1e-9 ? (1.0 / std::fabs(RayDx)) : 1e30;
			const double InvDy = std::fabs(RayDy) > 1e-9 ? (1.0 / std::fabs(RayDy)) : 1e30;

			double TMaxX = StepX > 0
				? (static_cast<double>(C + 1) - X0) * InvDx
				: (StepX < 0 ? (X0 - static_cast<double>(C)) * InvDx : 1e30);
			double TMaxY = StepY > 0
				? (static_cast<double>(R + 1) - Y0) * InvDy
				: (StepY < 0 ? (Y0 - static_cast<double>(R)) * InvDy : 1e30);

			constexpr int MaxSteps = 96;
			for (int Step = 0; Step < MaxSteps && (C != EndC || R != EndR); ++Step)
			{
				if (TMaxX < TMaxY)
				{
					C += StepX;
					TMaxX += InvDx;
				}
				else if (TMaxY < TMaxX)
				{
					R += StepY;
					TMaxY += InvDy;
				}
				else
				{
					C += StepX;
					R += StepY;
					TMaxX += InvDx;
					TMaxY += InvDy;
				}
				if (C == EndC && R == EndR)
				{
					break;
				}
				if (IsWallTile(C, R))
				{
					++Walls;
					if (Walls >= 3)
					{
						break;
					}
				}
			}
		}

		float OccGain = 1.f;
		float OccLpf = 20000.f;
		if (Walls == 1)
		{
			OccGain = 0.68f;
			OccLpf = 2600.f;
		}
		else if (Walls == 2)
		{
			OccGain = 0.46f;
			OccLpf = 1350.f;
		}
		else if (Walls >= 3)
		{
			OccGain = 0.32f;
			OccLpf = 800.f;
		}
		if (bIndoorSubDungeon && Walls > 0)
		{
			OccLpf *= 0.88f;
		}

		Out.occludingWalls = Walls;
		Out.gainMul = DistGain * OccGain;
		Out.lpfHz = OccLpf;
		return Out;
	}

	inline FSpatialAcousticsResult EvaluateZoneGridAcoustics(
		const abyss::ZoneGrid* Grid, double HeroCol, double HeroRow, double SrcCol, double SrcRow,
		double MaxHearTiles, bool bIndoorSubDungeon)
	{
		if (Grid == nullptr)
		{
			return EvaluateGridSpatialAcoustics(HeroCol, HeroRow, SrcCol, SrcRow, MaxHearTiles, bIndoorSubDungeon,
				[](int, int) { return false; });
		}
		return EvaluateGridSpatialAcoustics(HeroCol, HeroRow, SrcCol, SrcRow, MaxHearTiles, bIndoorSubDungeon,
			[Grid](int Col, int Row)
			{
				return Grid->InBounds(Col, Row) && IsAcousticallySolidTile(Grid->Tile(Col, Row));
			});
	}
}
