#include "stdafx.h"

#include "AckManager.h"
#include "Artillery.h"
#include "B2AI.h"
#include "Building.h"
#include "Commands.h"
#include "Common_RTS_AI/PathFinder.h"
#include "CommonStates.h"
#include "DBAIConsts.h"
#include "Diplomacy.h"
#include "Entrenchment.h"
#include "ExecutorContainer.h"
#include "Formation.h"
#include "GlobalWarFog.h"
#include "GroupLogic.h"
#include "GroupMoveExecutor.h"
#include "Guns.h"
#include "HitsStore.h"
#include "NewUpdater.h"
#include "PathFinder.h"
#include "Probability.h"
#include "Soldier.h"
#include "System/Commands.h"
#include "System/Time.h"
#include "Technics.h"
#include "Turret.h"

#include "AILogic_export.h"

#include <cstdint>

#include <float.h>

REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1108D4DE, CMechAttackUnitState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1108D4CF, CFollowState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1108D49E, CCommonSwarmState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1108D4AF, CCommonAmbushState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1508D482, CCommonMoveToGridState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1508D494, CMechUnitRestState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x31130B80, CMoveByFormationState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1915DB80, CCommonPatrolState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x6B290001, CMechUseSpyglassState );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x6B290002, CMechRotateTurretState );
extern NTimer::STime curTime;
extern CDiplomacy theDipl;
extern CHitsStore theHitsStore;
extern CGroupLogic theGroupLogic;
extern CEventUpdater updater;
extern CAckManager theAckManager;

SPatrolWaypoints thePatrolWaypoints;
bool g_bAgressiveMovement = true;

START_REGISTER( CommonStatesVars )
REGISTER_VAR_EX( "aggressive_units", NGlobal::VarBoolHandler, &g_bAgressiveMovement, true, STORAGE_NONE );
FINISH_REGISTER

CMechRotateTurretState::CMechRotateTurretState( CAIUnit *pOwner, const CVec2 &point )
	: CStatusUpdatesHelper( EUS_ROTATE, pOwner )
	, pUnit( pOwner )
	, vPoint( point )
{
	// Fixed-wing aircraft must keep flying. Helicopters can hover like they do for Rotate.
	if ( !pUnit->GetStats()->IsAviation() || pUnit->GetStats()->eDBtype == NDb::DB_RPG_TYPE_AVIA_HELICOPTER )
	{
		pUnit->Stop();
	}
}

int CMechRotateTurretState::operator&( IBinSaver &saver )
{
	saver.Add( 1, static_cast<CStatusUpdatesHelper *>( this ) );
	saver.Add( 2, &pUnit );
	saver.Add( 3, &vPoint );
	saver.Add( 4, &angles );
	saver.Add( 5, &holdStart );
	saver.Add( 6, &holdDuration );
	return 0;
}

void CMechRotateTurretState::Segment()
{
	if ( !pUnit->IsOperable() )
	{
		TryInterruptState( nullptr );
		return;
	}
	// A queued move may have packed the artillery. Deployment controls the turrets until it finishes.
	if ( !pUnit->IsInstalled() )
	{
		auto *pArtillery = dynamic_cast<CArtillery *>( pUnit.GetPtr() );
		if ( pArtillery && pArtillery->IsUninstalled() )
		{
			pArtillery->InstallBack( false );
		}
		if ( !pArtillery || !pArtillery->IsInInstallAction() )
		{
			pUnit->SetCommandFinished();
		}
		return;
	}

	if ( angles.empty() )
	{
		InitStatus();
		for ( int i = 0; i < pUnit->GetNGuns(); ++i )
		{
			CBasicGun *pGun = pUnit->GetGun( i );
			const CTurret *pTurret = pGun ? pGun->GetTurret() : nullptr;
			if ( pTurret && pTurret->CanTurnHorizontally() )
			{
				// Stop tracking the previous target and start the normal idle return timer.
				pGun->StopFire();
			}
		}
		// Record each bearing once. Platform zero is the hull and each turret has its own pivot.
		bool bHasTarget = false;
		angles.reserve( pUnit->GetNTurrets() );
		for ( int i = 0; i < pUnit->GetNTurrets(); ++i )
		{
			CTurret *pTurret = pUnit->GetTurret( i );
			const CVec2 vOffset = vPoint - pUnit->GetGunCenter( 0, i + 1 );
			const bool bHasBearing = fabs2( vOffset ) > 0.0f;
			if ( pTurret->CanTurnHorizontally() )
			{
				pTurret->StopTracing();
				bHasTarget = bHasTarget || bHasBearing;
			}
			angles.push_back( bHasBearing ? pTurret->GetRelativeBearing( GetDirectionByVector( vOffset ) )
			                              : pTurret->GetHorCurAngle() );
		}
		// A click on the only pivot gives no direction to hold.
		if ( !bHasTarget )
		{
			TryInterruptState( nullptr );
			return;
		}
	}

	bool bFinished = true;
	for ( int i = 0; i < angles.size(); ++i )
	{
		CTurret *pTurret = pUnit->GetTurret( i );
		if ( pTurret->CanTurnHorizontally() && !pTurret->TurnWithinLimits( angles[i] ) )
		{
			bFinished = false;
		}
	}
	if ( !bFinished )
	{
		holdDuration = 0;
		return;
	}

	// Keep idle return pending until the slowest turret has held its reachable angle for the full interval.
	if ( holdDuration == 0 )
	{
		const IAILogic *pAI = Singleton<IAILogic>();
		const NDb::SAIGameConsts *pConsts = pAI ? pAI->GetAIConsts() : nullptr;
		holdStart = curTime;
		holdDuration = pConsts && pConsts->nRotateTurretHoldTime > 0 ? pConsts->nRotateTurretHoldTime : 0;
	}
	if ( curTime - holdStart >= holdDuration )
	{
		pUnit->SetCommandFinished();
	}
}

ETryStateInterruptResult CMechRotateTurretState::TryInterruptState( CAICommand *pCommand )
{
	for ( int i = 0; i < angles.size(); ++i )
	{
		CTurret *pTurret = pUnit->GetTurret( i );
		if ( pTurret->CanTurnHorizontally() && !pTurret->IsHorFinished() )
		{
			pTurret->StopHorTurning();
		}
	}
	pUnit->SetCommandFinished();
	return TSIR_YES_IMMIDIATELY;
}

int CMechUseSpyglassState::operator&( IBinSaver &saver )
{
	saver.Add( 1, static_cast<CStatusUpdatesHelper *>( this ) );
	saver.Add( 2, &pUnit );
	saver.Add( 3, &pTurret );
	saver.Add( 4, &vPoint2Look );
	saver.Add( 5, &bActive );
	saver.Add( 6, &bStarted );
	return 0;
}

CMechUseSpyglassState::CMechUseSpyglassState( CAIUnit *pOwner, const CVec2 &point )
	: CStatusUpdatesHelper( EUS_USE_SPY_GLASS, pOwner )
	, pUnit( pOwner )
	, vPoint2Look( point )
	, bActive( true )
{
	const auto *pStats = dynamic_cast<const NDb::SMechUnitRPGStats *>( pUnit->GetStats() );
	if ( pStats && pStats->pExtendedStats && !pStats->pExtendedStats->szBinocularsPlatform.empty() )
	{
		for ( int nPlatform = 0; nPlatform < pStats->GetPlatformsSize( pUnit->GetUniqueId() ); ++nPlatform )
		{
			if ( pStats->GetPlatform( pUnit->GetUniqueId(), nPlatform ).szRotatePoint ==
			     pStats->pExtendedStats->szBinocularsPlatform )
			{
				// Platform zero is the hull; unavailable turrets also fall back to the hull.
				if ( nPlatform > 0 && nPlatform <= pUnit->GetNTurrets() )
				{
					pTurret = pUnit->GetTurret( nPlatform - 1 );
				}
				break;
			}
		}
	}
}

void CMechUseSpyglassState::Segment()
{
	if ( !bActive || !IsValidObj( pUnit ) )
	{
		return;
	}
	CArtillery *pArtillery = dynamic_cast<CArtillery *>( pUnit.GetPtr() );
	if ( !bStarted )
	{
		// Start after the queue installs this state, so fog updates see the active binocular cone.
		pUnit->Stop();
		for ( int i = 0; i < pUnit->GetNGuns(); ++i )
		{
			pUnit->GetGun( i )->StopFire();
		}
		if ( pTurret )
		{
			pTurret->StopTracing();
			if ( !pArtillery || !pArtillery->IsInInstallAction() )
			{
				pTurret->TurnHor( pTurret->GetHorCurAngle() );
			}
		}
		pUnit->SendAcknowledgement( ACK_POSITIVE );
		pUnit->StartCamouflating();
		bStarted = true;
	}
	InitStatus();

	const CVec2 vToPoint = vPoint2Look - pUnit->GetCenterPlain();
	if ( fabs2( vToPoint ) > 0.0f )
	{
		const uint16_t wDirection = GetDirectionByVector( vToPoint );
		const uint16_t wRelative = wDirection - pUnit->GetFrontDirection();
		const uint16_t wLimit = pTurret ? (std::min)( pTurret->GetHorTurnConstraint(), uint16_t( 32768 ) ) : 0;
		// Passengers can lock a transport turret at its current angle; aim the hull around that offset.
		const bool bTurretLocked = pTurret && !pTurret->GetRotateTurretState();
		const uint16_t wHullDirection = wDirection - ( bTurretLocked ? pTurret->GetHorCurAngle() : 0 );
		const bool bNeedsHull = !pTurret || bTurretLocked || DirsDifference( wRelative, 0 ) > wLimit;
		if ( bNeedsHull && pUnit->CanRotate() && pUnit->IsIdle() && wHullDirection != pUnit->GetFrontDirection() &&
		     pUnit->CheckTurn( 1.0f, GetVectorByDirection( wHullDirection ), false, false ) )
		{
			// A limited turret may need hull rotation, but binoculars never translate the vehicle.
			if ( pArtillery )
			{
				// Towed guns must finish their normal packing sequence before rotating.
				if ( !pArtillery->IsInTankPit() )
				{
					pArtillery->TurnToDir( wHullDirection, false, true );
				}
			}
			else
			{
				pUnit->TurnToDirection( wHullDirection, false, true );
			}
		}
		if ( pTurret && pTurret->GetRotateTurretState() && ( !pArtillery || !pArtillery->IsInInstallAction() ) )
		{
			const uint16_t wTurretDirection = wDirection - pUnit->GetFrontDirection();
			const uint16_t wClamped = wTurretDirection <= 32768
			                              ? (std::min)( wTurretDirection, wLimit )
			                              : uint16_t( -(std::min)( 65536 - int( wTurretDirection ), int( wLimit ) ) );
			if ( pTurret->GetHorFinalAngle() != wClamped )
			{
				pTurret->TurnHor( wClamped );
			}
		}
	}
	// Turret interpolation advances even when the hull is stationary.
	pUnit->WarFogChanged();
}

