#include "stdafx.h"

#include "AIGeneralState.h"
#include "CameraPositionState.h"
#include "CliffFill.h"
#include "EditorMethods.h"
#include "EditorScene.h"
#include "FieldState.h"
#include "HeightStateV3.h"
#include "libdb/EditorDb.h"
#include "libdb/ResourceManager.h"
#include "MapEditorLib/CommandHandlerDefines.h"
#include "MapEditorLib/CommonEditorMethods.h"
#include "MapEditorLib/Interface_Logger.h"
#include "MapEditorLib/Interface_Progress.h"
#include "MapEditorLib/ObjectController.h"
#include "MapEditorLib/PaletteList.h"
#include "MapEditorLib/ResourceDefines.h"
#include "MapEditorLib/StringManager.h"
#include "MapInfoInterface.h"
#include "MapInfoState.h"
#include "MapObjectMultiState.h"
#include "port/wordpack.h"
#include "ReinfPointsState.h"
#include "SceneB2/Scene.h"
#include "ScriptAreaState.h"
#include "ScriptCameraState.h"
#include "ScriptPathPointsState.h"
#include "SimpleObjectInfoData.h"
#include "Stats_B2_M1/Vis2AI.h"
#include "UnitStartCmdState.h"
#include "VSOMultiState.h"

#include <algorithm>
#include <vector>

#include <fmt/format.h>

const unsigned CMapInfoState::INPUT_STATE_LABEL_ID[IS_COUNT] = {
	IDS_IS_TERRAIN_LABEL,
	IDS_IS_OBJECT_LABEL,
	IDS_IS_GAMEPLAY_LABEL,
	IDS_IS_SCRIPT_LABEL,
};

const unsigned CMapInfoState::TERRAIN_INPUT_SUSBSTATE_LABEL_ID[TERRAIN_ISS_COUNT] = {
	IDS_TERRAIN_ISS_HEIGHT_V3_LABEL,
	IDS_TERRAIN_ISS_FIELD_LABEL,
};

const unsigned CMapInfoState::OBJECT_INPUT_SUSBSTATE_LABEL_ID[OBJECT_ISS_COUNT] = {
	IDS_OBJECT_ISS_MAP_OBJECT_LABEL,
	IDS_OBJECT_ISS_VSO_LABEL,
};

const unsigned CMapInfoState::GAMEPLAY_INPUT_SUSBSTATE_LABEL_ID[GAMEPLAY_ISS_COUNT] = {
	IDS_GP_ISS_REINF_POINTS_LABEL,
	IDS_GP_ISS_START_CAMERA_LABEL,
	IDS_GP_ISS_AIGENERAL_LABEL,
	IDS_GP_ISS_UNIT_START_CMD_LABEL };

const unsigned CMapInfoState::SCRIPT_INPUT_SUSBSTATE_LABEL_ID[SCRIPT_ISS_COUNT] = {
	IDS_SCRIPT_ISS_SCRIPT_AREAS_LABEL, IDS_SCRIPT_ISS_SCRIPT_MOVIES_LABEL };

//const unsigned CMapInfoState::MOV_EDITOR_INPUT_SUSBSTATE_LABEL_ID[MOV_EDITOR_ISS_COUNT] =
//{
//	IDS_MOV_EDITOR_ISS_EDITOR_LABEL
//};

const unsigned CMapInfoState::DEFAULT_INPUT_STATE = IS_OBJECT;

const unsigned CMapInfoState::INPUT_SUBSTATE_COUNT[IS_COUNT] = {
	TERRAIN_ISS_COUNT,
	OBJECT_ISS_COUNT,
	GAMEPLAY_ISS_COUNT,
	SCRIPT_ISS_COUNT,
};

const unsigned CMapInfoState::DEFAULT_INPUT_SUBSTATE[IS_COUNT] = {
	TERRAIN_ISS_HEIGHT_V3,
	OBJECT_ISS_MAP_OBJECT,
	GAMEPLAY_ISS_START_CAMERA,
	SCRIPT_ISS_SCRIPT_AREAS,
};

