#include "World/AbyssTerrain.h"

#include "abyss/world/Grid.h"

#include "Framework/AbyssUnits.h"
#include "World/AbyssSubDungeonRules.h"
#include "World/AbyssWorldTypes.h"

namespace AbyssTerrainPrivate
{
	constexpr uint8 TileGrass = 0;
	constexpr uint8 TileDirt = 1;
	constexpr uint8 TileStone = 2;
	constexpr uint8 TileWater = 3;
	constexpr uint8 TileWall = 4;
	constexpr uint8 TileCamp = 5;
	constexpr uint8 TileCampWall = 6;

	float SmoothStep01(float T)
	{
		const float X = FMath::Clamp(T, 0.f, 1.f);
		return X * X * (3.f - 2.f * X);
	}

	/** Lattice value noise in [0, 1] (deterministic, from the web tile hash). */
	float ValueNoise(double X, double Y, int32 Salt)
	{
		const int32 X0 = FMath::FloorToInt32(X);
		const int32 Y0 = FMath::FloorToInt32(Y);
		const float Fx = SmoothStep01(static_cast<float>(X - X0));
		const float Fy = SmoothStep01(static_cast<float>(Y - Y0));
		auto Lattice = [Salt](int32 Lx, int32 Ly)
		{
			return static_cast<float>(AbyssWorldUtil::TileHash(Lx, Ly, Salt) & 0xFFFF) / 65535.f;
		};
		const float A = FMath::Lerp(Lattice(X0, Y0), Lattice(X0 + 1, Y0), Fx);
		const float B = FMath::Lerp(Lattice(X0, Y0 + 1), Lattice(X0 + 1, Y0 + 1), Fx);
		return FMath::Lerp(A, B, Fy);
	}

	/** Multi-octave fBm in [-1, 1] for rolling natural battlefield terrain. */
	float Fbm3(double X, double Y, int32 SeedSalt)
	{
		const float N1 = ValueNoise(X / 16.0, Y / 16.0, SeedSalt + 101) * 2.f - 1.f;
		const float N2 = ValueNoise(X / 7.5, Y / 7.5, SeedSalt + 211) * 2.f - 1.f;
		const float N3 = ValueNoise(X / 3.2, Y / 3.2, SeedSalt + 307) * 2.f - 1.f;
		return 0.58f * N1 + 0.29f * N2 + 0.13f * N3;
	}

	/** Base sculptural height offset (cm) per tile type before smoothing. */
	float BaseTileReliefCm(uint8 TileType)
	{
		switch (TileType)
		{
		case TileDirt:     return -24.f; // sunken battlefield trenches & worn hollows
		case TileStone:    return  22.f; // raised stone roadways & causeways
		case TileWall:     return  46.f; // raised perimeter earthwork berms
		case TileCamp:     return  32.f; // elevated camp footing
		case TileCampWall: return  52.f; // fortified camp rampart earthwork
		case TileWater:    return   0.f; // water carved separately into river/seep basin
		case TileGrass:
		default:           return   0.f;
		}
	}

	void BlurGridSeparable(TArray<float>& Grid, int32 Cols, int32 Rows, int32 Passes)
	{
		if (Cols <= 1 || Rows <= 1 || Passes <= 0)
		{
			return;
		}
		TArray<float> Temp;
		Temp.SetNumUninitialized(Cols * Rows);
		for (int32 Pass = 0; Pass < Passes; ++Pass)
		{
			for (int32 R = 0; R < Rows; ++R)
			{
				const int32 RowBase = R * Cols;
				for (int32 C = 0; C < Cols; ++C)
				{
					const float L = Grid[RowBase + FMath::Max(0, C - 1)];
					const float M = Grid[RowBase + C];
					const float Ri = Grid[RowBase + FMath::Min(Cols - 1, C + 1)];
					Temp[RowBase + C] = 0.25f * L + 0.5f * M + 0.25f * Ri;
				}
			}
			for (int32 R = 0; R < Rows; ++R)
			{
				const int32 Ru = FMath::Max(0, R - 1) * Cols;
				const int32 Rm = R * Cols;
				const int32 Rd = FMath::Min(Rows - 1, R + 1) * Cols;
				for (int32 C = 0; C < Cols; ++C)
				{
					Grid[Rm + C] = 0.25f * Temp[Ru + C] + 0.5f * Temp[Rm + C] + 0.25f * Temp[Rd + C];
				}
			}
		}
	}
}

