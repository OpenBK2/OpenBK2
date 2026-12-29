#include "stdafx.h"

#include "CliffFill.h"
#include "SceneB2/RidgeHeight.h"
#include "SceneB2/TerrainInfo.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace NCliffFill
{
namespace
{
	constexpr float EXTRA_TILES = 5.0f;
	constexpr int MAX_PASSES = 16;

	CVec2 TilePosition( const CVec3 &v )
	{
		return CVec2( v.x * DEF_INV_TILE_SIZE, v.y * DEF_INV_TILE_SIZE );
	}

	// Only the selected cliff can compensate for the change in its base height.
	void ProtectFaces( const STerrainInfo &terrain, int nID, int nLeft, int nTop, CArray2D<float> *pBrush )
	{
		const auto Protect = [&]( const CVec2 &pos )
		{
			const int x = std::clamp( int( pos.x ), 0, terrain.heights.GetSizeX() - 2 ) - nLeft;
			const int y = std::clamp( int( pos.y ), 0, terrain.heights.GetSizeY() - 2 ) - nTop;
			for ( int j = (std::max)( y, 0 ); j <= y + 1 && j < pBrush->GetSizeY(); ++j )
			{
				for ( int i = (std::max)( x, 0 ); i <= x + 1 && i < pBrush->GetSizeX(); ++i )
				{
					( *pBrush )[j][i] = 0.0f;
				}
			}
		};
		for ( const auto &crag : terrain.crags )
		{
			if ( crag.nID == nID )
			{
				continue;
			}
			for ( const auto &v : crag.precVerts )
			{
				Protect( TilePosition( v ) );
			}
		}
		// Intersections introduce extra samples between the original face vertices.
		for ( const auto &node : terrain.precNodes )
		{
			if ( node.precs.size() > 1 )
			{
				Protect( node.vPos * DEF_INV_TILE_SIZE );
			}
		}
	}

	// Match CTerraGen::GetTerraHeight at the actual (jittered) cliff face.
	struct SFootprint
	{
		int x, y;
		float dx, dy;
		float fMaxRise;

		float Rise( const CArray2D<float> &brush ) const
		{
			const float bottom = brush[y][x] * ( 1 - dx ) + brush[y][x + 1] * dx;
			const float top = brush[y + 1][x] * ( 1 - dx ) + brush[y + 1][x + 1] * dx;
			return bottom * ( 1 - dy ) + top * dy;
		}

		void LimitRise( CArray2D<float> *pBrush ) const
		{
			const float fRise = Rise( *pBrush );
			if ( fRise <= fMaxRise )
			{
				return;
			}

			// On a tile boundary the opposite corners have no influence on the face.
			const float fScale = fMaxRise / fRise;
			for ( int j = 0; j < 2; ++j )
			{
				for ( int i = 0; i < 2; ++i )
				{
					const float fWeight = ( i ? dx : 1 - dx ) * ( j ? dy : 1 - dy );
					if ( fWeight > 0.0f )
					{
						( *pBrush )[y + j][x + i] *= fScale;
					}
				}
			}
		}
	};

	float RidgeHeight( const CVec2 &pos, const std::vector<CVec3fEx> &ridge )
	{
		float fHeight = 0.0f;
		GetIncRidgeHeight( pos, ridge, &fHeight, []( float t ) { return 1.0f - t * t; } );
		return fHeight;
	}

	void MatchCrest( const STerrainInfo &terrain,
	                 const STerrainInfo::SCrag &crag,
	                 int nLeft,
	                 int nTop,
	                 CArray2D<float> *pBrush,
	                 std::vector<float> *pBaseRises )
	{
		std::vector<SFootprint> footprints;
		for ( size_t i = 0; i < crag.precVerts.size(); ++i )
		{
			const auto &v = crag.precVerts[i];
			const CVec2 pos = TilePosition( v );
			const int x = std::clamp( int( pos.x ), 0, terrain.heights.GetSizeX() - 2 );
			const int y = std::clamp( int( pos.y ), 0, terrain.heights.GetSizeY() - 2 );
			const float dx = std::clamp( ( v.x - x * DEF_TILE_SIZE ) * DEF_INV_TILE_SIZE, 0.0f, 1.0f );
			const float dy = std::clamp( ( v.y - y * DEF_TILE_SIZE ) * DEF_INV_TILE_SIZE, 0.0f, 1.0f );

			// Retain three quarters of the drop to the low ground, even after repeated fills.
			// A zero-height end therefore stays anchored, as does a face on a steep slope.
			const auto &h = terrain.heights;
			const float fLow = (std::min)( { h[y][x], h[y][x + 1], h[y + 1][x], h[y + 1][x + 1] } );
			const float fDrop = (std::max)( crag.sampPoints[i].vPos.z, crag.precHeights[i] - fLow );
			const float fLimit = (std::max)( 0.0f, crag.sampPoints[i].vPos.z - 0.75f * fDrop );
			footprints.push_back( { x - nLeft, y - nTop, dx, dy, fLimit } );
		}

		// Only vertices on the ridge depend on the edited cliff. At overlaps the
		// generator uses the highest ridge, so a neighbour can take over as we lower this one.
		struct SRidgeVertex
		{
			int x, y;
			CVec2 pos;
			float fTarget, fOther;
		};

		std::vector<SRidgeVertex> vertices;
		auto ridge = crag.ridge;
		for ( int y = 0; y < pBrush->GetSizeY(); ++y )
		{
			for ( int x = 0; x < pBrush->GetSizeX(); ++x )
			{
				float &fRaise = ( *pBrush )[y][x];
				const float fAdded = terrain.addHeights[y + nTop][x + nLeft];
				if ( fRaise <= 0.0f || fAdded <= 0.0f )
				{
					continue;
				}
				const CVec2 pos( ( x + nLeft ) * DEF_TILE_SIZE, ( y + nTop ) * DEF_TILE_SIZE );
				if ( ridge.size() == 2 * footprints.size() && IsInsideBB( pos, crag.vBBMin, crag.vBBMax ) )
				{
					float fOther = 0.0f;
					for ( const auto &other : terrain.crags )
					{
						if ( other.nID != crag.nID && IsInsideBB( pos, other.vBBMin, other.vBBMax ) )
						{
							fOther = (std::max)( fOther, RidgeHeight( pos, other.ridge ) );
						}
					}
					vertices.push_back( { x, y, pos, fRaise, fOther } );
				}
				fRaise = (std::max)( 0.0f, fRaise - fAdded );
			}
		}

		// Raising the ground shortens the relative cliff, which also reduces the
		// ridge contribution. Re-evaluate that contribution until the two agree.
		pBaseRises->assign( footprints.size(), 0.0f );
		for ( int pass = 0; pass < MAX_PASSES; ++pass )
		{
			for ( const auto &footprint : footprints )
			{
				footprint.LimitRise( pBrush );
			}
			float fChange = 0.0f;
			for ( size_t i = 0; i < footprints.size(); ++i )
			{
				const float fRise = footprints[i].Rise( *pBrush );
				fChange = (std::max)( fChange, std::fabs( fRise - ( *pBaseRises )[i] ) );
				( *pBaseRises )[i] = fRise;
				if ( !vertices.empty() )
				{
					const float fNewHeight = crag.sampPoints[i].vPos.z - fRise;
					ridge[i].z = fNewHeight;
					ridge[ridge.size() - 1 - i].z = fNewHeight;
				}
			}
			if ( fChange < DEF_EPS || vertices.empty() || pass + 1 == MAX_PASSES )
			{
				break;
			}
			for ( const auto &v : vertices )
			{
				const float fAdded = (std::max)( RidgeHeight( v.pos, ridge ), v.fOther );
				( *pBrush )[v.y][v.x] = (std::max)( 0.0f, v.fTarget - fAdded );
			}
		}
	}
} // namespace

bool BuildBrush( const STerrainInfo &terrain,
                 int nID,
                 CArray2D<float> *pBrush,
                 CTPoint<int> *pCenter,
                 std::vector<float> *pBaseRises )
{
	const auto it =
			std::find_if( terrain.crags.begin(), terrain.crags.end(), [nID]( const auto &crag ) { return crag.nID == nID; } );
	if ( it == terrain.crags.end() || terrain.heights.GetSizeX() < 2 || terrain.heights.GetSizeY() < 2 ||
	     terrain.heights.GetSizeX() != terrain.addHeights.GetSizeX() ||
	     terrain.heights.GetSizeY() != terrain.addHeights.GetSizeY() )
	{
		return false;
	}
	const auto &crag = *it;
	const auto &face = crag.precVerts;
	if ( face.size() < 2 || face.size() != crag.precHeights.size() || face.size() != crag.precNorms.size() ||
	     face.size() != crag.sampPoints.size() )
	{
		return false;
	}

	// The generator has already applied the border jitter and oriented both types
	// of cliff with normals pointing downhill. Work in visual tiles throughout.
	float fReach = EXTRA_TILES;
	CVec2 vMin = TilePosition( face.front() );
	CVec2 vMax = vMin;
	for ( size_t i = 0; i < face.size(); ++i )
	{
		const CVec2 pos = TilePosition( face[i] );
		vMin.Minimize( pos );
		vMax.Maximize( pos );
		fReach = (std::max)( fReach, crag.sampPoints[i].fWidth * DEF_INV_TILE_SIZE + EXTRA_TILES );
	}
	const int nLeft = (std::max)( 0, int( std::ceil( vMin.x - fReach ) ) );
	const int nTop = (std::max)( 0, int( std::ceil( vMin.y - fReach ) ) );
	const int nRight = (std::min)( terrain.heights.GetSizeX() - 1, int( vMax.x + fReach ) );
	const int nBottom = (std::min)( terrain.heights.GetSizeY() - 1, int( vMax.y + fReach ) );
	if ( nRight <= nLeft || nBottom <= nTop )
	{
		return false;
	}

	const int nWidth = nRight - nLeft + 1;
	const int nHeight = nBottom - nTop + 1;
	pCenter->Set( nLeft + nWidth / 2, nTop + nHeight / 2 );
	pBrush->SetSizes( nWidth, nHeight );
	pBrush->FillZero();
	CArray2D<float> nearest( nWidth, nHeight );
	nearest.FillEvery( ( std::numeric_limits<float>::max )() );
	for ( size_t i = 1; i < face.size(); ++i )
	{
		const CVec2 a = TilePosition( face[i - 1] );
		const CVec2 b = TilePosition( face[i] );
		const CVec2 edge = b - a;
		const float fLengthSq = edge * edge;
		if ( fLengthSq < DEF_EPS2 )
		{
			continue;
		}

		const int x1 = (std::max)( nLeft, int( (std::min)( a.x, b.x ) - fReach ) );
		const int x2 = (std::min)( nRight, int( (std::max)( a.x, b.x ) + fReach ) );
		const int y1 = (std::max)( nTop, int( (std::min)( a.y, b.y ) - fReach ) );
		const int y2 = (std::min)( nBottom, int( (std::max)( a.y, b.y ) + fReach ) );
		for ( int y = y1; y <= y2; ++y )
		{
			for ( int x = x1; x <= x2; ++x )
			{
				const CVec2 delta = CVec2( x, y ) - a;
				const float fAlong = ( delta * edge ) / fLengthSq;
				const float t = std::clamp( fAlong, 0.0f, 1.0f );
				const CVec2 offset = delta - edge * t;
				const float fDistSq = offset * offset;
				float &fNearest = nearest[y - nTop][x - nLeft];
				if ( fDistSq >= fNearest )
				{
					continue;
				}

				// Let the nearest segment veto a fill from across a bend, even on its low side.
				fNearest = fDistSq;
				float &fDelta = ( *pBrush )[y - nTop][x - nLeft];
				fDelta = 0.0f;
				const CVec3 normal = crag.precNorms[i - 1] * ( 1 - t ) + crag.precNorms[i] * t;
				const float fWidth = crag.sampPoints[i - 1].fWidth * ( 1 - t ) + crag.sampPoints[i].fWidth * t;
				const float fLimit = fWidth * DEF_INV_TILE_SIZE + EXTRA_TILES;
				if ( offset * CVec2( normal.x, normal.y ) >= 0 || fDistSq > fLimit * fLimit || ( i == 1 && fAlong < 0 ) ||
				     ( i + 1 == face.size() && fAlong > 1 ) )
				{
					continue;
				}

				// Keep the target relative to the original ground until we know the new ridge height.
				const float fTop = crag.precHeights[i - 1] + ( crag.precHeights[i] - crag.precHeights[i - 1] ) * t;
				fDelta = (std::max)( 0.0f, fTop - terrain.heights[y][x] );
			}
		}
	}

	ProtectFaces( terrain, nID, nLeft, nTop, pBrush );
	MatchCrest( terrain, crag, nLeft, nTop, pBrush, pBaseRises );
	for ( int y = 0; y < nHeight; ++y )
	{
		for ( int x = 0; x < nWidth; ++x )
		{
			if ( ( *pBrush )[y][x] > DEF_EPS )
			{
				return true;
			}
		}
	}
	return false;
}
} // namespace NCliffFill
