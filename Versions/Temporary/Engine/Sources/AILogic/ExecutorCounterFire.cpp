#include "stdafx.h"

#include "AIUnit.h"
#include "AntiArtillery.h"
#include "AntiArtilleryManager.h"
#include "Commands.h"
#include "ExecutorContainer.h"
#include "ExecutorCounterFire.h"
#include "GroupLogic.h"
#include "Guns.h"
#include "NewUpdater.h"
#include "Stats_B2_M1/StatusUpdates.h"

#include "AILogic_export.h"

extern NTimer::STime curTime;
extern CEventUpdater updater;
extern CGroupLogic theGroupLogic;

#define RETARGET_DELTA 10.0f

CExecutorCounterFire::CExecutorCounterFire( CAIUnit *_pUnit )
	: pUnit( _pUnit )
	, CExecutor( TID_COUNTER_FIRE, 1000 / SConsts::AI_SEGMENT_DURATION )
	, fSearchRadius( 0.0f )
	, bBonusApplied( false )
	, vSearchCenter( VNULL2 )
	, vLastCirclePos( VNULL2 )
	, timeLastHeard( curTime )
{
	state.eState = EASS_READY_TO_ON;
	state.bAutocast = false;
	stateBeforeDisable.eState = EASS_DISABLE;
	stateBeforeDisable.bAutocast = false;
}

void CExecutorCounterFire::SetTarget( CAIUnit *pUnit, const SAIUnitCmd &cmd )
{
	// NotifyAbilityRun already handles autocast toggles. Only a manual order supplies a search point.
	const auto action = NDb::ESpecialAbilityParam( int( cmd.fNumber ) );
	if ( action == NDb::PARAM_ABILITY_AUTOCAST_ON || action == NDb::PARAM_ABILITY_AUTOCAST_OFF )
	{
		return;
	}

	SExecutorEventParam par( EID_ABILITY_SET_TARGET, 0, pUnit->GetUniqueId() );
	CExecutorEventSpecialAbilitySetTarget event( par, NDb::ABILITY_ANTIATRILLERY_FIRE, cmd.vPos );
	theExecutorContainer.RaiseEvent( event );
}

void CExecutorCounterFire::UpdateState()
{
	if ( !pUpdate )
	{
		pUpdate = new SAISpecialAbilityUpdate;
	}

	pUpdate->info.nAbilityType = NDb::ABILITY_ANTIATRILLERY_FIRE;
	pUpdate->info.state = state;
	pUpdate->info.fCurValue = 0.0f;
	pUpdate->info.nObjUniqueID = pUnit->GetUniqueId();

	if ( 0 != memcmp( &lastSent, &pUpdate->info, sizeof( lastSent ) ) )
	{
		updater.AddUpdate( pUpdate, ACTION_NOTIFY_SPECIAL_ABLITY, pUnit, -1 );
		lastSent = pUpdate->info;
		pUpdate = 0;
	}

	if ( state.eState == EASS_DISABLE )
	{
		updater.AddUpdate( CreateStatusUpdate( EUS_COUNTER_FIRE, false, 0.0f ), ACTION_NOTIFY_UPDATE_STATUS, pUnit, -1 );
	}
	else
	{
		updater.AddUpdate( CreateStatusUpdate( EUS_COUNTER_FIRE, true, 0.0f ), ACTION_NOTIFY_UPDATE_STATUS, pUnit, -1 );
	}
}

void CExecutorCounterFire::ApplyBonus( const bool bForward )
{
	if ( !IsValid( pUnit ) )
	{
		return;
	}

	if ( bForward != bBonusApplied )
	{
		pUnit->SetAbilityStatsModifier( NDb::ABILITY_ANTIATRILLERY_FIRE, bForward );
		bBonusApplied = bForward;
	}
}

int CExecutorCounterFire::Segment()
{
	if ( !IsExecutorValid() )
	{
		return -1; // The executor is to be deleted
	}

	// Rocket salvos and sustained bombardment use different states but share this order.
	const CAICommand *pCurrent = pUnit->GetCurCmd();
	const bool bFiring = pCurrent && pCurrent->ToUnitCmd().nCmdType == ACTION_MOVE_COUNTER_FIRE;
	const NDb::SUnitSpecialAblityDesc *pSA = pUnit->GetUnitAbilityDesc( NDb::ABILITY_ANTIATRILLERY_FIRE );
	if ( !pSA )
	{
		ApplyBonus( false );
		return -1;
	}
	if ( state.eState == EASS_ACTIVE && !bFiring )
	{
		// A short salvo can finish between executor ticks. Only wait if the order is still queued.
		const CAICommand *pNext = pUnit->GetNextCommand();
		if ( pNext && pNext->ToUnitCmd().nCmdType == ACTION_MOVE_COUNTER_FIRE )
		{
			return GetNextTime();
		}

		state.eState = EASS_READY_TO_ON;
		state.bAutocast = false;
		ApplyBonus( false );
		UpdateState();
	}
	else
	{
		switch ( state.eState )
		{
			case EASS_SWITCHING_ON:
			{
				pCurrentTarget = nullptr;
				float fMinDist2 = fSearchRadius * fSearchRadius;
				for ( CAntiArtilleryManager::CIterator it( pUnit->GetParty() ); !it.IsFinished(); it.Iterate() )
				{
					const float fDist2 = fabs2( vSearchCenter - ( *it ).center );
					if ( fDist2 < fMinDist2 )
					{
						pCurrentTarget = it.GetAntiArtillery();
						fMinDist2 = fDist2;
					}
				}

				if ( pCurrentTarget )
				{
					vLastCirclePos = pCurrentTarget->GetLastRevealCenter( pUnit->GetParty() );
					timeLastHeard = pCurrentTarget->GetLastHeardTime( pUnit->GetParty() );
					theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_MOVE_COUNTER_FIRE, vLastCirclePos ), pUnit, true );
					state.eState = EASS_ACTIVE;
				}
				else
				{
					state.eState = EASS_READY_TO_ON;
				}

				ApplyBonus( state.eState == EASS_ACTIVE );
				UpdateState();
			}
			break;
			case EASS_ACTIVE: // Check if expired, retarget if necessary
			{
				if ( IsValid( pCurrentTarget ) ) // Target alive, check when it last shot.
				{
					timeLastHeard = pCurrentTarget->GetLastHeardTime( pUnit->GetParty() );
				}
				//otherwise, keep previous time

				if ( curTime - timeLastHeard >= pSA->nWorkTime ) // No activity for specified time
				{
					theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_COMMAND_STOP ), pUnit, false );
					state.eState = EASS_READY_TO_ON;
					ApplyBonus( false );
				}
				else if ( IsValid( pCurrentTarget ) )
				{ // Check if the circle moved since last time
					const CVec2 vOldPos( vLastCirclePos );
					vLastCirclePos = pCurrentTarget->GetLastRevealCenter( pUnit->GetParty() );

					if ( fabs2( vOldPos - vLastCirclePos ) > RETARGET_DELTA ) // Circle moved sufficiently, retarget
					{
						const CVec2 vNewPos = ( vLastCirclePos + vOldPos ) * 0.5f;
						SAIUnitCmd cmd( ACTION_MOVE_COUNTER_FIRE, vNewPos );
						theGroupLogic.UnitCommand( cmd, pUnit, true );
					}
				}
				UpdateState();
			}
			break;
			case EASS_READY_TO_ON:
			{
				if ( state.bAutocast ) //Start searching for target immediately
				{
					state.eState = EASS_SWITCHING_ON;
				}
			}
			break;
		}
	}

	return GetNextTime();
}