void FAbyssTerrainMesh::Reset()
{
	Vertices.Reset();
	Triangles.Reset();
	Normals.Reset();
	TangentX.Reset();
	FlipTangentY.Reset();
	UV0.Reset();
	UV1.Reset();
	Colors.Reset();
}

void FAbyssTerrainField::Reset()
{
	Cols = 0;
	Rows = 0;
	Tiles.Reset();
	Walkable.Reset();
	SmoothedTileRelief.Reset();
	WaterBankFactor.Reset();
	Heights.Reset();
	VertexColors.Reset();
	VertsX = 0;
	VertsY = 0;
	NumChunksX = 0;
	NumChunksY = 0;
	MinHeight = 0.f;
	MaxHeight = 0.f;
}

void FAbyssTerrainField::Build(const abyss::ZoneGrid& Grid, const FAbyssTerrainSettings& InSettings)
{
	Reset();
	Settings = InSettings;
	Settings.Subdivisions = FMath::Clamp(Settings.Subdivisions, 1, 4);
	Settings.SkirtTiles = FMath::Max(0, Settings.SkirtTiles);
	Settings.ChunkTiles = FMath::Max(4, Settings.ChunkTiles);
	Cols = Grid.Cols();
	Rows = Grid.Rows();
	if (Cols <= 0 || Rows <= 0)
	{
		Reset();
		return;
	}

	Tiles.SetNumUninitialized(Cols * Rows);
	Walkable.SetNumUninitialized(Cols * Rows);
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		for (int32 Col = 0; Col < Cols; ++Col)
		{
			Tiles[Row * Cols + Col] = static_cast<uint8>(Grid.Tile(Col, Row));
			Walkable[Row * Cols + Col] = Grid.Walkable(Col, Row) ? 1 : 0;
		}
	}

	// Precompute smoothed tile-type sculptural relief and river/seep bank proximity mask.
	if (Settings.bEnableRelief && !Settings.bVoidRock && Settings.ReliefScale > 0.f)
	{
		SmoothedTileRelief.SetNumUninitialized(Cols * Rows);
		WaterBankFactor.SetNumUninitialized(Cols * Rows);
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Col = 0; Col < Cols; ++Col)
			{
				const int32 Idx = Row * Cols + Col;
				const uint8 T = Tiles[Idx];
				SmoothedTileRelief[Idx] = AbyssTerrainPrivate::BaseTileReliefCm(T);
				WaterBankFactor[Idx] = (T == AbyssTerrainPrivate::TileWater) ? 1.f : 0.f;
			}
		}
		AbyssTerrainPrivate::BlurGridSeparable(SmoothedTileRelief, Cols, Rows, 2);
		// Build exact shoreline bank proximity mask so even 1-tile seeps saturate at the shore edge (no floating water shelf).
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Col = 0; Col < Cols; ++Col)
			{
				const int32 Idx = Row * Cols + Col;
				if (Tiles[Idx] == AbyssTerrainPrivate::TileWater)
				{
					WaterBankFactor[Idx] = 1.f;
					continue;
				}
				float Best = 0.f;
				for (int32 Dr = -2; Dr <= 2; ++Dr)
				{
					const int32 Nr = Row + Dr;
					if (Nr < 0 || Nr >= Rows) continue;
					for (int32 Dc = -2; Dc <= 2; ++Dc)
					{
						const int32 Nc = Col + Dc;
						if (Nc < 0 || Nc >= Cols) continue;
						if (Tiles[Nr * Cols + Nc] == AbyssTerrainPrivate::TileWater)
						{
							const float Dist = FMath::Sqrt(static_cast<float>(Dc * Dc + Dr * Dr));
							// Distance 1.0..1.42 (immediate shoreline) saturates at 1.0; distance 2.0 tapers smoothly.
							const float Prox = Dist <= 1.45f ? 1.f : FMath::Clamp(1.f - (Dist - 1.45f) / 1.4f, 0.f, 1.f);
							Best = FMath::Max(Best, Prox);
						}
					}
				}
				WaterBankFactor[Idx] = Best;
			}
		}
		AbyssTerrainPrivate::BlurGridSeparable(WaterBankFactor, Cols, Rows, 1);
		// Re-saturate water tiles and immediate orthogonal/diagonal neighbours after the smoothing pass.
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Col = 0; Col < Cols; ++Col)
			{
				const int32 Idx = Row * Cols + Col;
				if (Tiles[Idx] == AbyssTerrainPrivate::TileWater)
				{
					WaterBankFactor[Idx] = 1.f;
				}
				else
				{
					WaterBankFactor[Idx] = FMath::Clamp(WaterBankFactor[Idx] * 1.35f, 0.f, 1.f);
				}
			}
		}
	}

	const int32 ExtTilesX = Cols + 2 * Settings.SkirtTiles;
	const int32 ExtTilesY = Rows + 2 * Settings.SkirtTiles;
	Step = 1.0 / static_cast<double>(Settings.Subdivisions);
	OriginX = -0.5 - Settings.SkirtTiles;
	OriginY = -0.5 - Settings.SkirtTiles;
	VertsX = ExtTilesX * Settings.Subdivisions + 1;
	VertsY = ExtTilesY * Settings.Subdivisions + 1;
	NumChunksX = FMath::DivideAndRoundUp(ExtTilesX, Settings.ChunkTiles);
	NumChunksY = FMath::DivideAndRoundUp(ExtTilesY, Settings.ChunkTiles);

	// Wave 3: which tiles are lit ground (AbyssSubDungeonRules::WallTouchesOpen: open tiles and the wall tiles that touch
	// one); the rest of a sub-dungeon is void rock.
	TArray<uint8> LitTiles;
	if (Settings.bVoidRock)
	{
		auto IsWallTile = [this](int32 C, int32 R)
		{
			const uint8 T = Tiles[R * Cols + C];
			return T == AbyssTerrainPrivate::TileWall || T == AbyssTerrainPrivate::TileCampWall;
		};
		LitTiles.SetNumZeroed(Cols * Rows);
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Col = 0; Col < Cols; ++Col)
			{
				LitTiles[Row * Cols + Col] =
					!IsWallTile(Col, Row) || AbyssSubDungeonRules::WallTouchesOpen(Cols, Rows, Col, Row, IsWallTile) ? 1 : 0;
			}
		}
	}
	auto LitAt = [this, &LitTiles](int32 C, int32 R)
	{
		return C >= 0 && R >= 0 && C < Cols && R < Rows && LitTiles[R * Cols + C] != 0 ? 1.f : 0.f;
	};

	Heights.SetNumUninitialized(VertsX * VertsY);
	VertexColors.SetNumUninitialized(VertsX * VertsY);
	MinHeight = TNumericLimits<float>::Max();
	MaxHeight = TNumericLimits<float>::Lowest();
	for (int32 J = 0; J < VertsY; ++J)
	{
		for (int32 I = 0; I < VertsX; ++I)
		{
			const FVector2D P = VertexTilePos(I, J);
			float Water = 0.f;
			float Wall = 0.f;
			float Skirt = 0.f;
			const float H = ComputeHeight(P.X, P.Y, Water, Wall, Skirt);
			Heights[VertexIndex(I, J)] = H;
			float Lit = 1.f;
			if (Settings.bVoidRock)
			{
				const int32 C0 = FMath::FloorToInt32(P.X);
				const int32 R0 = FMath::FloorToInt32(P.Y);
				const float Fx = static_cast<float>(P.X - C0);
				const float Fy = static_cast<float>(P.Y - R0);
				Lit = FMath::Lerp(FMath::Lerp(LitAt(C0, R0), LitAt(C0 + 1, R0), Fx),
					FMath::Lerp(LitAt(C0, R0 + 1), LitAt(C0 + 1, R0 + 1), Fx), Fy);
			}
			VertexColors[VertexIndex(I, J)] = FLinearColor(Water, Wall, Skirt, Lit);
			MinHeight = FMath::Min(MinHeight, H);
			MaxHeight = FMath::Max(MaxHeight, H);
		}
	}
}

