#include "ED_B2_M1/stdafx.h"

#include "3Dmotor/DBScene.h" // Complete SMaterial for the terrain fixture's CDBPtr destructors.
#include "ED_B2_M1/CliffFill.h"
#include "SceneB2/RidgeHeight.h"
#include "SceneB2/TerrainInfo.h"

#include <vector>

#include <gtest/gtest.h>

namespace
{
class CCliffFill : public testing::Test
{
protected:
	STerrainInfo terrain;
	CArray2D<float> brush;
	CTPoint<int> center;
	std::vector<float> baseRises;

	void SetUp() override
	{
		terrain.heights.SetSizes( 32, 24 );
		terrain.heights.FillEvery( 2.0f );
		terrain.addHeights.SetSizes( 32, 24 );
		terrain.addHeights.FillZero();
		terrain.crags.emplace_back().nID = 5;
	}

	void Sample( float x, float y, float nx, float ny, float fHeight = 8.0f, float fWidth = 2.0f )
	{
		auto &crag = terrain.crags.back();
		crag.precVerts.emplace_back( x * VIS_TILE_SIZE, y * VIS_TILE_SIZE, 2.0f );
		crag.precHeights.push_back( fHeight );
		crag.precNorms.emplace_back( nx, ny, 0.0f );
		crag.sampPoints.emplace_back().fWidth = fWidth * VIS_TILE_SIZE;
		crag.sampPoints.back().vPos.z = fHeight - 2.0f;
	}

	// Rebuild the folded ridge, including the actual quadratic height profile
	// used by CragsBuilder, so the test observes the surface after regeneration.
	void Rebuild()
	{
		auto &crag = terrain.crags.front();
		const size_t n = crag.precVerts.size();
		crag.ridge.resize( 2 * n );
		crag.vBBMin.Set( 0, 0 );
		crag.vBBMax.Set( 32 * VIS_TILE_SIZE, 24 * VIS_TILE_SIZE );
		for ( size_t i = 0; i < n; ++i )
		{
			CVec3 v = crag.precVerts[i];
			v.z = crag.sampPoints[i].vPos.z;
			crag.ridge[i] = CVec3fEx( v );
			crag.ridge[2 * n - 1 - i] = CVec3fEx( v - crag.precNorms[i] * crag.sampPoints[i].fWidth );
		}
		for ( int y = 0; y < terrain.heights.GetSizeY(); ++y )
		{
			for ( int x = 0; x < terrain.heights.GetSizeX(); ++x )
			{
				GetIncRidgeHeight( CVec2( x * VIS_TILE_SIZE, y * VIS_TILE_SIZE ),
				                   crag.ridge,
				                   &terrain.addHeights[y][x],
				                   []( float t ) { return 1.0f - t * t; } );
			}
		}
	}

	float Delta( int x, int y ) const
	{
		const int i = x - center.x + brush.GetSizeX() / 2;
		const int j = y - center.y + brush.GetSizeY() / 2;
		if ( i < 0 || j < 0 || i >= brush.GetSizeX() || j >= brush.GetSizeY() )
		{
			return 0.0f;
		}
		return brush[j][i];
	}

	void ApplyGround()
	{
		for ( int y = 0; y < terrain.heights.GetSizeY(); ++y )
		{
			for ( int x = 0; x < terrain.heights.GetSizeX(); ++x )
			{
				terrain.heights[y][x] += Delta( x, y );
			}
		}
	}
};
} // namespace

TEST_F( CCliffFill, CoversRidgeAndFiveMoreTilesOnlyOnHighSide )
{
	Sample( 3, 10.25f, 0, -1 );
	Sample( 24, 10.25f, 0, -1 );
	terrain.addHeights[12][8] = 1.5f;
	terrain.heights[14][9] = 10.0f;
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	EXPECT_FLOAT_EQ( 4.5f, Delta( 8, 12 ) );
	EXPECT_FLOAT_EQ( 0, Delta( 9, 14 ) );
	EXPECT_FLOAT_EQ( 6, Delta( 10, 17 ) );
	EXPECT_FLOAT_EQ( 0, Delta( 10, 18 ) );
	EXPECT_FLOAT_EQ( 0, Delta( 10, 9 ) );
	EXPECT_FLOAT_EQ( 0, Delta( 2, 15 ) );
	EXPECT_FLOAT_EQ( 0, Delta( 25, 15 ) );

	// Repeating the command must neither stack heights nor add an empty undo step.
	ApplyGround();
	EXPECT_FALSE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
}