CMapInfoState::CMapInfoState( CMapInfoEditor *_pMapInfoEditor )
	: pMapInfoEditor( _pMapInfoEditor )
{
	int nStateIndex = INVALID_INPUT_STATE_INDEX;

	// IS_TERRAIN
	//
	{
		CMultiInputState *pMultiInputState = new CMultiInputState();
		nStateIndex = AddInputState( pMultiInputState );
		NI_ASSERT( nStateIndex == IS_TERRAIN,
		           fmt::format( "CMapInfoState(): Wrong state number IS_TERRAIN: {} ({})",
		                        nStateIndex,
		                        static_cast<int>( IS_TERRAIN ) ) );
		// TERRAIN_ISS_HEIGHT_V3
		{
			CHeightStateV3 *pHeightStateV3 = new CHeightStateV3( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pHeightStateV3 );
			NI_ASSERT( nStateIndex == TERRAIN_ISS_HEIGHT_V3,
			           fmt::format( "CMapInfoMainState(): Wrong state number TERRAIN_ISS_HEIGHT_V3: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( TERRAIN_ISS_HEIGHT_V3 ) ) );
		}
		// TERRAIN_ISS_FIELD
		{
			CFieldState *pFieldState = new CFieldState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pFieldState );
			NI_ASSERT( nStateIndex == TERRAIN_ISS_FIELD,
			           fmt::format( "CMapInfoMainState(): Wrong state number TERRAIN_ISS_FIELD: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( TERRAIN_ISS_FIELD ) ) );
		}
	}

	// IS_OBJECT
	//
	{
		CMultiInputState *pMultiInputState = new CMultiInputState();
		nStateIndex = AddInputState( pMultiInputState );
		NI_ASSERT( nStateIndex == IS_OBJECT,
		           fmt::format( "CMapInfoState(): Wrong state number IS_OBJECT: {} ({})",
		                        nStateIndex,
		                        static_cast<int>( IS_OBJECT ) ) );
		// OBJECT_ISS_MAP_OBJECT
		{
			CMapObjectMultiState *pMapObjectMultiState = new CMapObjectMultiState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pMapObjectMultiState );
			NI_ASSERT( nStateIndex == OBJECT_ISS_MAP_OBJECT,
			           fmt::format( "CMapInfoMainState(): Wrong state number OBJECT_ISS_MAP_OBJECT: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( OBJECT_ISS_MAP_OBJECT ) ) );
		}
		// OBJECT_ISS_VSO
		{
			CVSOMultiState *pVSOMultiState = new CVSOMultiState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pVSOMultiState );
			NI_ASSERT( nStateIndex == OBJECT_ISS_VSO,
			           fmt::format( "CMapInfoMainState(): Wrong state number OBJECT_ISS_VSO: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( OBJECT_ISS_VSO ) ) );
		}
	}

	// IS_GAMEPLAY
	//
	{
		CMultiInputState *pMultiInputState = new CMultiInputState();
		nStateIndex = AddInputState( pMultiInputState );
		NI_ASSERT( nStateIndex == IS_GAMEPLAY,
		           fmt::format( "CMapInfoState(): Wrong state number IS_GAMEPLAY: {} ({})",
		                        nStateIndex,
		                        static_cast<int>( IS_GAMEPLAY ) ) );
		// GAMEPLAY_ISS_REINF_POINTS
		{
			CReinfPointsState *pState = new CReinfPointsState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pState );
			NI_ASSERT( nStateIndex == GAMEPLAY_ISS_REINF_POINTS,
			           fmt::format( "CMapInfoMainState(): Wrong state number GAMEPLAY_ISS_REINF_POINTS: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( GAMEPLAY_ISS_REINF_POINTS ) ) );
		}
		// GAMEPLAY_ISS_START_CAMERA
		{
			CCameraPositionState *pState = new CCameraPositionState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pState );
			NI_ASSERT( nStateIndex == GAMEPLAY_ISS_START_CAMERA,
			           fmt::format( "CMapInfoMainState(): Wrong state number GAMEPLAY_ISS_START_CAMERA: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( GAMEPLAY_ISS_START_CAMERA ) ) );
		}
		// GAMEPLAY_ISS_AIGENERAL
		{
			CAIGeneralPointsState *pState = new CAIGeneralPointsState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pState );
			NI_ASSERT( nStateIndex == GAMEPLAY_ISS_AIGENERAL,
			           fmt::format( "CMapInfoMainState(): Wrong state number GAMEPLAY_ISS_AIGENERAL: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( GAMEPLAY_ISS_AIGENERAL ) ) );
		}
		// GAMEPLAY_ISS_UNIT_START_CMD
		{
			CUnitStartCmdState *pState = new CUnitStartCmdState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pState );
			NI_ASSERT( nStateIndex == GAMEPLAY_ISS_UNIT_START_CMD,
			           fmt::format( "CMapInfoMainState(): Wrong state number GAMEPLAY_ISS_UNIT_START_CMD: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( GAMEPLAY_ISS_UNIT_START_CMD ) ) );
		}
	}

	// IS_SCRIPT
	//
	{
		CMultiInputState *pMultiInputState = new CMultiInputState();
		nStateIndex = AddInputState( pMultiInputState );
		NI_ASSERT( nStateIndex == IS_SCRIPT,
		           fmt::format( "CMapInfoState(): Wrong state number IS_SCRIPT: {} ({})",
		                        nStateIndex,
		                        static_cast<int>( IS_SCRIPT ) ) );
		// SCRIPT_ISS_SCRIPT_AREAS
		{
			CScriptAreaState *pScriptAreaState = new CScriptAreaState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pScriptAreaState );
			NI_ASSERT( nStateIndex == SCRIPT_ISS_SCRIPT_AREAS,
			           fmt::format( "CMapInfoMainState(): Wrong state number SCRIPT_ISS_SCRIPT_AREAS: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( SCRIPT_ISS_SCRIPT_AREAS ) ) );
		}
		// SCRIPT_ISS_SCRIPT_MOVIES
		{
			CScriptCameraState *pState = new CScriptCameraState( pMapInfoEditor );
			nStateIndex = pMultiInputState->AddInputState( pState );
			NI_ASSERT( nStateIndex == SCRIPT_ISS_SCRIPT_MOVIES,
			           fmt::format( "CMapInfoState(): Wrong state number SCRIPT_ISS_SCRIPT_MOVIES: {}, ({})",
			                        nStateIndex,
			                        static_cast<int>( SCRIPT_ISS_SCRIPT_MOVIES ) ) );
		}
	}
	// Keep temporary tools outside IS_COUNT so palette indices and saved settings stay stable.
	nScriptPathInputState = AddInputState( new CScriptPathPointsState() );
}

CCragState *CMapInfoState::GetSelectedCliff()
{
	// Only the active palette owns a selection. Other spline types can reuse the same ID.
	auto *pObjects = dynamic_cast<CMultiInputState *>( GetActiveInputState() );
	auto *pSplines = pObjects ? dynamic_cast<CVSOMultiState *>( pObjects->GetActiveInputState() ) : nullptr;
	auto *pCliff = pSplines ? dynamic_cast<CCragState *>( pSplines->GetActiveInputState() ) : nullptr;
	if ( !pCliff || pCliff->GetSelectedVSOID() == INVALID_NODE_ID )
	{
		return nullptr;
	}
	return pCliff->GetVSO( pCliff->GetSelectedVSOID(), nullptr ) ? pCliff : nullptr;
}

void CMapInfoState::RefreshCliffSelection( int nID )
{
	// Escape must restore the latest heights, including after undo and redo.
	CCragState *pCliff = GetSelectedCliff();
	if ( pCliff && pCliff->GetSelectedVSOID() == nID )
	{
		pCliff->BeginSelectionEdit();
	}
}

bool CMapInfoState::FillSelectedCliff()
{
	CCragState *pCliff = GetSelectedCliff();
	IEditorScene *pScene = EditorScene();
	ITerraManager *pTerrain = pScene ? pScene->GetTerraManager() : nullptr;
	if ( !pCliff || !pTerrain )
	{
		return false;
	}

	// A dragged cliff is only a preview until confirmed. Commit it as its own undo step
	// before reading the generated face, then keep the cliff selected for further edits.
	const int nID = pCliff->GetSelectedVSOID();
	if ( pCliff->HasPendingEdit() )
	{
		auto &points = pCliff->GetVSO( nID, nullptr )->points;
		if ( points.size() < 2 )
		{
			return false;
		}
		points.front().vPos.z = 0.0f;
		points.back().vPos.z = 0.0f;
		pCliff->UpdateVSO( nID, CVSOState::UT_FINISH, CVSOManager::SVSOSelection::ST_UNKNOWN, 0 );
		pCliff->BeginSelectionEdit();
	}

	const STerrainInfo *pInfo = pTerrain->GetTerraInfo();
	CArray2D<float> brush;
	CTPoint<int> center;
	std::vector<float> baseRises;
	if ( !pInfo || !NCliffFill::BuildBrush( *pInfo, nID, &brush, &center, &baseRises ) )
	{
		return true;
	}

	// Undoing a deletion can append the selection to the collector in a different
	// order from the map record. Resolve the property index in the record itself.
	const auto &crags = pMapInfoEditor->pMapInfo->crags;
	const auto it = std::find_if( crags.begin(), crags.end(), [nID]( const auto &v ) { return v.nVSOID == nID; } );
	if ( it == crags.end() )
	{
		return false;
	}
	const int nIndex = int( it - crags.begin() );
	const auto *pOriginal = pCliff->GetVSO( nID, nullptr );
	CPtr<CMapInfoController> pController = pMapInfoEditor->CreateController();
	if ( !pController || !pOriginal || !pOriginal->pDescriptor || pOriginal->points.size() != baseRises.size() )
	{
		return false;
	}

	// CragsBuilder reverses the samples of right-sided cliffs. Only change the
	// relative height, leaving the authored curve, width and border jitter intact.
	const auto *pDesc = static_cast<const NDb::SCragDesc *>( pOriginal->pDescriptor.GetPtr() );
	NDb::SVSOInstance updated = *pOriginal;
	for ( size_t i = 0; i < baseRises.size(); ++i )
	{
		const float fRise = baseRises[pDesc->bLeftSided ? i : baseRises.size() - 1 - i];
		if ( fRise <= 0.0f )
		{
			continue;
		}
		updated.points[i].vPos.z -= Vis2AIFast( fRise );
		if ( !pController->AddChangeOperation( fmt::format( "Crags.[{}].points.[{}].Pos.z", nIndex, i ),
		                                       updated.points[i].vPos.z,
		                                       pMapInfoEditor->GetViewManipulator() ) )
		{
			pController->Undo( true, false, pMapInfoEditor );
			return false;
		}
	}
	if ( !pController->undoDataList.empty() )
	{
		pController->AddChangeVSOOperation( CMapInfoController::SVSOUndoData::VSO_CRAG, *pOriginal, updated );
		pController->Redo( false, true, pMapInfoEditor );
	}
	pController->bFillCliff = true;
	pController->AddChangeHeightOperation( brush, center );
	pMapInfoEditor->Redo( pController );
	Singleton<IControllerContainer>()->Add( pController );
	return true;
}

void CMapInfoState::ToggleScriptPathPoints()
{
	if ( !pMapInfoEditor || !pMapInfoEditor->pMapInfo )
	{
		return;
	}

	if ( IsCreatingScriptPathPoints() )
	{
		SetActiveInputState( nPreviousInputState, true, false );
	}
	else
	{
		nPreviousInputState = GetActiveInputStateIndex();
		SetActiveInputState( nScriptPathInputState, true, false );
	}
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_SET_FOCUS, 0 );
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_UPDATE, 0 );
}

bool CMapInfoState::IsMultiInputState( int nStateIndex )
{
	if ( ( nStateIndex == IS_TERRAIN ) || ( nStateIndex == IS_OBJECT ) || ( nStateIndex == IS_GAMEPLAY ) ||
	     ( nStateIndex == IS_SCRIPT ) )
	{
		return true;
	}
	else
	{
		return false;
	}
}

void CMapInfoState::LoadEnterConfig()
{
	if ( pMapInfoEditor )
	{
		for ( int nStateIndex = IS_TERRAIN; nStateIndex < IS_COUNT; ++nStateIndex )
		{
			if ( CMultiInputState *pMultiInputState = dynamic_cast<CMultiInputState *>( GetInputState( nStateIndex ) ) )
			{
				CMapInfoEditorSettings::CActiveStateMap::const_iterator posActiveStateMap =
						pMapInfoEditor->editorSettings.activeStateMap.find( nStateIndex );
				if ( ( posActiveStateMap != pMapInfoEditor->editorSettings.activeStateMap.end() ) &&
				     ( posActiveStateMap->second >= 0 ) && ( posActiveStateMap->second < INPUT_SUBSTATE_COUNT[nStateIndex] ) )
				{
					pMultiInputState->SetActiveInputState( posActiveStateMap->second, false, false );
				}
				else
				{
					pMultiInputState->SetActiveInputState( DEFAULT_INPUT_SUBSTATE[nStateIndex], false, false );
				}
			}
		}
		if ( ( pMapInfoEditor->editorSettings.nActiveStateIndex >= 0 ) &&
		     ( pMapInfoEditor->editorSettings.nActiveStateIndex < IS_COUNT ) )
		{
			SetActiveInputState( pMapInfoEditor->editorSettings.nActiveStateIndex, false, false );
		}
		else
		{
			SetActiveInputState( DEFAULT_INPUT_STATE, false, false );
		}
	}
}

void CMapInfoState::SaveEnterConfig()
{
	if ( pMapInfoEditor )
	{
		for ( int nStateIndex = IS_TERRAIN; nStateIndex < IS_COUNT; ++nStateIndex )
		{
			if ( CMultiInputState *pMultiInputState = dynamic_cast<CMultiInputState *>( GetInputState( nStateIndex ) ) )
			{
				pMapInfoEditor->editorSettings.activeStateMap[nStateIndex] = pMultiInputState->GetActiveInputStateIndex();
			}
		}
		pMapInfoEditor->editorSettings.nActiveStateIndex = GetActiveInputStateIndex();
	}
}

void CMapInfoState::Enter2()
{
	int nLakesCount = 0;
	int nCoastsCount = 0;

	IResourceManager *pResourceManager = Singleton<IResourceManager>();
	IManipulator *pFolderMan = pResourceManager->CreateFolderManipulator( "MapInfo" );
	IEditorScene *pScene = EditorScene();
	ILogger *pLogger = NLog::GetLogger();

	for ( CPtr<IManipulatorIterator> pIt = pFolderMan->Iterate( true, ECT_CACHE_LOCAL ); !pIt->IsEnd(); pIt->Next() )
	{
		if ( !pIt->IsFolder() )
		{
			std::string szName;
			if ( pIt->GetName( &szName ) != false )
			{
				NHPTimer::STime time = 0;
				NHPTimer::GetTime( &time );
				//
				CDBID dbID( szName );
				//pMapInfoEditor->ClearMapInfoData();
				Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_CLEAR, 0 );
				//
				if ( ( pMapInfoEditor->pMapInfo = NDb::Get<NDb::SMapInfo>( dbID ) ) )
				{
					nLakesCount += pMapInfoEditor->pMapInfo->lakes.size();
					if ( pMapInfoEditor->pMapInfo->coast.points.size() > 1 )
					{
						++nCoastsCount;
					}

					continue;

					if ( ITerraManager *pTerraManager = pScene->GetTerraManager() )
					{
						try
						{
							NEditor::LoadTerrain( pTerraManager, pMapInfoEditor->pMapInfo );
							NEditor::SaveTerrain( pTerraManager );
						}
						catch ( ... )
						{
							pLogger->Log( LT_ERROR, fmt::format( "Map {} caused error during export\n", szName.c_str() ) );
						}
					}
					pLogger->Log( LT_NORMAL, fmt::format( "Map {} was exported succesfully\n", szName.c_str() ) );
					DebugTrace( "Map %s (%dx%d) : %g",
					            szName.c_str(),
					            pMapInfoEditor->pMapInfo->nNumPatchesX,
					            pMapInfoEditor->pMapInfo->nNumPatchesY,
					            NHPTimer::GetTimePassed( &time ) );
				}
			}
		}
	}

	DebugTrace( "%d lakes, %d coasts", nLakesCount, nCoastsCount );
}

void CMapInfoState::Enter()
{
	// There was a commented-out sketch here of a second progress display, on the
	// editor's IProgressHook singleton. That hook and the threaded dialog behind
	// it never ran and have been removed; NProgress below is the one that works.

	NProgress::Create( true );
	NProgress::SetRange( 0, 20 );
	NProgress::IteratePosition(); // 1
	//
	NHPTimer::STime time = 0;
	NHPTimer::GetTime( &time );
	//
	NI_ASSERT( pMapInfoEditor != 0, "CMapInfoState::Enter(), pMapInfoEditor == 0" );
	NI_ASSERT( !( pMapInfoEditor->GetObjectSet().objectNameSet.empty() ),
	           "CMapInfoState::Enter() GetObjectSet().objectNameSet is empty" );
	IEditorScene *pScene = EditorScene();
	NI_ASSERT( pScene != 0, "CMapInfoState::Enter(): pScene == 0" );
	IManipulator *pMapInfoManipulator = pMapInfoEditor->GetViewManipulator();
	NI_ASSERT( pMapInfoManipulator != 0, "CMapInfoState::Enter(): GetViewManipulator() == 0" );
	// Загружаем Terrain
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_CLEAR, 0 );
	NProgress::IteratePosition(); // 2
	NI_ASSERT( pMapInfoEditor != 0, "CMapInfoState::Enter(), pMapInfoEditor == 0" );
	//
	Singleton<ICommandHandlerContainer>()->HandleCommand(
			CHID_SCENE,
			ID_SCENE_ENABLE_GAME_INPUT,
			reinterpret_cast<uintptr_t>( new CMapInfoInterfaceCommand( new CMapInfoInterface( this ) ) ) );
	//
	pMapInfoEditor->ClearMapInfoData();
	NProgress::IteratePosition(); // 3
	//
	DebugTrace( "CMapInfoState::Enter(): clear data: %g", NHPTimer::GetTimePassed( &time ) );
	//
	DebugTrace( "CMapInfoState::Enter(): set dialogs: %g", NHPTimer::GetTimePassed( &time ) );
	//
	if ( ( pMapInfoEditor->pMapInfo =
	           NDb::Get<NDb::SMapInfo>( pMapInfoEditor->GetObjectSet().objectNameSet.begin()->first ) ) )
	{
		NProgress::IteratePosition(); // 4
		DebugTrace( "CMapInfoState::Enter(): load NDb::MapInfo: %g", NHPTimer::GetTimePassed( &time ) );
		//
		//NDb::SMapInfo *pMapInfo = const_cast<NDb::SMapInfo*>( pMapInfoEditor->pMapInfo );
		// Заполняем информацию об terrain
		if ( pMapInfoEditor->pMapInfo )
		{
			pScene->SetLight( pMapInfoEditor->pMapInfo->pLight );
			if ( ITerraManager *pTerraManager = pScene->GetTerraManager() )
			{
				//SUserData *pUserData = Singleton<IUserDataContainer>()->Get();
				//pTerrain->SetStreamPathes( pUserData->szExportDestinationFolder, pUserData->szExportSourceFolder );
				NEditor::LoadTerrain( pTerraManager, pMapInfoEditor->pMapInfo );
				if ( Camera() && !( pMapInfoEditor->pMapInfo->players.empty() ) )
				{
					Camera()->SetAnchor( pMapInfoEditor->pMapInfo->players[0].camera.vAnchor );
				}
			}
		}
		NProgress::IteratePosition(); // 5
		DebugTrace( "CMapInfoState::Enter(): load terrain: %g", NHPTimer::GetTimePassed( &time ) );
		//
		pMapInfoEditor->heightContainer.SetSize( ( pMapInfoEditor->pMapInfo->nNumPatchesX * VIS_TILES_IN_PATCH ) + 1,
		                                         ( pMapInfoEditor->pMapInfo->nNumPatchesY * VIS_TILES_IN_PATCH ) + 1,
		                                         false );
		//
		SSWTParams swtParams;
		swtParams.dwFlags = SWT_PARAMS;
		swtParams.szParams =
				fmt::format( "{}x{}", pMapInfoEditor->pMapInfo->nNumPatchesX, pMapInfoEditor->pMapInfo->nNumPatchesY );
		Singleton<IMainFrameContainer>()->Get()->SetWindowTitle( swtParams );
		NProgress::IteratePosition(); // 6
		//
		const int nCragCount = pMapInfoEditor->pMapInfo->crags.size();
		for ( int nCragIndex = 0; nCragIndex < nCragCount; ++nCragIndex )
		{
			const NDb::SVSOInstance &rCrag = pMapInfoEditor->pMapInfo->crags[nCragIndex];
			pMapInfoEditor->heightContainer.InsertVSO( rCrag );
		}
		NProgress::IteratePosition(); // 7
		DebugTrace( "CMapInfoState::Enter(): Fill heightContainer: %g", NHPTimer::GetTimePassed( &time ) );
		//pMapInfoEditor->heightContainer.Trace();
		//
		pMapInfoEditor->VSOCollector.Load( pMapInfoEditor->pMapInfo );
		NProgress::IteratePosition(); // 8
		DebugTrace( "CMapInfoState::Enter(): Fill VSOCollector: %g", NHPTimer::GetTimePassed( &time ) );
		//
		pMapInfoEditor->objectInfoCollector.SetMapInfoEditor( pMapInfoEditor );
		//
		DebugTrace( "CMapInfoState::Enter(): get object types: %g", NHPTimer::GetTimePassed( &time ) );
		//
		//CPtr<IManipulatorIterator> pIterator = pMapInfoManipulator->Iterate( true, ECT_CACHE_GLOBAL );
		//
		DebugTrace( "CMapInfoState::Enter(): get object Iteratior: %g", NHPTimer::GetTimePassed( &time ) );
		//
		const int nObjectCount = pMapInfoEditor->pMapInfo->objects.size();
		const int nSpotCount = pMapInfoEditor->pMapInfo->spots.size();
		//
		// Заполняем массив LinkID объектов
		for ( unsigned nObjectIndex = 0; nObjectIndex < nObjectCount; ++nObjectIndex )
		{
			if ( pMapInfoEditor->pMapInfo->objects[nObjectIndex].pObject == 0 )
			{
				NLog::GetLogger()->Log( LT_ERROR,
				                        fmt::format( "Map object {} on the map \"{}\" has no RPG stats. Skiping...\n",
				                                     nObjectIndex,
				                                     NDb::GetResName( pMapInfoEditor->pMapInfo ) ) );
				continue;
			}
			if ( !pMapInfoEditor->objectInfoCollector.linkIDCollector.LockID(
							 pMapInfoEditor->pMapInfo->objects[nObjectIndex].link.nLinkID ) )
			{
				const int nLinkID = pMapInfoEditor->objectInfoCollector.linkIDCollector.LockID();
				CPtr<CObjectBaseController> pObjectController = pMapInfoEditor->CreateController();
				const std::string szObjectPrefix = fmt::format( "Objects.[{}]", nObjectIndex );
				if ( pObjectController->AddChangeOperation( szObjectPrefix + ".Link.LinkID", nLinkID, pMapInfoManipulator ) )
				{
					pObjectController->Redo( false, true, pMapInfoEditor );
				}
			}
			//
			pMapInfoEditor->objectInfoCollector.linkIDToIndexCollector.Insert(
					pMapInfoEditor->pMapInfo->objects[nObjectIndex].link.nLinkID, nObjectIndex, false );
		}
		//
		NProgress::IteratePosition(); // 9
		DebugTrace( "CMapInfoState::Enter(): get object LinkIDs: %g", NHPTimer::GetTimePassed( &time ) );
		//
		//Споты
		for ( int nSpotIndex = 0; nSpotIndex < nSpotCount; ++nSpotIndex )
		{
			if ( pMapInfoEditor->pMapInfo->spots[nSpotIndex].pDescriptor == 0 )
			{
				NLog::GetLogger()->Log( LT_ERROR,
				                        fmt::format( "Spot {} on the map \"{}\" has no RPG stats. Skiping...\n",
				                                     nSpotIndex,
				                                     NDb::GetResName( pMapInfoEditor->pMapInfo ) ) );
				continue;
			}
			if ( !pMapInfoEditor->objectInfoCollector.linkIDCollector.LockID(
							 pMapInfoEditor->pMapInfo->spots[nSpotIndex].nSpotID ) )
			{
				int nLinkID = pMapInfoEditor->objectInfoCollector.linkIDCollector.LockID();
				CPtr<CObjectBaseController> pObjectController = pMapInfoEditor->CreateController();
				const std::string szObjectPrefix = fmt::format( "Spots.[{}]", nSpotIndex );
				if ( pObjectController->AddChangeOperation( szObjectPrefix + ".SpotID", nLinkID, pMapInfoManipulator ) )
				{
					pObjectController->Redo( false, true, pMapInfoEditor );
				}
			}
			//
			pMapInfoEditor->objectInfoCollector.spotIDToIndexCollector.Insert(
					pMapInfoEditor->pMapInfo->spots[nSpotIndex].nSpotID, nSpotIndex, false );
		}
		//
		NProgress::IteratePosition(); // 10
		DebugTrace( "CMapInfoState::Enter(): get spot LinkIDs: %g", NHPTimer::GetTimePassed( &time ) );
		//
		for ( unsigned nObjectIndex = 0; nObjectIndex < nObjectCount; ++nObjectIndex )
		{
			if ( pMapInfoEditor->pMapInfo->objects[nObjectIndex].pObject == 0 )
			{
				continue;
			}
			CDBID objectRPGStatsDBID = pMapInfoEditor->pMapInfo->objects[nObjectIndex].pObject->GetDBID();
			std::string szObjectRPGStatsTypeName = NDb::GetClassTypeName( objectRPGStatsDBID );
			// создаем записи в mapInfo в зависимости от типа объекта
			if ( ( szObjectRPGStatsTypeName == "MineRPGStats" ) || ( szObjectRPGStatsTypeName == "BuildingRPGStats" ) ||
			     ( szObjectRPGStatsTypeName == "MechUnitRPGStats" ) || ( szObjectRPGStatsTypeName == "ObjectRPGStats" ) ||
			     ( szObjectRPGStatsTypeName == "TerraObjSetRPGStats" ) || ( szObjectRPGStatsTypeName == "FenceRPGStats" ) ||
			     ( szObjectRPGStatsTypeName == "SquadRPGStats" ) )
			{
				NMapInfoEditor::SObjectLoadInfo objectLoadInfo;
				objectLoadInfo.nObjectIndex = nObjectIndex;
				objectLoadInfo.nLinkID = pMapInfoEditor->pMapInfo->objects[nObjectIndex].link.nLinkID;
				objectLoadInfo.nLinkWith = pMapInfoEditor->pMapInfo->objects[nObjectIndex].link.nLinkWith;
				objectLoadInfo.bSearchIndices = false;
				objectLoadInfo.bAdditionalDataFilled = true;
				objectLoadInfo.szRPGStatsTypeName = szObjectRPGStatsTypeName;
				objectLoadInfo.rpgStatsDBID = objectRPGStatsDBID;
				objectLoadInfo.nFrameIndex = pMapInfoEditor->pMapInfo->objects[nObjectIndex].nFrameIndex;
				objectLoadInfo.nPlayer = pMapInfoEditor->pMapInfo->objects[nObjectIndex].nPlayer;
				objectLoadInfo.fHP = pMapInfoEditor->pMapInfo->objects[nObjectIndex].fHP;
				objectLoadInfo.vPosition = pMapInfoEditor->pMapInfo->objects[nObjectIndex].vPos;
				objectLoadInfo.fDirection = AI2VisRad( pMapInfoEditor->pMapInfo->objects[nObjectIndex].nDir );
				unsigned nSimpleObjectInfoID = INVALID_NODE_ID;
				if ( NMapInfoEditor::SSimpleObjectInfo *pSimpleObjectInfo = pMapInfoEditor->objectInfoCollector.Insert(
								 static_cast<NMapInfoEditor::SSimpleObjectInfo *>( 0 ), &nSimpleObjectInfoID ) )
				{
					pSimpleObjectInfo->Load( &objectLoadInfo, pScene, pMapInfoManipulator );
				}
			}
		}
		//
		NProgress::IteratePosition(); // 11
		DebugTrace( "CMapInfoState::Enter(): process objects: %g", NHPTimer::GetTimePassed( &time ) );
		//
		//Споты
		for ( int nSpotIndex = 0; nSpotIndex < nSpotCount; ++nSpotIndex )
		{
			if ( pMapInfoEditor->pMapInfo->spots[nSpotIndex].pDescriptor == 0 )
			{
				continue;
			}
			NMapInfoEditor::SSpotLoadInfo spotLoadInfo;
			spotLoadInfo.nObjectIndex = nSpotIndex;
			spotLoadInfo.nLinkID = pMapInfoEditor->pMapInfo->spots[nSpotIndex].nSpotID;
			spotLoadInfo.bAdditionalDataFilled = true;
			spotLoadInfo.rpgStatsDBID = pMapInfoEditor->pMapInfo->spots[nSpotIndex].pDescriptor->GetDBID();
			spotLoadInfo.szRPGStatsTypeName = NDb::GetClassTypeName( spotLoadInfo.rpgStatsDBID );
			spotLoadInfo.spotSquare = pMapInfoEditor->pMapInfo->spots[nSpotIndex].points;
			spotLoadInfo.bSearchIndices = false;
			unsigned nSpotInfoID = INVALID_NODE_ID;
			if ( NMapInfoEditor::SSpotInfo *pSpotInfo = pMapInfoEditor->objectInfoCollector.Insert(
							 static_cast<NMapInfoEditor::SSpotInfo *>( 0 ), &nSpotInfoID ) )
			{
				pSpotInfo->Load( &spotLoadInfo, pScene, pMapInfoManipulator );
			}
		}
		//
		NProgress::IteratePosition(); // 12
		DebugTrace( "CMapInfoState::Enter(): process spots: %g", NHPTimer::GetTimePassed( &time ) );
		//
		// Мосты
		int nBidgeCount = 0;
		CManipulatorManager::GetValue( &nBidgeCount, pMapInfoManipulator, "Bridges" );
		for ( unsigned nBridgeIndex = 0; nBridgeIndex < nBidgeCount; ++nBridgeIndex )
		{
			NMapInfoEditor::SObjectLoadInfo objectLoadInfo;
			objectLoadInfo.nObjectIndex = nBridgeIndex;
			objectLoadInfo.bSearchIndices = false;
			unsigned nBridgeInfoID = INVALID_NODE_ID;
			if ( NMapInfoEditor::SBridgeInfo *pBridgeInfo = pMapInfoEditor->objectInfoCollector.Insert(
							 static_cast<NMapInfoEditor::SBridgeInfo *>( 0 ), &nBridgeInfoID ) )
			{
				pBridgeInfo->Load( &objectLoadInfo, pScene, pMapInfoManipulator );
			}
		}
		//
		NProgress::IteratePosition(); // 13
		DebugTrace( "CMapInfoState::Enter(): process bridges: %g", NHPTimer::GetTimePassed( &time ) );
		//
		// Окопы
		const int nEntrenchmentCount = pMapInfoEditor->pMapInfo->entrenchments.size();
		for ( unsigned nEntrenchmentIndex = 0; nEntrenchmentIndex < nEntrenchmentCount; ++nEntrenchmentIndex )
		{
			NMapInfoEditor::SObjectLoadInfo objectLoadInfo;
			objectLoadInfo.nObjectIndex = nEntrenchmentIndex;
			objectLoadInfo.bSearchIndices = false;
			unsigned nEntrenchmentInfoID = INVALID_NODE_ID;
			if ( NMapInfoEditor::SEntrenchmentInfo *pEntrenchmentInfo = pMapInfoEditor->objectInfoCollector.Insert(
							 static_cast<NMapInfoEditor::SEntrenchmentInfo *>( 0 ), &nEntrenchmentInfoID ) )
			{
				pEntrenchmentInfo->Load( &objectLoadInfo, pScene, pMapInfoManipulator );
			}
		}
		//
		NProgress::IteratePosition(); // 14
		DebugTrace( "CMapInfoState::Enter(): process entrenches: %g", NHPTimer::GetTimePassed( &time ) );
		//
		pMapInfoEditor->objectInfoCollector.PostLoad( pScene, pMapInfoManipulator );
		//
		NProgress::IteratePosition(); // 15
		const std::string szDebugParam = Singleton<IUserDataContainer>()->Get()->szDebugParam;
		const bool bShowMiniMap = CStringManager::GetBoolValueFromString( szDebugParam, "ShowMiniMap", 0, ";: ,|\t", true );
		if ( bShowMiniMap )
		{
			if ( pMapInfoEditor->pMiniMapView != 0 )
			{
				pMapInfoEditor->pMiniMapView->LoadMap( pMapInfoEditor->pMapInfo );
			}
			Singleton<ICommandHandlerContainer>()->Set( CHID_MAP_INFO_EDITOR, pMapInfoEditor );
		}
		//
		NProgress::IteratePosition(); // 16
		DebugTrace( "CMapInfoState::Enter(): process minimap: %g", NHPTimer::GetTimePassed( &time ) );
		//
		//Singleton<IAILogic>()->InitAfterMapLoad( pMapInfo );
	}
	// TODO: progress bar
	//pProgress->SetProgressPosition( 100 );

	// загружаем данные в панели
	Singleton<ICommandHandlerContainer>()->HandleCommand(
			CHID_MAPINFO_TERRAIN_FIELD_STATE, ID_UPDATE_EDIT_PARAMETERS, MITFEP_ALL );
	Singleton<ICommandHandlerContainer>()->HandleCommand(
			CHID_MAPINFO_TERRAIN_HEIGHT_STATE_V3, ID_SET_EDIT_PARAMETERS, MITHV3EP_ALL );
	Singleton<ICommandHandlerContainer>()->HandleCommand(
			CHID_MAPINFO_MAPOBJECT_MULTI_STATE, ID_UPDATE_EDIT_PARAMETERS, MIMOSEP_ALL );
	Singleton<ICommandHandlerContainer>()->HandleCommand(
			CHID_MAPINFO_VSO_MULTI_STATE, ID_UPDATE_EDIT_PARAMETERS, MIVSOSEP_ALL );
	//
	Singleton<ICommandHandlerContainer>()->Set( CHID_MAPINFO_STATE, this );
	// Обновляем сцену
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_RESET_CAMERA, false );
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_UPDATE, 0 );
	// Очищаем буфер Undo / Redo
	Singleton<IControllerContainer>()->RemoveTemporaryControllers( CMapInfoController::TEMPORARY_LABEL );
	pMapInfoEditor->SetModified( false );
	NProgress::IteratePosition(); // 17
	// Loading view filter from
	pMapInfoEditor->ApplyViewFilter();
	// загружаем состояние панелей
	LoadEnterConfig();
	NProgress::IteratePosition(); // 18
	//
	// TODO: progress bar
	//pProgress->SetProgressPosition( 500 );
	CMultiInputState::Enter();
	// TODO: progress bar
	//pProgress->SetProgressPosition( 1000 );
	NProgress::IteratePosition(); // 19
	NProgress::Destroy();
}

void CMapInfoState::Leave()
{
	CMultiInputState::Leave();
	// Discard the temporary tool before saving the palette selection, without re-entering a tool.
	if ( IsCreatingScriptPathPoints() )
	{
		SetActiveInputState( nPreviousInputState, false, false );
	}
	// сохраняем состояние панелей
	SaveEnterConfig();
	//
	NI_ASSERT( pMapInfoEditor != 0, "CMapInfoState::Leave(), pMapInfoEditor == 0" );
	IEditorScene *pScene = EditorScene();
	NI_ASSERT( pScene != 0, "CMapInfoState::Leave(): pScene == 0" );
	// store last loaded map and camera's anchor
	pMapInfoEditor->editorSettings.nLastLoadedMap = pMapInfoEditor->pMapInfo->GetRecordID();
	pMapInfoEditor->editorSettings.vLastMapCameraAnchor = Camera()->GetAnchor();
	//
	Singleton<ICommandHandlerContainer>()->Remove( CHID_MAPINFO_STATE );
	// Выгружаем MapInfo
	pMapInfoEditor->ClearMapInfoData();
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_CLEAR, 0 );
	//
	const std::string szDebugParam = Singleton<IUserDataContainer>()->Get()->szDebugParam;
	const bool bShowMiniMap = CStringManager::GetBoolValueFromString( szDebugParam, "ShowMiniMap", 0, ";: ,|\t", true );
	if ( bShowMiniMap )
	{
		Singleton<ICommandHandlerContainer>()->Remove( CHID_MAP_INFO_EDITOR );
		if ( pMapInfoEditor->pMiniMapView != 0 )
		{
			pMapInfoEditor->pMiniMapView->LoadMap( 0 );
		}
	}

	// Обновляем сцену
	// Очищаем буфер Undo / Redo
	Singleton<IControllerContainer>()->RemoveTemporaryControllers( CMapInfoController::TEMPORARY_LABEL );

	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_ENABLE_MOUSE_CAPTURE, 0 );
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_DISABLE_GAME_INPUT, 0 );
}

bool CMapInfoState::HandleCommand( unsigned nCommandID, uintptr_t dwData )
{
	switch ( nCommandID )
	{
		case ID_MIS_CHANGE_STATE:
		{
			const unsigned nShortcutIndex = HIWORD( dwData );
			const unsigned nTabIndex = LOWORD( dwData );
			if ( nShortcutIndex >= IS_COUNT )
			{
				return false;
			}

			if ( nTabIndex != INVALID_TAB_INDEX && IsMultiInputState( nShortcutIndex ) )
			{
				CMultiInputState *pMultiInputState = checked_cast<CMultiInputState *>( GetInputState( nShortcutIndex ) );
				if ( nTabIndex < pMultiInputState->GetCount() )
				{
					// Prepare an inactive section before entering it. Entering its old
					// tab first can initialize or save a tool the user did not select.
					pMultiInputState->SetActiveInputState( nTabIndex, GetActiveInputStateIndex() == nShortcutIndex, false );
				}
			}
			SetActiveInputState( nShortcutIndex, true, false );
			return true;
		}
		default:
			return false;
	}
	return false;
}

bool CMapInfoState::UpdateCommand( unsigned nCommandID, bool *pbEnable, bool *pbCheck )
{
	NI_ASSERT( pbEnable != 0, "CMapInfoState::UpdateCommand(), pbEnable == 0" );
	NI_ASSERT( pbCheck != 0, "CMapInfoState::UpdateCommand(), pbCheck == 0" );
	//
	switch ( nCommandID )
	{
		case ID_MIS_CHANGE_STATE:
			( *pbEnable ) = true;
			( *pbCheck ) = false;
			return true;
		default:
			return false;
	}
	return false;
}

void CMapInfoState::OnLButtonDown( unsigned nFlags, const CTPoint<int> &rMousePoint )
{
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_ENABLE_MOUSE_CAPTURE, 1 );
	CMultiInputState::OnLButtonDown( nFlags, rMousePoint );
}