FVector2D FAbyssTerrainField::VertexTilePos(int32 I, int32 J) const
{
	return FVector2D(OriginX + I * Step, OriginY + J * Step);
}

uint8 FAbyssTerrainField::TileAt(int32 Col, int32 Row) const
{
	if (Cols <= 0 || Rows <= 0)
	{
		return AbyssTerrainPrivate::TileGrass;
	}
	return Tiles[FMath::Clamp(Row, 0, Rows - 1) * Cols + FMath::Clamp(Col, 0, Cols - 1)];
}

bool FAbyssTerrainField::IsWaterTile(int32 Col, int32 Row) const
{
	return InMap(Col, Row) && Tiles[Row * Cols + Col] == AbyssTerrainPrivate::TileWater;
}

float FAbyssTerrainField::ComputeWaterDistance(double X, double Y) const
{
	// Distance (tiles) from a point inside a water tile to the nearest non-water tile square; 0 on land.
	const int32 C = FMath::FloorToInt32(X + 0.5);
	const int32 R = FMath::FloorToInt32(Y + 0.5);
	if (!IsWaterTile(C, R))
	{
		return 0.f;
	}
	double Best = 2.0;
	for (int32 Dr = -1; Dr <= 1; ++Dr)
	{
		for (int32 Dc = -1; Dc <= 1; ++Dc)
		{
			const int32 Nc = C + Dc;
			const int32 Nr = R + Dr;
			if (IsWaterTile(Nc, Nr))
			{
				continue;
			}
			const double Dx = FMath::Max(0.0, FMath::Abs(X - Nc) - 0.5);
			const double Dy = FMath::Max(0.0, FMath::Abs(Y - Nr) - 0.5);
			Best = FMath::Min(Best, FMath::Sqrt(Dx * Dx + Dy * Dy));
		}
	}
	return static_cast<float>(Best);
}

