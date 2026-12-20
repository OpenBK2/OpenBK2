#include "stdafx.h"

#include "AILogicInternal.h"
#include "AIUnitInfoForGeneral.h"
#include "Commands.h"
#include "Formation.h"
#include "GeneralAirForce.h"
#include "GeneralArtillery.h"
#include "GeneralConsts.h"
#include "GeneralHelper.h"
#include "GeneralIntendant.h"
#include "GeneralInternal.h"
#include "GeneralTasks.h"
#include "Misc/DetMath.h"
#include "Technics.h"
#include "TimeCounter.h"
#include "UnitCreation.h"
#include "UnitsIterators2.h"
#include "UnitStates.h"

//#include "..\Scene\Statistics.h"
#include "PlayerReinforcement.h"

#include "AILogic_export.h"

#include <cstdint>

extern CPlayerReinforcementArray theReinfArray;
extern NAI::CTimeCounter timeCounter;
extern NTimer::STime curTime;
extern CDiplomacy theDipl;
extern CUnitCreation theUnitCreation;

//BASIC_REGISTER_CLASS( AILOGIC, CGeneral );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1508D4B3, CGeneral );

//*******************************************************************
//*														CGeneral															*
//*******************************************************************

void CGeneral::EnumWorkers( const enum EForceType eType, IWorkerEnumerator *pEnumerator )
{
	//search trough reserve to give it to the task
	switch ( eType )
	{
		case FT_INFANTRY_IN_TRENCHES:
			EnumWorkersInternal( eType, pEnumerator, &infantryInTrenches );

			break;
		case FT_FREE_INFANTRY:
			EnumWorkersInternal( eType, pEnumerator, &infantryFree );

			break;
		case FT_SWARMING_TANKS:
			EnumWorkersInternal( eType, pEnumerator, &tanksFree );

			break;
		case FT_MOBILE_TANKS:
			EnumWorkersInternal( eType, pEnumerator, &tanksFree );

			break;
		case FT_STATIONARY_MECH_UNITS:
			EnumWorkersInternal( eType, pEnumerator, &stationaryTanks );

			break;
		case FT_TRUCK_REPAIR_BUILDING:
			EnumWorkersInternal( eType, pEnumerator, &transportsFree );
			break;

		default:
			NI_ASSERT( false, fmt::format( "wrong type asked from commander {}", int( eType ) ) );
			break;
	}
}

void CGeneral::CancelRequest( int nRequestID, enum EForceType eType )
{
	switch ( eType )
	{
		case FT_AIR_SCOUT:
		case FT_AIR_GUNPLANE:
			pAirForce->CancelRequest( nRequestID, eType );
			break;
		case FT_RECAPTURE_STORAGE:
		{
			//find desired task
			RequestedTasks::iterator it = requestedTasks.find( nRequestID );
			if ( it != requestedTasks.end() )
			{
				IGeneralTask *pTask = requestedTasks[nRequestID];
				pTask->CancelTask( this );
				requestIDs.Return( nRequestID );
				requestedTasks.erase( it );
			}
		}
		break;
		default:
			break;
	}
}

int /*request ID*/ CGeneral::RequestForSupport( const CVec2 &vSupportCenter, enum EForceType eType )
{
	switch ( eType )
	{
		case FT_AIR_SCOUT:
		case FT_AIR_GUNPLANE:
			return pAirForce->RequestForSupport( vSupportCenter, eType );
			break;
		case FT_RECAPTURE_STORAGE:
		{
			const int nID = requestIDs.Get();
			CGeneralTaskRecaptureStorage *pTask = new CGeneralTaskRecaptureStorage( vSupportCenter, this );
			requestedTasks[nID] = pTask;
			tasks.push_back( pTask );

			return nID;
		}
		break;
		default:
			break;
	}
	return 0;
}

