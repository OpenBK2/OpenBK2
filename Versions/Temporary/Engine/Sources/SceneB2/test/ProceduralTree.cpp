#include "SceneB2/stdafx.h"

#include "3DLib/Bound.h"
#include "3DLib/GGeometry.h"
#include "3Dmotor/GAnimation.hpp"
#include "SceneB2/ProceduralTree.h"
#include "Stats_B2_M1/RPGStats.h"
#include "System/Dg.h"

#include <algorithm>
#include <array>
#include <limits>

#include <gtest/gtest.h>

TEST( ProceduralTree, SeedAndRecipeChooseTheShape )
{
	CObj<NDb::SProceduralTreeRecipe> pRecipe = new NDb::SProceduralTreeRecipe;
	auto &recipe = *pRecipe;
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> first = CreateProceduralTree( recipe, 17, nullptr );
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> other = CreateProceduralTree( recipe, 31, nullptr );
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> repeated = CreateProceduralTree( recipe, 17, nullptr );
	ASSERT_TRUE( first && other && repeated );
	const auto &mesh = *first->GetValue();
	EXPECT_EQ( mesh.GetPositions(), repeated->GetValue()->GetPositions() );
	EXPECT_NE( mesh.GetPositions(), other->GetValue()->GetPositions() );

	// Changing the random draw order would silently regrow trees on previously saved maps.
	const CVec3 firstTwig( -1.7801133f, 3.2153504f, 6.949485f );
	EXPECT_TRUE( std::any_of( mesh.GetPositions().begin(),
	                          mesh.GetPositions().end(),
	                          [&]( const CVec3 &p ) { return fabs2( p - firstTwig ) < 1e-8f; } ) );

	recipe.nBranchCount += 3;
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> bushier = CreateProceduralTree( recipe, 17, nullptr );
	ASSERT_TRUE( bushier );
	EXPECT_GT( bushier->GetValue()->GetGeometry().size(), mesh.GetGeometry().size() );
}

TEST( ProceduralTree, FixedRangesReproduceLegacyTrees )
{
	CObj<NDb::SProceduralTreeRecipe> legacy = new NDb::SProceduralTreeRecipe;
	CObj<NDb::SProceduralTreeRecipe> ranged = new NDb::SProceduralTreeRecipe;
	ranged->fHeightMin = ranged->fHeightMax = legacy->fHeight = 18.0f;
	ranged->fCrownRadiusMin = ranged->fCrownRadiusMax = legacy->fCrownRadius = 4.0f;
	ranged->fTrunkRadiusMin = ranged->fTrunkRadiusMax = legacy->fTrunkRadius = 0.3f;
	ranged->fCrownBaseMin = ranged->fCrownBaseMax = legacy->fCrownBase = 0.5f;
	ranged->nBranchCountMin = ranged->nBranchCountMax = legacy->nBranchCount = 9;
	ranged->fBranchLiftMin = ranged->fBranchLiftMax = legacy->fBranchLift = 0.8f;
	ranged->fTrunkBendMin = ranged->fTrunkBendMax = legacy->fTrunkBend = 0.04f;
	ranged->fFoliageScaleMin = ranged->fFoliageScaleMax = legacy->fFoliageScale = 1.2f;
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> oldTree = CreateProceduralTree( *legacy, 0, nullptr );
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> newTree = CreateProceduralTree( *ranged, 0, nullptr );
	ASSERT_TRUE( oldTree && newTree );
	EXPECT_EQ( oldTree->GetValue()->GetPositions(), newTree->GetValue()->GetPositions() );
}

TEST( ProceduralTree, OmittedEndpointsUseTheirLegacyScalar )
{
	CObj<NDb::SProceduralTreeRecipe> mixed = new NDb::SProceduralTreeRecipe;
	CObj<NDb::SProceduralTreeRecipe> explicitRange = new NDb::SProceduralTreeRecipe;
	mixed->fHeight = explicitRange->fHeightMin = 10.0f;
	mixed->fHeightMax = explicitRange->fHeightMax = 21.0f;
	mixed->nBranchCountMin = explicitRange->nBranchCountMin = 5;
	mixed->nBranchCount = explicitRange->nBranchCountMax = 20;
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> first = CreateProceduralTree( *mixed, 7, nullptr );
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> second = CreateProceduralTree( *explicitRange, 7, nullptr );
	ASSERT_TRUE( first && second );
	EXPECT_EQ( first->GetValue()->GetPositions(), second->GetValue()->GetPositions() );
}