float FAbyssTerrainField::SampleTileGridBilinear(const TArray<float>& Grid, double X, double Y, float OutsideValue) const
{
	if (Grid.Num() != Cols * Rows || Cols <= 0 || Rows <= 0)
	{
		return OutsideValue;
	}
	const int32 C0 = FMath::FloorToInt32(X);
	const int32 R0 = FMath::FloorToInt32(Y);
	const float Fx = static_cast<float>(X - C0);
	const float Fy = static_cast<float>(Y - R0);
	auto At = [this, &Grid](int32 C, int32 R) -> float
	{
		const int32 ClampedC = FMath::Clamp(C, 0, Cols - 1);
		const int32 ClampedR = FMath::Clamp(R, 0, Rows - 1);
		return Grid[ClampedR * Cols + ClampedC];
	};
	return FMath::Lerp(
		FMath::Lerp(At(C0, R0), At(C0 + 1, R0), Fx),
		FMath::Lerp(At(C0, R0 + 1), At(C0 + 1, R0 + 1), Fx),
		Fy);
}

float FAbyssTerrainField::ComputeHeight(double X, double Y, float& OutWaterDepth01, float& OutWall01, float& OutSkirt01) const
{
	using namespace AbyssTerrainPrivate;
	// Water basin (inside the map only).
	const float WaterDistance = ComputeWaterDistance(X, Y);
	OutWaterDepth01 = Settings.BankWidthTiles > 0.f ? FMath::Clamp(WaterDistance / Settings.BankWidthTiles, 0.f, 1.f)
													: (WaterDistance > 0.f ? 1.f : 0.f);
	float Height = Settings.WaterBedCm * SmoothStep01(OutWaterDepth01);

	// Wall coverage: bilinear indicator over the four surrounding tile centres.
	{
		const int32 C0 = FMath::FloorToInt32(X);
		const int32 R0 = FMath::FloorToInt32(Y);
		const float Fx = static_cast<float>(X - C0);
		const float Fy = static_cast<float>(Y - R0);
		auto IsWall = [this](int32 C, int32 R)
		{
			const uint8 T = TileAt(C, R);
			return (T == TileWall || T == TileCampWall) ? 1.f : 0.f;
		};
		OutWall01 = FMath::Lerp(FMath::Lerp(IsWall(C0, R0), IsWall(C0 + 1, R0), Fx),
			FMath::Lerp(IsWall(C0, R0 + 1), IsWall(C0 + 1, R0 + 1), Fx), Fy);
	}

	// Skirt distance outside the map rectangle.
	const double Dx = FMath::Max3(0.0, -0.5 - X, X - (Cols - 0.5));
	const double Dy = FMath::Max3(0.0, -0.5 - Y, Y - (Rows - 0.5));
	const double Outside = FMath::Sqrt(Dx * Dx + Dy * Dy);
	OutSkirt01 = Settings.SkirtRampTiles > 0.f ? SmoothStep01(static_cast<float>(Outside / Settings.SkirtRampTiles)) : 0.f;

	// Amplified 3D verticality inside the playable zone (smoothly attenuated into river banks and skirt hills).
	if (Settings.bEnableRelief && !Settings.bVoidRock && Settings.ReliefScale > 0.f && WaterDistance <= 0.f)
	{
		const float ReliefScale = Settings.ReliefScale;
		const float BankMask = SampleTileGridBilinear(WaterBankFactor, X, Y, 0.f);
		// Carve river/seep banks smoothly down toward shoreline level (Z ~ 0..+4 cm) so water surface (-12 cm) sits
		// cleanly inside sculpted channels without ever clipping walkable land.
		const float DryWeight = (1.f - SmoothStep01(BankMask)) * (1.f - OutSkirt01);

		const float TileRelief = SampleTileGridBilinear(SmoothedTileRelief, X, Y, 0.f);
		float MacroRelief = Fbm3(X, Y, 17) * Settings.MacroReliefCm;
		// Subtle furrow micro-undulation on trenches/ground.
		float Furrow = (ValueNoise(X * 0.7, Y * 0.7, 503) * 2.f - 1.f) * 5.f;
		if (Settings.bLabyrinthArena)
		{
			// Labyrinth obsidian arena: crisp flat combat floor with gentle micro-grain and architectural wall berms.
			MacroRelief *= 0.22f;
			Furrow *= 0.35f;
		}
		float LandRelief = (MacroRelief + TileRelief + Furrow) * ReliefScale;

		// Elevated camp & boss daises: smooth flattened plateau with a natural approach ramp.
		float DaisWeightMax = 0.f;
		float DaisTargetCm = 0.f;
		for (const FAbyssTerrainDais& Dais : Settings.DaisPoints)
		{
			const float Dist = static_cast<float>(FMath::Sqrt(
				FMath::Square(X - Dais.TileCenter.X) + FMath::Square(Y - Dais.TileCenter.Y)));
			const float W = 1.f - SmoothStep01((Dist - Dais.RadiusTiles) / FMath::Max(0.5f, Dais.BlendTiles));
			if (W > DaisWeightMax)
			{
				DaisWeightMax = W;
				DaisTargetCm = Dais.ElevationCm * ReliefScale;
			}
		}
		if (DaisWeightMax > 0.f)
		{
			// Flatten noisy relief inside the dais and lift cleanly to the dais elevation.
			const float Flattened = LandRelief * (1.f - 0.85f * DaisWeightMax);
			LandRelief = FMath::Lerp(Flattened, DaisTargetCm, DaisWeightMax);
		}

		// Slight carved bank lip right outside water edges (BankMask in 0.2..0.7) for crisp riverbanks.
		const float BankRim = FMath::Sin(FMath::Clamp(BankMask, 0.f, 1.f) * PI) * 8.f * ReliefScale * (1.f - OutSkirt01);
		Height += LandRelief * DryWeight + BankRim;
		// Guarantee land within ~1.5 tiles of any water tile (including 1-tile seeps) stays safely above the water
		// surface so water quads never float as a visible shelf over sunken dirt/trench relief.
		if (BankMask > 0.20f)
		{
			const float MinShoreCm = Settings.WaterSurfaceCm + 8.f;
			Height = FMath::Max(Height, MinShoreCm);
		}
	}

	// Skirt hills outside the map rectangle.
	if (Outside > 0.0)
	{
		const float Broad = ValueNoise(X / 6.0, Y / 6.0, 11);
		const float Fine = ValueNoise(X / 2.5, Y / 2.5, 23);
		Height += Settings.SkirtHillCm * OutSkirt01 * (0.3f + 0.55f * Broad + 0.15f * Fine);
	}
	return Height;
}