void CGeneral::Give( CCommonUnit *pWorker, bool bFromReinforcement )
{
	if ( !pWorker || !pWorker->IsRefValid() || !pWorker->IsAlive() || !OwnsUnit( pWorker ) )
	{
		return;
	}

	// A trailer remains a target for the other side, but cannot take independent orders.
	if ( dynamic_cast<CTrailer *>( pWorker ) )
	{
		return;
	}

	const int nScriptID = dynamic_cast<CAILogic *>( Singleton<IAILogic>() )->GetScriptID( pWorker );
	if ( IsMobileReinforcement( nScriptID ) || ( bFromReinforcement && nScriptID == -1 ) )
	{
		controlledUnits.insert( pWorker->GetUniqueId() );
		if ( pWorker->IsFormation() )
		{
			CFormation *pFormation = checked_cast<CFormation *>( pWorker );
			if ( pFormation->GetState()->GetName() == EUSN_GUN_CAPTURE )
			{
				// don't consider gunners as infantry. they are pictures.
			}
			else if ( pFormation->IsInEntrenchment() ||
			          ( pFormation->GetNextCommand() &&
			            ( ACTION_COMMAND_IDLE_TRENCH == pFormation->GetNextCommand()->ToUnitCmd().nCmdType ||
			              ACTION_COMMAND_IDLE_BUILDING == pFormation->GetNextCommand()->ToUnitCmd().nCmdType ||
			              ACTION_COMMAND_ENTER == pFormation->GetNextCommand()->ToUnitCmd().nCmdType ) ) )
			{
				infantryInTrenches.push_back( checked_cast<CFormation *>( pWorker ) );
			}
			else
			{
				infantryFree.push_back( checked_cast<CFormation *>( pWorker ) );
			}
		}
		else
		{
			NI_ASSERT( dynamic_cast<CAIUnit *>( pWorker ) != 0, "Wrong unit passed" );
			CAIUnit *pUnit = checked_cast<CAIUnit *>( pWorker );
			const SUnitBaseRPGStats *pStats = pUnit->GetStats();

			if ( pStats->IsAviation() )
			{
				pAirForce->Give( pUnit );
			}
			// дальнобойные орудия
			else if ( pUnit->GetFirstArtilleryGun() != 0 )
			{
				if ( pUnit->GetStats()->IsArtillery() || pUnit->GetStats()->IsSPG() ||
				     pUnit->GetStats()->etype == RPG_TYPE_TRAIN_SUPER )
				{
					pGeneralArtillery->TakeArtillery( pUnit );
				}
			}
			else
			{
				if ( pStats->IsTransport() )
				{
					const int nWorkerScriptID = dynamic_cast<CAILogic *>( Singleton<IAILogic>() )->GetScriptID( pWorker );
					if ( IsMobileReinforcement( nWorkerScriptID ) || ( bFromReinforcement && nWorkerScriptID == -1 ) )
					{
						if ( pStats->etype == RPG_TYPE_TRN_CIVILIAN_AUTO )
						{
							// такая байда нафиг не нужна генералу
						}
						else if ( pStats->etype == RPG_TYPE_TRN_MILITARY_AUTO )
						{
							pIntendant->AddReiforcePosition( pUnit->GetCenterPlain(), pUnit->GetDirection() );
							pIntendant->Give( pUnit );
						}
						else
						{
							CAITransportUnit *pTransport = checked_cast<CAITransportUnit *>( pUnit );
							if ( !pTransport->IsMustTow() )
							{
								pIntendant->AddReiforcePosition( pUnit->GetCenterPlain(), pUnit->GetDirection() );
								pIntendant->Give( pWorker );
							}
							else
							{
								pGeneralArtillery->TakeTruck( pUnit );
							}
						}
					}
				}
				else
				{
					if ( bFromReinforcement ||
					     IsMobileReinforcement( dynamic_cast<CAILogic *>( Singleton<IAILogic>() )->GetScriptID( pWorker ) ) )
					{
						tanksFree.push_back( pWorker );
					}
					else
					{
						stationaryTanks.push_back( pWorker );
					}
				}
			}
		}
	}
}

void CGeneral::EraseLastSeen()
{
	int nStep = 10; // optimisation parameter;

	// if finished, start again
	if ( curProcessed == enemys.end() )
	{
		curProcessed = enemys.begin();
	}

	// убрать всех врагов, которых видели давно.
	for ( ; curProcessed != enemys.end() && nStep > 0; ++curProcessed )
	{
		--nStep;
		const CUnitTimeSeen &unitTimeSeen = curProcessed->second;
		if ( unitTimeSeen.second != -1 &&
		     curTime - unitTimeSeen.second > SGeneralConsts::TIME_DONT_SEE_ENEMY_BEFORE_FORGET )
		{
			erased.push_back( curProcessed->first );
		}
	}
	while ( !erased.empty() )
	{
		BalanceUpdate( BA_REMOVE_ENEMY, CAIUnit::GetUnitByUniqueID( *erased.begin() ) );
		enemys.erase( *erased.begin() );
		erased.pop_front();
	}
}

