#include "stdafx.h"

#include "3DLib/Bound.h"
#include "3DLib/GGeometry.h"
#include "ProceduralTree.h"
#include "Stats_B2_M1/RPGStats.h"
#include "System/Dg.h"

#include <array>
#include <cmath>
#include <limits>
#include <random>
#include <vector>

#include <fmt/format.h>

namespace
{
// A fork starts at an existing joint. Each limb has its own radius there so a twig
// can meet a thick bough without inheriting the bough's girth.
struct SLimbJoint
{
	int nJoint;
	float fRadius;
};

using TLimb = std::vector<SLimbJoint>;

struct SLeafSpray
{
	int nJoint;
	CVec3 right;
	CVec3 forward;
	float fDome;
	int nIsland;
};

struct STreeSkeleton
{
	std::vector<CVec3> joints;
	std::vector<TLimb> limbs;
	std::vector<SLeafSpray> foliage;
	float fRootAngle;

	int AddJoint( const CVec3 &pos )
	{
		joints.push_back( pos );
		return static_cast<int>( joints.size() ) - 1;
	}
};

// Concrete dimensions for this placement. Each branch grows from the same sampled tree.
struct STreeParameters
{
	float fHeight;
	float fCrownRadius;
	float fTrunkRadius;
	float fCrownBase;
	int nBranchCount;
	float fBranchLift;
	float fTrunkBend;
	float fFoliageScale;
};

template <class T>
struct SRecipeRange
{
	T minimum;
	T maximum;

	SRecipeRange( T lower, T upper, T legacy )
		: minimum( NDb::SProceduralTreeRecipe::ResolveEndpoint( lower, legacy ) )
		, maximum( NDb::SProceduralTreeRecipe::ResolveEndpoint( upper, legacy ) )
	{
	}

	bool Fits( T lower, T upper ) const
	{
		// The game and editor XDB readers can round an inclusive decimal limit a few ULPs apart.
		constexpr T tolerance = 8 * std::numeric_limits<T>::epsilon();
		return minimum <= maximum && minimum >= lower * ( 1 - tolerance ) && maximum <= upper * ( 1 + tolerance );
	}
};

class CTreeRandom
{
	std::mt19937 engine;

public:
	explicit CTreeRandom( uint32_t nSeed )
		: engine( nSeed )
	{
	}

	float Range( float fMin, float fMax )
	{
		return fMin + ( fMax - fMin ) * ( static_cast<float>( engine() >> 8 ) / 16777216.0f );
	}

	float Sample( const SRecipeRange<float> &range )
	{
		return Range( range.minimum, range.maximum );
	}