ETryStateInterruptResult CMechUseSpyglassState::TryInterruptState( CAICommand *pCommand )
{
	bActive = false;
	if ( pTurret )
	{
		pTurret->StopHorTurning();
		pTurret->SetCanReturn();
	}
	pUnit->WarFogChanged();
	pUnit->SetCommandFinished();
	return TSIR_YES_IMMIDIATELY;
}

void CMechUseSpyglassState::AddSight( SWarFogUnitInfo *pInfo ) const
{
	if ( !bActive )
	{
		return;
	}
	SWarFogSight sight;
	sight.nRadius = int( (std::min)( SConsts::SPY_GLASS_RADIUS / SConsts::TILE_SIZE / AI_TILES_IN_VIS_TILE,
	                                 float( theWarFog.GetMaxRadius() ) ) );
	const uint16_t wFacing = pUnit->GetFrontDirection() + ( pTurret ? pTurret->GetHorCurAngle() : 0 );
	if ( SConsts::SPY_GLASS_ANGLE < 32768 )
	{
		sight.sector = SSector( wFacing - SConsts::SPY_GLASS_ANGLE, wFacing + SConsts::SPY_GLASS_ANGLE );
	}
	if ( sight.nRadius > 0 )
	{
		pInfo->specialSights.push_back( sight );
	}
}

//*******************************************************************
//*										  CMechAttackUnitState												*
//*******************************************************************

IUnitState *CMechAttackUnitState::Instance(
		CAIUnit *pOwner, CAIUnit *pEnemy, bool bAim, const bool bSwarmAttack, bool bStationaryAutoAttack )
{
	return new CMechAttackUnitState( pOwner, pEnemy, bAim, bSwarmAttack, bStationaryAutoAttack );
}

CMechAttackUnitState::CMechAttackUnitState(
		CAIUnit *_pOwner, CAIUnit *_pEnemy, bool _bAim, const bool _bSwarmAttack, bool _bStationaryAutoAttack )
	: CFreeFireManager( _pOwner )
	, lastShootCheck( 0 )
	, lastEnemyTile( -1, -1 )
	, bAim( _bAim )
	, wLastEnemyDir( 0 )
	, pEnemy( _pEnemy )
	, pUnit( _pOwner )
	, pGun( 0 )
	, bFinish( false )
	, bSwarmAttack( _bSwarmAttack )
	, bTurningToBest( false )
	, nBestAngle( -1 )
	, lastEnemyCenter( -1, -1 )
	, nEnemyParty( _pEnemy->GetParty() )
	, vEnemyCenter( _pEnemy->GetCenterPlain() )
	, wEnemyDir( _pEnemy->GetFrontDirection() )
	, eAttackType( EAT_POOR_PROB )
	, nBestSide( 0 )
	, state( ESAS_ESTIMATING )
	, bAllowMove( !_bStationaryAutoAttack && !_pOwner->IsInTankPit() &&
                ( g_bAgressiveMovement || theDipl.IsAIPlayer( _pOwner->GetPlayer() ) || bSwarmAttack ) )
	, bStationaryAutoAttack( _bStationaryAutoAttack )
{
	fProb.resize( 4, 0 );
	ResetTime( pEnemy );

	if ( bSwarmAttack )
	{
		//		pUnit->ResetTargetScan();
	}
	else
	{
		pUnit->ResetGunChoosing();
	}
}

void CMechAttackUnitState::FireToEnemy()
{
	FireNow();
	bAim = false;
	bTurningToBest = false;
}

void CMechAttackUnitState::StartAgain()
{
	if ( pGun )
	{
		if ( IsValidObj( pEnemy ) )
		{
			pGun->TraceAim( pEnemy );
		}
		//		pGun->StopTracing();
		pGun->StopFire();
	}

	pGun = 0;
	bTurningToBest = false;

	damageToEnemyUpdater.UnsetDamageFromEnemy( pEnemy );
}

void CMechAttackUnitState::TraceAim()
{
	if ( fabs2( pEnemy->GetCenter() - pUnit->GetCenter() ) <= 4 * sqr( pGun->GetFireRangeMax() ) )
	{
		if ( pGun->IsOnTurret() )
		{
			pGun->GetTurret()->Lock( pGun );
		}

		pGun->TraceAim( pEnemy );
	}
	//	else
	//		pGun->StopTracing();
}

bool CMechAttackUnitState::TurnToBestPos()
{
	if ( pGun->IsRelaxing() && bTurningToBest && nBestAngle != -1 )
	{
		pUnit->TurnToDirection( nBestAngle, false, true );
		return true;
	}
	else if ( pGun->IsRelaxing() && ( !bTurningToBest || bTurningToBest && nBestAngle != -1 ) )
	{
		if ( pUnit->IsMoving() )
		{
			pUnit->Stop();
		}

		if ( DirsDifference( pGun->GetGun().wDirection, 0 ) < 2 && pGun->IsOnTurret() && !pUnit->NeedDeinstall() &&
		     pGun->GetRestTimeOfRelax() > 0 && pUnit->IsIdle() )
		{
			const CVec2 vEnemyCenter = pEnemy->GetCenterPlain();
			if ( !bTurningToBest || fabs2( lastEnemyCenter - vEnemyCenter ) >= 200.0f )
			{
				bTurningToBest = true;
				const uint16_t wDirToEnemy = GetDirectionByVector( pEnemy->GetCenterPlain() - pUnit->GetCenterPlain() );
				if ( wDirToEnemy != 0 )
				{
					const uint16_t wFrontDir = pUnit->GetFrontDirection();
					const uint16_t wDirsDiff = DirsDifference( wDirToEnemy, wFrontDir );
					const int wBaseAngle = pGun->GetRestTimeOfRelax() * pUnit->GetTurnSpeed();
					const int wTurretAngle = pGun->GetRestTimeOfRelax() * pGun->GetRotateSpeed();

					const uint16_t wAngleOfTurn = (std::min)( wDirsDiff, uint16_t( (std::min)( wBaseAngle, wTurretAngle ) ) );

					if ( DirsDifference( wAngleOfTurn + wFrontDir, wDirToEnemy ) <
					     DirsDifference( wFrontDir - wAngleOfTurn, wDirToEnemy ) )
					{
						nBestAngle = uint16_t( wAngleOfTurn + wFrontDir );
					}
					else
					{
						nBestAngle = uint16_t( wFrontDir - wAngleOfTurn );
					}

					if ( DirsDifference( nBestAngle, wFrontDir ) > SConsts::MIN_ROTATE_ANGLE &&
					     pUnit->CanTurnToFrontDir( nBestAngle ) )
					{
						pGun->TurnToRelativeDir( pGun->GetGlobalDir() - nBestAngle );
						pUnit->TurnToDirection( nBestAngle, false, true );

						bAim = true;
					}
					else
					{
						nBestAngle = -1;
					}
				}
				else
				{
					nBestAngle = -1;
				}

				lastEnemyCenter = pEnemy->GetCenterPlain();
			}
			else if ( nBestAngle != -1 )
			{
				pUnit->TurnToDirection( nBestAngle, false, true );
			}
		}
		else
		{
			bTurningToBest = true;
			nBestAngle = -1;
		}

		return true;
	}
	else
	{
		return false;
	}
}

void CMechAttackUnitState::AnalyzeBruteMovingPosition()
{
	bool bTurn = true;
	const bool bIdle = pUnit->IsIdle();
	const bool bEnemyVisible = pEnemy->IsVisible( pUnit->GetParty() );
	const SVector vEnemyTile = AICellsTiles::GetTile( vEnemyCenter );
	const bool bCanShootToUnitWOMove = pGun->CanShootToUnitWOMove( pEnemy );

	if ( bIdle || bTurningToBest ||
	     curTime - lastShootCheck >= SHOOTING_CHECK && ( !bEnemyVisible || lastEnemyTile != vEnemyTile ) ||
	     bEnemyVisible && bCanShootToUnitWOMove )
	{
		TraceAim();

		// враг в зоне огня
		if ( bEnemyVisible && bCanShootToUnitWOMove )
		{
			if ( TurnToBestPos() )
			{
				bTurn = false;
			}
			else
			{
				FireToEnemy();
			}
		}
		else if ( pGun->TooCloseToFire( pEnemy ) )
		{
			pUnit->SendAcknowledgement( ACK_NOT_IN_FIRE_RANGE );
			StopFire();
		}
		else if ( pUnit->IsInTankPit() )
		{
			StopFire();
		}
		// позиция врага сменилась или уже стоим
		else if ( bIdle || lastEnemyTile != vEnemyTile )
		{
			CPtr<IStaticPath> pStaticPath;
			if ( bEnemyVisible )
			{
				pStaticPath = CreateStaticPathForAttack(
						pUnit, pEnemy, pGun->GetWeapon()->fRangeMin, pGun->GetFireRange( pEnemy->GetCenter().z ), 0.0f, false );
			}
			else
			{
				pStaticPath = CreateStaticPathToPoint( vEnemyCenter, VNULL2, pUnit, false, GetAIMap() );
			}

			bool bSent = false;
			if ( pStaticPath )
			{
				lastEnemyTile = vEnemyTile;
				bAim = true;
				bSent = pUnit->SendAlongPath( pStaticPath, VNULL2, true );
			}

			if ( !bSent )
			{
				pUnit->SendAcknowledgement( ACK_NEGATIVE_NOTIFICATION );
				StopFire();
			}
		}

		lastEnemyTile = vEnemyTile;
		lastShootCheck = curTime;
	}

	if ( bTurn )
	{
		bTurningToBest = false;
	}
}

bool CMechAttackUnitState::CanShootToEnemyNow() const
{
	return !pGun->IsRelaxing() && pGun->CanShootWOGunTurn( pEnemy, !bAim );
}