void CGeneral::Segment()
{
	if ( curTime > timeNextUpdate )
	{
		SGeneralHelper::RemoveNotOwned( &infantryInTrenches, this );
		SGeneralHelper::RemoveNotOwned( &infantryFree, this );
		SGeneralHelper::RemoveNotOwned( &tanksFree, this );
		SGeneralHelper::RemoveNotOwned( &stationaryTanks, this );
		SGeneralHelper::RemoveNotOwned( &transportsFree, this );

		EraseLastSeen();

		CCommander::Segment();

		pAirForce->Segment();

		// бомбардировака областей
		BombardmentSegment();
		pGeneralArtillery->Segment();
		if ( pIntendant )
		{
			pIntendant->Segment();
		}
		if ( theDipl.IsNetGame() || NGlobal::GetVar( "temp.general_reinforcement", true ) )
		{
			CheckAvailableReinforcement();
		}
		// Tasks have now released foreign/dead workers. Keep registration until this
		// cleanup so a same-tick transfer away and back cannot assign a unit twice.
		for ( auto it = controlledUnits.begin(); it != controlledUnits.end(); )
		{
			CCommonUnit *pUnit = GetObjectByUniqueIdSafe<CCommonUnit>( *it );
			CAIUnit *pAIUnit = dynamic_cast<CAIUnit *>( pUnit );
			const bool bOwnedTow = pAIUnit && pAIUnit->GetState() && pAIUnit->GetState()->GetName() == EUSN_BEING_TOWED &&
			                       OwnsUnit( pAIUnit->GetTruck() );
			if ( !pUnit || !pUnit->IsRefValid() || !pUnit->IsAlive() || ( !OwnsUnit( pUnit ) && !bOwnedTow ) )
			{
				it = controlledUnits.erase( it );
			}
			else
			{
				++it;
			}
		}

		timeNextUpdate = curTime + SGeneralConsts::GENERAL_UPDATE_PERIOD + NRandom::Random( 1000 );
		RecordRandomCall();

		//Singleton<IStatistics>()->UpdateEntry( "General: visible enemies", "" );
		//Singleton<IStatistics>()->UpdateEntry( "General: antiartillery circles", "" );
	}
}

void CGeneral::GiveCommandToBombardment()
{
	if ( 2 == cBombardmentType )
	{
		return;
	}

	const float fComparativeWeight =
			cBombardmentType == 1 ? SGeneralConsts::MIN_WEIGHT_TO_SEND_BOMBERS : SGeneralConsts::MIN_WEIGHT_TO_ARTILLERY_FIRE;
	// количество областей, среди которых кидать рандом
	int cnt = 0;
	CResistancesContainer::iterator iter = resContainer.begin();
	while ( cnt < 10 && !iter.IsFinished() && ( *iter ).GetWeight() >= fComparativeWeight )
	{
		const CVec2 vCellCenter = SResistance::GetResistanceCellCenter( ( *iter ).GetCellNumber() );
		if ( cBombardmentType == 1 || pGeneralArtillery->CanBombardRegion( vCellCenter ) )
		{
			++cnt;
		}

		iter.Iterate();
	}

	// можно бомбить
	if ( cnt > 0 )
	{
		const int nRegion = NRandom::Random( 1, cnt );
		RecordRandomCall();

		cnt = 0;
		iter = resContainer.begin();
		while ( cnt < nRegion )
		{
			const CVec2 vCellCenter = SResistance::GetResistanceCellCenter( ( *iter ).GetCellNumber() );
			if ( cBombardmentType == 1 || pGeneralArtillery->CanBombardRegion( vCellCenter ) )
			{
				++cnt;
			}
			if ( cnt < nRegion )
			{
				iter.Iterate();
			}
		}

		const CVec2 vCellCenter = SResistance::GetResistanceCellCenter( ( *iter ).GetCellNumber() );
		const float fRadius =
				SGeneralConsts::RESISTANCE_CELL_SIZE * SConsts::TILE_SIZE + NRandom::Random( 0, 2 ) * SConsts::TILE_SIZE;
		RecordRandomCall();

		CVec2 vCenter( VNULL2 );
		int nUnits = 0;
		bool bIsAntiArtilleryFight = false;
		for ( CUnitsIter<0, 3> unitsIter( nParty, EDI_ENEMY, vCellCenter, fRadius ); !unitsIter.IsFinished();
		      unitsIter.Iterate() )
		{
			CAIUnit *pUnit = *unitsIter;
			CAIUnitInfoForGeneral *pInfo = pUnit->GetUnitInfoForGeneral();

			// если послать бомберов или если это враг и его видели не так давно
			if ( cBombardmentType == 1 || curTime - pInfo->GetLastTimeOfVisibility() < pUnit->GetTimeToForget() )
			{
				if ( pInfo->IsLastVisibleAntiArt() )
				{
					bIsAntiArtilleryFight = true;
				}

				vCenter += pUnit->GetCenterPlain();
				++nUnits;
			}
		}

		if ( nUnits > 0 )
		{
			vCenter /= float( nUnits );

			if ( cBombardmentType == 1 )
			{
				if ( ( *iter ).IsWeightExceed() )
				{
					pAirForce->RequestForSupport( vCenter, FT_AIR_GUNPLANE, ( *iter ).GetCellNumber() );
				}
				pAirForce->RequestForSupport( vCenter, FT_AIR_BOMBER, ( *iter ).GetCellNumber() );
			}
			else
			{
				float fMaxDistance = 0;
				for ( CUnitsIter<0, 3> unitsIter( nParty, EDI_ENEMY, vCellCenter, fRadius ); !unitsIter.IsFinished();
				      unitsIter.Iterate() )
				{
					CAIUnit *pUnit = *unitsIter;
					CAIUnitInfoForGeneral *pInfo = pUnit->GetUnitInfoForGeneral();

					// если это враг и его видели не так давно
					if ( curTime - pInfo->GetLastTimeOfVisibility() < pUnit->GetTimeToForget() )
					{
						const float fDist = fabs( pUnit->GetCenterPlain() - vCenter );
						if ( fDist > fMaxDistance )
						{
							fMaxDistance = fDist;
						}

						// "забыть" о невидимых юнитах в этом радиусе
						if ( !pUnit->IsVisible( nParty ) )
						{
							pUnit->SetLastVisibleTime( 0 );
						}
					}
				}

				pGeneralArtillery->RequestForSupport( vCenter, fMaxDistance, bIsAntiArtilleryFight, ( *iter ).GetCellNumber() );
			}
		}
	}
}

