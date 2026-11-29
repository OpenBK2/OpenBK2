#include "stdafx.h"

#include "3DLib/Transform.h"
#include "3Dmotor/DBScene.h"
#include "3Dmotor/GAnimation.hpp"
#include "ProceduralRock.h"
#include "ProceduralTree.h"
#include "SceneInternal.h"
#include "Stats_B2_M1/RPGStats.h"
#include "TreeFallingMutator.h"
#include "TreeWindMutator.h"
#include "VisObjDesc.h"

static CPtrFuncBase<NGScene::CObjectInfo> *
CreateProceduralGeometry( const NDb::SProceduralObjectRecipe *pRecipe, int nSeed, SBound *pBounds )
{
	if ( const auto *pRock = dynamic_cast<const NDb::SProceduralRockRecipe *>( pRecipe ) )
	{
		return CreateProceduralRock( pRock->vSize, pRock->fRoughness, static_cast<uint32_t>( nSeed ), pBounds );
	}
	if ( const auto *pTree = dynamic_cast<const NDb::SProceduralTreeRecipe *>( pRecipe ) )
	{
		return CreateProceduralTree( *pTree, static_cast<uint32_t>( nSeed ), pBounds );
	}
	return nullptr;
}

struct SProceduralVisObjDesc : public SStaticVisObjDesc
{
	OBJECT_NOCOPY_METHODS( SProceduralVisObjDesc );
	// Geometry is local to this placement. A save only needs the inputs to rebuild it.
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> pGeometry;
	SBound bounds = {};

public:
	CDBPtr<NDb::SProceduralObjectRecipe> pRecipe;
	CDBPtr<NDb::SModel> pIntactModel;
	int nSeed = 0;

	int operator&( IBinSaver &saver ) override
	{
		saver.Add( 1, static_cast<SStaticVisObjDesc *>( this ) );
		saver.Add( 2, &pRecipe );
		saver.Add( 3, &nSeed );
		saver.Add( 4, &pIntactModel );
		return 0;
	}

	CObjectBase *CreateStaticMesh( NGScene::IGameView *pView ) override
	{
		// Damage stages supply their own models. Repairs restore the original seeded shape.
		if ( pModel != pIntactModel || !pRecipe || pModel->materials.empty() || !pModel->materials.front() )
		{
			return SStaticVisObjDesc::CreateStaticMesh( pView );
		}
		if ( !pGeometry )
		{
			pGeometry = CreateProceduralGeometry( pRecipe, nSeed, &bounds );
		}
		if ( !pGeometry )
		{
			return SStaticVisObjDesc::CreateStaticMesh( pView );
		}
		return pView->CreateMesh( pView->MakeMeshInfo( pGeometry, pModel->materials.front() ), transform, bounds, 0 );
	}

	void GetVisualBounds( CVec3 *pCenter, CVec3 *pHalfSize ) const override
	{
		if ( pGeometry && pModel == pIntactModel )
		{
			*pCenter = bounds.s.ptCenter;
			*pHalfSize = bounds.ptHalfBox;
		}
		else
		{
			SStaticVisObjDesc::GetVisualBounds( pCenter, pHalfSize );
		}
	}
};

class CProceduralTreeBound : public CFuncBase<SBound>
{
	OBJECT_NOCOPY_METHODS( CProceduralTreeBound );
	SBound localBounds = {};
	CDGPtr<NAnimation::ISkeletonAnimator> pAnimator;

	CProceduralTreeBound() {}

	bool NeedUpdate() override
	{
		return pAnimator.Refresh();
	}

	void Recalc() override
	{
		// The local bounds include the full sweep of each leaf spray. The root tips that volume with the trunk.
		const auto &bones = pAnimator->GetValue().compositePose;
		if ( !bones.empty() )
		{
			TransformBound( &value, localBounds, bones.front() );
		}
		else
		{
			value = localBounds;
		}
	}

public:
	CProceduralTreeBound( const SBound &bounds, NAnimation::ISkeletonAnimator *pTreeAnimator )
		: localBounds( bounds )
		, pAnimator( pTreeAnimator )
	{
		value = bounds;
	}

	int operator&( IBinSaver &saver ) override
	{
		saver.Add( 1, &localBounds );
		saver.Add( 2, &pAnimator );
		return 0;
	}
};