void CMapInfoState::OnLButtonUp( unsigned nFlags, const CTPoint<int> &rMousePoint )
{
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_ENABLE_MOUSE_CAPTURE, 0 );
	CMultiInputState::OnLButtonUp( nFlags, rMousePoint );
}

void CMapInfoState::OnRButtonDown( unsigned nFlags, const CTPoint<int> &rMousePoint )
{
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_ENABLE_MOUSE_CAPTURE, 1 );
	CMultiInputState::OnRButtonDown( nFlags, rMousePoint );
}

void CMapInfoState::OnRButtonUp( unsigned nFlags, const CTPoint<int> &rMousePoint )
{
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_ENABLE_MOUSE_CAPTURE, 0 );
	CMultiInputState::OnRButtonUp( nFlags, rMousePoint );
}

void CMapInfoState::OnMButtonDown( unsigned nFlags, const CTPoint<int> &rMousePoint )
{
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_ENABLE_MOUSE_CAPTURE, 1 );
	CMultiInputState::OnMButtonDown( nFlags, rMousePoint );
}

void CMapInfoState::OnMButtonUp( unsigned nFlags, const CTPoint<int> &rMousePoint )
{
	Singleton<ICommandHandlerContainer>()->HandleCommand( CHID_SCENE, ID_SCENE_ENABLE_MOUSE_CAPTURE, 0 );
	CMultiInputState::OnMButtonUp( nFlags, rMousePoint );
}