void CGeneral::GiveResistances( IEnemyEnumerator *pEnumerator )
{
	if ( bSendReserves )
	{
		CResistancesContainer::iterator iter = resContainer.begin();
		while ( !iter.IsFinished() && ( *iter ).GetWeight() > SGeneralConsts::MIN_WEIGHT_TO_SEND_SWARM &&
		        pEnumerator->EnumResistances( *iter ) )
		{
			iter.Iterate();
		}
	}
}

const float Func( const float fX, const float fBound )
{
	//	return ( 1 - exp( -fX * 0.3 ) ) * fBound;

	// x <= f  -->  exp( k * ( x - f ) )
	// x > f   -->  2 - exp( -k * ( x - f ) )

	// точка смены - пятерная минимальная
	const float f = 5.0f;
	// угол касательной в точке f
	const float k = 2.0f;

	float func;
	if ( fX <= f )
	{
		func = NDetMath::Exp( k * ( fX - f ) );
	}
	else
	{
		func = 2 - NDetMath::Exp( -k * ( fX - f ) );
	}

	// сдвиг функции в ноль в нуле и в fBound в бесконечности
	func = ( func - NDetMath::Exp( -k * f ) ) / ( 2 - NDetMath::Exp( -k * f ) ) * fBound;

	return func;
}

