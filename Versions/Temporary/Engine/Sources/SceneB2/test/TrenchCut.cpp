#include "../stdafx.h"

#include "../TrenchCut.h"
#include "B2_M1_Terrain/TerrUtils.h"
#include "Stats_B2_M1/Vis2AI.h"

#include <gtest/gtest.h>

namespace
{
CVec3dEx Point( float x, float y )
{
	return CVec3dEx( x, y, 0, 0 );
}

struct STileMesh
{
	std::vector<CVec3dEx> vertices;
	std::vector<STriangle> triangles;

	void Cut( const std::vector<CVec3dEx> &border )
	{
		STileMesh result;
		for ( const STriangle &tri : triangles )
		{
			const CVec3dEx face[] = { vertices[tri.i1], vertices[tri.i2], vertices[tri.i3] };
			CutTrenchTriangle( face, border, &result.vertices, &result.triangles );
		}
		vertices.swap( result.vertices );
		triangles.swap( result.triangles );
	}

	double Area() const
	{
		double sum = 0;
		for ( const STriangle &tri : triangles )
		{
			const CVec3dEx &a = vertices[tri.i1], &b = vertices[tri.i2], &c = vertices[tri.i3];
			const double area = ( ( b.x - a.x ) * ( c.y - a.y ) - ( b.y - a.y ) * ( c.x - a.x ) ) / 2;
			EXPECT_GT( area, 0 );
			sum += area;
		}
		return sum;
	}

	bool Covers( const CVec3dEx &point ) const
	{
		for ( const STriangle &tri : triangles )
		{
			const CVec3dEx &a = vertices[tri.i1], &b = vertices[tri.i2], &c = vertices[tri.i3];
			if ( IsCCW( a, b, point ) && IsCCW( b, c, point ) && IsCCW( c, a, point ) )
			{
				return true;
			}
		}
		return false;
	}
};

STileMesh Tile( float x, float y )
{
	const float size = VIS_TILE_SIZE;
	return { { Point( x, y ), Point( x + size, y ), Point( x + size, y + size ), Point( x, y + size ) },
	         { STriangle( 0, 1, 2 ), STriangle( 2, 3, 0 ) } };
}

// Each SummerTest trench extends a previous cut, moving its end corners slightly.
// The expected area is the tile area minus the union of the three clipped quads.
void CheckJoint( STileMesh tile,
                 const std::vector<CVec3dEx> &first,
                 const std::vector<CVec3dEx> &extension,
                 double expectedArea,
                 const CVec3dEx &pointInGap )
{
	const std::vector<CVec3dEx> adjusted = { first[0], extension[0], extension[3], first[3] };
	tile.Cut( first );
	tile.Cut( adjusted );
	tile.Cut( extension );
	EXPECT_NEAR( tile.Area(), expectedArea, 0.00001 );
	EXPECT_TRUE( tile.Covers( pointInGap ) );
	tile.Cut( extension );
	EXPECT_NEAR( tile.Area(), expectedArea, 0.00001 );
}

TEST( TrenchCut, SummerTestFivePartTrench )
{
	CheckJoint( Tile( 27.5f, 13.75f ),
	            { Point( 23.9553661f, 14.0889378f ),
	              Point( 28.5114193f, 14.1782904f ),
	              Point( 28.5282688f, 13.3190813f ),
	              Point( 23.9762707f, 13.2298164f ) },
	            { Point( 28.5093937f, 14.1782465f ),
	              Point( 33.0601616f, 14.3104486f ),
	              Point( 33.0851173f, 13.4514360f ),
	              Point( 28.5302944f, 13.3191252f ) },
	            6.35080164,
	            Point( 28.7f, 14.4f ) );
}

TEST( TrenchCut, SummerTestSixPartTrench )
{
	CheckJoint( Tile( 24.75f, 19.25f ),
	            { Point( 20.3395748f, 19.8077145f ),
	              Point( 24.8961487f, 19.8625774f ),
	              Point( 24.9064941f, 19.0032635f ),
	              Point( 20.3539753f, 18.9484615f ) },
	            { Point( 24.8941212f, 19.8625469f ),
	              Point( 29.4457531f, 19.9603062f ),
	              Point( 29.4642048f, 19.1011295f ),
	              Point( 24.9085217f, 19.0032940f ) },
	            5.80519635,
	            Point( 25.1f, 20.0f ) );
}

TEST( TrenchCut, EnclosedHoleOnSlopingFace )
{
	STileMesh mesh = { { { 0, 0, 0, 0 }, { 0, 8, 8, 0 }, { 8, 0, 8, 0 } }, { STriangle( 0, 1, 2 ) } };
	mesh.Cut( { Point( 1, 1 ), Point( 3, 1 ), Point( 3, 2 ), Point( 1, 2 ) } );
	EXPECT_DOUBLE_EQ( mesh.Area(), 30 );
	EXPECT_FALSE( mesh.Covers( Point( 2, 1.5f ) ) );
	for ( const CVec3dEx &p : mesh.vertices )
	{
		EXPECT_NEAR( p.z, p.x + p.y, 0.000001 );
	}
}
} // namespace