	int Sample( const SRecipeRange<int> &range )
	{
		// Map one full-width draw to the inclusive integer range, including when it has one value.
		const uint64_t span = static_cast<uint64_t>( range.maximum - range.minimum + 1 );
		return range.minimum + static_cast<int>( ( span * engine() ) >> 32 );
	}
};

CVec3 Horizontal( float fAngle )
{
	return CVec3( std::cos( fAngle ), std::sin( fAngle ), 0.0f );
}

void AddSpray( STreeSkeleton *pTree, CTreeRandom *pRandom, int nJoint, float fRadius, float fAngle, int nIsland )
{
	// The original leaf clusters are shallow domes seen from above. Pitch and roll
	// neighboring clusters independently so their silhouettes also read from the side.
	const CVec3 right = Horizontal( fAngle );
	const CVec3 forward = V3_AXIS_Z ^ right;
	const float fWidth = fRadius * pRandom->Range( 0.88f, 1.12f );
	const float fDepth = fRadius * pRandom->Range( 0.76f, 1.04f );
	const float fPitch = pRandom->Range( -0.50f, 0.44f );
	const float fRoll = pRandom->Range( -0.24f, 0.24f );
	const float fDome = fRadius * pRandom->Range( 0.22f, 0.44f );
	const float fDrop = fDome + fWidth * std::abs( fRoll ) + fDepth * std::abs( fPitch );
	const float fVerticalScale = (std::min)( 1.0f, 0.95f * pTree->joints[nJoint].z / fDrop );
	pTree->foliage.push_back( { nJoint,
	                            fWidth * ( right + V3_AXIS_Z * ( fRoll * fVerticalScale ) ),
	                            fDepth * ( forward + V3_AXIS_Z * ( fPitch * fVerticalScale ) ),
	                            fDome * fVerticalScale,
	                            nIsland } );
}

STreeSkeleton GrowSkeleton( const STreeParameters &r, uint32_t nSeed )
{
	CTreeRandom random( nSeed );
	STreeSkeleton tree;
	tree.fRootAngle = random.Range( 0.0f, FP_2PI );
	const CVec3 lean = Horizontal( random.Range( 0.0f, FP_2PI ) ) * ( r.fHeight * r.fTrunkBend );
	const CVec3 bend = Horizontal( random.Range( 0.0f, FP_2PI ) ) * ( r.fHeight * r.fTrunkBend * 0.65f );
	auto trunkAt = [&]( float t ) { return lean * t * t + bend * std::sin( FP_PI * t ) + V3_AXIS_Z * ( r.fHeight * t ); };

	// Reserve the leader's place in the graph. All primary limbs share a joint with it.
	tree.limbs.emplace_back();
	TLimb leader = { { tree.AddJoint( VNULL3 ), r.fTrunkRadius * 1.28f },
	                 { tree.AddJoint( trunkAt( 0.065f ) ), r.fTrunkRadius } };
	const float fCrownDepth = r.fHeight * ( 1.0f - r.fCrownBase );
	for ( int i = 0; i < r.nBranchCount; ++i )
	{
		const float t = ( i + random.Range( 0.10f, 0.85f ) ) / r.nBranchCount;
		const float fStation = r.fCrownBase + ( 0.88f - r.fCrownBase ) * t;
		const CVec3 origin = trunkAt( fStation );
		const int nOrigin = tree.AddJoint( origin );
		const float fStemRadius = r.fTrunkRadius * ( 1.0f - 0.90f * fStation );
		leader.push_back( { nOrigin, fStemRadius } );

		// Successive limbs turn by the golden angle. Offsets in height, direction and
		// reach break up the spiral while leaving each branch a share of the daylight.
		const float fAngle = tree.fRootAngle + 2.39996323f * i + random.Range( -0.42f, 0.42f );
		const CVec3 dir = Horizontal( fAngle );
		const CVec3 side = V3_AXIS_Z ^ dir;
		const float fEnvelope = 0.38f + 0.62f * std::sin( FP_PI * ( 0.15f + 0.84f * t ) );
		const float fSpread = r.fCrownRadius * fEnvelope * random.Range( 0.85f, 1.13f );
		const float fLift = ( r.fHeight - origin.z ) * ( 0.17f + 0.32f * r.fBranchLift ) * random.Range( 0.78f, 1.16f );
		const float fBranchRadius = fStemRadius * random.Range( 0.40f, 0.64f );
		const float fSide = random.Range( 0.16f, 0.32f ) * ( i % 2 == 0 ? 1.0f : -1.0f );
		const CVec3 fork = origin + dir * ( 0.32f * fSpread ) + V3_AXIS_Z * ( 0.38f * fLift );
		const int nFork = tree.AddJoint( fork );
		const int nTip = tree.AddJoint( origin + ( dir * 0.72f + side * fSide ) * fSpread + V3_AXIS_Z * fLift );
		const float fForkLift = fLift * random.Range( 0.72f, 1.24f );
		const int nSide =
				tree.AddJoint( origin + ( dir * 0.53f - side * ( 1.23f * fSide ) ) * fSpread + V3_AXIS_Z * fForkLift );
		tree.limbs.push_back(
				{ { nOrigin, fBranchRadius }, { nFork, fBranchRadius * 0.64f }, { nTip, fBranchRadius * 0.13f } } );
		tree.limbs.push_back( { { nFork, fBranchRadius * 0.48f }, { nSide, fBranchRadius * 0.10f } } );

		// Neighboring terminal sprays overlap at the fork, with smaller, airier
		// clusters near the edge. Limit vertical relief on wide, short crowns.
		const float fLeafRadius =
				(std::min)( r.fCrownRadius * ( 0.34f + 0.13f * fEnvelope ), fCrownDepth * 0.50f ) * r.fFoliageScale;
		const float fYaw = fAngle + random.Range( -0.85f, 0.85f );
		AddSpray( &tree, &random, nTip, fLeafRadius, fYaw, i % 4 == 0 ? 0 : 1 );
		AddSpray( &tree, &random, nSide, fLeafRadius * 0.81f, fYaw + 1.54f, i % 3 == 0 ? 0 : 2 );
	}
	const int nTop = tree.AddJoint( trunkAt( 1.0f ) );
	leader.push_back( { nTop, r.fTrunkRadius * 0.045f } );
	tree.limbs.front().swap( leader );
	const float fTopRadius = (std::min)( 0.42f * r.fCrownRadius, 0.35f * fCrownDepth ) * r.fFoliageScale;
	AddSpray( &tree, &random, nTop, fTopRadius, tree.fRootAngle, 2 );
	return tree;
}

uint16_t AddVertex( NGScene::CObjectInfo::SData *pMesh,
                    const CVec3 &pos,
                    const CVec3 &normal,
                    const CVec3 &tangent,
                    const CVec2 &uv,
                    bool bFlipTexV = false )
{
	NGScene::SVertex vertex;
	vertex.pos = pos;
	vertex.tex = uv;
	CVec3 v = normal ^ tangent;
	Normalize( &v );
	NGfx::CalcCompactVector( &vertex.normal, normal );
	NGfx::CalcCompactVector( &vertex.texU, v ^ normal );
	NGfx::CalcCompactVector( &vertex.texV, bFlipTexV ? -v : v );
	pMesh->verts.push_back( vertex );
	return static_cast<uint16_t>( pMesh->verts.size() - 1 );
}

constexpr int N_TRUNK_SIDES = 6;

void AddTrunkRing( NGScene::CObjectInfo::SData *pMesh,
                   const std::array<CVec3, N_TRUNK_SIDES> &normals,
                   const CVec3 &center,
                   float fRadius,
                   float fUTexel,
                   bool bMirrorU )
{
	const CVec3 tangent = bMirrorU ? V3_AXIS_Z : -V3_AXIS_Z;
	for ( int j = 0; j < N_TRUNK_SIDES; ++j )
	{
		// Each facet gets the strip's full width. Mirrored neighbors meet at
		// identical texels but need their own tangent frames.
		const bool bMirrorV = j % 2 != 0;
		for ( int edge : { j, j + 1 } )
		{
			const CVec3 &normal = normals[edge % N_TRUNK_SIDES];
			const float fVTexel = edge % 2 == 0 ? 115.5f : 123.0f;
			AddVertex(
					pMesh, center + normal * fRadius, normal, tangent, CVec2( fUTexel, fVTexel ) / 128.0f, bMirrorU != bMirrorV );
		}
	}
}

void AddTrunk( NGScene::CObjectInfo::SData *pMesh, const STreeSkeleton &tree )
{
	constexpr float fTileHeight = 3.0f;
	std::array<CVec3, N_TRUNK_SIDES> normals;
	for ( int j = 0; j < N_TRUNK_SIDES; ++j )
	{
		normals[j] = Horizontal( tree.fRootAngle + FP_2PI * j / N_TRUNK_SIDES );
	}

	// The bark runs along U in the stock atlas. Split the original trunk faces at each
	// repeat so all triangles sample the bark island, including halfway between vertices.
	const TLimb &trunk = tree.limbs.front();
	for ( size_t k = 1; k < trunk.size(); ++k )
	{
		const CVec3 &bottom = tree.joints[trunk[k - 1].nJoint];
		const CVec3 &top = tree.joints[trunk[k].nJoint];
		for ( int band = static_cast<int>( bottom.z / fTileHeight ); band * fTileHeight < top.z; ++band )
		{
			const float fBandBase = band * fTileHeight;
			const bool bMirrorU = band % 2 != 0;
			const auto first = static_cast<uint16_t>( pMesh->verts.size() );
			for ( float z : { (std::max)( bottom.z, fBandBase ), (std::min)( top.z, fBandBase + fTileHeight ) } )
			{
				const float t = ( z - bottom.z ) / ( top.z - bottom.z );
				const CVec3 center( bottom.x * ( 1.0f - t ) + top.x * t, bottom.y * ( 1.0f - t ) + top.y * t, z );
				const float fRadius = trunk[k - 1].fRadius * ( 1.0f - t ) + trunk[k].fRadius * t;
				const float fTileU = ( z - fBandBase ) / fTileHeight;
				const float fUTexel = bMirrorU ? 85.0f + 30.0f * fTileU : 115.0f - 30.0f * fTileU;
				AddTrunkRing( pMesh, normals, center, fRadius, fUTexel, bMirrorU );
			}
			for ( int j = 0; j < N_TRUNK_SIDES; ++j )
			{
				const uint16_t a = first + 2 * j;
				const uint16_t b = a + 2 * N_TRUNK_SIDES;
				pMesh->geometry.emplace_back( a, a + 1, b + 1 );
				pMesh->geometry.emplace_back( a, b + 1, b );
			}
		}
	}
}

void AddBranch( NGScene::CObjectInfo::SData *pMesh, const STreeSkeleton &tree, const TLimb &limb )
{
	constexpr int nSides = 4;
	const CVec3 reference = V3_AXIS_Z ^ ( tree.joints[limb.back().nJoint] - tree.joints[limb.front().nJoint] );
	const float fStartZ = tree.joints[limb.front().nJoint].z;
	const float fLengthZ = tree.joints[limb.back().nJoint].z - fStartZ;
	for ( int k = 0; k < static_cast<int>( limb.size() ); ++k )
	{
		const CVec3 pos = tree.joints[limb[k].nJoint];
		const float t = ( pos.z - fStartZ ) / fLengthZ;
		CVec3 axis = tree.joints[limb[(std::min)( k + 1, int( limb.size() ) - 1 )].nJoint] -
		             tree.joints[limb[(std::max)( k - 1, 0 )].nJoint];
		Normalize( &axis );
		CVec3 v = axis ^ reference;
		Normalize( &v );
		const CVec3 u = v ^ axis;
		for ( int j = 0; j <= nSides; ++j )
		{
			// Duplicate the seam UV while keeping its position exactly coincident.
			const float s = float( j ) / nSides;
			const float fAngle = tree.fRootAngle + FP_2PI * ( j % nSides ) / nSides;
			const CVec3 radial = u * std::cos( fAngle ) + v * std::sin( fAngle );
			// The bough island narrows towards its tip on the right of the atlas.
			const CVec2 texel( 117.0f + ( 2.0f * s - 1.0f ) * ( 5.0f - 4.0f * t ), 90.0f - 38.0f * t );
			const uint16_t index = AddVertex( pMesh, pos + radial * limb[k].fRadius, radial, axis ^ radial, texel / 128.0f );
			if ( k > 0 && j > 0 )
			{
				pMesh->geometry.emplace_back( index - nSides - 2, index - nSides - 1, index );
				pMesh->geometry.emplace_back( index - nSides - 2, index, index - 1 );
			}
		}
	}
}

struct SAtlasRect
{
	float u0, v0, u1, v1;
};

// The first three rectangles are the stock sparse, dense upper and dense lower crowns.
constexpr std::array<SAtlasRect, 4> islands = { SAtlasRect{ 0.015f, 0.124f, 0.354f, 0.463f },
                                                SAtlasRect{ 0.387f, 0.012f, 0.846f, 0.471f },
                                                SAtlasRect{ 0.002f, 0.492f, 0.508f, 0.998f },
                                                SAtlasRect{ 0.54f, 0.54f, 0.80f, 0.79f } };

void AddFan( NGScene::CObjectInfo::SData *pMesh, const CVec3 &center, const SLeafSpray &spray, bool bTwoSided )
{
	const SAtlasRect &rect = islands[spray.nIsland];
	const uint16_t hub = AddVertex(
			pMesh, center, V3_AXIS_Z, spray.right, CVec2( 0.5f * ( rect.u0 + rect.u1 ), 0.5f * ( rect.v0 + rect.v1 ) ) );
	for ( int i = 0; i < 4; ++i )
	{
		const bool bRight = i == 1 || i == 2;
		const bool bFront = i >= 2;
		const CVec3 rim = ( bRight ? spray.right : -spray.right ) + ( bFront ? spray.forward : -spray.forward );
		// Smooth the rosette's lighting around its crown, including its underside.
		// The seasonal leaf images already contain the shadows of individual twigs.
		CVec3 normal( rim.x, rim.y, 2.8f * fabs( rim ) );
		Normalize( &normal );
		AddVertex( pMesh,
		           center + rim - V3_AXIS_Z * spray.fDome,
		           normal,
		           spray.right,
		           CVec2( bRight ? rect.u1 : rect.u0, bFront ? rect.v0 : rect.v1 ) );
	}
	for ( int i = 0; i < 4; ++i )
	{
		const uint16_t a = hub + 1 + i;
		const uint16_t b = hub + 1 + ( i + 1 ) % 4;
		pMesh->geometry.emplace_back( hub, a, b );
		if ( bTwoSided )
		{
			pMesh->geometry.emplace_back( hub, b, a );
		}
	}
}

class CTreeGeometry : public CPtrFuncBase<NGScene::CObjectInfo>
{
	OBJECT_NOCOPY_METHODS( CTreeGeometry );