void CGeneral::Bombardment()
{
	const float fComparativeWeight =
			cBombardmentType == 1 ? SGeneralConsts::MIN_WEIGHT_TO_SEND_BOMBERS : SGeneralConsts::MIN_WEIGHT_TO_ARTILLERY_FIRE;
	// количество областей, среди которых кидать рандом
	int cnt = 0;
	CResistancesContainer::iterator iter = resContainer.begin();
	while ( cnt < 10 && !iter.IsFinished() && ( *iter ).GetWeight() >= fComparativeWeight )
	{
		const CVec2 vCellCenter = SResistance::GetResistanceCellCenter( ( *iter ).GetCellNumber() );
		if ( cBombardmentType == 1 || pGeneralArtillery->CanBombardRegion( vCellCenter ) )
		{
			++cnt;
		}

		iter.Iterate();
	}

	// можно бомбить
	if ( cnt > 0 )
	{
		const int nRegion = NRandom::Random( 1, cnt );
		RecordRandomCall();

		cnt = 0;
		iter = resContainer.begin();
		while ( cnt < nRegion )
		{
			const CVec2 vCellCenter = SResistance::GetResistanceCellCenter( ( *iter ).GetCellNumber() );
			if ( cBombardmentType == 1 || pGeneralArtillery->CanBombardRegion( vCellCenter ) )
			{
				++cnt;
			}
			if ( cnt < nRegion )
			{
				iter.Iterate();
			}
		}

		const CVec2 vCellCenter = SResistance::GetResistanceCellCenter( ( *iter ).GetCellNumber() );
		const float fRadius =
				SGeneralConsts::RESISTANCE_CELL_SIZE * SConsts::TILE_SIZE + NRandom::Random( 0, 2 ) * SConsts::TILE_SIZE;
		RecordRandomCall();

		CVec2 vCenter( VNULL2 );
		int nUnits = 0;
		bool bIsAntiArtilleryFight = false;
		for ( CUnitsIter<0, 3> unitsIter( nParty, EDI_ENEMY, vCellCenter, fRadius ); !unitsIter.IsFinished();
		      unitsIter.Iterate() )
		{
			CAIUnit *pUnit = *unitsIter;
			CAIUnitInfoForGeneral *pInfo = pUnit->GetUnitInfoForGeneral();

			// если послать бомберов или если это враг и его видели не так давно
			if ( cBombardmentType == 1 || curTime - pInfo->GetLastTimeOfVisibility() < pUnit->GetTimeToForget() )
			{
				if ( pInfo->IsLastVisibleAntiArt() )
				{
					bIsAntiArtilleryFight = true;
				}

				vCenter += pUnit->GetCenterPlain();
				++nUnits;
			}
		}

		if ( nUnits > 0 )
		{
			vCenter /= float( nUnits );

			if ( cBombardmentType == 1 )
			{
				std::vector<EForceType> availFroces;
				if ( theReinfArray[nPlayer].HasReinforcement( NDb::RT_GROUND_ATTACK_PLANES ) )
				{
					availFroces.push_back( FT_AIR_GUNPLANE );
				}
				if ( theReinfArray[nPlayer].HasReinforcement( NDb::RT_BOMBERS ) )
				{
					availFroces.push_back( FT_AIR_BOMBER );
				}
				if ( !availFroces.empty() )
				{
					float fMaxDistance = 0;
					for ( CUnitsIter<0, 3> unitsIter( nParty, EDI_ENEMY, vCellCenter, fRadius ); !unitsIter.IsFinished();
					      unitsIter.Iterate() )
					{
						CAIUnit *pUnit = *unitsIter;
						CAIUnitInfoForGeneral *pInfo = pUnit->GetUnitInfoForGeneral();

						// если это враг и его видели не так давно
						if ( curTime - pInfo->GetLastTimeOfVisibility() < pUnit->GetTimeToForget() )
						{
							// "забыть" о невидимых юнитах в этом радиусе
							if ( !pUnit->IsVisible( nParty ) )
							{
								pUnit->SetLastVisibleTime( 0 );
							}
						}
					}
					pAirForce->RequestForSupport(
							vCenter, availFroces[NRandom::Random( 0, availFroces.size() - 1 )], ( *iter ).GetCellNumber() );
					RecordRandomCall();
				}
			}
			else
			{
				float fMaxDistance = 0;
				for ( CUnitsIter<0, 3> unitsIter( nParty, EDI_ENEMY, vCellCenter, fRadius ); !unitsIter.IsFinished();
				      unitsIter.Iterate() )
				{
					CAIUnit *pUnit = *unitsIter;
					CAIUnitInfoForGeneral *pInfo = pUnit->GetUnitInfoForGeneral();

					// если это враг и его видели не так давно
					if ( curTime - pInfo->GetLastTimeOfVisibility() < pUnit->GetTimeToForget() )
					{
						const float fDist = fabs( pUnit->GetCenterPlain() - vCenter );
						if ( fDist > fMaxDistance )
						{
							fMaxDistance = fDist;
						}

						// "забыть" о невидимых юнитах в этом радиусе
						if ( !pUnit->IsVisible( nParty ) )
						{
							pUnit->SetLastVisibleTime( 0 );
						}
					}
				}

				pGeneralArtillery->RequestForSupport( vCenter, fMaxDistance, bIsAntiArtilleryFight, ( *iter ).GetCellNumber() );
			}
		}
	}
}

void CGeneral::ArtilleryBombardment()
{
	cBombardmentType = 0;
	Bombardment();
}