TEST_F( CCliffFill, RepairsFirstUphillRowWithoutRaisingTheCrest )
{
	for ( int i = 0; i <= 40; ++i )
	{
		Sample( 4 + 0.5f * i, 10.25f, 0, -1, 8, 1.5f );
	}
	Rebuild();
	// A previous fill left the first row low, even though the next one is level.
	for ( int x = 4; x <= 24; ++x )
	{
		terrain.heights[12][x] = 8.0f;
	}
	ASSERT_FLOAT_EQ( 6.5f, terrain.heights[11][12] + terrain.addHeights[11][12] );
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	auto &crag = terrain.crags.front();
	ASSERT_EQ( crag.precVerts.size(), baseRises.size() );
	for ( size_t i = 0; i < baseRises.size(); ++i )
	{
		crag.sampPoints[i].vPos.z -= baseRises[i];
		const int x = 4 + i / 2;
		const float fRaise = i % 2 ? ( Delta( x, 11 ) + Delta( x + 1, 11 ) ) * 0.5f : Delta( x, 11 );
		EXPECT_NEAR( 8.0f, 2.0f + 0.25f * fRaise + crag.sampPoints[i].vPos.z, 0.0001f );
	}
	Rebuild();
	for ( int x = 4; x <= 24; ++x )
	{
		EXPECT_EQ( 0, Delta( x, 10 ) );
		EXPECT_NEAR( 8.0f, terrain.heights[11][x] + terrain.addHeights[11][x] + Delta( x, 11 ), 0.0002f );
		EXPECT_EQ( 0, Delta( x, 12 ) );
	}
	ApplyGround();
	EXPECT_FALSE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
}

TEST_F( CCliffFill, DiagonalCrestStaysLevelAtFractionalSamples )
{
	for ( int i = 0; i <= 48; ++i )
	{
		const float x = 4 + i / 3.0f;
		Sample( x, x + 0.25f, 0.70710678f, -0.70710678f, 8, 1.875f );
	}
	Rebuild();
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	ApplyGround();
	auto &crag = terrain.crags.front();
	for ( size_t i = 0; i < baseRises.size(); ++i )
	{
		const float x = crag.precVerts[i].x / VIS_TILE_SIZE;
		const float y = crag.precVerts[i].y / VIS_TILE_SIZE;
		const int ix = int( x );
		const int iy = int( y );
		const float dx = x - ix;
		const float dy = y - iy;
		const auto &h = terrain.heights;
		const float fBase = ( h[iy][ix] * ( 1 - dx ) + h[iy][ix + 1] * dx ) * ( 1 - dy ) +
		                    ( h[iy + 1][ix] * ( 1 - dx ) + h[iy + 1][ix + 1] * dx ) * dy;
		crag.sampPoints[i].vPos.z -= baseRises[i];
		EXPECT_NEAR( 8.0f, fBase + crag.sampPoints[i].vPos.z, 0.0001f );
	}
	Rebuild();
	for ( int x = 5; x < 18; ++x )
	{
		EXPECT_EQ( 2, terrain.heights[x][x] );
		for ( int y = x + 1; y <= x + 3; ++y )
		{
			EXPECT_NEAR( 8.0f, terrain.heights[y][x] + terrain.addHeights[y][x], 0.001f );
		}
	}
	EXPECT_FALSE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
}

TEST_F( CCliffFill, RepeatedFillsDoNotEatAwayANarrowCliff )
{
	for ( int x = 4; x <= 24; ++x )
	{
		Sample( x, 10.5f, 0, -1, 8, 0.5f );
	}
	Rebuild();
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	ApplyGround();
	auto &crag = terrain.crags.front();
	for ( size_t i = 0; i < baseRises.size(); ++i )
	{
		crag.sampPoints[i].vPos.z -= baseRises[i];
		EXPECT_FLOAT_EQ( 4.5f, crag.sampPoints[i].vPos.z );
	}
	Rebuild();
	EXPECT_FALSE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
}

