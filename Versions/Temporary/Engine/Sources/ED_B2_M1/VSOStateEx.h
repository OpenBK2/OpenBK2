#pragma once

#include "MapInfoController.h"
#include "MapInfoEditorData.h"
#include "VSOState.h"

class CVSOStateEx : public CVSOState
{
	const NDb::SCragDesc *pSelectedCragDesc;
	NDb::SVSOInstance oldVSOInstance;

	void ClearOldVSOInstance()
	{
		oldVSOInstance.nVSOID = INVALID_NODE_ID;
		oldVSOInstance.pDescriptor = 0;
		oldVSOInstance.controlPoints.clear();
		oldVSOInstance.points.clear();
	}

	bool bVSOChanged;

protected:
	bool HasPendingEdit() const
	{
		return bVSOChanged;
	}

	// CVSOState
	bool CanEdit() override;
	//
	void PickVSO( const CVec3 &rvPos, CVSOIDList *pPickVSOIDList ) override;
	bool CanInsertVSO() override;
	NDb::SVSOInstance *GetVSO( int nVSOID, int *pnVSOIndex ) override;
	virtual int GetFreeVSOID();
	void UpdateVSO( int nVSOID,
	                EUpdateType eEpdateType,
	                CVSOManager::SVSOSelection::ESelectionType eSelectionType,
	                unsigned nFlags ) override;
	int InsertVSO( const std::vector<CVec3> &rControlPointList ) override;
	void RemoveVSO( int nVSOID ) override;

	virtual bool
	InsertVSOToBase( class CObjectBaseController *pObjectController, int nVSOIndex, const NDb::SVSOInstance &rVSO );
	virtual bool RemoveVSOFromBase( class CObjectBaseController *pObjectController, int nVSOIndex );
	virtual bool
	UpdateVSOInBase( class CObjectBaseController *pObjectController, int nVSOIndex, const NDb::SVSOInstance &rVSO );

public:
	//конструкторы и операторы присваивания
	CVSOStateEx( class CVSOMultiState *_pParentState = 0 )
		: CVSOState( _pParentState )
		, bVSOChanged( false )
	{
		NI_ASSERT( _pParentState != 0, "CVSOStateEx(): Invalid parameter: _pParentState == 0" );
		ClearOldVSOInstance();
	}

	//
	//CVSOStateEx
	// real time updare in terrain while editing
	virtual bool IsRealtimeUpdate() const = 0;
	// array name in MapInfo structure (like "roads" )
	virtual const std::string GetVSOName() const = 0;
	// VSO DB type name ( like "RoadDesc" )
	virtual const std::string GetVSOTypeName() const = 0;
	// VSO DB type ID ( like NDb::SRoadDesc::nID )
	virtual int GetVSOTypeID() const = 0;
	// VSO type in CMapInfoController::SVSOUndoData structure (like CMapInfoController::SVSOUndoData::VSO_ROAD )
	virtual const CMapInfoController::SVSOUndoData::EVSOType GetVSOType() const = 0;
	// VSO list in pMapInfo structure ( like pMapInfo->roads )
	virtual NMapInfoEditor::CVSOInstanceList *GetVSOList() = 0;
	//
	// Terrain only
	virtual void InsertVSOInTerrain( const NDb::SVSOInstance &rVSO ) = 0;
	virtual void RemoveVSOFromTerrain( int nVSOID ) = 0;
	virtual void UpdateVSOInTerrain( int nVSOID ) = 0;
};