TEST( ProceduralTree, TopologyBoundsAndRootWeightsMatchTheRenderedTree )
{
	CObj<NDb::SProceduralTreeRecipe> pRecipe = new NDb::SProceduralTreeRecipe;
	auto &recipe = *pRecipe;
	for ( int nBranches : { 4, 12, 24 } )
	{
		recipe.nBranchCount = nBranches;
		for ( uint32_t seed : { 0u, 42u, UINT32_MAX } )
		{
			SBound bound;
			CObj<CPtrFuncBase<NGScene::CObjectInfo>> tree = CreateProceduralTree( recipe, seed, &bound );
			ASSERT_TRUE( tree );
			const auto &mesh = *tree->GetValue();
			const auto &points = mesh.GetPositions();
			SBoundCalcer calcer;
			calcer.LookSet( points, SGetSelf<CVec3>() );
			SBound expected;
			calcer.Make( &expected );
			EXPECT_EQ( bound.s.ptCenter, expected.s.ptCenter );
			EXPECT_EQ( bound.ptHalfBox, expected.ptHalfBox );
			EXPECT_EQ( mesh.GetRigidBone(), 0 );
			EXPECT_EQ( calcer.ptMin.z, 0.0f );
			EXPECT_GE( calcer.ptMax.z, recipe.fHeight );

			std::vector<STriangle> triangles;
			mesh.GetPosTriangles( &triangles );
			ASSERT_FALSE( triangles.empty() );
			EXPECT_LT( triangles.size(), 1800u );
			for ( const STriangle &tri : triangles )
			{
				ASSERT_LT( tri.i1, points.size() );
				ASSERT_LT( tri.i2, points.size() );
				ASSERT_LT( tri.i3, points.size() );
				ASSERT_GT( fabs2( ( points[tri.i2] - points[tri.i1] ) ^ ( points[tri.i3] - points[tri.i1] ) ), 0.0f );
			}
			for ( const auto &vertex : mesh.verts )
			{
				EXPECT_GE( vertex.tex.nU, 0 );
				EXPECT_GE( vertex.tex.nV, 0 );
				EXPECT_LE( vertex.tex.nU, NGScene::N_VERTEX_TEX_SIZE );
				EXPECT_LE( vertex.tex.nV, NGScene::N_VERTEX_TEX_SIZE );
			}
		}
	}
}

TEST( ProceduralTree, HeightVariesWithinTheAuthoredRangeAndRepeatsPerSeed )
{
	CObj<NDb::SProceduralTreeRecipe> recipe = new NDb::SProceduralTreeRecipe;
	recipe->fHeightMin = 8.0f;
	recipe->fHeightMax = 20.0f;
	recipe->fTrunkBendMin = 0.0f;
	recipe->fTrunkBendMax = 0.0f;
	float shortest = recipe->fHeightMax;
	float tallest = recipe->fHeightMin;
	for ( uint32_t seed = 0; seed < 16; ++seed )
	{
		SCOPED_TRACE( seed );
		CObj<CPtrFuncBase<NGScene::CObjectInfo>> tree = CreateProceduralTree( *recipe, seed, nullptr );
		ASSERT_TRUE( tree );
		const auto &positions = tree->GetValue()->GetPositions();
		// With a straight trunk the top spray attaches directly above the origin.
		// Its leaves can extend above that point, so the bounding box can be taller.
		float tip = 0.0f;
		for ( const CVec3 &p : positions )
		{
			if ( p.x == 0.0f && p.y == 0.0f )
			{
				tip = (std::max)( tip, p.z );
			}
		}
		EXPECT_GE( tip, recipe->fHeightMin );
		EXPECT_LE( tip, recipe->fHeightMax );
		if ( seed == 7 )
		{
			// A change to the parameter stream would change tree heights on saved maps.
			EXPECT_NEAR( tip, 14.205907f, 0.00001f );
		}
		shortest = (std::min)( shortest, tip );
		tallest = (std::max)( tallest, tip );
		CObj<CPtrFuncBase<NGScene::CObjectInfo>> repeated = CreateProceduralTree( *recipe, seed, nullptr );
		ASSERT_TRUE( repeated );
		EXPECT_EQ( positions, repeated->GetValue()->GetPositions() );
	}
	EXPECT_GT( tallest, shortest );
}