void CMechAttackUnitState::AnalyzeMovingPosition()
{
	bTurningToBest = false;
	const bool bIdle = pUnit->IsIdle();
	const bool bEnemyVisible = pEnemy->IsVisible( pUnit->GetParty() );
	const SVector enemyTile = AICellsTiles::GetTile( vEnemyCenter );

	if ( bEnemyVisible && curTime - lastShootCheck >= SHOOTING_CHECK && CanShootToEnemyNow() )
	{
		FireToEnemy();
	}
	else if ( bIdle || curTime - lastShootCheck >= SHOOTING_CHECK && ( !bEnemyVisible || lastEnemyTile != enemyTile ) )
	{
		TraceAim();

		// в зоне поиска пути к стороне
		if ( !bEnemyVisible || pGun->InGoToSideRange( pEnemy ) )
		{
			nBestSide = uint8_t( -1 );
			lastEnemyTile = SVector( -1, -1 );
			//			if ( IsValidObj( pGun ) )
			//				pGun->StopTracing();

			state = ESAS_MOVING_TO_SIDE;
		}
		// слишком близко
		else if ( pGun->TooCloseToFire( pEnemy ) )
		{
			pUnit->SendAcknowledgement( ACK_NOT_IN_FIRE_RANGE );
			StopFire();
		}
		// позиция врага сменилась или уже стоим, но далеко, чтобы идти к стороне
		else if ( bIdle || lastEnemyTile != enemyTile )
		{
			CPtr<IStaticPath> pStaticPath;
			if ( bEnemyVisible )
			{
				pStaticPath = CreateStaticPathForAttack(
						pUnit, pEnemy, pGun->GetWeapon()->fRangeMin, 2 * pGun->GetFireRange( pEnemy->GetCenter().z ), 0.0f, false );
			}
			else
			{
				pStaticPath = CreateStaticPathToPoint( vEnemyCenter, VNULL2, pUnit, false, GetAIMap() );
			}
			// путь до расстояния, достаточно близкого до юнита, чтобы оттуда потом бежать к стороне
			bool bSent = false;
			if ( pStaticPath )
			{
				lastEnemyTile = enemyTile;
				bAim = true;
				bSent = pUnit->SendAlongPath( pStaticPath, VNULL2, true );
			}

			if ( !bSent )
			{
				pUnit->SendAcknowledgement( ACK_NEGATIVE_NOTIFICATION );
				StopFire();
			}

			lastEnemyTile = pEnemy->GetCenterTile();
			lastShootCheck = curTime;
		}
	}
}

IStaticPath *CMechAttackUnitState::BestSidePath()
{
	IStaticPath *pBestPath = 0;
	const float fRangeMin = pGun->GetWeapon()->fRangeMin;
	const float fRangeMax = pGun->GetFireRange( pEnemy->GetCenter().z );

	float fMinLength = 1e10;
	float fBestProbability = -1;

	CVec2 posDir = pEnemy->GetDirectionVector();

	// цикл по всем направлениям
	for ( int i = 0; i < 4; ++i )
	{
		// можно пробить по этому направлению
		if ( pGun->CanBreach( pEnemy, i ) )
		{
			if ( eAttackType == EAT_GOOD_PROB && fProb[i] >= SConsts::GOOD_ATTACK_RPOBABILITY ||
			     eAttackType == EAT_POOR_PROB && fProb[i] >= fBestProbability )
			{
				// не CPtr, т.к. pPath не должен удаляться в случае, если он оптимален
				IStaticPath *pPath = CreateStaticPathForSideAttack(
						pUnit, pEnemy, posDir, fRangeMin, fRangeMax, 8.0f * SConsts::TILE_SIZE, 8192, false );

				if ( pPath != 0 )
				{
					if ( eAttackType == EAT_GOOD_PROB && pPath->GetLength() < fMinLength )
					{
						// чтобы удалился
						CPtr<IStaticPath> pGarbage = pBestPath;
						pBestPath = pPath;
						fMinLength = pPath->GetLength();
					}
					else if ( eAttackType == EAT_POOR_PROB &&
					          ( fProb[i] > fBestProbability || fProb[i] == fBestProbability && pPath->GetLength() < fMinLength ) )
					{
						// чтобы удалился
						CPtr<IStaticPath> pGarbage = pBestPath;
						pBestPath = pPath;
						fBestProbability = fProb[i];
						fMinLength = pPath->GetLength();
						nBestSide = i;
					}
					else
					{
						// чтоб удалился
						CPtr<IStaticPath> pGarbage = pPath;
					}
				}
			}
		}

		std::swap( posDir.x, posDir.y );
		posDir.x *= -1;
	}

	return pBestPath;
}

void CMechAttackUnitState::AnalyzeMovingToSidePosition()
{
	bool bTurn = true;
	const bool bEnemyVisible = pEnemy->IsVisible( pUnit->GetParty() );
	const SVector enemyTile = AICellsTiles::GetTile( vEnemyCenter );

	if ( !bEnemyVisible && pUnit->IsIdle() && !pEnemy->IsRevealed() )
	{
		StopFire();
		return;
	}

	// можно стрельнуть прямо сейчас, не поворачиваясь
	if ( bEnemyVisible && !pGun->IsRelaxing() && CanShootToEnemyNow() )
	{
		FireToEnemy();
	}
	// стоим или пора проверять позицию и враг сдвинулся или намного повернулся
	else
	{
		const bool bEnemyChangedPosition =
				bEnemyVisible &&
				( lastEnemyTile != enemyTile || DirsDifference( wEnemyDir, wLastEnemyDir ) >= ENEMY_DIR_TOLERANCE );

		// если стоим, или пора проверять позицию врага, и враг её поменял
		if ( pUnit->IsIdle() || bTurningToBest || curTime - lastShootCheck >= SHOOTING_CHECK && bEnemyChangedPosition )
		{
			TraceAim();

			// враг подставился удобной стороной брони к нам
			const bool bGoodSideToShoot =
					bEnemyVisible && eAttackType == EAT_GOOD_PROB &&
							fProb[pEnemy->GetUnitRect().GetSide( pUnit->GetCenterPlain() )] >= SConsts::GOOD_ATTACK_RPOBABILITY ||
					eAttackType == EAT_POOR_PROB && pEnemy->GetUnitRect().GetSide( pUnit->GetCenterPlain() ) == nBestSide;

			// можно выстрелить из этой позиции по хорошей по пробиваемости стороне; может быть, придётся повернуться
			if ( bGoodSideToShoot && pGun->CanShootToUnitWOMove( pEnemy ) )
			{
				// довернуться в хорошую позицию по пробиваемости, если сейчас relax у gun
				if ( TurnToBestPos() )
				{
					bTurn = false;
				}
				else
				{
					FireToEnemy();
					nBestAngle = -1;
				}
			}
			// стоим или враг сменил положение
			else if ( pUnit->IsIdle() || bEnemyChangedPosition )
			{
				// убежал слишком далеко
				if ( !pGun->InGoToSideRange( pEnemy ) )
				{
					state = ESAS_MOVING;
				}
				else if ( ( pUnit->GetStats()->eDBtype == DB_RPG_TYPE_SPG_ANTITANK   //Do not go to side
				            || pUnit->GetStats()->eDBtype == DB_RPG_TYPE_SPG_ASSAULT //if it is an SPG
				            || pUnit->GetStats()->eDBtype == DB_RPG_TYPE_SPG_SUPER ) //without a turret
				          && !pGun->IsOnTurret() )
				{
					state = ESAS_BRUTE_MOVING;
				}
				// в радиуса поиска пути к стороне
				else
				{
					CPtr<IStaticPath> pStaticPath;
					if ( bEnemyVisible )
					{
						pStaticPath = BestSidePath();
					}
					else
					{
						pStaticPath = CreateStaticPathToPoint( vEnemyCenter, VNULL2, pUnit, false, GetAIMap() );
					}

					bool bSent = false;
					if ( pStaticPath )
					{
						bAim = true;
						bSent = pUnit->SendAlongPath( pStaticPath, VNULL2, true );
					}
					else if ( pGun->CanBreakArmor( pEnemy ) )
					{
						state = ESAS_BRUTE_MOVING;
						bSent = true;
					}

					if ( !bSent )
					{
						pUnit->SendAcknowledgement( ACK_NEGATIVE_NOTIFICATION );
						StopFire();
					}
				}
			}

			lastShootCheck = curTime;
			lastEnemyTile = enemyTile;
			wLastEnemyDir = wEnemyDir;
		}
	}

	if ( bTurn )
	{
		bTurningToBest = false;
	}
}

bool CMechAttackUnitState::IsBruteMoving()
{
	const auto eType = pGun->GetShell().epiercingType;
	const int nMinPossiblePiercing = pGun->GetMinPossiblePiercing();
	return !bAllowMove || !pUnit->CanMove() ||
	       pEnemy->GetArmor( 0, eType ) <= nMinPossiblePiercing && pEnemy->GetArmor( 1, eType ) <= nMinPossiblePiercing &&
	           pEnemy->GetArmor( 2, eType ) <= nMinPossiblePiercing &&
	           pEnemy->GetArmor( 3, eType ) <= nMinPossiblePiercing;
}

void CMechAttackUnitState::CalculateProbabilitites()
{
	const float x0 = pGun->GetPiercing() - pGun->GetPiercingRandom();
	const float x1 = pGun->GetPiercing() + pGun->GetPiercingRandom();

	const auto eType = pGun->GetShell().epiercingType;
	eAttackType = EAT_POOR_PROB;
	for ( int i = 0; i < 4; ++i )
	{
		fProb[i] = CalculateProbability(
				x0, pEnemy->GetMinPossibleArmor( i, eType ), x1, pEnemy->GetMaxPossibleArmor( i, eType ) );
		NI_ASSERT( fProb[i] >= 0, "Wrong probability" );

		if ( fProb[i] >= SConsts::GOOD_ATTACK_RPOBABILITY )
		{
			eAttackType = EAT_GOOD_PROB;
		}
	}
}

void CMechAttackUnitState::StartStateWithGun( CBasicGun *_pGun )
{
	pGun = _pGun;

	damageToEnemyUpdater.UnsetDamageFromEnemy( pEnemy );

	pUnit->Lock( pGun );

	const bool bSPGCanShootWOMove = pUnit->GetStats()->IsSPG() && pGun->CanShootToUnitWOMove( pEnemy );

	if ( pEnemy->IsVisible( pUnit->GetParty() ) && ( !bAllowMove || pUnit->NeedDeinstall() || !pUnit->CanMove() ||
	                                                 pGun->IsBallisticTrajectory() || bSPGCanShootWOMove ) )
	{
		state = ESAS_SIMPLE_FIRING;
	}
	else if ( !bSPGCanShootWOMove )
	{
		if ( IsBruteMoving() )
		{
			state = ESAS_BRUTE_MOVING;
		}
		else
		{
			CalculateProbabilitites();
			state = ESAS_MOVING;
		}
	}
	else
	{
		FinishState();
	}
}