struct SProceduralTreeVisObjDesc : public SAnimatedStaticVisObjDesc
{
	OBJECT_NOCOPY_METHODS( SProceduralTreeVisObjDesc );
	CObj<CPtrFuncBase<NGScene::CObjectInfo>> pGeometry;
	SBound bounds = {};
	SProceduralTreeRig rig;

	void PrepareGeneratedTree( CCSTime *pTimer )
	{
		if ( !pGeometry )
		{
			pGeometry = CreateProceduralTree( *pRecipe, static_cast<uint32_t>( nSeed ), &bounds, &rig );
		}
		if ( !pGeometry )
		{
			pAnimator = nullptr;
			return;
		}
		if ( NAnimation::MatchesProceduralSkeleton( pAnimator, rig.boneNames, rig.bindPositions ) )
		{
			return;
		}
		// Older saves kept the seasonal animator. Carry a fall already in progress onto the new rig.
		CObj<NAnimation::IAnimMutator> pMutator = pAnimator ? pAnimator->GetSpecialMutator() : nullptr;
		pAnimator = NAnimation::CreateProceduralSkeletonAnimator( rig.boneNames, rig.bindPositions, pTimer );
		if ( !pAnimator )
		{
			pGeometry = nullptr;
			return;
		}
		pAnimator->SetGlobalTransform( pTransform );
		if ( pMutator )
		{
			const int nTwigs = static_cast<int>( rig.boneNames.size() ) - 1;
			if ( auto *pFall = dynamic_cast<CTreeFallingMutator *>( pMutator.GetPtr() ) )
			{
				pFall->RebindProceduralTwigs( nTwigs, Vis2AI( rig.fHeight ) * 0.66f );
			}
			else if ( auto *pWind = dynamic_cast<CTreeWindMutator *>( pMutator.GetPtr() ) )
			{
				pWind->RebindProceduralTwigs( nTwigs );
			}
			pAnimator->SetSpecialMutator( pMutator );
		}
	}

public:
	CDBPtr<NDb::SProceduralTreeRecipe> pRecipe;
	CDBPtr<NDb::SModel> pIntactModel;
	int nSeed = 0;

	int operator&( IBinSaver &saver ) override
	{
		saver.Add( 1, static_cast<SAnimatedStaticVisObjDesc *>( this ) );
		saver.Add( 2, &pRecipe );
		saver.Add( 3, &pIntactModel );
		saver.Add( 4, &nSeed );
		return 0;
	}

	void ReCreateObject( NGScene::IGameView *pView, CSyncSrc<IVisObj> *pSyncSrc, CCSTime *pTimer, bool bShowBB ) override
	{
		if ( bHidden || !pModel )
		{
			return;
		}
		if ( pModel == pIntactModel )
		{
			if ( pRecipe && !pModel->materials.empty() && pModel->materials.front() )
			{
				PrepareGeneratedTree( pTimer );
			}
			else
			{
				pGeometry = nullptr;
				pAnimator = nullptr;
			}
		}
		if ( !pAnimator && pModel->pSkeleton )
		{
			pAnimator = NAnimation::CreateSkeletonAnimator( NAnimation::SSkeletonHandle( pModel->pSkeleton, 0 ), pTimer );
			if ( pAnimator )
			{
				pAnimator->SetGlobalTransform( pTransform );
			}
		}
		SAnimatedStaticVisObjDesc::ReCreateObject( pView, pSyncSrc, pTimer, bShowBB );
	}

	void ChangeModel( const NDb::SModel *pNewModel,
	                  CCSTime *pTimer,
	                  NGScene::IGameView *pView,
	                  CSyncSrc<IVisObj> *pSyncSrc,
	                  bool bShowBB ) override
	{
		ClearObject();
		if ( pModel != pNewModel && ( !pModel || !pNewModel || pModel == pIntactModel || pNewModel == pIntactModel ||
		                              pModel->pSkeleton != pNewModel->pSkeleton ) )
		{
			// A damage model can share the intact material template's skeleton, but has its own skin indices.
			attachedObjects.clear();
			pAnimator = nullptr;
		}
		pModel = pNewModel;
		ReCreateObject( pView, pSyncSrc, pTimer, bShowBB );
	}