bool CExecutorCounterFire::NotifyEvent( const CExecutorEvent &event )
{
	//Filter out wrong calls
	if ( pUnit->GetUniqueId() != event.GetParam().nUnitID )
	{
		return false;
	}

	const CExecutorEventSpecialAbility *pEv = static_cast<const CExecutorEventSpecialAbility *>( &event );
	if ( pEv == 0 )
	{
		return false;
	}

	if ( pEv->GetAbility() != NDb::ABILITY_ANTIATRILLERY_FIRE )
	{
		return false;
	}
	//end - Filter out wrong calls

	switch ( event.GetParam().eEventID )
	{
		case EID_ABILITY_SET_TARGET:
		{
			const NDb::SUnitSpecialAblityDesc *pSA = pUnit->GetUnitAbilityDesc( NDb::ABILITY_ANTIATRILLERY_FIRE );
			if ( !pSA )
			{
				return false;
			}
			ApplyBonus( false );
			const CExecutorEventSpecialAbilitySetTarget *pEvSetTarget =
					static_cast<const CExecutorEventSpecialAbilitySetTarget *>( pEv );
			NI_ASSERT( pEvSetTarget, "Wrong event passed to executor (SetTarget expected)" );
			if ( !pEvSetTarget )
			{
				return false;
			}

			state.eState = EASS_SWITCHING_ON;
			state.bAutocast = false;

			vSearchCenter = pEvSetTarget->GetTargetCoords();
			fSearchRadius = pSA->fParameter; //Parameter in ability is search radius
		}
			return true;
		case EID_ABILITY_ACTIVATE_AUTOCAST:
		{
			CBasicGun *pGun = pUnit->GetFirstArtilleryGun();
			if ( !pGun )
			{
				return false;
			}
			ApplyBonus( false );
			vSearchCenter = pUnit->GetCenterPlain();
			fSearchRadius = pGun->GetFireRangeMax();

			state.bAutocast = true;
			state.eState = EASS_READY_TO_ON;
			UpdateState();
		}
			return true;
		case EID_ABILITY_DEACTIVATE:
		case EID_ABILITY_DEACTIVATE_AUTOCAST:
		{
			// Leaving the active state must remove its bonus before Segment loses that state.
			ApplyBonus( false );
			state.bAutocast = false;
			state.eState = EASS_READY_TO_ON;
			UpdateState();
		}
			return true;
		case EID_ABILITY_ENABLE:
		{
			ApplyBonus( false );
			state.eState = EASS_READY_TO_ON;
			state.bAutocast = false;
			UpdateState();
		}
			return true;
		case EID_ABILITY_DISABLE:
		{
			ApplyBonus( false );
			state.eState = EASS_DISABLE;
			state.bAutocast = false;
			UpdateState();
		}
			return true;
		default:
			break;
	}
	return false;
}

void CExecutorCounterFire::RegisterOnEvents( IExecutorContainer *pContainer )
{
	SExecutorEventParam par;
	par.nUnitID = pUnit->GetUniqueId();

	par.eEventID = EID_ABILITY_SET_TARGET;
	pContainer->RegisterOnEvent( this, par );

	par.eEventID = EID_ABILITY_ACTIVATE_AUTOCAST;
	pContainer->RegisterOnEvent( this, par );

	par.eEventID = EID_ABILITY_DEACTIVATE_AUTOCAST;
	pContainer->RegisterOnEvent( this, par );

	par.eEventID = EID_ABILITY_DEACTIVATE;
	pContainer->RegisterOnEvent( this, par );

	par.eEventID = EID_ABILITY_ENABLE;
	pContainer->RegisterOnEvent( this, par );

	par.eEventID = EID_ABILITY_DISABLE;
	pContainer->RegisterOnEvent( this, par );
}

REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1912D300, CExecutorCounterFire )