void CGeneral::AviationBombardment()
{
	cBombardmentType = 1;
	Bombardment();
}

void CGeneral::BombardmentSegment()
{
	// allow tank swarm if weight is sufficient
	CResistancesContainer::iterator iter = resContainer.begin();
	if ( !iter.IsFinished() )
	{
		if ( curTime >= lastBombardmentCheck + 1000 )
		{
			const float fComparativeWeight =
					(std::min)( SGeneralConsts::MIN_WEIGHT_TO_ARTILLERY_FIRE, SGeneralConsts::MIN_WEIGHT_TO_SEND_BOMBERS );
			const SResistance &maxCell = *iter;
			const float fRatio = maxCell.GetWeight() / fComparativeWeight;
			const CVec2 vCellCenter = SResistance::GetResistanceCellCenter( maxCell.GetCellNumber() );

			bSendReserves = maxCell.GetWeight() >= SGeneralConsts::MIN_WEIGHT_TO_SEND_SWARM;

			// check if best region have sufficient weight to bombard it
			if ( fRatio >= 1.0f )
			{
				const float fProbability = Func( fRatio, 1 - SGeneralConsts::PROBABILITY_TO_SHOOT_AFTER_ARTILLERY_FIRE ) +
				                           SGeneralConsts::PROBABILITY_TO_SHOOT_AFTER_ARTILLERY_FIRE;
				// делится на 1000, т.к. проверка раз в секунду
				const float fProbNow =
						fProbability >= 1.0f
								? 1.0f
								: 1 - NDetMath::Exp( 1.0f / ( (float)SGeneralConsts::TIME_TO_ARTILLERY_FIRE / 1000.0f ) *
				                             NDetMath::Log( 1.0f - fProbability ) );

				// нужно стрелять
				const float fRand = NRandom::Random( 0.0f, 1.0f );
				RecordRandomCall();
				if ( fRand < fProbNow )
				{
					// check if artillery can reach
					if ( pGeneralArtillery->CanBombardRegion( vCellCenter ) )
					{
						// if it can - bombard region with artillery
						ArtilleryBombardment();
					}
					else
					{
						// else try send bombers or ground attack planes
						AviationBombardment();
					}
				}
			}
		}
	}
}

bool CGeneral::IsMobileReinforcement( int nGroupID ) const
{
	return mobileReinforcementGroupIDs.find( nGroupID ) != mobileReinforcementGroupIDs.end();
}

void CGeneral::GiveNewUnits( const std::list<CCommonUnit *> &pUnits, bool bFromReinforcement )
{
	typedef det_map<int, bool> Formations;
	Formations formations; // добавляемые формации

	// забрать все юниты, кроме солдат. солдат забирать формациями
	std::vector<CCommonUnit *> units;
	for ( CCommonUnit *pUnit : pUnits )
	{
		if ( pUnit && pUnit->IsRefValid() && pUnit->IsAlive() )
		{
			units.push_back( pUnit );
		}
	}
	std::sort( units.begin(),
	           units.end(),
	           []( const CCommonUnit *a, const CCommonUnit *b ) { return a->GetUniqueId() < b->GetUniqueId(); } );
	for ( CCommonUnit *pUnit : units )
	{
		if ( OwnsUnit( pUnit ) )
		{
			if ( pUnit->IsInFormation() && pUnit->GetFormation()->GetState()->GetName() != EUSN_GUN_CREW_STATE )
			{
				formations[pUnit->GetFormation()->GetUniqueId()] = true;
			}
			else
			{
				// A scripted spawn can notify us individually and again as a completed batch.
				if ( controlledUnits.find( pUnit->GetUniqueId() ) == controlledUnits.end() )
				{
					Give( pUnit, bFromReinforcement );
				}
				BalanceUpdate( BA_ADD_OWN, pUnit );
			}
		}
	}

	// забрать формации
	for ( Formations::iterator it = formations.begin(); it != formations.end(); ++it )
	{
		if ( CCommonUnit *pUnit = GetObjectByUniqueIdSafe<CCommonUnit>( it->first ) )
		{
			if ( controlledUnits.find( pUnit->GetUniqueId() ) == controlledUnits.end() )
			{
				Give( pUnit, bFromReinforcement );
			}
			BalanceUpdate( BA_ADD_OWN, pUnit );
		}
	}

	// another oppotunity to ask for worker for tasks
	for ( Tasks::iterator it = tasks.begin(); it != tasks.end(); ++it )
	{
		( *it )->AskForWorker( this, 0, true );
	}
}