float FAbyssTerrainField::GetHeight(double WorldX, double WorldY) const
{
	if (!IsValid())
	{
		return 0.f;
	}
	const double Fi = (WorldX / AbyssUnits::TileUU - OriginX) / Step;
	const double Fj = (WorldY / AbyssUnits::TileUU - OriginY) / Step;
	const double Ci = FMath::Clamp(Fi, 0.0, static_cast<double>(VertsX - 1));
	const double Cj = FMath::Clamp(Fj, 0.0, static_cast<double>(VertsY - 1));
	const int32 I0 = FMath::Min(FMath::FloorToInt32(Ci), VertsX - 2);
	const int32 J0 = FMath::Min(FMath::FloorToInt32(Cj), VertsY - 2);
	if (I0 < 0 || J0 < 0)
	{
		return Heights[0];
	}
	const float Tx = static_cast<float>(Ci - I0);
	const float Ty = static_cast<float>(Cj - J0);
	const float H00 = Heights[VertexIndex(I0, J0)];
	const float H10 = Heights[VertexIndex(I0 + 1, J0)];
	const float H01 = Heights[VertexIndex(I0, J0 + 1)];
	const float H11 = Heights[VertexIndex(I0 + 1, J0 + 1)];
	return FMath::Lerp(FMath::Lerp(H00, H10, Tx), FMath::Lerp(H01, H11, Tx), Ty);
}

