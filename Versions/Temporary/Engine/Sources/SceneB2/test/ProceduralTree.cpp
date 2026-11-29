#include "SceneB2/stdafx.h"

#include "3DLib/Bound.h"
#include "3DLib/GGeometry.h"
#include "SceneB2/ProceduralTree.h"
#include "Stats_B2_M1/RPGStats.h"
#include "System/Dg.h"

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