void CGeneral::Init()
{
	bSendReserves = false;
	SGeneralConsts::Init( theDipl.IsNetGame() );
	pAirForce = new CGeneralAirForce( nParty, nPlayer, this );
	pGeneralArtillery = new CGeneralArtillery( this );
	pIntendant = new CGeneralIntendant( nPlayer, nParty, this );
	pIntendant->Init();

	tasks.push_back( new CGeneralTaskToSwarmToPoint( this ) );

	curProcessed = enemys.begin();

	InitRearManager();
}

void CGeneral::Init( const NDb::SAIGeneralSide &mapInfo )
{
	// создать список мобильных отрядов
	for ( int i = 0; i < mapInfo.mobileScriptIDs.size(); ++i )
	{
		mobileReinforcementGroupIDs.insert( mapInfo.mobileScriptIDs[i] );
	}
	nMaxAllowedMobileTanks = mapInfo.nMaxMobileTanks;

	Init();

	bool bReinforceCreated = false;

	for ( int i = 0; i < mapInfo.parcels.size(); ++i )
	{
		switch ( mapInfo.parcels[i].eType )
		{
			case EPATCH_DEFENCE: // защита патчей
			{
				CGeneralTaskToDefendPatch *pTask = new CGeneralTaskToDefendPatch;
				pTask->Init( mapInfo.parcels[i], this );
				pTask->AskForWorker( this, 0, true );
				tasks.push_back( pTask );
			}
			break;
			case EPATCH_REINFORCE:
			{
				bReinforceCreated = true;
				// манипулирование резервами
				CGeneralTaskToHoldReinforcement *pTask = new CGeneralTaskToHoldReinforcement( this );
				pTask->Init( mapInfo.parcels[i] );
				// notify Intendant about points to hold reinforcement.
				pIntendant->AddReiforcePositions( mapInfo.parcels[i] );
				pTask->AskForWorker( this, 0, true );
				tasks.push_back( pTask );
			}
			break;
			default:
				break;
		}
	}
	/*
	// there is no reinforcement positions. create one, MUST HAVE at leas one
	if ( !bReinforceCreated )
	{
		// манипулирование резервами
		CGeneralTaskToHoldReinforcement * pTask = new CGeneralTaskToHoldReinforcement;
		pTask->Init();
		pTask->AskForWorker( this, 0, true );
		tasks.push_back( pTask );
		pTask->SetEnemyConatiner( this );
	}*/
}

void CGeneral::SetAAVisible( class CAIUnit *pUnit, const bool bVisible )
{
	pAirForce->SetAAVisible( pUnit, bVisible );
	enemys[pUnit->GetUniqueId()] = CUnitTimeSeen( pUnit, bVisible ? -1 : curTime );
}

void CGeneral::SetUnitVisible( class CAIUnit *pUnit, const bool bVisible )
{
	const SUnitBaseRPGStats *pStats = pUnit->GetStats();
	if ( EDI_ENEMY == theDipl.GetDiplStatusForParties( pUnit->GetParty(), nParty ) )
	{
		if ( !pStats->IsAviation() )
		{
			if ( pStats->IsArtillery() )
			{
				// invisible artillery is cannot be supplied
			}
			if ( pUnit->CanShootToPlanes() )
			{
				SetAAVisible( pUnit, bVisible );
			}
			else
			{
				NI_ASSERT( pUnit->GetUniqueId(), "unit has zero unique ID" );
				enemys[pUnit->GetUniqueId()] = CUnitTimeSeen( pUnit, bVisible ? -1 : curTime );
			}
		}
		BalanceUpdate( BA_ADD_ENEMY, pUnit );
	}
	if ( pUnit->GetParty() == theDipl.GetNeutralParty() && pStats->IsArtillery() )
	{
		pIntendant->SetArtilleryVisible( pUnit, bVisible );
	}
}

void CGeneral::RemoveResistance( const CVec2 &vCenter )
{
	resContainer.RemoveExcluded( vCenter );
}

void CGeneral::AddResistance( const CVec2 &vCenter, const float fRadius )
{
	resContainer.AddExcluded( vCenter, fRadius );
}

void CGeneral::GiveEnemies( IEnemyEnumerator *pEnumerator )
{
	for ( CEnemyVisibility::iterator it = enemys.begin();
	      it != enemys.end() && pEnumerator->EnumEnemy( it->second.first );
	      ++it )
		;
}

