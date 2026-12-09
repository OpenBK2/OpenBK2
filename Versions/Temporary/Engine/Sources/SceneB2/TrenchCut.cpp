#include "stdafx.h"

#include "B2_M1_Terrain/TerrUtils.h"
#include "TrenchCut.h"

#include <array>

namespace
{
using TFace = std::array<CVec3dEx, 3>;

double Side( const CVec3dEx &a, const CVec3dEx &b, const CVec3dEx &p )
{
	return ( b.x - a.x ) * ( p.y - a.y ) - ( b.y - a.y ) * ( p.x - a.x );
}

CVec3dEx CrossEdge( const CVec3dEx &a, const CVec3dEx &b, double da, double db )
{
	if ( db == 0 )
	{
		return b;
	}
	const double t = da / ( da - db );
	return CVec3dEx( a.x + t * ( b.x - a.x ), a.y + t * ( b.y - a.y ), a.z + t * ( b.z - a.z ), 1 );
}

int AddTrenchVertex( std::vector<CVec3dEx> *pVertices, const CVec3dEx &point )
{
	// Weld at the precision stored by STile. A distance tolerance can collapse
	// distinct corners at the narrow end of a surviving triangle.
	for ( int i = 0; i < pVertices->size(); ++i )
	{
		if ( ( *pVertices )[i].x == point.x && ( *pVertices )[i].y == point.y )
		{
			return i;
		}
	}
	pVertices->push_back( point );
	return pVertices->size() - 1;
}

void CutFace( const TFace &face,
              const std::vector<CVec3dEx> &border,
              size_t firstEdge,
              std::vector<CVec3dEx> *pVertices,
              std::vector<STriangle> *pTriangles )
{
	const double area = Side( face[0], face[1], face[2] );
	if ( area <= 0 )
	{
		return;
	}

	for ( size_t edge = firstEdge; edge < border.size(); ++edge )
	{
		const CVec3dEx &start = border[edge];
		const CVec3dEx &end = border[( edge + 1 ) % border.size()];
		bool startInside = true, endInside = true, separated = false;
		for ( int i = 0; i < 3; ++i )
		{
			const CVec3dEx &a = face[i], &b = face[( i + 1 ) % 3];
			const double ds = Side( a, b, start ), de = Side( a, b, end );
			if ( ds <= 0 && de <= 0 )
			{
				separated = true;
				break;
			}
			startInside = startInside && ds > 0;
			endInside = endInside && de > 0;
		}
		if ( separated )
		{
			continue;
		}
		if ( startInside || endInside )
		{
			// Give an interior trench corner its own vertex before following the
			// edge. This also handles a trench entirely inside one terrain face.
			CVec3dEx corner = startInside ? start : end;
			corner.z = face[0].z + ( Side( face[2], face[0], corner ) * ( face[1].z - face[0].z ) +
			                         Side( face[0], face[1], corner ) * ( face[2].z - face[0].z ) ) /
			                           area;
			for ( int i = 0; i < 3; ++i )
			{
				CutFace( { face[i], face[( i + 1 ) % 3], corner }, border, edge, pVertices, pTriangles );
			}
			return;
		}

		// Both ends are on or beyond the face. A crossing separates one vertex
		// from the other two, leaving a triangle and a quadrilateral.
		const double d[3] = { Side( start, end, face[0] ), Side( start, end, face[1] ), Side( start, end, face[2] ) };
		for ( int i = 0; i < 3; ++i )
		{
			const int j = ( i + 1 ) % 3, k = ( i + 2 ) % 3;
			if ( d[i] * d[j] >= 0 || d[i] * d[k] > 0 )
			{
				continue;
			}
			const CVec3dEx ab = CrossEdge( face[i], face[j], d[i], d[j] );
			const CVec3dEx ac = CrossEdge( face[i], face[k], d[i], d[k] );
			CutFace( { face[i], ab, ac }, border, edge + 1, pVertices, pTriangles );
			CutFace( { ab, face[j], face[k] }, border, edge + 1, pVertices, pTriangles );
			CutFace( { ab, face[k], ac }, border, edge + 1, pVertices, pTriangles );
			return;
		}
	}

	// No border crosses the interior. Count crossings of a horizontal ray from
	// the centroid, including only one end of each edge at a shared corner.
	const CVec3dEx center( ( face[0].x + face[1].x + face[2].x ) / 3, ( face[0].y + face[1].y + face[2].y ) / 3, 0, 0 );
	bool inside = false;
	for ( size_t i = 0; i < border.size(); ++i )
	{
		const CVec3dEx &a = border[i], &b = border[( i + 1 ) % border.size()];
		if ( ( a.y > center.y ) != ( b.y > center.y ) && ( Side( a, b, center ) > 0 ) == ( b.y > a.y ) )
		{
			inside = !inside;
		}
	}
	if ( !inside )
	{
		TFace stored;
		for ( int i = 0; i < 3; ++i )
		{
			stored[i].Set( face[i].GetVec3(), face[i].flag );
		}
		if ( Side( stored[0], stored[1], stored[2] ) > 0 )
		{
			const int a = AddTrenchVertex( pVertices, stored[0] );
			const int b = AddTrenchVertex( pVertices, stored[1] );
			const int c = AddTrenchVertex( pVertices, stored[2] );
			pTriangles->emplace_back( a, b, c );
		}
	}
}
} // namespace

void CutTrenchTriangle( const CVec3dEx ( &points )[3],
                        const std::vector<CVec3dEx> &border,
                        std::vector<CVec3dEx> *pVertices,
                        std::vector<STriangle> *pTriangles )
{
	TFace face = { points[0], points[1], points[2] };
	if ( !IsCCW( face[0], face[1], face[2] ) )
	{
		std::swap( face[1], face[2] );
	}
	CutFace( face, border, 0, pVertices, pTriangles );
}