	CTreeGeometry() {}

public:
	CTreeGeometry( const STreeSkeleton &tree, SBound *pBound, SProceduralTreeRig *pRig )
	{
		NGScene::CObjectInfo::SData mesh;
		AddTrunk( &mesh, tree );
		for ( size_t i = 1; i < tree.limbs.size(); ++i )
		{
			AddBranch( &mesh, tree, tree.limbs[i] );
		}
		const float fRootSize = tree.limbs.front().front().fRadius * 2.4f;
		const CVec3 right = Horizontal( tree.fRootAngle ) * fRootSize;
		const float fRootHeight = fRootSize * 0.30f;
		AddFan( &mesh, V3_AXIS_Z * fRootHeight, { 0, right, V3_AXIS_Z ^ right, fRootHeight, 3 }, false );
		NGScene::SVertexWeight weight;
		weight.fWeights[0] = 1.0f;
		SBoundCalcer animated;
		if ( pRig )
		{
			mesh.weights.assign( mesh.verts.size(), weight );
			pRig->boneNames = { "Root" };
			pRig->bindPositions = { VNULL3 };
			pRig->boneNames.reserve( tree.foliage.size() + 1 );
			pRig->bindPositions.reserve( tree.foliage.size() + 1 );
		}
		for ( const SLeafSpray &spray : tree.foliage )
		{
			const CVec3 &pivot = tree.joints[spray.nJoint];
			const size_t first = mesh.verts.size();
			AddFan( &mesh, pivot, spray, true );
			if ( pRig )
			{
				// Assign the skin index and its joint together, in the logical tree's growth order.
				const size_t index = pRig->bindPositions.size();
				pRig->boneNames.push_back( fmt::format( "Twig{:02}", index ) );
				pRig->bindPositions.push_back( pivot );
				weight.cBoneIndices[0] = static_cast<uint8_t>( index );
				mesh.weights.resize( mesh.verts.size(), weight );
				// The leaf card can turn through any angle about this attachment during a fall.
				float radiusSquared = 0.0f;
				for ( size_t i = first; i < mesh.verts.size(); ++i )
				{
					radiusSquared = (std::max)( radiusSquared, fabs2( mesh.verts[i].pos - pivot ) );
				}
				animated.Add( pivot, std::sqrt( radiusSquared ) );
			}
		}
		if ( pBound || pRig )
		{
			SBoundCalcer bounds;
			bounds.LookSet( mesh.verts, []( const NGScene::SVertex &v ) -> const CVec3 & { return v.pos; } );
			if ( pBound )
			{
				bounds.Make( pBound );
			}
			if ( pRig )
			{
				animated.Add( bounds );
				animated.Make( &pRig->animatedBounds );
			}
		}
		if ( !pRig )
		{
			mesh.weights.assign( mesh.verts.size(), weight );
		}
		pValue = new NGScene::CObjectInfo;
		pValue->Assign( mesh, false );
	}
};

} // namespace