	CObjectBase *CreateModelMesh( NGScene::IGameView *pView ) override
	{
		if ( pGeometry && pModel == pIntactModel )
		{
			pBounder = new CProceduralTreeBound( rig.animatedBounds, pAnimator );
			return pView->CreateMesh( pView->MakeMeshInfo( pGeometry, pModel->materials.front() ),
			                          pTransform.GetPtr(),
			                          pBounder.GetPtr(),
			                          NGScene::CMeshAnimStuff( nullptr, pAnimator ) );
		}
		return SAnimatedStaticVisObjDesc::CreateModelMesh( pView );
	}

	void GetAnimationInfo( std::vector<std::string> *pJoints, float *pHeight ) const
	{
		if ( pGeometry && pModel == pIntactModel )
		{
			if ( pJoints )
			{
				// Bone zero carries the wood. All remaining joints are generated foliage attachments.
				pJoints->assign( rig.boneNames.begin() + 1, rig.boneNames.end() );
			}
			if ( pHeight )
			{
				*pHeight = Vis2AI( rig.fHeight );
			}
		}
	}

	void GetVisualBounds( CVec3 *pCenter, CVec3 *pHalfSize ) const override
	{
		if ( pGeometry && pModel == pIntactModel )
		{
			*pCenter = bounds.s.ptCenter;
			*pHalfSize = bounds.ptHalfBox;
		}
		else
		{
			SModelVisObjDesc::GetVisualBounds( pCenter, pHalfSize );
		}
	}
};

int CScene::AddProceduralObject( int nID,
                                 const NDb::SModel *pModel,
                                 const NDb::SModel *pIntactModel,
                                 const NDb::SProceduralObjectRecipe *pRecipe,
                                 int nSeed,
                                 const CVec3 &vPos,
                                 const CQuat &qRot )
{
	if ( !pRecipe || !pModel || !pModel->pGeometry )
	{
		return -1;
	}
	const int nObjectID = GetID( nID );
	if ( CheckObjExist( nObjectID ) )
	{
		return nObjectID;
	}
	CPtr<SModelVisObjDesc> pDesc;
	const auto *pTree = dynamic_cast<const NDb::SProceduralTreeRecipe *>( pRecipe );
	if ( pTree )
	{
		CPtr<SProceduralTreeVisObjDesc> pTreeDesc = new SProceduralTreeVisObjDesc();
		pTreeDesc->pRecipe = pTree;
		pTreeDesc->pIntactModel = pIntactModel;
		pTreeDesc->nSeed = nSeed;
		pTreeDesc->pTransform = new CCSFBTransform;
		pDesc = pTreeDesc;
	}
	else
	{
		CPtr<SProceduralVisObjDesc> pStaticDesc = new SProceduralVisObjDesc();
		pStaticDesc->pRecipe = pRecipe;
		pStaticDesc->pIntactModel = pIntactModel;
		pStaticDesc->nSeed = nSeed;
		pDesc = pStaticDesc;
	}
	pDesc->nID = nObjectID;
	pDesc->pModel = pModel;
	CVec3 vVisPos;
	AI2Vis( &vVisPos, vPos );
	auto *pView = data[eScene]->GetGScene();
	pDesc->UpdatePlacement( pView, vVisPos, qRot, CVec3( 1, 1, 1 ) );
	pDesc->ReCreateObject(
			pView, data[eScene]->pSyncSrc, data[eScene]->pGameTimer, data[eScene]->showModes[SCENE_SHOW_BBOXES] );
	if ( !pDesc->pObj )
	{
		return -1;
	}
	data[eScene]->visObjects[nObjectID] = pDesc;
	return nObjectID;
}

void CScene::GetProceduralTreeAnimationInfo( int nID, std::vector<std::string> *pJoints, float *pHeight ) const
{
	const auto &objects = data[eScene]->visObjects;
	const auto it = objects.find( nID );
	if ( it != objects.end() )
	{
		if ( const auto *pTree = dynamic_cast<const SProceduralTreeVisObjDesc *>( it->second.GetPtr() ) )
		{
			pTree->GetAnimationInfo( pJoints, pHeight );
		}
	}
}

REGISTER_SAVELOAD_CLASS( SCENEB2, 0x10141BC6, SProceduralVisObjDesc );
REGISTER_SAVELOAD_CLASS( SCENEB2, 0x10141BC7, SProceduralTreeVisObjDesc );
REGISTER_SAVELOAD_CLASS( SCENEB2, 0x10141BC8, CProceduralTreeBound );