TEST( ProceduralTree, FoliageBonesAndBoundsMatchTheGeneratedSprays )
{
	CObj<NDb::SProceduralTreeRecipe> recipe = new NDb::SProceduralTreeRecipe;
	recipe->nBranchCount = 24;
	recipe->fHeightMin = 8.0f;
	recipe->fHeightMax = 20.0f;
	for ( uint32_t seed : { 0u, 7u, UINT32_MAX } )
	{
		SCOPED_TRACE( seed );
		SProceduralTreeRig rig;
		CObj<CPtrFuncBase<NGScene::CObjectInfo>> tree = CreateProceduralTree( *recipe, seed, nullptr, &rig );
		ASSERT_TRUE( tree );
		ASSERT_EQ( rig.bindPositions.size(), 50u );
		ASSERT_EQ( rig.boneNames.size(), rig.bindPositions.size() );
		EXPECT_EQ( rig.boneNames.front(), "Root" );
		EXPECT_EQ( rig.bindPositions.front(), VNULL3 );
		EXPECT_EQ( rig.boneNames[1], "Twig01" );
		EXPECT_EQ( rig.boneNames.back(), "Twig49" );
		EXPECT_EQ( rig.fHeight, rig.bindPositions.back().z );
		const auto &mesh = *tree->GetValue();
		ASSERT_EQ( mesh.GetWeights().size(), mesh.GetPositions().size() );
		std::vector<int> vertices( rig.bindPositions.size() );
		std::vector<int> hubs( vertices.size() );
		for ( size_t i = 0; i < mesh.GetPositions().size(); ++i )
		{
			const CVec3 &point = mesh.GetPositions()[i];
			const auto &weight = mesh.GetWeights()[i];
			const size_t bone = weight.cBoneIndices[0];
			ASSERT_LT( bone, vertices.size() );
			++vertices[bone];
			EXPECT_EQ( weight.fWeights[0], 1.0f );
			const CVec3 &pivot = bone == 0 ? point : rig.bindPositions[bone];
			if ( bone != 0 && pivot == point )
			{
				++hubs[bone];
			}
			// A leaf corner can reach this far along any axis while its twig rotates.
			const float radius = fabs( point - pivot );
			const CVec3 d = rig.animatedBounds.s.ptCenter - pivot;
			EXPECT_LE( std::abs( d.x ) + radius, rig.animatedBounds.ptHalfBox.x + 0.00001f );
			EXPECT_LE( std::abs( d.y ) + radius, rig.animatedBounds.ptHalfBox.y + 0.00001f );
			EXPECT_LE( std::abs( d.z ) + radius, rig.animatedBounds.ptHalfBox.z + 0.00001f );
		}
		EXPECT_GT( vertices[0], 5 );
		for ( size_t i = 1; i < vertices.size(); ++i )
		{
			EXPECT_EQ( vertices[i], 5 );
			EXPECT_EQ( hubs[i], 1 );
		}
	}
}

namespace
{
DEFINE_DG_CONSTANT_NODE( CTestTreeTime, STime );
} // namespace

TEST( ProceduralTree, EachTwigRotatesIndependentlyWhileItsAttachmentFollowsTheFallingTrunk )
{
	CObj<NDb::SProceduralTreeRecipe> recipe = new NDb::SProceduralTreeRecipe;
	SProceduralTreeRig rig;
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> tree = CreateProceduralTree( *recipe, 42, nullptr, &rig );
	ASSERT_TRUE( tree );
	ASSERT_GT( rig.boneNames.size(), 9u );
	CObj<CTestTreeTime> time = new CTestTreeTime( 0 );
	CDGPtr<NAnimation::ISkeletonAnimator> animator =
			NAnimation::CreateProceduralSkeletonAnimator( rig.boneNames, rig.bindPositions, time );
	ASSERT_TRUE( animator );
	auto *bones = dynamic_cast<NAnimation::IGetBone *>( animator.GetPtr() );
	ASSERT_NE( bones, nullptr );
	animator.Refresh();
	SHMatrix identity;
	Identity( &identity );
	EXPECT_EQ( animator->GetValue().compositePose, std::vector<SHMatrix>( rig.boneNames.size(), identity ) );
	for ( size_t i = 0; i < rig.boneNames.size(); ++i )
	{
		CVec3 position;
		EXPECT_EQ( bones->GetBoneIndex( rig.boneNames[i].c_str() ), static_cast<int>( i ) );
		ASSERT_TRUE( animator->GetBonePosition( rig.boneNames[i].c_str(), &position ) );
		EXPECT_EQ( position, rig.bindPositions[i] );
	}
	// A twig beyond the stock tree's eight joints must rotate independently of the first eight.
	animator->SetBoneMutator( "Root", 0, { { 100, CQuat( FP_PI * 0.5f, V3_AXIS_X ) } } );
	animator->SetBoneMutator( "Twig09", 0, { { 100, CQuat( FP_PI * 0.5f, V3_AXIS_Z ) } } );
	time->Set( 100 );
	MarkNewDGFrame();
	animator.Refresh();
	const auto &palette = animator->GetValue().compositePose;
	ASSERT_EQ( palette.size(), rig.bindPositions.size() );
	CVec3 tip;
	palette[0].RotateHVector( &tip, rig.bindPositions.back() );
	EXPECT_GT( fabs( tip - rig.bindPositions.back() ), rig.fHeight * 0.5f );
	for ( size_t i = 1; i < palette.size(); ++i )
	{
		const CVec3 &pivot = rig.bindPositions[i];
		CVec3 fixed, attached, rigidCorner, animatedCorner;
		palette[0].RotateHVector( &fixed, pivot );
		palette[i].RotateHVector( &attached, pivot );
		EXPECT_LT( fabs( fixed - attached ), 0.0001f );
		palette[0].RotateHVector( &rigidCorner, pivot + V3_AXIS_X );
		palette[i].RotateHVector( &animatedCorner, pivot + V3_AXIS_X );
		if ( i == 9 )
		{
			EXPECT_GT( fabs( animatedCorner - rigidCorner ), 1.0f );
		}
		else
		{
			EXPECT_LT( fabs( animatedCorner - rigidCorner ), 0.0001f );
		}
	}
}