void CMechAttackUnitState::FinishState()
{
	StopFire();
	damageToEnemyUpdater.UnsetDamageFromEnemy( pEnemy );

	pUnit->SetCommandFinished();
}

void CMechAttackUnitState::Segment()
{
	if ( pUnit->IsInTankPit() )
	{
		// Cover also constrains explicit orders and movement phases restored from a saved game.
		bAllowMove = false;
		state = ESAS_SIMPLE_FIRING;
		if ( pGun && ( pGun->GetNAmmo() <= 0 || !pGun->CanShootToUnitWOMove( pEnemy ) ) )
		{
			StartAgain();
		}
	}

	if ( bStationaryAutoAttack )
	{
		// An autonomous shot never follows last-known positions or moves to improve its firing solution.
		if ( pUnit->GetBehaviourFire() != SBehaviour::EFAtWill || !pUnit->CanShoot() || !IsValidObj( pEnemy ) ||
		     !pEnemy->IsAlive() || pEnemy->GetHitPoints() <= 0.0f || !pEnemy->IsVisible( pUnit->GetParty() ) ||
		     theDipl.GetDiplStatus( pUnit->GetPlayer(), pEnemy->GetPlayer() ) != EDI_ENEMY ||
		     ( !pUnit->IsAggressiveAttacker() && !( pUnit->BlocksLooseAirAttacks() && pEnemy->GetStats()->IsAviation() ) ) )
		{
			FinishState();
			return;
		}
		if ( pGun && ( pGun->GetNAmmo() <= 0 || !pGun->CanShootToUnitWOMove( pEnemy ) ) )
		{
			StartAgain();
		}
	}

	if ( bFinish )
	{
		StopFire();
		pUnit->SetCommandFinished();
	}
	else if ( pGun == 0 )
	{
		if ( IsValidObj( pEnemy ) )
		{
			pUnit->ResetShootEstimator( pEnemy, false, pUnit->GetForbiddenGuns() );
			pGun = pUnit->GetBestShootEstimatedGun();
			if ( bStationaryAutoAttack && !pGun )
			{
				FinishState();
				return;
			}
			const EUnitAckType eReject = pUnit->GetGunsRejectReason();
			if ( !pGun && pUnit->IsInTankPit() )
			{
				// An attack order cannot implicitly leave cover or pursue the target's crew.
				pUnit->SendAcknowledgement( eReject );
				FinishState();
				return;
			}
			if ( pGun == 0 )
			{
				if ( pEnemy->GetStats()->IsArtillery() )
				{
					if ( CFormation *pFormation = checked_cast_ptr<CArtillery *>( pEnemy )->GetCrew() )
					{
						for ( int i = 0; i < pFormation->Size(); ++i )
						{
							theGroupLogic.InsertUnitCommand(
									SAIUnitCmd( ACTION_COMMAND_ATTACK_UNIT, ( *pFormation )[i]->GetUniqueId(), float( bSwarmAttack ) ),
									pUnit );
						}
					}
					else
					{
						pUnit->SendAcknowledgement( eReject );
					}
				}
				else
				{
					pUnit->SendAcknowledgement( eReject );
				}
			}
		}

		if ( pGun == 0 )
		{
			StopFire();
		}
		else
		{
			StartStateWithGun( pGun );
		}
	}
	else if ( !pGun || !pGun->IsFiring() && !pGun->CanShootToUnit( pEnemy ) )
	{
		StartAgain();
	}
	else if ( pGun->GetNAmmo() == 0 )
	{
		if ( pGun->GetShell().etrajectory == NDb::SWeaponRPGStats::SShell::TRAJECTORY_FLAME_THROWER ||
		     ( IsValidObj( pEnemy ) && ( pEnemy->GetStats()->IsArtillery() || pEnemy->GetArtilleryIfCrew() != 0 ) ) )
		{
			// An empty preferred weapon must hand these engagements back to the remaining guns.
			StartAgain();
		}
		else
		{
			StopFire();
		}
	}
	else
	{
		CFreeFireManager::Analyze( pUnit, pGun );
		damageToEnemyUpdater.SetDamageToEnemy( pUnit, pEnemy, pGun );

		if ( !pGun->IsFiring() )
		{
			if ( !IsValidObj( pEnemy ) || pEnemy == pUnit || pEnemy->GetParty() != nEnemyParty )
			{
				FinishState();
			}

			// если можно перевыбирать цель, то выбрать цель
			if ( bSwarmAttack )
			{
				const uint8_t nScanResult = pUnit->AnalyzeTargetScan( pEnemy, damageToEnemyUpdater.IsDamageUpdated(), false );
				if ( !bFinish && nScanResult == 2 && IsValidObj( pEnemy ) && pEnemy->IsAlive() )
				{
					const bool bArtilleryTarget = pEnemy->GetStats()->IsArtillery() || pEnemy->GetArtilleryIfCrew() != 0;
					bool bRefreshWeapons = bArtilleryTarget;
					if ( !bRefreshWeapons && pEnemy->IsInfantry() )
					{
						for ( int i = 0; i < pUnit->GetNGuns(); ++i )
						{
							if ( pUnit->GetGun( i )->GetShell().etrajectory ==
							     NDb::SWeaponRPGStats::SShell::TRAJECTORY_FLAME_THROWER )
							{
								bRefreshWeapons = true;
								break;
							}
						}
					}
					if ( bRefreshWeapons )
					{
						// Target scanning keeps a live current enemy without reevaluating its weapons.
						// Also reconsider artillery approaches at this cadence, without interrupting bursts.
						pUnit->ResetShootEstimator( pEnemy, false, pUnit->GetForbiddenGuns() );
						CBasicGun *pNewGun = pUnit->GetBestShootEstimatedGun();
						if ( pNewGun && pNewGun != pGun &&
						     ( bArtilleryTarget ||
						       pNewGun->GetShell().etrajectory == NDb::SWeaponRPGStats::SShell::TRAJECTORY_FLAME_THROWER ||
						       pGun->GetShell().etrajectory == NDb::SWeaponRPGStats::SShell::TRAJECTORY_FLAME_THROWER ) )
						{
							// Release only the old gun so secondary weapons can keep firing.
							pGun->StopFire();
							bAim = true;
							StartStateWithGun( pNewGun );
						}
					}
				}
			}
			else
			{
				CBasicGun *pNewGun = pUnit->AnalyzeGunChoose( pEnemy );
				if ( pNewGun != 0 && pNewGun != pGun )
				{
					StartStateWithGun( pNewGun );
				}
			}

			if ( !bFinish )
			{
				if ( pEnemy->IsVisible( pUnit->GetParty() ) || pEnemy->IsRevealed() )
				{
					vEnemyCenter = pEnemy->GetCenterPlain();
					wEnemyDir = pEnemy->GetFrontDirection();
				}
				switch ( state )
				{
					case ESAS_SIMPLE_FIRING:
						if ( !pEnemy->IsVisible( pUnit->GetParty() ) && !pEnemy->IsRevealed() )
						{
							FinishState();
						}
						else
						{
							const IAILogic *pAI = Singleton<IAILogic>();
							const NDb::SAIGameConsts *pConsts = pAI ? pAI->GetAIConsts() : nullptr;
							// Keep the first aim, then reuse the mobile attack's repeat-fire timing in a tank pit.
							if ( pUnit->IsInTankPit() && pConsts && pConsts->bDisableEntrenchmentReloadSlowdown )
							{
								FireToEnemy();
							}
							else
							{
								FireNow();
							}
						}

						break;
					case ESAS_BRUTE_MOVING:
						AnalyzeBruteMovingPosition();

						break;
					case ESAS_MOVING:
						AnalyzeMovingPosition();

						break;
					case ESAS_MOVING_TO_SIDE:
						AnalyzeMovingToSidePosition();

						break;
					default:
						break;
				}
			}
		}
	}
}

const CVec2 CMechAttackUnitState::GetPurposePoint() const
{
	if ( IsValidObj( pEnemy ) )
	{
		return pEnemy->GetCenterPlain();
	}
	else
	{
		return CVec2( -1.0f, -1.0f );
	}
}

ETryStateInterruptResult CMechAttackUnitState::TryInterruptState( CAICommand *pCommand )
{
	if ( !pCommand )
	{
		StopFire();
		pUnit->SetCommandFinished();
		return TSIR_YES_IMMIDIATELY;
	}

	const SAIUnitCmd &cmd = pCommand->ToUnitCmd();
	// An explicit order for the same target must be able to replace autonomous stationary fire.
	if ( cmd.nCmdType == ACTION_COMMAND_ATTACK_UNIT && GetObjectByCmd( cmd ) == pEnemy &&
	     ( !bStationaryAutoAttack || pCommand->IsStationaryAutoAttack() ) )
	{
		return TSIR_NO_COMMAND_INCOMPATIBLE;
	}

	if ( !IsValid( pGun ) || !pGun->IsBursting() )
	{
		StopFire();
		pUnit->SetCommandFinished();
		return TSIR_YES_IMMIDIATELY;
	}
	else
	{
		bFinish = true;
		return TSIR_YES_WAIT;
	}
}

void CMechAttackUnitState::FireNow()
{
	NI_ASSERT( pGun != 0, "Wrong gun descriptor" );

	pUnit->RegisterAsBored( ACK_BORED_ATTACK );

	pUnit->Stop();
	if ( pGun->IsOnTurret() )
	{
		pGun->GetTurret()->Lock( pGun );
	}
	// выстрелить
	pGun->StartEnemyBurst( pEnemy, bAim );
}

void CMechAttackUnitState::StopFire()
{
	if ( pGun != 0 )
	{
		//		pGun->StopTracing();

		if ( pUnit->IsMech() )
		{
			for ( int i = 0; i < pUnit->GetNGuns(); ++i )
			{
				pUnit->GetGun( i )->StopFire();
			}
		}
		else
		{
			pGun->StopFire();
		}

		if ( IsValidObj( pEnemy ) )
		{
			pGun->TraceAim( pEnemy );
		}
	}

	damageToEnemyUpdater.UnsetDamageFromEnemy( pEnemy );
	pUnit->UnRegisterAsBored( ACK_BORED_ATTACK );

	// CRAP: reset IgnoreAABB
	if ( pUnit->IsIgnoreAABBCoeff() )
	{
		pUnit->SetIgnoreAABBCoeff( false );
	}

	bFinish = true;
}

//*******************************************************************
//*									CCommonAttackCommonStatObjState									*
//*******************************************************************

