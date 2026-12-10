#include "stdafx.h"

#include "EditorScene.h"
#include "MapEditorLib/Tools_Geometry.h"
#include "Misc/2Darray.h"
#include "SceneB2/Camera.h"
#include "SceneB2/TerraGen.h"
#include "Stats_B2_M1/IconsSet.h"
#include "Stats_B2_M1/Vis2AI.h"
#include "Tools_SceneGeometry.h"

#include <zconf.h>

float GetDistanceTo3DLine( const CVec3 &rvPoint, CVec2 &rvScreenPos )
{
	CVec3 vOrigin = VNULL3;
	CVec3 vDirection = VNULL3;
	Camera()->GetProjectiveRay( &vOrigin, &vDirection, rvScreenPos );
	Vis2AI( &vOrigin );
	//Vis2AI( &vDirection );
	return GetDistanceTo3DLine( rvPoint, vOrigin, vDirection );
}

void Get2DPosOnMapHeights( CVec3 *pvPos, const CVec2 &rvScreenPos, bool bClampToMap )
{
	if ( !pvPos )
	{
		return;
	}
	*pvPos = VNULL3;
	IEditorScene *pScene = EditorScene();
	if ( !pScene || !pScene->DoesTerraManagerExist() )
	{
		return;
	}

	CVec3 vNear, vFar;
	Camera()->GetProjectiveRayPoints( &vNear, &vFar, rvScreenPos );
	Vis2AI( &vNear );
	Vis2AI( &vFar );
	// The editor ray follows the border height beyond the map. Its XY is still valid for
	// a terrain control point when the intersection is reported as outside.
	pScene->GetIntersectionWithTerrainForEditor( pvPos, vNear, vFar );
	pvPos->z = 0.0f;
	if ( bClampToMap )
	{
		const ITerraManager *pTerrain = pScene->GetTerraManager();
		const float fTileSize = AI_TILES_IN_VIS_TILE * AI_TILE_SIZE;
		pvPos->x = Clamp( pvPos->x, 0.0f, pTerrain->GetTilesCountX() * fTileSize );
		pvPos->y = Clamp( pvPos->y, 0.0f, pTerrain->GetTilesCountY() * fTileSize );
	}
}

void Get3DPosOnMapHeights( CVec3 *pvPos, const CVec2 &rvScreenPos )
{
	Get2DPosOnMapHeights( pvPos, rvScreenPos );
	UpdateTerrainHeight( pvPos );
}

float GetTerrainHeight( float x, float y )
{
	return EditorScene()->GetZ( x, y );
}

void UpdateTerrainHeight( CVec3 *pvPos )
{
	EditorScene()->UpdateZ( pvPos );
}

//
//		CAMERA UTILS
//

void GetCameraPosition( CVec3 *pvCamAnchor )
{
	*pvCamAnchor = Camera()->GetAnchor();
}

void SetCameraPosition( const CVec3 &rvCamAnchor )
{
	CObj<ICamera> pCamera = Camera();
	CVec3 vCamNewPos = rvCamAnchor;
	AI2Vis( &vCamNewPos );
	pCamera->SetAnchor( vCamNewPos );
}

// basement storage