TEST( ProceduralTree, BranchCountRangeIncludesBothEnds )
{
	CObj<NDb::SProceduralTreeRecipe> recipe = new NDb::SProceduralTreeRecipe;
	CObj<NDb::SProceduralTreeRecipe> fixed = new NDb::SProceduralTreeRecipe;
	recipe->nBranchCountMin = 4;
	recipe->nBranchCountMax = 5;
	bool sawFour = false;
	bool sawFive = false;
	for ( uint32_t seed = 0; seed < 16; ++seed )
	{
		SCOPED_TRACE( seed );
		SProceduralTreeRig rig;
		CObj<CPtrFuncBase<NGScene::CObjectInfo>> tree = CreateProceduralTree( *recipe, seed, nullptr, &rig );
		ASSERT_TRUE( tree );
		SProceduralTreeRig fourRig, fiveRig;
		fixed->nBranchCountMin = fixed->nBranchCountMax = 4;
		CObj<CPtrFuncBase<NGScene::CObjectInfo>> four = CreateProceduralTree( *fixed, seed, nullptr, &fourRig );
		fixed->nBranchCountMin = fixed->nBranchCountMax = 5;
		CObj<CPtrFuncBase<NGScene::CObjectInfo>> five = CreateProceduralTree( *fixed, seed, nullptr, &fiveRig );
		ASSERT_TRUE( four && five );
		const auto &positions = tree->GetValue()->GetPositions();
		const bool hasFour = positions == four->GetValue()->GetPositions();
		const bool hasFive = positions == five->GetValue()->GetPositions();
		EXPECT_NE( hasFour, hasFive );
		EXPECT_EQ( rig.boneNames.size(), hasFour ? 10u : 12u );
		EXPECT_EQ( rig.boneNames, hasFour ? fourRig.boneNames : fiveRig.boneNames );
		EXPECT_EQ( rig.bindPositions, hasFour ? fourRig.bindPositions : fiveRig.bindPositions );
		sawFour |= hasFour;
		sawFive |= hasFive;
	}
	EXPECT_TRUE( sawFour && sawFive );
}

TEST( ProceduralTree, RejectsInvalidRecipe )
{
	CObj<NDb::SProceduralTreeRecipe> pRecipe = new NDb::SProceduralTreeRecipe;
	auto &recipe = *pRecipe;
	recipe.nBranchCount = 1000000;
	EXPECT_EQ( CreateProceduralTree( recipe, 0, nullptr ), nullptr );
	recipe.nBranchCount = 12;
	recipe.fCrownBase = 1.0f;
	EXPECT_EQ( CreateProceduralTree( recipe, 0, nullptr ), nullptr );
	recipe.fCrownBase = 0.3f;
	recipe.fFoliageScale = std::numeric_limits<float>::quiet_NaN();
	EXPECT_EQ( CreateProceduralTree( recipe, 0, nullptr ), nullptr );
	recipe.fFoliageScale = 1.0f;
	recipe.fTrunkRadius = std::numeric_limits<float>::denorm_min();
	EXPECT_EQ( CreateProceduralTree( recipe, 0, nullptr ), nullptr );
}