CCommonAttackCommonStatObjState::CCommonAttackCommonStatObjState( CAIUnit *pOwner,
                                                                  CStaticObject *_pObj,
                                                                  bool _bSwarmAttack )
	: CFreeFireManager( pOwner )
	, pObj( _pObj )
	, pGun( 0 )
	, bAim( true )
	, bFinish( false )
	, bSwarmAttack( _bSwarmAttack )
	, nStartObjParty( theDipl.GetNParty( _pObj->GetPlayer() ) )
{
}

void CCommonAttackCommonStatObjState::StartAgain()
{
	if ( IsValid( pGun ) )
	{
		pGun->StopFire();
		pGun->StopTracing();
	}

	pGun = 0;
}

void CCommonAttackCommonStatObjState::FinishState()
{
	if ( GetUnit()->IsMech() )
	{
		for ( int i = 0; i < GetUnit()->GetNGuns(); ++i )
		{
			GetUnit()->GetGun( i )->StopFire();
		}
	}

	if ( IsValid( pGun ) )
	{
		pGun->StopFire();
		pGun->StopTracing();
	}

	GetUnit()->SetCommandFinished();
}

void CCommonAttackCommonStatObjState::AnalyzePosition( bool bPlanApproach )
{
	CAIUnit *pUnit = GetUnit();
	const bool bTankAttackingBuilding = pObj->GetObjectType() == ESOT_BUILDING && dynamic_cast<CTank *>( pUnit );
	if ( !bPlanApproach && !bTankAttackingBuilding )
	{
		return;
	}

	const CVec2 vAttackPoint = pObj->GetAttackCenter( pUnit->GetCenterPlain() );
	if ( pGun->CanShootToPointWOMove( vAttackPoint, 0.0f ) )
	{
		FireNow();
		bAim = false;
		return;
	}

	// Recheck the shot while driving, but keep the current path until the tank can fire or reaches its destination.
	if ( !bPlanApproach )
	{
		return;
	}
	const CVec3 vTarget( vAttackPoint, 0.0f );
	if ( pGun->TooCloseToFire( vTarget ) )
	{
		pUnit->SendAcknowledgement( ACK_NOT_IN_FIRE_RANGE );
		FinishState();
	}
	else if ( bSwarmAttack || g_bAgressiveMovement )
	{
		float fRangeMax = pGun->GetFireRange( 0 );
		if ( bTankAttackingBuilding && !pGun->InFireRange( vTarget ) )
		{
			// Movement can stop one waypoint short. Allow for a diagonal step and fire as soon as the gun is in range.
			fRangeMax = (std::max)( pGun->GetWeapon()->fRangeMin, fRangeMax - FP_SQRT_2 * SConsts::TILE_SIZE );
		}
		else
		{
			// A direct-fire tank already in range may still need to close to see the target.
			fRangeMax = (std::min)( fRangeMax, pUnit->GetSightRadius() );
		}
		if ( CPtr<IStaticPath> pStaticPath =
		         CreateStaticPathForStObjAttack( pUnit, pObj, pGun->GetWeapon()->fRangeMin, fRangeMax, false ) )
		{
			if ( pUnit->GetCenterTile() != pStaticPath->GetFinishTile() )
			{
				bAim = true;
			}

			pUnit->SendAlongPath( pStaticPath, VNULL2, true );
		}
		else
		{
			pUnit->SendAcknowledgement( ACK_NEGATIVE_NOTIFICATION );
			FinishState();
		}
	}
}

void CCommonAttackCommonStatObjState::AnalyzeShootingObj()
{
	const bool bIdle = GetUnit()->IsIdle();
	if ( bIdle && GetUnit()->IsMech() )
	{
		Analyze( GetUnit(), pGun );
	}
	AnalyzePosition( bIdle );
}

bool CCommonAttackCommonStatObjState::AttackUnits( CStaticObject *pObj )
{
	CAIUnit *pUnit = GetUnit();
	pUnit->ResetShootEstimator( 0, false, pUnit->GetForbiddenGuns() );

	ILoadableObject *pLoadObject;

	if ( pObj->GetObjectType() == ESOT_BUILDING )
	{
		pLoadObject = checked_cast<CBuilding *>( pObj );
	}
	else if ( pObj->GetObjectType() == ESOT_ENTRENCHMENT )
	{
		pLoadObject = checked_cast<CEntrenchment *>( pObj );
	}
	else
	{
		NI_ASSERT( false, "Wrong object to attack units inside" );
		return false;
	}

	pLoadObject->StartIterate();
	while ( !pLoadObject->IsIterateFinished() )
	{
		GetUnit()->AddUnitToShootEstimator( pLoadObject->GetIteratedUnit() );
		pLoadObject->Iterate();
	}

	if ( CAIUnit *pTarget = GetUnit()->GetBestShootEstimatedUnit() )
	{
		theGroupLogic.InsertUnitCommand( SAIUnitCmd( ACTION_COMMAND_ATTACK_UNIT, pTarget->GetUniqueId() ), GetUnit() );
		return true;
	}
	else
	{
		return false;
	}
}

void CCommonAttackCommonStatObjState::Segment()
{
	if ( !IsValid( pGun ) )
	{
		if ( IsValidObj( pObj ) )
		{
			// обстрел всего объекта из чего-нибудь тяжёлого
			pGun = 0;
			EUnitAckType eRejectFireToObjReason = ACK_NONE;
			if ( pObj->GetObjectType() != ESOT_ENTRENCHMENT )
			{
				pGun = GetUnit()->ChooseGunForStatObjWOTime( pObj );
				if ( pGun == 0 )
				{
					eRejectFireToObjReason = GetUnit()->GetGunsRejectReason();
				}
				else if ( pGun->GetShell().etrajectory == NDb::SWeaponRPGStats::SShell::TRAJECTORY_GRENADE )
				{
					if ( !( GetUnit()->GetNGuns() > 1 && GetUnit()->GetGun( 0 )->GetNAmmo() == 0 ||
					        fabs2( pObj->GetAttackCenter( GetUnit()->GetCenterPlain() ) - GetUnit()->GetCenterPlain() ) <
					                sqr( SConsts::MAX_DISTANCE_TO_THROW_GRENADE ) &&
					            pObj->GetHitPoints() < 100.0f ) )
					{
						pGun = 0;
					}
				}
			}

			if ( GetUnit()->GetCurCmd() && !GetUnit()->GetCurCmd()->IsFromAI() && GetUnit()->IsInTankPit() &&
			     ( GetUnit()->GetGunsRejectReason() == ACK_NOT_IN_FIRE_RANGE ) )
			{
				theGroupLogic.InsertUnitCommand( SAIUnitCmd( ACTION_MOVE_LEAVE_SELF_ENTRENCH ), GetUnit() );
				return;
			}

			// здание целиком не обстрелять, но внутри могут быть люди
			if ( pGun == 0 )
			{
				if ( pObj->GetObjectType() == ESOT_BUILDING || pObj->GetObjectType() == ESOT_ENTRENCHMENT )
				{
					// юнитов внутри обстрелять нельзя
					if ( !AttackUnits( pObj ) )
					{
						if ( pObj->GetObjectType() == ESOT_ENTRENCHMENT )
						{
							GetUnit()->SendAcknowledgement( ACK_NEGATIVE );
						}
						else
						{
							GetUnit()->SendAcknowledgement( GetUnit()->GetGunsRejectReason() );
						}

						GetUnit()->SetCommandFinished();
					}
				}
				else
				{
					GetUnit()->SendAcknowledgement( eRejectFireToObjReason );
					GetUnit()->SetCommandFinished();
				}
			}
			else
			{
				GetUnit()->Lock( pGun );
				AnalyzePosition( true );
			}
		}
		else
		{
			FinishState();
		}
	}
	// не момент стрельбы
	else if ( !pGun->IsBursting() &&
	          ( !IsValidObj( pObj ) || bFinish || theDipl.GetNParty( pObj->GetPlayer() ) != nStartObjParty ) )
	{
		FinishState();
	}
	else if ( !pGun->IsFiring() )
	{
		// если объект разрушен
		if ( !IsValidObj( pObj ) || bFinish || theDipl.GetNParty( pObj->GetPlayer() ) != nStartObjParty )
		{
			FinishState();
		}
		else if ( pGun->GetNAmmo() == 0 )
		{
			StartAgain();
		}
		else
		{
			AnalyzeShootingObj();
		}
	}
}

const CVec2 CCommonAttackCommonStatObjState::GetPurposePoint() const
{
	CCommonUnit *pUnit = GetUnit();
	if ( IsValidObj( pObj ) && pUnit && pUnit->IsRefValid() && pUnit->IsAlive() )
	{
		return pObj->GetAttackCenter( pUnit->GetCenterPlain() );
	}
	else
	{
		return CVec2( -1.0f, -1.0f );
	}
}

//*******************************************************************
//*												CMechUnitRestState												*
//*******************************************************************

IUnitState *CMechUnitRestState::Instance( class CAIUnit *pUnit,
                                          const CVec2 &guardPoint,
                                          const uint16_t wDir,
                                          const bool bFinishWnenCanMove,
                                          const float _fTimeToWait )
{
	return new CMechUnitRestState( pUnit, guardPoint, wDir, bFinishWnenCanMove, _fTimeToWait );
}

CMechUnitRestState::CMechUnitRestState( CAIUnit *_pUnit,
                                        const CVec2 &_guardPoint,
                                        const uint16_t _wDir,
                                        const bool _bFinishWnenCanMove,
                                        const float _fTimeToWait )
	: pUnit( _pUnit )
	, CCommonRestState( _guardPoint, _wDir, _pUnit, _fTimeToWait )
	, bFinishWhenCanMove( _bFinishWnenCanMove )
{
	pUnit->StartCamouflating();
}

void CMechUnitRestState::Segment()
{
	//CRAP{ FIRST TEST
	//pUnit->SetCoordWOUpdate( CVec3(pUnit->GetCenter().x + 0.1f, pUnit->GetCenter().y + 0.1f, 0) );
	//pUnit->TurnToDir( pUnit->GetDirection() + 20, false );
	//CRAP}

	if ( pUnit->GetStats()->etype != RPG_TYPE_ART_ROCKET || theDipl.IsAIPlayer( pUnit->GetPlayer() ) )
	{
		CCommonRestState::Segment();
	}

	AnalyzeUnderFire( pUnit );

	if ( bFinishWhenCanMove && pUnit->CanMove() )
	{
		pUnit->SetCommandFinished();
	}
}