TEST_F( CCliffFill, ProtectsNeighbouringCliffsAndIntersections )
{
	Sample( 3.25f, 6.25f, 0, -1 );
	Sample( 9.75f, 6.75f, 0, -1 );
	Sample( 25.25f, 6.25f, 0, -1 );
	terrain.crags.emplace_back().nID = 6;
	Sample( 14.5f, 10.5f, 0, 1 );
	Sample( 12.5f, 10.5f, 0, 1 );
	auto &crossing = terrain.precNodes.emplace_back();
	crossing.precs = { 5, 6 };
	crossing.vPos.Set( 18.5f * VIS_TILE_SIZE, 9.5f * VIS_TILE_SIZE );
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	for ( const auto &v : terrain.crags.back().precVerts )
	{
		const int x = int( v.x / VIS_TILE_SIZE );
		const int y = int( v.y / VIS_TILE_SIZE );
		EXPECT_EQ( 0, Delta( x, y ) );
		EXPECT_EQ( 0, Delta( x + 1, y ) );
		EXPECT_EQ( 0, Delta( x, y + 1 ) );
		EXPECT_EQ( 0, Delta( x + 1, y + 1 ) );
	}
	EXPECT_EQ( 6, Delta( 15, 12 ) );
	EXPECT_EQ( 0, Delta( 18, 9 ) );
	EXPECT_EQ( 0, Delta( 19, 10 ) );
}

TEST_F( CCliffFill, DoesNotReachThroughTheFarSideOfANarrowBend )
{
	// Both arms face out. The five-tile extension from either arm reaches past the other.
	Sample( 3, 10, 0, -1 );
	Sample( 24, 10, 0, -1 );
	Sample( 26, 12, 1, 0 );
	Sample( 24, 14, 0, 1 );
	Sample( 3, 14, 0, 1 );
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	EXPECT_EQ( 6, Delta( 14, 12 ) );
	EXPECT_EQ( 0, Delta( 14, 8 ) );
	EXPECT_EQ( 0, Delta( 14, 16 ) );
}

TEST_F( CCliffFill, ClosedLoopLeavesDistantCenterAlone )
{
	Sample( 3, 2, -1, -1 );
	Sample( 27, 2, 1, -1 );
	Sample( 27, 22, 1, 1 );
	Sample( 3, 22, -1, 1 );
	Sample( 3, 2, -1, -1 );
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	EXPECT_EQ( 6, Delta( 15, 9 ) );
	EXPECT_EQ( 6, Delta( 15, 15 ) );
	EXPECT_EQ( 0, Delta( 15, 12 ) );
	EXPECT_EQ( 0, Delta( 15, 1 ) );
}

TEST_F( CCliffFill, DiagonalUsesPerpendicularDistanceAndTapersToZero )
{
	Sample( 20, 20, -0.707f, 0.707f, 8 );
	Sample( 4, 4, -0.707f, 0.707f, 2 );
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	EXPECT_FLOAT_EQ( 3, Delta( 16, 8 ) );
	EXPECT_EQ( 0, Delta( 17, 7 ) );
	EXPECT_EQ( 0, Delta( 8, 16 ) );
	EXPECT_EQ( 0, Delta( 6, 2 ) );
}

TEST_F( CCliffFill, InterpolatesWidthAndHeightAndClipsToMap )
{
	Sample( 12, 24, -1, 0, 10, 3 );
	Sample( 12, 0, -1, 0, 4, 1 );
	ASSERT_TRUE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	EXPECT_FLOAT_EQ( 5, Delta( 19, 12 ) );
	EXPECT_FLOAT_EQ( 0, Delta( 20, 12 ) );
	EXPECT_FLOAT_EQ( 2, Delta( 18, 0 ) );
	EXPECT_FLOAT_EQ( 0, Delta( 19, 0 ) );
	EXPECT_FLOAT_EQ( 0, Delta( 11, 12 ) );
}

TEST_F( CCliffFill, RejectsMissingAndDegenerateCliffs )
{
	Sample( 10, 10, 0, 1 );
	EXPECT_FALSE( NCliffFill::BuildBrush( terrain, 6, &brush, &center, &baseRises ) );
	EXPECT_FALSE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
	Sample( 10, 10, 0, 1 );
	EXPECT_FALSE( NCliffFill::BuildBrush( terrain, 5, &brush, &center, &baseRises ) );
}