TEST( ProceduralTree, RejectsInvalidEndpointsBeforeSampling )
{
	CObj<NDb::SProceduralTreeRecipe> recipe = new NDb::SProceduralTreeRecipe;
	recipe->fHeightMin = 20.0f;
	recipe->fHeightMax = 10.0f;
	EXPECT_EQ( CreateProceduralTree( *recipe, 42, nullptr ), nullptr );
	recipe->fHeightMin = 8.0f;
	recipe->fHeightMax = std::numeric_limits<float>::quiet_NaN();
	EXPECT_EQ( CreateProceduralTree( *recipe, 42, nullptr ), nullptr );
	recipe->fHeightMax = 20.0f;
	recipe->fTrunkBendMin = -0.1f;
	EXPECT_EQ( CreateProceduralTree( *recipe, 42, nullptr ), nullptr );
	recipe->fTrunkBendMin = 0.0f;
	// Some individual samples fit, but the widest trunk would exceed a fifth of the shortest tree's height.
	recipe->fTrunkRadiusMax = 2.0f;
	EXPECT_EQ( CreateProceduralTree( *recipe, 42, nullptr ), nullptr );
}

TEST( ProceduralTree, UsesTheAuthoredBarkRootAndLeafIslands )
{
	CObj<NDb::SProceduralTreeRecipe> recipe = new NDb::SProceduralTreeRecipe;
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> tree = CreateProceduralTree( *recipe, 7u, nullptr );
	ASSERT_TRUE( tree );
	// Half-texel tolerance covers the engine's quantized UV representation.
	const std::array<std::array<int, 4>, 6> islands = { { { 84, 115, 116, 124 },
	                                                      { 111, 51, 123, 91 },
	                                                      { 68, 68, 104, 102 },
	                                                      { 1, 15, 46, 60 },
	                                                      { 49, 1, 109, 61 },
	                                                      { 0, 62, 66, 128 } } };
	std::array<int, islands.size()> uses = {};
	for ( const auto &vertex : tree->GetValue()->verts )
	{
		const float u = 128.0f * vertex.tex.nU / NGScene::N_VERTEX_TEX_SIZE;
		const float v = 128.0f * vertex.tex.nV / NGScene::N_VERTEX_TEX_SIZE;
		const auto it = std::find_if( islands.begin(),
		                              islands.end(),
		                              [&]( const auto &r ) { return u >= r[0] && u <= r[2] && v >= r[1] && v <= r[3]; } );
		ASSERT_NE( it, islands.end() );
		++uses[it - islands.begin()];
	}
	for ( int count : uses )
	{
		EXPECT_GT( count, 0 );
	}
}

TEST( ProceduralTree, TrunkBarkRepeatsAtTheSameScaleOnTallTrees )
{
	CObj<NDb::SProceduralTreeRecipe> recipe = new NDb::SProceduralTreeRecipe;
	constexpr float unitsPerTexel = NGScene::N_VERTEX_TEX_SIZE / 128.0f;
	// The stock strip is 30 texels along the grain, tiled every three scene units.
	constexpr float texelsPerUnit = 30.0f / 3.0f;
	for ( float height : { recipe->fHeight, 15.0f, 256.0f } )
	{
		SCOPED_TRACE( height );
		recipe->fHeight = height;
		CObj<CPtrFuncBase<NGScene::CObjectInfo>> tree = CreateProceduralTree( *recipe, 42, nullptr );
		ASSERT_TRUE( tree );
		const auto &mesh = *tree->GetValue();
		const auto z = [&]( int i ) { return mesh.positions[mesh.posIndices[i]].z; };
		bool grainRises = false;
		bool grainFalls = false;
		for ( const STriangle &tri : mesh.GetGeometry() )
		{
			const auto &tex = mesh.verts[tri.i1].tex;
			if ( tex.nU < 70 * unitsPerTexel || tex.nV < 106 * unitsPerTexel )
			{
				continue;
			}
			const std::array<int, 3> corners = { tri.i1, tri.i2, tri.i3 };
			const auto [bottom, top] =
					std::minmax_element( corners.begin(), corners.end(), [&]( int a, int b ) { return z( a ) < z( b ); } );
			const float dz = z( *top ) - z( *bottom );
			const float du = ( mesh.verts[*top].tex.nU - mesh.verts[*bottom].tex.nU ) / unitsPerTexel;
			ASSERT_GT( dz, 0.0f );
			// A triangle that interpolates across a mirrored fold stretches the grain there.
			EXPECT_NEAR( std::abs( du ), texelsPerUnit * dz, 0.125f );
			const auto [left, right] = std::minmax( { tex.nV, mesh.verts[tri.i2].tex.nV, mesh.verts[tri.i3].tex.nV } );
			EXPECT_NEAR( ( right - left ) / unitsPerTexel, 7.5f, 0.125f );
			grainRises |= du > 0.0f;
			grainFalls |= du < 0.0f;
		}
		EXPECT_TRUE( grainRises && grainFalls );
	}
}
