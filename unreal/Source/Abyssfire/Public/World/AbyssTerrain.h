// FAbyssTerrainField: the render-only height field of a zone and its generated ground / water meshes
// (world-map-nav.md 1.3, 15.1; art-inventory-ch1.md 6.1, 6.10).
//
// * Amplified 3D verticality (render-only; gameplay stays 2D tile-space): when bEnableRelief is true (outdoor zones),
//   walkable ground carries smooth multi-octave rolling relief, sunken dirt trenches, raised stone roadways, wall berms,
//   elevated camp/boss daises, and carved river/seep banks clamped safely above WaterSurfaceCm (-12 cm) so water basins
//   (bed -60 cm) never float as shelves. Hand-authored sub-dungeons (bVoidRock) stay flat at Z = 0. Outside the map a
//   skirt of rolling hills (SkirtTiles wide) keeps the orbiting camera from ever seeing the void.
// * Vertex grid: Subdivisions vertices per tile, covering [-0.5 - Skirt, Cols - 0.5 + Skirt] in tile space.
// * Vertex colours (M_AF_Terrain contract, WorldContract.md): R = water depth 0..1, G = wall-tile coverage 0..1,
//   B = skirt factor 0 (map) .. 1 (4+ tiles outside), A = 1. UV0 = tile-space position (col, row); UV1 = UV0 / 3 (the
//   web's 3x3-tile pattern period). The tile types come from the tile-id texture (BuildTileTexture).
// * Pure data (no UObjects): the zone actor turns the meshes into ProceduralMeshComponent sections.
#pragma once

#include "CoreMinimal.h"

namespace abyss
{
	class ZoneGrid;
}

struct FAbyssTerrainDais
{
	FVector2D TileCenter = FVector2D::ZeroVector;
	float RadiusTiles = 3.5f;
	float ElevationCm = 42.f;
	float BlendTiles = 2.5f;
};

struct FAbyssTerrainSettings
{
	int32 SkirtTiles = 18;
	int32 Subdivisions = 2;
	int32 ChunkTiles = 32;
	float WaterBedCm = -60.f;
	float WaterSurfaceCm = -12.f;
	float BankWidthTiles = 0.3f;
	float SkirtHillCm = 180.f;
	float SkirtRampTiles = 4.f;
	/** Amplified 3D terrain verticality: multi-octave rolling relief, sunken dirt trenches, raised stone roads,
	 *  carved river/seep banks, and elevated camp/boss daises. Automatically suppressed when bVoidRock is true. */
	bool bEnableRelief = true;
	float ReliefScale = 1.f;
	float MacroReliefCm = 38.f;
	TArray<FAbyssTerrainDais> DaisPoints;
	/**
	 * Wave 3 (a sub-dungeon is cut out of solid rock; implementation-plan.md 3D notes 23 / 24): the ground under wall
	 * tiles that touch no open tile, and everything beyond the map, is void - vertex colour A = 0 there (bilinear over
	 * the tile centres), which the terrain masters multiply their colour by (black). Off: A = 1 everywhere, as before.
	 */
	bool bVoidRock = false;
	/**
	 * Wave 2 (Abyss Labyrinth 2.0): sculpted obsidian arena floor - flat walkable floor for fast combat readability,
	 * crisp perimeter wall berms, compact outer skirt, and subtle central arena dais.
	 */
	bool bLabyrinthArena = false;
};

struct FAbyssTerrainMesh
{
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	/** Per-vertex orthonormal tangent (+U / +X projected onto slope) and bitangent handedness flag for TerrainPBR. */
	TArray<FVector> TangentX;
	TArray<bool> FlipTangentY;
	TArray<FVector2D> UV0;
	TArray<FVector2D> UV1;
	TArray<FLinearColor> Colors;

	void Reset();
	bool IsEmpty() const { return Triangles.Num() == 0; }
};

class ABYSSFIRE_API FAbyssTerrainField
{
public:
	void Build(const abyss::ZoneGrid& Grid, const FAbyssTerrainSettings& InSettings);
	void Reset();
	bool IsValid() const { return Cols > 0 && Rows > 0 && Heights.Num() > 0; }

	int32 GetCols() const { return Cols; }
	int32 GetRows() const { return Rows; }
	const FAbyssTerrainSettings& GetSettings() const { return Settings; }

	/** Tile type (abyss::TileType value) of a tile; out of bounds = the nearest edge tile. */
	uint8 TileAt(int32 Col, int32 Row) const;
	bool IsWaterTile(int32 Col, int32 Row) const;
	bool InMap(int32 Col, int32 Row) const { return Col >= 0 && Row >= 0 && Col < Cols && Row < Rows; }

	/** Ground height (uu) at a UE world XY: bilinear on the vertex grid. */
	float GetHeight(double WorldX, double WorldY) const;
	/** Smooth terrain surface normal at a UE world XY (central difference on GetHeight). */
	FVector GetNormal(double WorldX, double WorldY) const;
	/** Ray / height-field intersection (input picking, ue58-platform.md 8.4). Dir need not be normalised. */
	bool Raycast(const FVector& Origin, const FVector& Dir, double MaxDistance, FVector& OutHit) const;

	// ---- meshes ----
	int32 GetNumChunksX() const { return NumChunksX; }
	int32 GetNumChunksY() const { return NumChunksY; }
	/** Ground (and water surface) mesh of one chunk, world space (uu). */
	void BuildChunkMeshes(int32 ChunkX, int32 ChunkY, FAbyssTerrainMesh& OutGround, FAbyssTerrainMesh& OutWater) const;
	/**
	 * BGRA8 bytes, Cols x Rows (M_AF_Terrain contract, WorldContract.md 3.1): R = paint material index (the tile type,
	 * except walls -> WallPaintTile, the zone's dominant ground, and camp walls -> camp ground 5), G = detail variant
	 * (tileHash(c, r, 7) % 12), B = 255 if walkable, A = the raw tile type.
	 */
	void BuildTileTexture(TArray<uint8>& OutBGRA, uint8 WallPaintTile) const;
	FBox GetWorldBounds() const;

private:
	int32 VertexIndex(int32 I, int32 J) const { return J * VertsX + I; }
	FVector2D VertexTilePos(int32 I, int32 J) const;
	float ComputeWaterDistance(double X, double Y) const;
	float SampleTileGridBilinear(const TArray<float>& Grid, double X, double Y, float OutsideValue) const;
	float ComputeHeight(double X, double Y, float& OutWaterDepth01, float& OutWall01, float& OutSkirt01) const;
	FVector VertexNormal(int32 I, int32 J) const;
	void VertexTangent(int32 I, int32 J, const FVector& Normal, FVector& OutTangentX, bool& OutFlipY) const;

	FAbyssTerrainSettings Settings;
	int32 Cols = 0;
	int32 Rows = 0;
	TArray<uint8> Tiles;      // row-major tile types
	TArray<uint8> Walkable;   // row-major
	TArray<float> SmoothedTileRelief; // row-major smoothed tile-type sculptural relief (uu)
	TArray<float> WaterBankFactor;    // row-major [0..1]: 1 at/adjacent to water, 0 away from water
	int32 VertsX = 0;
	int32 VertsY = 0;
	double OriginX = 0.0;     // tile-space position of vertex (0, 0)
	double OriginY = 0.0;
	double Step = 0.5;        // tiles per vertex step
	TArray<float> Heights;    // uu
	TArray<FLinearColor> VertexColors;
	float MinHeight = 0.f;
	float MaxHeight = 0.f;
	int32 NumChunksX = 0;
	int32 NumChunksY = 0;
};