CPtrFuncBase<NGScene::CObjectInfo> *
CreateProceduralTree( const NDb::SProceduralTreeRecipe &r, uint32_t nSeed, SBound *pBound )
{
	return CreateProceduralTree( r, nSeed, pBound, nullptr );
}

CPtrFuncBase<NGScene::CObjectInfo> *
CreateProceduralTree( const NDb::SProceduralTreeRecipe &r, uint32_t nSeed, SBound *pBound, SProceduralTreeRig *pRig )
{
	const SRecipeRange height( r.fHeightMin, r.fHeightMax, r.fHeight );
	const SRecipeRange crownRadius( r.fCrownRadiusMin, r.fCrownRadiusMax, r.fCrownRadius );
	const SRecipeRange trunkRadius( r.fTrunkRadiusMin, r.fTrunkRadiusMax, r.fTrunkRadius );
	const SRecipeRange crownBase( r.fCrownBaseMin, r.fCrownBaseMax, r.fCrownBase );
	const SRecipeRange branchCount( r.nBranchCountMin, r.nBranchCountMax, r.nBranchCount );
	const SRecipeRange branchLift( r.fBranchLiftMin, r.fBranchLiftMax, r.fBranchLift );
	const SRecipeRange trunkBend( r.fTrunkBendMin, r.fTrunkBendMax, r.fTrunkBend );
	const SRecipeRange foliageScale( r.fFoliageScaleMin, r.fFoliageScaleMax, r.fFoliageScale );
	// Check the extremes together so a recipe works for every seed.
	if ( !( height.Fits( 0.1f, 256.0f ) && crownRadius.Fits( 0.1f, 256.0f ) && trunkRadius.Fits( 0.01f, 256.0f ) &&
	        trunkRadius.maximum < crownRadius.minimum && trunkRadius.maximum < height.minimum * 0.2f &&
	        crownBase.Fits( 0.12f, 0.75f ) && branchCount.Fits( 4, 24 ) && branchLift.Fits( 0.0f, 1.0f ) &&
	        trunkBend.Fits( 0.0f, 0.25f ) && foliageScale.Fits( 0.4f, 1.6f ) ) )
	{
		return nullptr;
	}
	// Sample in a fixed order on a separate stream. Editing a range preserves the branch layout's
	// random draws, and equal endpoints reproduce the original fixed recipe for this seed.
	CTreeRandom random( nSeed ^ 0x9e3779b9u );
	const STreeParameters params = { random.Sample( height ),
	                                 random.Sample( crownRadius ),
	                                 random.Sample( trunkRadius ),
	                                 random.Sample( crownBase ),
	                                 random.Sample( branchCount ),
	                                 random.Sample( branchLift ),
	                                 random.Sample( trunkBend ),
	                                 random.Sample( foliageScale ) };
	if ( pRig )
	{
		pRig->fHeight = params.fHeight;
	}
	return new CTreeGeometry( GrowSkeleton( params, nSeed ), pBound, pRig );
}