ETryStateInterruptResult CMechUnitRestState::TryInterruptState( class CAICommand *pCommand )
{
	//if ( bFinishWhenCanMove )
	//return TSIR_YES_WAIT;

	pUnit->UnRegisterAsBored( ACK_BORED_IDLE );

	for ( int i = 0; i < pUnit->GetNTurrets(); ++i )
	{
		//		pUnit->GetTurret( i )->StopTracing();
		pUnit->GetTurret( i )->SetCanReturn();
	}

	pUnit->SetCommandFinished();
	return TSIR_YES_IMMIDIATELY;
}

//*******************************************************************
//*												CCommonRestState													*
//*******************************************************************

extern CExecutorContainer theExecutorContainer;

CCommonRestState::CCommonRestState( const CVec2 &_guardPoint,
                                    const uint16_t _wDir,
                                    CCommonUnit *_pUnit,
                                    const float fTimeToWait )
	: pUnit( _pUnit )
	, nextMove( 0 )
	, guardPoint( _guardPoint )
	, wDir( _wDir )
	, startMoveTime( curTime )
	, bWait( fTimeToWait >= 0 )
	, timeToFinishState( fTimeToWait >= 0 ? curTime + fTimeToWait * 1000 : 0 )
{
	ResetTime( pUnit );
	pUnit->ResetTargetScan();
	pUnit->Stop();

	if ( _pUnit )
	{
		SExecutorEventParam par( EID_START_IDLE, 0, pUnit->GetUniqueId() ); //Report to executors
		theExecutorContainer.RaiseEvent( par );
	}

	bScanned = pUnit->IsFormation();
}

bool CCommonRestState::IsRestState() const
{
	return !bWait || curTime >= timeToFinishState;
}

void CCommonRestState::Segment()
{
	if ( guardPoint.x == -1 )
	{
		guardPoint = pUnit->GetCenterPlain();
		wDir = pUnit->GetFrontDirection();

		if ( pUnit->GetCurCmd() == 0 )
		{
			theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_COMMAND_GUARD, guardPoint, wDir ), pUnit, false );
		}
		else
		{
			pUnit->GetCurCmd()->ToUnitCmd().vPos = guardPoint;
			pUnit->GetCurCmd()->ToUnitCmd().fNumber = wDir;
		}
	}

	bool bTargetFound = false;
	if ( !pUnit->IsFormation() )
	{
		uint8_t cResult = pUnit->AnalyzeTargetScan( 0, false, false );
		if ( cResult & 2 )
		{
			bScanned = true;
		}
		bTargetFound = cResult & 1;
	}

	if ( bWait )
	{
		if ( curTime >= timeToFinishState )
		{
			pUnit->SetCommandFinished();
		}
		else
		{
			return;
		}
	}

	if ( !bTargetFound )
	{
		if ( bScanned && curTime >= nextMove && pUnit->CanMoveForGuard() && pUnit->IsIdle() )
		{
			const CVec2 vUnitCenter = pUnit->GetCenterPlain();

			if ( pUnit->IsInFollowState() &&
			     fabs( vUnitCenter - pUnit->GetFollowedUnit()->GetCenterPlain() ) >= SConsts::FOLLOW_GO_RADIUS )
			{
				theGroupLogic.UnitCommand(
						SAIUnitCmd( ACTION_COMMAND_FOLLOW_NOW, pUnit->GetFollowedUnit()->GetUniqueId() ), pUnit, false );
			}
			else if ( curTime <= startMoveTime + 10000 )
			{
				const float fDistToGuardPoint = fabs( guardPoint - vUnitCenter );
				const bool bTooFar = fDistToGuardPoint > 2.0f * (int)SConsts::TILE_SIZE;

				bool bSent = false;
				if ( bTooFar )
				{
					CPtr<IStaticPath> pStaticPath = CreateStaticPathToPoint( guardPoint, VNULL2, pUnit, false, GetAIMap() );
					if ( pStaticPath )
					{
						const float fNewDistToGuardPoint = fabs( pStaticPath->GetFinishPoint() - guardPoint );
						if ( fNewDistToGuardPoint < fDistToGuardPoint - 2 * SConsts::TILE_SIZE &&
						     fabs2( pStaticPath->GetFinishPoint() - pUnit->GetCenterPlain() ) >= sqr( 2.0f * SConsts::TILE_SIZE ) )
						{
							pUnit->SendAlongPath( pStaticPath, VNULL2, true );
							bSent = true;
						}
					}
				}
				else if ( ( pUnit->GetTurnSpeed() > 0 || pUnit->IsFormation() ) &&
				          DirsDifference( pUnit->GetFrontDirection(), wDir ) > 3000 && pUnit->CanTurnToFrontDir( wDir ) )
				{
					theGroupLogic.UnitCommand(
							SAIUnitCmd( ACTION_COMMAND_ROTATE_TO, vUnitCenter + GetVectorByDirection( wDir ) ), pUnit, false );
					theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_COMMAND_GUARD, vUnitCenter, wDir ), pUnit, true );
					bSent = true;
				}

				if ( !bSent )
				{
					pUnit->RegisterAsBored( ACK_BORED_IDLE );
					pUnit->FreezeByState( true );
				}
				else
				{
					pUnit->UnRegisterAsBored( ACK_BORED_IDLE );
				}
			}

			nextMove = curTime + NRandom::Random( 2000, 6000 );
			RecordRandomCall();
		}
	}
}

ETryStateInterruptResult CCommonRestState::TryInterruptState( class CAICommand *pCommand )
{
	pUnit->UnRegisterAsBored( ACK_BORED_IDLE );
	pUnit->SetCommandFinished();

	if ( pCommand )
	{
		SExecutorEventParam par( EID_STOP_IDLE, 0, pUnit->GetUniqueId() ); //Report to executors
		theExecutorContainer.RaiseEvent( par );
	}

	return TSIR_YES_IMMIDIATELY;
}

//*******************************************************************
//*												CCommonAmbushState												*
//*******************************************************************

IUnitState *CCommonAmbushState::Instance( CCommonUnit *pUnit )
{
	return new CCommonAmbushState( pUnit );
}

CCommonAmbushState::CCommonAmbushState( CCommonUnit *_pUnit )
	: pUnit( _pUnit )
	, pTarget( 0 )
	, eState( EAS_COMMON )
{
	pUnit->Stop();
	//	pUnit->SetAmbush();
	startTime = curTime;
	lastCheckTime = curTime;
	lastVisibleCheck = curTime;
	pUnit->RegisterAsBored( ACK_BORED_IDLE );

	theGroupLogic.UnitSetToAmbush( pUnit );
}

void CCommonAmbushState::CommonState()
{
	bool bAttack = false;
	if ( curTime - lastCheckTime >= AMBUSH_CHECK && ( pGun == 0 || !pGun->IsFiring() ) )
	{
		lastCheckTime = curTime;
		CAIUnit *pTargetLookingFor = 0;
		CBasicGun *pGunLookingFor = 0;
		if ( pUnit->GetBehaviourFire() == SBehaviour::EFAtWill )
		{
			pUnit->LookForTarget( 0, false, &pTargetLookingFor, &pGunLookingFor );
		}
		pTarget = pTargetLookingFor;
		pGun = pGunLookingFor;
		if ( pTarget != 0 )
		{
			if ( pGun != 0 )
			{
				pGun->DontShoot();
				pGun->StartEnemyBurst( pTarget, true );
			}
		}
	}
	if ( curTime - lastVisibleCheck >= VISIBLE_CHECK )
	{
		lastVisibleCheck = curTime;
		if ( pUnit->GetParty() != theDipl.GetNeutralParty() && pUnit->IsVisible( 1 - pUnit->GetParty() ) )
		{
			bAttack = true;
		}
	}

	if ( !bAttack )
	{
		pUnit->FreezeByState( true );
	}

	if ( bAttack )
	{

		int nSpecialGroup = pUnit->GetSpecialGroup();
		if ( nSpecialGroup == 0 && pUnit->IsInFormation() )
		{
			nSpecialGroup = pUnit->GetFormation()->GetSpecialGroup();
		}

		if ( nSpecialGroup == 0 )
		{
			if ( pTarget != 0 && pUnit->GetBehaviourFire() == SBehaviour::EFAtWill )
			{
				theGroupLogic.UnitCommand(
						SAIUnitCmd( ACTION_COMMAND_ATTACK_UNIT, pTarget->GetUniqueId(), float( 1 ) ), pUnit, false );
			}
			else
			{
				theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_COMMAND_STOP_THIS_ACTION ), pUnit, false );
			}
		}
		else
		{
			std::list<CPtr<CCommonUnit>> groupUnits;
			for ( int iter = theGroupLogic.BeginGroup( nSpecialGroup ); iter != theGroupLogic.EndGroup();
			      iter = theGroupLogic.Next( iter ) )
			{
				groupUnits.push_back( theGroupLogic.GetGroupUnit( iter ) );
			}

			if ( pTarget != 0 && pUnit->GetBehaviourFire() == SBehaviour::EFAtWill )
			{
				theGroupLogic.UnitCommand(
						SAIUnitCmd( ACTION_COMMAND_ATTACK_UNIT, pTarget->GetUniqueId(), float( 1 ) ), pUnit, false );
			}
			else
			{
				theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_COMMAND_STOP_THIS_ACTION ), pUnit, false );
			}

			for ( std::list<CPtr<CCommonUnit>>::iterator iter = groupUnits.begin(); iter != groupUnits.end(); ++iter )
			{
				CCommonUnit *pGroupUnit = *iter;
				if ( pUnit != pGroupUnit && IsValidObj( pGroupUnit ) && pGroupUnit->GetState()->GetName() == EUSN_AMBUSH )
				{
					CAIUnit *pTarget = checked_cast<CCommonAmbushState *>( pGroupUnit->GetState() )->GetTarget();

					if ( pTarget != 0 && pGroupUnit->GetBehaviourFire() == SBehaviour::EFAtWill )
					{
						theGroupLogic.UnitCommand(
								SAIUnitCmd( ACTION_COMMAND_ATTACK_UNIT, pTarget->GetUniqueId(), float( 1 ) ), pGroupUnit, false );
					}
					else
					{
						theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_COMMAND_STOP_THIS_ACTION ), pGroupUnit, false );
					}
				}
			}

			if ( pUnit->GetSpecialGroup() )
			{
				theGroupLogic.UnregisterSpecialGroup( pUnit->GetSpecialGroup() );
			}
		}
	}
}

void CCommonAmbushState::FiringState()
{
	if ( pGun == 0 || !pGun->IsFiring() )
	{
		pUnit->SetCommandFinished();
	}
}