FVector FAbyssTerrainField::GetNormal(double WorldX, double WorldY) const
{
	if (!IsValid())
	{
		return FVector::UpVector;
	}
	const double Eps = FMath::Max(12.0, Step * AbyssUnits::TileUU * 0.5);
	const double DhDx = (static_cast<double>(GetHeight(WorldX + Eps, WorldY)) - static_cast<double>(GetHeight(WorldX - Eps, WorldY))) / (2.0 * Eps);
	const double DhDy = (static_cast<double>(GetHeight(WorldX, WorldY + Eps)) - static_cast<double>(GetHeight(WorldX, WorldY - Eps))) / (2.0 * Eps);
	return FVector(-DhDx, -DhDy, 1.0).GetSafeNormal();
}

bool FAbyssTerrainField::Raycast(const FVector& Origin, const FVector& Dir, double MaxDistance, FVector& OutHit) const
{
	const FVector D = Dir.GetSafeNormal();
	if (D.IsNearlyZero())
	{
		return false;
	}
	if (!IsValid())
	{
		if (D.Z > -UE_KINDA_SMALL_NUMBER)
		{
			return false;
		}
		const double T = -Origin.Z / D.Z;
		if (T < 0.0)
		{
			return false;
		}
		OutHit = Origin + D * T;
		return true;
	}
	// Restrict the march to the slab of possible heights.
	const double Top = MaxHeight + 1.0;
	const double Bottom = MinHeight - 1.0;
	double TStart = 0.0;
	double TEnd = MaxDistance;
	if (FMath::Abs(D.Z) > UE_KINDA_SMALL_NUMBER)
	{
		const double TTop = (Top - Origin.Z) / D.Z;
		const double TBottom = (Bottom - Origin.Z) / D.Z;
		TStart = FMath::Max(TStart, FMath::Min(TTop, TBottom));
		TEnd = FMath::Min(TEnd, FMath::Max(TTop, TBottom));
	}
	else if (Origin.Z > Top || Origin.Z < Bottom)
	{
		return false;
	}
	if (TEnd < TStart)
	{
		return false;
	}
	const double StepLen = FMath::Max(5.0, Step * AbyssUnits::TileUU * 0.5);
	auto Above = [this, &Origin, &D](double T)
	{
		const FVector P = Origin + D * T;
		return P.Z - GetHeight(P.X, P.Y);
	};
	double PrevT = TStart;
	if (Above(PrevT) <= 0.0)
	{
		OutHit = Origin + D * PrevT;
		return true;
	}
	for (double T = TStart + StepLen; T <= TEnd + StepLen; T += StepLen)
	{
		const double ClampedT = FMath::Min(T, TEnd);
		const double F = Above(ClampedT);
		if (F <= 0.0)
		{
			double Lo = PrevT;
			double Hi = ClampedT;
			for (int32 Iteration = 0; Iteration < 12; ++Iteration)
			{
				const double Mid = 0.5 * (Lo + Hi);
				if (Above(Mid) > 0.0)
				{
					Lo = Mid;
				}
				else
				{
					Hi = Mid;
				}
			}
			OutHit = Origin + D * Hi;
			OutHit.Z = GetHeight(OutHit.X, OutHit.Y);
			return true;
		}
		PrevT = ClampedT;
		if (ClampedT >= TEnd)
		{
			break;
		}
	}
	return false;
}

FVector FAbyssTerrainField::VertexNormal(int32 I, int32 J) const
{
	const int32 Il = FMath::Max(I - 1, 0);
	const int32 Ir = FMath::Min(I + 1, VertsX - 1);
	const int32 Jd = FMath::Max(J - 1, 0);
	const int32 Ju = FMath::Min(J + 1, VertsY - 1);
	const double SpanX = (Ir - Il) * Step * AbyssUnits::TileUU;
	const double SpanY = (Ju - Jd) * Step * AbyssUnits::TileUU;
	const double DhDx = SpanX > 0.0 ? (Heights[VertexIndex(Ir, J)] - Heights[VertexIndex(Il, J)]) / SpanX : 0.0;
	const double DhDy = SpanY > 0.0 ? (Heights[VertexIndex(I, Ju)] - Heights[VertexIndex(I, Jd)]) / SpanY : 0.0;
	return FVector(-DhDx, -DhDy, 1.0).GetSafeNormal();
}

