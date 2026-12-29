#pragma once

#include "MapEditorLib/Interface_CommandHandler.h"
#include "MapEditorLib/MaskManipulator.h"
#include "MapEditorLib/MultiInputState.h"

#include <cstdint>

class CMapInfoEditor;
class CCragState;

class CMapInfoState : public CMultiInputState, public ICommandHandler
{
	friend class CMapInfoEditor;

	// Данные общего назначения
	CMapInfoEditor *pMapInfoEditor;
	CPtr<CMaskManipulator> pMaskManipulator;
	// The clipboard tool has no palette or persisted state of its own.
	int nScriptPathInputState;
	int nPreviousInputState = DEFAULT_INPUT_STATE;
	// Методы общего назначения
	bool IsMultiInputState( int nStateIndex );
	void LoadEnterConfig();
	void SaveEnterConfig();
	void SetShowStatistic( bool _bShowStatistic );
	void ShowStatistic();
	CCragState *GetSelectedCliff();
	void RefreshCliffSelection( int nID );
	bool FillSelectedCliff();

	//конструкторы и операторы присваивания
	CMapInfoState( CMapInfoEditor *_pMapInfoEditor );

public:
	enum EInputStates
	{
		IS_TERRAIN = 0,
		IS_OBJECT = 1,
		IS_GAMEPLAY = 2,
		IS_SCRIPT = 3,
		IS_COUNT = 4,
	};

	enum ETerrainInputSubstates
	{
		//TERRAIN_ISS_TILE							= 0,
		//TERRAIN_ISS_HEIGHT						= 1,
		//TERRAIN_ISS_HEIGHT_V2					= 2,
		TERRAIN_ISS_HEIGHT_V3 = 0,
		TERRAIN_ISS_FIELD = 1,
		TERRAIN_ISS_COUNT = 2,
	};

	enum EObjectInputSubstates
	{
		OBJECT_ISS_MAP_OBJECT = 0,
		OBJECT_ISS_VSO = 1,
		OBJECT_ISS_COUNT = 2,
	};

	enum EGameplayInputSubstates
	{
		GAMEPLAY_ISS_REINF_POINTS = 0,
		GAMEPLAY_ISS_START_CAMERA = 1,
		GAMEPLAY_ISS_AIGENERAL = 2,
		GAMEPLAY_ISS_UNIT_START_CMD = 3,
		GAMEPLAY_ISS_COUNT = 4,
	};

	enum EScriptInputSubstates
	{
		SCRIPT_ISS_SCRIPT_AREAS = 0,
		SCRIPT_ISS_SCRIPT_MOVIES = 1,
		SCRIPT_ISS_COUNT = 2,
	};

	//enum EMovEditorInputSubstates
	//{
	//	MOV_EDITOR_ISS_EDITOR					= 0,
	//	MOV_EDITOR_ISS_COUNT					= 1,
	//};
	//
	static const unsigned INPUT_STATE_LABEL_ID[IS_COUNT];
	static const unsigned TERRAIN_INPUT_SUSBSTATE_LABEL_ID[TERRAIN_ISS_COUNT];
	static const unsigned OBJECT_INPUT_SUSBSTATE_LABEL_ID[OBJECT_ISS_COUNT];
	static const unsigned GAMEPLAY_INPUT_SUSBSTATE_LABEL_ID[GAMEPLAY_ISS_COUNT];
	static const unsigned SCRIPT_INPUT_SUSBSTATE_LABEL_ID[SCRIPT_ISS_COUNT];
	//static const unsigned MOV_EDITOR_INPUT_SUSBSTATE_LABEL_ID[MOV_EDITOR_ISS_COUNT];
	//
	static const unsigned DEFAULT_INPUT_STATE;
	static const unsigned INPUT_SUBSTATE_COUNT[IS_COUNT];
	static const unsigned DEFAULT_INPUT_SUBSTATE[IS_COUNT];

	//CMultiInputState
	void Enter() override;
	void Enter2();
	void Leave() override;
	void OnLButtonDown( unsigned nFlags, const CTPoint<int> &rMousePoint ) override;
	void OnLButtonUp( unsigned nFlags, const CTPoint<int> &rMousePoint ) override;
	void OnRButtonDown( unsigned nFlags, const CTPoint<int> &rMousePoint ) override;
	void OnRButtonUp( unsigned nFlags, const CTPoint<int> &rMousePoint ) override;
	void OnMButtonDown( unsigned nFlags, const CTPoint<int> &rMousePoint ) override;
	void OnMButtonUp( unsigned nFlags, const CTPoint<int> &rMousePoint ) override;

	void CancelSelection();
	void ToggleScriptPathPoints();

	bool IsCreatingScriptPathPoints()
	{
		return GetActiveInputStateIndex() == nScriptPathInputState;
	}

	//ICommandHandler
	bool HandleCommand( unsigned nCommandID, uintptr_t dwData ) override;
	bool UpdateCommand( unsigned nCommandID, bool *pbEnable, bool *pbCheck ) override;
};