void CCommonAmbushState::Segment()
{
	//if ( curTime - startTime >= pUnit->GetTimeToCamouflage() && eState != EAS_FIRING )
	//pUnit->SetCamoulfage();

	switch ( eState )
	{
		case EAS_COMMON:
			CommonState();

			break;
		case EAS_FIRING:
			FiringState();

			break;
	}
}

ETryStateInterruptResult CCommonAmbushState::TryInterruptState( CAICommand *pCommand )
{
	if ( pCommand && pCommand->ToUnitCmd().nCmdType == ACTION_COMMAND_AMBUSH )
	{
		return TSIR_NO_COMMAND_INCOMPATIBLE;
	}

	if ( pUnit->GetParty() != theDipl.GetNeutralParty() && pUnit->IsVisible( 1 - pUnit->GetParty() ) )
	{
		pUnit->RemoveCamouflage( ECRR_USER_COMMAND );
	}

	//	pUnit->RemoveAmbush();
	theGroupLogic.DelUnitFromSpecialGroup( pUnit );

	for ( int i = 0; i < pUnit->GetNGuns(); ++i )
	{
		pUnit->GetGun( i )->CanShoot();
	}

	// если следующая команда - стрелять по юниту, который мы отслеживали
	//CAICommand *pCommand = pUnit->GetNextCommand();
	if ( pCommand != 0 && pCommand->ToUnitCmd().nCmdType == ACTION_COMMAND_ATTACK_UNIT &&
	     pTarget->GetUniqueId() == pCommand->ToUnitCmd().nObjectID )
	{
		// целиться не надо
		pCommand->ToUnitCmd().fNumber = 1;
		eState = EAS_FIRING;
	}
	else
	{
		pUnit->SetCommandFinished();
	}

	pUnit->UnRegisterAsBored( ACK_BORED_IDLE );

	return TSIR_YES_IMMIDIATELY;
}

const CVec2 CCommonAmbushState::GetPurposePoint() const
{
	if ( pUnit && pUnit->IsAlive() )
	{
		return pUnit->GetCenterPlain();
	}
	else
	{
		return CVec2( -1.0f, -1.0f );
	}
}

//*******************************************************************
//*										CCommonAttackUnitInBuildingState							*
//*******************************************************************

CCommonAttackUnitInBuildingState::CCommonAttackUnitInBuildingState( CAIUnit *pOwner,
                                                                    CSoldier *_pTarget,
                                                                    bool _bAim,
                                                                    const bool _bSwarmAttack )
	: CFreeFireManager( pOwner )
	, pTarget( _pTarget )
	, bSwarmAttack( _bSwarmAttack )
{
	StartState( pOwner );
}

void CCommonAttackUnitInBuildingState::StartState( CAIUnit *pOwner )
{
	eState = EAUBS_START;
	targetCenter = pTarget->GetCenterPlain();
	runUpToEnemy.Init( pOwner, pTarget, bSwarmAttack );
	nSlot = pTarget->GetSlot();
}

void CCommonAttackUnitInBuildingState::FinishState()
{
	if ( GetUnit()->IsMech() )
	{
		for ( int i = 0; i < GetUnit()->GetNGuns(); ++i )
		{
			GetUnit()->GetGun( i )->StopFire();
		}
	}

	if ( IsValid( pGun ) )
	{
		pGun->StopFire();
		//		pGun->StopTracing();
	}

	GetUnit()->UnRegisterAsBored( ACK_BORED_ATTACK );
	damageToEnemyUpdater.UnsetDamageFromEnemy( pTarget );
	runUpToEnemy.Finish();
	GetUnit()->SetCommandFinished();
}

bool CCommonAttackUnitInBuildingState::IsInTargetSector() const
{
	return IsInTheAngle( GetDirectionByVector( GetUnit()->GetCenterPlain() - pTarget->GetCenterPlain() ),
	                     pTarget->GetMinAngle(),
	                     pTarget->GetMaxAngle() );
}

bool CCommonAttackUnitInBuildingState::FindPathToUnit()
{
	if ( CPtr<IStaticPath> pStaticPath =
	         CreateStaticPathToPoint( pTarget->GetCenterPlain(), VNULL2, GetUnit(), true, GetAIMap() ) )
	{
		GetUnit()->SendAlongPath( pStaticPath, VNULL2, true );
		return true;
	}
	else
	{
		return false;
	}
}

bool CCommonAttackUnitInBuildingState::FindPathToSector()
{
	const CVec2 point =
			pTarget->GetCenterPlain() +
			GetVectorByDirection( uint16_t( pTarget->GetMaxAngle() - pTarget->GetMinAngle() ) / 2 + pTarget->GetMinAngle() ) *
					320.0f;

	if ( CPtr<IStaticPath> pStaticPath = CreateStaticPathToPoint( point, VNULL2, GetUnit(), false, GetAIMap() ) )
	{
		GetUnit()->SendAlongPath( pStaticPath, VNULL2, true );
		return true;
	}
	else
	{
		return false;
	}
}

void CCommonAttackUnitInBuildingState::Segment()
{
	if ( !IsValidObj( pTarget ) || !pTarget->IsInBuilding() || nSlot == -1 )
	{
		FinishState();
	}
	// бегает
	else if ( nSlot != pTarget->GetSlot() )
	{
		CBuilding *pBuilding = pTarget->GetBuilding();
		if ( pBuilding && pBuilding->IsRefValid() )
		{
			CSoldier *pNewTarget = pBuilding->GetSoldierInFireplace( nSlot );
			if ( pNewTarget != 0 )
			{
				pTarget = pNewTarget;
				StartState( GetUnit() );
			}
			else
			{
				FinishState();
			}
		}
		else
		{
			FinishState();
		}
	}
	else if ( pGun == 0 || !pGun->IsFiring() )
	{
		damageToEnemyUpdater.SetDamageToEnemy( GetUnit(), pTarget, pGun );
		if ( pGun != 0 && GetUnit()->IsMech() )
		{
			Analyze( GetUnit(), pGun );
		}
		if ( bSwarmAttack )
		{
			GetUnit()->AnalyzeTargetScan( pTarget, damageToEnemyUpdater.IsDamageUpdated(), false );
		}

		if ( IsValid( pGun ) && !pGun->IsFiring() )
		{
			runUpToEnemy.Segment();
		}

		if ( !runUpToEnemy.IsRunningToEnemy() )
		{
			switch ( eState )
			{
				case EAUBS_START:
				{
					CAIUnit *pUnit = GetUnit();
					pUnit->ResetShootEstimator( pTarget, false, pUnit->GetForbiddenGuns() );
					pGun = pUnit->GetBestShootEstimatedGun();
					if ( pGun == 0 )
					{
						FinishState();
					}
					else
					{
						pUnit->Lock( pGun );

						bAim = true;
						if ( pGun->CanShootToUnitWOMove( pTarget ) )
						{
							eState = EAUBS_MOVING_UNIT;
						}
						else if ( IsInTargetSector() )
						{
							if ( FindPathToUnit() )
							{
								eState = EAUBS_MOVING_UNIT;
							}
							else
							{
								FinishState();
							}
						}
						else if ( FindPathToSector() )
						{
							eState = EAUBS_MOVING_SECTOR;
						}
						else
						{
							FinishState();
						}
					}
					if ( eState == EAUBS_START )
					{
						pUnit->SendAcknowledgement( ACK_NEGATIVE );
					}
				}

				break;
				case EAUBS_MOVING_SECTOR:
					if ( IsInTargetSector() )
					{
						if ( FindPathToUnit() )
						{
							eState = EAUBS_MOVING_UNIT;
						}
						else
						{
							FinishState();
						}
					}
					else if ( GetUnit()->IsIdle() )
					{
						eState = EAUBS_START;
					}

					break;
				case EAUBS_MOVING_UNIT:
					if ( pGun->CanShootToUnitWOMove( pTarget ) )
					{
						GetUnit()->RegisterAsBored( ACK_BORED_ATTACK );
						FireNow();
					}
					else if ( GetUnit()->IsIdle() )
					{
						FinishState();
					}

					break;
			}
		}
	}
}

const CVec2 CCommonAttackUnitInBuildingState::GetPurposePoint() const
{
	if ( IsValidObj( pTarget ) )
	{
		return pTarget->GetCenterPlain();
	}
	else
	{
		return CVec2( -1.0f, -1.0f );
	}
}

CAIUnit *CCommonAttackUnitInBuildingState::GetTargetUnit() const
{
	return GetTarget();
}

//*******************************************************************
//*													CFollowState														*
//*******************************************************************

IUnitState *CFollowState::Instance( CCommonUnit *pUnit, CCommonUnit *pHeadUnit )
{
	return new CFollowState( pUnit, pHeadUnit );
}

CFollowState::CFollowState( CCommonUnit *_pUnit, CCommonUnit *_pHeadUnit )
	: pUnit( _pUnit )
	, pHeadUnit( _pHeadUnit )
	, lastHeadUnitPos( -1.0f, -1.0f )
	, lastCheck( 0 )
{
}

void CFollowState::Segment()
{
	if ( !IsValidObj( pHeadUnit ) )
	{
		pUnit->UnsetDesirableSpeed();
		pUnit->SetCommandFinished();
	}
	else if ( ( pUnit->AnalyzeTargetScan( 0, false, false ) & 1 ) == 0 )
	{
		const float fDist = fabs( pUnit->GetCenter() - pHeadUnit->GetCenter() );

		if ( fDist <= SConsts::FOLLOW_STOP_RADIUS )
		{
			pUnit->UnsetDesirableSpeed();
			pUnit->Stop();
			pUnit->SetCommandFinished();
		}
		else
		{
			if ( curTime - lastCheck >= CHECK_HEAD && ( pUnit->IsIdle() || lastHeadUnitPos != pHeadUnit->GetCenterPlain() ) )
			{
				lastCheck = curTime;
				lastHeadUnitPos = pHeadUnit->GetCenterPlain();
				if ( CPtr<IStaticPath> pPath = CreateStaticPathToPoint(
								 pHeadUnit->GetCenterPlain() + pUnit->GetFollowShift(), VNULL2, pUnit, true, GetAIMap() ) )
				{
					pUnit->SendAlongPath( pPath, VNULL2, true );
				}
				else
				{
					pUnit->UnsetDesirableSpeed();
					pUnit->SetCommandFinished();
				}
			}

			pHeadUnit->FollowingByYou( pUnit );
			if ( fDist <= SConsts::FOLLOW_EQUALIZE_SPEED_RADIUS )
			{
				theGroupLogic.AddFollowingUnit( pUnit );
			}
		}
	}
}

ETryStateInterruptResult CFollowState::TryInterruptState( CAICommand *pCommand )
{
	pUnit->UnsetDesirableSpeed();
	pUnit->SetCommandFinished();
	return TSIR_YES_IMMIDIATELY;
}