void FAbyssTerrainField::VertexTangent(int32 I, int32 J, const FVector& Normal, FVector& OutTangentX, bool& OutFlipY) const
{
	const int32 Il = FMath::Max(I - 1, 0);
	const int32 Ir = FMath::Min(I + 1, VertsX - 1);
	const int32 Jd = FMath::Max(J - 1, 0);
	const int32 Ju = FMath::Min(J + 1, VertsY - 1);
	const double SpanX = (Ir - Il) * Step * AbyssUnits::TileUU;
	const double SpanY = (Ju - Jd) * Step * AbyssUnits::TileUU;
	const double DhDx = SpanX > 0.0 ? (Heights[VertexIndex(Ir, J)] - Heights[VertexIndex(Il, J)]) / SpanX : 0.0;
	const double DhDy = SpanY > 0.0 ? (Heights[VertexIndex(I, Ju)] - Heights[VertexIndex(I, Jd)]) / SpanY : 0.0;

	// UV0 = (col, row) -> +U = +X, +V = +Y. Orthogonalize TangentX = (1, 0, dh/dx) against Normal.
	const FVector RawT(1.0, 0.0, DhDx);
	const FVector RawB(0.0, 1.0, DhDy);
	FVector OrthoT = RawT - Normal * FVector::DotProduct(Normal, RawT);
	if (!OrthoT.Normalize())
	{
		OrthoT = FVector(1.0, 0.0, 0.0);
	}
	OutTangentX = OrthoT;
	// UE KismetProceduralMeshLibrary convention: flip bitangent when (N x T) disagrees with +V bitangent.
	OutFlipY = FVector::DotProduct(FVector::CrossProduct(Normal, OrthoT), RawB) < 0.0;
}

void FAbyssTerrainField::BuildChunkMeshes(int32 ChunkX, int32 ChunkY, FAbyssTerrainMesh& OutGround, FAbyssTerrainMesh& OutWater) const
{
	OutGround.Reset();
	OutWater.Reset();
	if (!IsValid())
	{
		return;
	}
	const int32 Sub = Settings.Subdivisions;
	const int32 I0 = ChunkX * Settings.ChunkTiles * Sub;
	const int32 J0 = ChunkY * Settings.ChunkTiles * Sub;
	const int32 I1 = FMath::Min(I0 + Settings.ChunkTiles * Sub, VertsX - 1);
	const int32 J1 = FMath::Min(J0 + Settings.ChunkTiles * Sub, VertsY - 1);
	if (I1 <= I0 || J1 <= J0)
	{
		return;
	}

	// ---- ground ----
	const int32 W = I1 - I0 + 1;
	const int32 H = J1 - J0 + 1;
	OutGround.Vertices.Reserve(W * H);
	OutGround.Normals.Reserve(W * H);
	OutGround.TangentX.Reserve(W * H);
	OutGround.FlipTangentY.Reserve(W * H);
	OutGround.UV0.Reserve(W * H);
	OutGround.UV1.Reserve(W * H);
	OutGround.Colors.Reserve(W * H);
	for (int32 J = J0; J <= J1; ++J)
	{
		for (int32 I = I0; I <= I1; ++I)
		{
			const FVector2D P = VertexTilePos(I, J);
			const FVector N = VertexNormal(I, J);
			FVector T;
			bool bFlipY = false;
			VertexTangent(I, J, N, T, bFlipY);
			OutGround.Vertices.Add(FVector(P.X * AbyssUnits::TileUU, P.Y * AbyssUnits::TileUU, Heights[VertexIndex(I, J)]));
			OutGround.Normals.Add(N);
			OutGround.TangentX.Add(T);
			OutGround.FlipTangentY.Add(bFlipY);
			OutGround.UV0.Add(P);
			OutGround.UV1.Add(P / 3.0);
			OutGround.Colors.Add(VertexColors[VertexIndex(I, J)]);
		}
	}
	OutGround.Triangles.Reserve((W - 1) * (H - 1) * 6);
	for (int32 J = 0; J < H - 1; ++J)
	{
		for (int32 I = 0; I < W - 1; ++I)
		{
			const int32 V00 = J * W + I;
			const int32 V10 = V00 + 1;
			const int32 V01 = V00 + W;
			const int32 V11 = V01 + 1;
			// UE front face = (V2 - V0) ^ (V1 - V0) (counter-clockwise in UE's left-handed frame, the order
			// FStaticMeshOperations / GenerateBoxMesh use), so an up-facing (+Z) triangle lists +Y before +X. The
			// reverse order faces down and the one-sided M_AF_Terrain is back-face culled from the overhead camera.
			OutGround.Triangles.Append({ V00, V01, V10, V10, V01, V11 });
		}
	}

	// ---- water surface: every water tile whose centre lies in this chunk ----
	const int32 Skirt = Settings.SkirtTiles;
	const int32 TileC0 = ChunkX * Settings.ChunkTiles - Skirt;
	const int32 TileR0 = ChunkY * Settings.ChunkTiles - Skirt;
	const int32 TileC1 = TileC0 + Settings.ChunkTiles;
	const int32 TileR1 = TileR0 + Settings.ChunkTiles;
	for (int32 Row = FMath::Max(TileR0, 0); Row < FMath::Min(TileR1, Rows); ++Row)
	{
		for (int32 Col = FMath::Max(TileC0, 0); Col < FMath::Min(TileC1, Cols); ++Col)
		{
			if (!IsWaterTile(Col, Row))
			{
				continue;
			}
			const int32 Base = OutWater.Vertices.Num();
			for (int32 Sj = 0; Sj <= Sub; ++Sj)
			{
				for (int32 Si = 0; Si <= Sub; ++Si)
				{
					const double X = Col - 0.5 + Si * Step;
					const double Y = Row - 0.5 + Sj * Step;
					const float Distance = ComputeWaterDistance(FMath::Clamp(X, Col - 0.499, Col + 0.499),
						FMath::Clamp(Y, Row - 0.499, Row + 0.499));
					// R = shore factor (foam), G = depth factor (shallow tint).
					const float Shore = 1.f - FMath::Clamp(Distance / 0.6f, 0.f, 1.f);
					const float Depth = Settings.BankWidthTiles > 0.f ? FMath::Clamp(Distance / Settings.BankWidthTiles, 0.f, 1.f) : 1.f;
					OutWater.Vertices.Add(FVector(X * AbyssUnits::TileUU, Y * AbyssUnits::TileUU, Settings.WaterSurfaceCm));
					OutWater.Normals.Add(FVector::UpVector);
					OutWater.TangentX.Add(FVector(1.0, 0.0, 0.0));
					OutWater.FlipTangentY.Add(FVector::DotProduct(FVector::CrossProduct(FVector::UpVector, FVector(1.0, 0.0, 0.0)), FVector(0.0, 1.0, 0.0)) < 0.0);
					OutWater.UV0.Add(FVector2D(X, Y));
					OutWater.UV1.Add(FVector2D(X, Y) / 3.0);
					OutWater.Colors.Add(FLinearColor(Shore, Depth, 0.f, 1.f));
				}
			}
			const int32 Stride = Sub + 1;
			for (int32 Sj = 0; Sj < Sub; ++Sj)
			{
				for (int32 Si = 0; Si < Sub; ++Si)
				{
					const int32 V00 = Base + Sj * Stride + Si;
					const int32 V10 = V00 + 1;
					const int32 V01 = V00 + Stride;
					const int32 V11 = V01 + 1;
					// Up-facing like the ground (UE front face = (V2 - V0) ^ (V1 - V0)): M_AF_Water is one-sided.
					OutWater.Triangles.Append({ V00, V01, V10, V10, V01, V11 });
				}
			}
		}
	}
}