void CMapInfoState::CancelSelection() {}

// basement storage

/*
namespace NTest
{
	class CBase
	{
	public:
		int nTest;
		virtual ~CBase();
	};
	//
	class CDerived : public CBase
	{
	public:
		int nDerived;
	};
	static CDerived derived;
	CDerived *GetDerived() { return &derived; }
	CBase *GetBase() { return &derived; }
	int GetDerivedValue( CDerived *pDerived ) { return pDerived->nDerived; }
	void Test()
	{
		{
			CDerived *pBase = GetBase();
			int nValue = GetDerivedValue( pBase );
		}
		{
			CBase *pBase = GetDerived();
			int nValue = GetDerivedValue( pBase );
		}
	}
};
*/
/*
				CVec3 vPos = pMapInfo->objects[nObjectIndex].vPos;
				vPos.z += GetTerrainHeight( vPos.x, vPos.y );
				CQuat qRot = CQuat( AI2VisRad( pMapInfo->objects[nObjectIndex].nDir ), V3_AXIS_Z );
				MakeOrientation( &qRot, DWORDToVec3( EditorScene()->GetHeights()->GetNormal( vPos.x, vPos.y ) ) );

				unsigned nSceneObjectID = 0;
				// add through MOObj
				// the reason is we need to execute some special functions for artists inside of CMapObj::Create
				if ( szObjectTypeName == "BuildingRPGStats" || szObjectTypeName == "ObjectRPGStats" )
				{
					CPtr<SAINewUnitUpdate> pUpdate = new SAINewUnitUpdate();
					// fill all because MOObjects don't check sometimes info.bNewFormat flag
					pUpdate->info.fResize = 1.0f;
					pUpdate->info.bNewFormat = true;
					pUpdate->info.vPlacement = vPos;
					pUpdate->info.rotation = qRot;
					pUpdate->info.nTypeID = nObjectRPGStatsTypeID;
					pUpdate->info.nRecordID = nObjectRPGStatsID;
					pUpdate->info.center = CVec2( vPos.x, vPos.y );
					pUpdate->info.z = vPos.z;
					pUpdate->info.dir = pMapInfo->objects[nObjectIndex].nDir;
					pUpdate->info.fHitPoints = pMapInfo->objects[nObjectIndex].fHP * pMapInfo->objects[nObjectIndex].pObject->fMaxHP;
					pUpdate->info.fFuel = 0.0f;
					pUpdate->info.eDipl = EDI_FRIEND;
					pUpdate->info.nPlayer = pMapInfo->objects[nObjectIndex].nPlayer;
					pUpdate->info.nFrameIndex = pMapInfo->objects[nObjectIndex].nFrameIndex;


					CPtr<CMapObj> pObj;
					if ( szObjectTypeName == "BuildingRPGStats" )
						pObj = new CMOBuilding();
					else
						pObj = new CMOObject();

					if ( !pObj->Create( nObjectIndex, pUpdate, pMapInfo->eSeason ) )
						continue;

					// because if nObjectIndex is given to Create, then id of scene object == nObjectIndex
					nSceneObjectID = nObjectIndex;
				}
				else
				{
					const NDb::SModel *pModel = ChooseModelWithHP( pMapInfo->objects[nObjectIndex].pObject, pMapInfo->objects[nObjectIndex].fHP, pMapInfo->eSeason );
					//const NDb::SModel *pModel = GetModel( pMapInfo->objects[nObjectIndex].pObject->pvisualObject, pMapInfo->eSeason );
					if ( pModel == 0 )
						continue;
					nSceneObjectID = pScene->AddObject( nObjectIndex, pModel, vPos, qRot, CVec3( 1, 1, 1 ), false );
				}
				//
				pMapInfoEditor->sceneToMap_ObjectIDMap[nSceneObjectID] = nObjectID;
				pMapInfoEditor->mapToScene_ObjectIDMap[nObjectID] = nSceneObjectID;
				*/