const CVec2 CFollowState::GetPurposePoint() const
{
	if ( IsValidObj( pHeadUnit ) )
	{
		return pHeadUnit->GetCenterPlain();
	}
	else
	{
		return CVec2( -1.0f, -1.0f );
	}
}

//*******************************************************************
//*												CCommonSwarmState													*
//*******************************************************************

IUnitState *CCommonSwarmState::Instance( CAIUnit *pUnit, const CVec2 &point, const float fContinue )
{
	return new CCommonSwarmState( pUnit, point, fContinue );
}

CCommonSwarmState::CCommonSwarmState( CAIUnit *_pUnit, const CVec2 &_point, const float fContinue )
	: CStatusUpdatesHelper( EUS_SWARM_TO, _pUnit )
	, pUnit( _pUnit )
	, state( ESSS_WAIT )
	, startTime( curTime )
	, bContinue( fContinue )
	, point( _point )
	, wDirToPoint( _pUnit->GetFrontDirection() )
{
	pUnit->ResetTargetScan();
	pUnit->UnlockTiles();
	pUnit->FixUnlocking();
}

void CCommonSwarmState::Segment()
{
	switch ( state )
	{
		case ESSS_WAIT:
			if ( curTime - startTime >= TIME_OF_WAITING )
			{
				state = ESSS_MOVING;
				/*
				if ( !bContinue )
				{
					if ( CPtr<IStaticPath> pStaticPath = pUnit->GetCurCmd()->CreateStaticPath( pUnit ) )
						pUnit->SendAlongPath( pStaticPath, pUnit->GetGroupShift(), true );
				}
				else if ( CPtr<IStaticPath> pStaticPath = CreateStaticPathToPoint( point, pUnit->GetGroupShift(), pUnit, false, GetAIMap() ) )
					pUnit->SendAlongPath( pStaticPath, pUnit->GetGroupShift(), true );
				*/
				if ( CPtr<IStaticPath> pStaticPath = pUnit->GetCurCmd()->CreateStaticPath( pUnit ) )
				{
					pUnit->SendAlongPath( pStaticPath, pUnit->GetGroupShift(), true );
				}
				else
				{
					pUnit->SendAcknowledgement( ACK_NEGATIVE );
					TryInterruptState( 0 );
				}

				point += pUnit->GetGroupShift();
				wDirToPoint = GetDirectionByVector( point - pUnit->GetCenterPlain() );

				pUnit->UnfixUnlocking();
			}

			pUnit->AnalyzeTargetScan( 0, false, true );
			InitStatus();

			break;
		case ESSS_MOVING:
			if ( pUnit->IsIdle() )
			{
				const SUnitBaseRPGStats *pStats = pUnit->GetStats();

				if ( pStats->IsArmor() || pStats->IsSPG() || pStats->IsTrain() )
				{
					CTank *pTank = checked_cast_ptr<CTank *>( pUnit );
					if ( pTank->IsTrackDamaged() )
					{
						theGroupLogic.InsertUnitCommand( SAIUnitCmd( ACTION_MOVE_WAIT_FOR_TRUCKREPAIR ), pUnit );
						break;
					}
				}

				if ( pUnit->GetNextCommand() == 0 )
				{
					const uint16_t wDir =
							pUnit->GetFrontDirection() == pUnit->GetDirection() ? uint16_t( wDirToPoint ) : wDirToPoint + 32768;
					theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_COMMAND_GUARD, pUnit->GetCenterPlain(), wDir ), pUnit, false );
				}

				pUnit->SetCommandFinished();
			}
			pUnit->AnalyzeTargetScan( 0, false, true );

			break;
		default:
			break;
	}
}

ETryStateInterruptResult CCommonSwarmState::TryInterruptState( class CAICommand *pCommand )
{
	if ( pUnit->GetCurCmd() != 0 )
	{
		pUnit->GetCurCmd()->ToUnitCmd().fNumber = 1;
	}

	pUnit->UnfixUnlocking();
	pUnit->SetCommandFinished();

	return TSIR_YES_IMMIDIATELY;
}

//*******************************************************************
//*										  CCommonMoveToGridState											*
//*******************************************************************

IUnitState *CCommonMoveToGridState::Instance( CCommonUnit *pUnit, const CVec2 &vPoint, const CVec2 &vDir )
{
	return new CCommonMoveToGridState( pUnit, vPoint, vDir );
}

CCommonMoveToGridState::CCommonMoveToGridState( CCommonUnit *_pUnit, const CVec2 &_vPoint, const CVec2 &_vDir )
	: pUnit( _pUnit )
	, vPoint( _vPoint )
	, vDir( _vDir )
	, startMoveTime( curTime + NRandom::Random( 200, 600 ) )
	, eState( ES_WAIT )
{
	RecordRandomCall();
}

void CCommonMoveToGridState::Segment()
{
	switch ( eState )
	{
		case ES_WAIT:
			if ( startMoveTime < curTime )
			{
				eState = ES_MOVE;

				CPtr<IStaticPath> pStaticPath = CreateStaticPathToPoint( vPoint, VNULL2, pUnit, false, GetAIMap() );
				if ( pStaticPath )
				{
					pUnit->SendAlongPath( pStaticPath, VNULL2, true );
				}
				else
				{
					pUnit->SetCommandFinished();
				}
			}
			break;
		case ES_MOVE:
			if ( pUnit->IsIdle() )
			{
				SAIUnitCmd cmd( ACTION_COMMAND_GUARD, vPoint, GetDirectionByVector( vDir ) );
				pUnit->PushFrontUnitCommand( new CAICommand( cmd ) );
			}

			break;
	}
}

ETryStateInterruptResult CCommonMoveToGridState::TryInterruptState( CAICommand *pCommand )
{
	pUnit->SetCommandFinished();
	return TSIR_YES_IMMIDIATELY;
}

// CMoveByFormationState

IUnitState *CMoveByFormationState::Instance( CCommonUnit *pUnit, const int nExecutorID )
{
	return new CMoveByFormationState( pUnit, nExecutorID );
}

CMoveByFormationState::CMoveByFormationState( CCommonUnit *_pUnit, const int _nExecutorID )
	: pUnit( _pUnit )
	, nExecutorID( _nExecutorID )
	, bNeedIdleNotification( false )
{
}

void CMoveByFormationState::Segment()
{
	if ( bNeedIdleNotification )
	{
		if ( pUnit->IsIdle() )
		{
			bNeedIdleNotification = false;
			SExecutorEventParam param( EID_START_IDLE, nExecutorID, 0 );
			CGroupMoveExecutorEvent event( param, pUnit->GetUniqueId() );
			theExecutorContainer.RaiseEvent( event );
		}
	}
}

ETryStateInterruptResult CMoveByFormationState::TryInterruptState( class CAICommand *pCommand )
{
	SExecutorEventParam param( EID_TERMINATE_STATE, nExecutorID, 0 );
	CGroupMoveExecutorEvent event( param, pUnit->GetUniqueId() );
	theExecutorContainer.RaiseEvent( event );
	pUnit->SetCommandFinished();
	return TSIR_YES_IMMIDIATELY;
}

const bool CMoveByFormationState::SendUnit( const CVec2 &vGroupFinishPoint )
{
	pUnit->UnlockTiles();
	const CVec2 vUnitShift = pUnit->GetGroupShift();
	const CVec2 vUnitFinishPoint = vGroupFinishPoint + vUnitShift;

	CPtr<IStaticPath> pPath = CreateStaticPathToPoint( vUnitFinishPoint, VNULL2, pUnit, false, GetAIMap() );
	if ( pPath )
	{
		pUnit->SendAlongPath( pPath, vUnitFinishPoint - pPath->GetFinishPoint(), true );
		if ( pUnit->IsIdle() )
		{
			FinishState();
		}
		else
		{
			bNeedIdleNotification = true;
			return true;
		}
	}
	else
	{
		FinishState();
	}

	bNeedIdleNotification = false;
	return false;
}

const bool CMoveByFormationState::SendUnitToPosition( const CVec2 &vDestination )
{
	pUnit->UnlockTiles();
	CPtr<IStaticPath> pPath = CreateStaticPathToPoint( vDestination, VNULL2, pUnit, false, GetAIMap() );
	if ( pPath )
	{
		pUnit->SendAlongPath( pPath, vDestination - pPath->GetFinishPoint(), true );
		if ( !pUnit->IsIdle() )
		{
			bNeedIdleNotification = true;
			return true;
		}
	}

	bNeedIdleNotification = false;
	return false;
}

void CMoveByFormationState::FinishState()
{
	pUnit->SetCommandFinished();
}

// CCommonPatrolState

IUnitState *CCommonPatrolState::Instance( CCommonUnit *pUnit, CVec2 &vTarget )
{
	bool bLastPatrolCommand = false;
	bool bNoMoreCommands = false;
	const int nID = pUnit->GetUniqueID();

	// determine values
	CAICommand *pNextCmd = pUnit->GetNextCommand();

	if ( pNextCmd )
	{
		if ( pNextCmd->ToUnitCmd().nCmdType != ACTION_COMMAND_PATROL )
		{
			bLastPatrolCommand = true;
		}
	}
	else
	{
		bLastPatrolCommand = true;
		bNoMoreCommands = true;
	}

	std::vector<CVec2> &points = thePatrolWaypoints[nID];
	points.push_back( vTarget );

	if ( bLastPatrolCommand )
	{
		if ( bNoMoreCommands )
		{
			// Insert patrols
			for ( int i = points.size() - 1; i >= 0; --i )
			{
				theGroupLogic.InsertUnitCommand( SAIUnitCmd( ACTION_COMMAND_PATROL, points[i] ), pUnit );
			}
			// Insert move
			theGroupLogic.InsertUnitCommand( SAIUnitCmd( ACTION_COMMAND_MOVE_TO, points[0] ), pUnit );
		}
		// Insert swarms
		for ( int i = points.size() - 1; i >= 0; --i )
		{
			if ( pUnit->CanCommandBeExecutedByStats( ACTION_COMMAND_SWARM_TO ) )
			{
				theGroupLogic.InsertUnitCommand( SAIUnitCmd( ACTION_COMMAND_SWARM_TO, points[i] ), pUnit );
			}
			else
			{
				theGroupLogic.InsertUnitCommand( SAIUnitCmd( ACTION_COMMAND_MOVE_TO, points[i] ), pUnit );
			}
		}

		// Clear patrol points
		thePatrolWaypoints.points.erase( nID );
	}

	return 0;
}