void CGeneral::UpdateEnemyUnitInfo( CAIUnitInfoForGeneral *pInfo,
                                    const NTimer::STime lastVisibleTimeDelta,
                                    const CVec2 &vLastVisiblePos,
                                    const NTimer::STime lastAntiArtTimeDelta,
                                    const CVec2 &vLastVisibleAntiArtCenter,
                                    const float fDistToLastVisibleAntiArt )
{
	resContainer.UpdateEnemyUnitInfo( pInfo,
	                                  lastVisibleTimeDelta,
	                                  vLastVisiblePos,
	                                  lastAntiArtTimeDelta,
	                                  vLastVisibleAntiArtCenter,
	                                  fDistToLastVisibleAntiArt );
}

void CGeneral::UnitDied( class CCommonUnit *pUnit )
{
	controlledUnits.erase( pUnit->GetUniqueId() );
	pIntendant->UnitDead( pUnit );
	if ( theDipl.IsNetGame() )
	{
		// Aircraft affect the balance too, even though ground enemy memory excludes them.
		BalanceUpdate( BA_REMOVE_ENEMY, pUnit );
	}
	CEnemyVisibility::iterator it = enemys.find( pUnit->GetUniqueId() );
	if ( it != enemys.end() )
	{
		if ( curProcessed == it )
		{
			++curProcessed;
		}
		BalanceUpdate( BA_REMOVE_ENEMY, pUnit );
		enemys.erase( it );
	}
	else if ( pUnit->GetPlayer() != uint8_t( -1 ) && OwnsUnit( pUnit ) ) // Own unit died
	{
		BalanceUpdate( BA_REMOVE_OWN, pUnit );
	}
}

void CGeneral::UnitDied( CAIUnitInfoForGeneral *pInfo )
{
	UnitDied( pInfo->GetOwner() );

	if ( EDI_ENEMY == theDipl.GetDiplStatusForParties( pInfo->GetOwner()->GetParty(), nParty ) )
	{
		resContainer.UnitDied( pInfo );
		pAirForce->DeleteAA( pInfo->GetOwner() );
	}
	else
	{
		CAIUnit *pUnit = pInfo->GetOwner();
		CAIUnit *pTruck = pUnit->GetTruck();
		if ( pTruck && pTruck->IsRefValid() && pTruck->IsAlive() )
		{
			Give( pTruck );
		}
	}
}

void CGeneral::UnitChangedPosition( class CCommonUnit *pUnit, const CVec2 &vNewPos )
{
	if ( pUnit->IsFormation() || !checked_cast<CAIUnit *>( pUnit )->GetStats()->IsAviation() )
	{
		pIntendant->UnitChangedPosition( pUnit, vNewPos );
	}
}

void CGeneral::UnitAskedForResupply( class CCommonUnit *pUnit, const EResupplyType eType, const bool bSet )
{
	pIntendant->UnitAskedForResupply( pUnit, eType, bSet );
}

void CGeneral::UnitChangedParty( CAIUnit *pUnit, const int nNewParty )
{
	// Called before ownership changes. Remove only this general's old contributions.
	if ( OwnsUnit( pUnit ) )
	{
		BalanceUpdate( BA_REMOVE_OWN, pUnit );
	}
	if ( theDipl.IsNetGame() )
	{
		BalanceUpdate( BA_REMOVE_ENEMY, pUnit );
	}
	const auto enemy = enemys.find( pUnit->GetUniqueId() );
	if ( enemy != enemys.end() )
	{
		if ( curProcessed == enemy )
		{
			++curProcessed;
		}
		BalanceUpdate( BA_REMOVE_ENEMY, pUnit );
		enemys.erase( enemy );
	}
	resContainer.UnitChangedParty( pUnit->GetUnitInfoForGeneral() );
	pAirForce->DeleteAA( pUnit );
	pIntendant->UnitDead( pUnit );
}

void CGeneral::SetCellInUse( const int nResistanceCellNumber, bool bInUse )
{
	resContainer.SetCellInUse( nResistanceCellNumber, bInUse );
}

bool CGeneral::IsInResistanceCircle( const CVec2 &vPoint ) const
{
	return resContainer.IsInResistanceCircle( vPoint );
}

bool CGeneral::OwnsUnit( const CCommonUnit *pUnit ) const
{
	// Single-player maps historically share one general across an enemy side.
	return pUnit && pUnit->GetParty() == nParty && ( !theDipl.IsNetGame() || pUnit->GetPlayer() == nPlayer );
}