/*
	int nID = 0;
	bool bLockID = true;
	CFreeIDCollector freeIDCollector;
	DebugTrace( "Empty:" );
	freeIDCollector.Trace();
	//
	nID = 5;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 5;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 6;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 4;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 4;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 8;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	//
	nID = 9;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 1;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 2;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 3;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 20;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 16;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 17;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 19;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
	//
	nID = 18;
	bLockID = freeIDCollector.LockID( nID );
	DebugTrace( "LockID( %d ): %d", nID, bLockID );
	freeIDCollector.Trace();
*/
/*
			std::string szRPGStatsTypeName;
			std::string szRPGStatsName;
			unsigned nObjectRPGStatsTypeID = INVALID_NODE_ID;
			unsigned nObjectRPGStatsID = INVALID_NODE_ID;
			CManipulatorManager::GetParamsFromReference( szObjectPrefix + ".Object", pMapInfoManipulator, &szRPGStatsTypeName, &szRPGStatsName, &nObjectRPGStatsTypeID, &nObjectRPGStatsID, 0 );
			if ( szRPGStatsTypeName.empty() || szRPGStatsName.empty() )
			{
				NI_ASSERT( 0, fmt::format( "Empty object {}", nObjectIndex ) );
				continue;
			}
			*/
/*
			CManipulatorManager::GetParamsFromReference( szObjectPrefix + ".Object", pMapInfoManipulator, &szRPGStatsTypeName, &szRPGStatsName, 0, 0, 0 );
			if ( szRPGStatsTypeName.empty() || szRPGStatsName.empty() )
			{
				NI_ASSERT( 0, fmt::format( "Empty object {}", nObjectIndex ) );
				continue;
			}
			*/
/*
			else if ( nObjectRPGStatsTypeID == NDb::SEntrenchmentRPGStats::typeID )
			{
			}
			else if ( nObjectRPGStatsTypeID == NDb::SBridgeRPGStats::typeID )
			{
			}
			*/
