#include "stdafx.h"

#include "3DLib/Transform.h"
#include "3Dmotor/DBScene.h"
#include "ProceduralRock.h"
#include "ProceduralTree.h"
#include "SceneInternal.h"
#include "Stats_B2_M1/RPGStats.h"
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
		// The whole tree follows the root, including when a vehicle tips the crown onto the ground.
		const auto &bones = pAnimator->GetValue().compositePose;
		if ( !bones.empty() )
		{
			TransformBound( &value, localBounds, bones.front() );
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

	CObjectBase *CreateModelMesh( NGScene::IGameView *pView ) override
	{
		if ( pModel == pIntactModel && pRecipe && !pModel->materials.empty() && pModel->materials.front() )
		{
			if ( !pGeometry )
			{
				pGeometry = CreateProceduralTree( *pRecipe, static_cast<uint32_t>( nSeed ), &bounds );
			}
			if ( pGeometry )
			{
				// Keep the stock root animator for wind and falling, and the seasonal material for both bark and leaves.
				pBounder = new CProceduralTreeBound( bounds, pAnimator );
				return pView->CreateMesh( pView->MakeMeshInfo( pGeometry, pModel->materials.front() ),
				                          pTransform.GetPtr(),
				                          pBounder.GetPtr(),
				                          NGScene::CMeshAnimStuff( pModel, pAnimator ) );
			}
		}
		return SAnimatedStaticVisObjDesc::CreateModelMesh( pView );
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
	if ( pTree && pModel->pSkeleton )
	{
		CPtr<SProceduralTreeVisObjDesc> pTreeDesc = new SProceduralTreeVisObjDesc();
		pTreeDesc->pRecipe = pTree;
		pTreeDesc->pIntactModel = pIntactModel;
		pTreeDesc->nSeed = nSeed;
		pTreeDesc->pAnimator = NAnimation::CreateSkeletonAnimator( NAnimation::SSkeletonHandle( pModel->pSkeleton, 0 ),
		                                                           data[eScene]->pGameTimer );
		if ( !pTreeDesc->pAnimator )
		{
			return -1;
		}
		pTreeDesc->pTransform = new CCSFBTransform;
		pTreeDesc->pAnimator->SetGlobalTransform( pTreeDesc->pTransform );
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

REGISTER_SAVELOAD_CLASS( SCENEB2, 0x10141BC6, SProceduralVisObjDesc );
REGISTER_SAVELOAD_CLASS( SCENEB2, 0x10141BC7, SProceduralTreeVisObjDesc );
REGISTER_SAVELOAD_CLASS( SCENEB2, 0x10141BC8, CProceduralTreeBound );