void FAbyssTerrainField::BuildTileTexture(TArray<uint8>& OutBGRA, uint8 WallPaintTile) const
{
	using namespace AbyssTerrainPrivate;
	OutBGRA.SetNumZeroed(FMath::Max(0, Cols * Rows * 4));
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		for (int32 Col = 0; Col < Cols; ++Col)
		{
			const int32 Index = (Row * Cols + Col) * 4;
			const uint8 Raw = Tiles[Row * Cols + Col];
			// Walls stand on the zone's dominant ground, camp walls on camp ground (ZoneTerrain.ts:84-102).
			const uint8 Paint = Raw == TileWall ? WallPaintTile : (Raw == TileCampWall ? TileCamp : Raw);
			OutBGRA[Index + 0] = Walkable[Row * Cols + Col] ? 255 : 0;                                   // B
			OutBGRA[Index + 1] = static_cast<uint8>(AbyssWorldUtil::TileHash(Col, Row, 7) % 12u);      // G
			OutBGRA[Index + 2] = Paint;                                                                 // R
			OutBGRA[Index + 3] = Raw;                                                                   // A
		}
	}
}

FBox FAbyssTerrainField::GetWorldBounds() const
{
	if (!IsValid())
	{
		return FBox(ForceInit);
	}
	const FVector2D Min = VertexTilePos(0, 0) * AbyssUnits::TileUU;
	const FVector2D Max = VertexTilePos(VertsX - 1, VertsY - 1) * AbyssUnits::TileUU;
	return FBox(FVector(Min.X, Min.Y, MinHeight), FVector(Max.X, Max.Y, MaxHeight));
}
