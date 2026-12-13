#include "stdafx.h"

#include "AIGeometry.h"
#include "AIUnit.h"
#include "Building.h"
#include "CommonStates.h"
#include "Diplomacy.h"
#include "Guns.h"
#include "NewUpdater.h"
#include "Turret.h"

#include "AILogic_export.h"

#include <cstdint>
#include <cstdlib>

REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1108D4B3, CUnitTurret );
REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1108D4B4, CMountedTurret );

extern CEventUpdater updater;
extern NTimer::STime curTime;
extern CDiplomacy theDipl;

//*******************************************************************
//*											  CTurret																		*
//*******************************************************************

BASIC_REGISTER_CLASS( AILOGIC, CTurret );

CTurret::CTurret( const uint16_t wHorRotationSpeed, const uint16_t wVerRotationSpeed, bool _bReturnToNULLVerAngle )
{
	SetAlive( true );
	SetUniqueIdForObjects();

	hor.wRotationSpeed = wHorRotationSpeed;
	hor.wCurAngle = 0;
	hor.wFinalAngle = 0;
	hor.bFinished = true;

	ver.wRotationSpeed = wVerRotationSpeed;
	ver.wCurAngle = 16384 * 3;
	ver.wFinalAngle = 16384 * 3;
	ver.bFinished = true;

	bVerAiming = wVerRotationSpeed > 0;

	wDefaultHorAngle = 0;
	bReturnToNULLVerAngle = _bReturnToNULLVerAngle;

	bCanReturn = false;
}

void CTurret::SetTurnParameters( SRotating *pRotateInfo, const uint16_t wAngle, const bool bInstantly )
{
	if ( !bInstantly )
	{
		const uint16_t wRotateAngle = DirsDifference( wAngle, pRotateInfo->wCurAngle );
		pRotateInfo->sign = ( uint16_t( wAngle - pRotateInfo->wCurAngle ) == wRotateAngle ) ? 1 : -1;

		pRotateInfo->startTime = curTime;
		if ( pRotateInfo->wRotationSpeed == 0 )
		{
			pRotateInfo->endTime = curTime;
		}
		else
		{
			pRotateInfo->endTime = curTime + wRotateAngle / pRotateInfo->wRotationSpeed;
		}

		pRotateInfo->wFinalAngle = wAngle;

		pRotateInfo->bFinished = false;
	}
	else
	{
		pRotateInfo->sign = 1;
		pRotateInfo->startTime = pRotateInfo->endTime = curTime;
		pRotateInfo->wCurAngle = pRotateInfo->wFinalAngle = wAngle;
		pRotateInfo->bFinished = true;
	}
}

bool CTurret::TurnHor( const uint16_t wHorAngle, const bool bInstantly )
{
	hor.wCurAngle = GetHorCurAngle();

	SetTurnParameters( &hor, wHorAngle, bInstantly );

	bCanReturn = false;

	return true;
}

bool CTurret::TurnVer( const uint16_t wVerAngle, const bool bInstantly )
{
	if ( bVerAiming )
	{
		ver.wCurAngle = GetVerCurAngle();

		SetTurnParameters( &ver, wVerAngle, bInstantly );
		bCanReturn = false;

		return true;
	}

	return false;
}

void CTurret::Turn( const uint16_t wHorAngle, const uint16_t wVerAngle, const bool bInstantly )
{
	TurnHor( wHorAngle, bInstantly );
	TurnVer( wVerAngle, bInstantly );
}

uint16_t CTurret::ConstraintAngle( const uint16_t wDesAngle, const uint16_t wTurnConstraint ) const
{
	if ( DirsDifference( wDesAngle, 0 ) > wTurnConstraint )
	{
		if ( DirsDifference( wDesAngle, wTurnConstraint ) < DirsDifference( wDesAngle, -wTurnConstraint ) )
		{
			return wTurnConstraint;
		}
		else
		{
			return -wTurnConstraint;
		}
	}
	else
	{
		return wDesAngle;
	}
}

uint16_t CTurret::GetRelativeBearing( uint16_t wDirection )
{
	return wDirection - GetOwnerFrontDir() + ( IsBackGunsDirection() ? 32768 : 0 );
}

bool CTurret::TurnWithinLimits( uint16_t wAngle )
{
	const SHorizontalArc arc = GetHorizontalArc();
	const uint16_t wEnd = arc.wStart + arc.wSpan;
	uint16_t wTarget = wAngle;
	if ( uint16_t( wAngle - arc.wStart ) > arc.wSpan )
	{
		// Compare circular distances, including points beyond the back of an asymmetric arc.
		wTarget = DirsDifference( wAngle, wEnd ) < DirsDifference( wAngle, arc.wStart ) ? wEnd : arc.wStart;
	}

	const uint16_t wCurrent = GetHorCurAngle();
	const uint16_t wFrom = wCurrent - arc.wStart;
	const uint16_t wTo = wTarget - arc.wStart;
	// TurnHor takes the short arc. Use an intermediate point inside a wide mount's arc
	// when the short path would cross its stops.
	const bool bViaCenter = arc.wSpan != 65535 && wFrom <= arc.wSpan && std::abs( wFrom - wTo ) >= 32768;
	const uint16_t wNext = bViaCenter ? arc.wStart + arc.wSpan / 2 : wTarget;
	if ( GetHorFinalAngle() != wNext )
	{
		// Changing legs on a long turn must not discard an idle return that is already due.
		const bool bPendingReturn = bCanReturn;
		TurnHor( wNext );
		bCanReturn = bPendingReturn;
	}
	return wCurrent == wTarget;
}

int GetSignOfTurn( const uint16_t wStartAngle, const uint16_t wFinishAngle )
{
	const uint16_t wRotateAngle = DirsDifference( wStartAngle, wFinishAngle );
	return ( uint16_t( wFinishAngle - wStartAngle ) == wRotateAngle ) ? 1 : -1;
}

void CTurret::Segment()
{
	CheckAlive();
	if ( !hor.bFinished && curTime >= hor.endTime )
	{
		hor.bFinished = true, hor.wCurAngle = hor.wFinalAngle;
	}

	if ( !ver.bFinished && curTime >= ver.endTime )
	{
		ver.bFinished = true, ver.wCurAngle = ver.wFinalAngle;
	}
	/*
	if ( !hor.bFinished && GetHorCurAngle() > GetHorTurnConstraint() ||
			 !ver.bFinished && GetVerCurAngle() > GetVerTurnConstraint() )
		StopTurning();
*/
	if ( pTracedUnit != 0 )
	{
		if ( !IsValidObj( pTracedUnit ) || !pTracedUnit->IsVisible( GetOwnerParty() ) ||
		     fabs2( GetOwnerCenter() - pTracedUnit->GetCenterPlain() ) > sqr( SAIConsts::TILE_SIZE * 60 ) )
		{
			pTracedUnit = 0;
		}
		else
		{
			const CVec2 toTracedUnit( pTracedUnit->GetCenterPlain() - GetOwnerCenter() );
			const uint16_t wDesHorAngle =
					ConstraintAngle( GetRelativeBearing( GetDirectionByVector( toTracedUnit ) ), GetHorTurnConstraint() );
			if ( hor.bFinished || GetSignOfTurn( GetHorCurAngle(), wDesHorAngle ) != hor.sign )
			{
				TurnHor( wDesHorAngle );
			}

			if ( bVerAiming )
			{
				const uint16_t wDesVerAngle = ConstraintAngle(
						GetZAngle( toTracedUnit, pTracedUnit->GetCenter().z - GetOwnerZ() ), GetVerTurnConstraint() );
				if ( ver.bFinished || GetSignOfTurn( GetVerCurAngle(), wDesVerAngle ) != ver.sign )
				{
					TurnVer( wDesVerAngle + 16384 * 3 );
				}
			}
		}
	}
	else if ( bCanReturn && IsOwnerOperable() && CanReturnToDefault() )
	{
		bCanReturn = false;

		if ( bReturnToNULLVerAngle )
		{
			Turn( wDefaultHorAngle, 16384 * 3 );
		}
	}
}

uint16_t CTurret::GetCurAngle( const SRotating &rotateInfo ) const
{
	if ( rotateInfo.bFinished )
	{
		return rotateInfo.wCurAngle;
	}
	else
	{
		if ( curTime >= rotateInfo.endTime )
		{
			return rotateInfo.wFinalAngle;
		}
		else
		{
			const float fAngle =
					rotateInfo.wCurAngle + rotateInfo.sign * rotateInfo.wRotationSpeed * ( curTime - rotateInfo.startTime );
			// A turn can cross zero; truncate in signed range before the defined uint16_t wrap.
			return static_cast<uint16_t>( static_cast<int32_t>( fAngle ) );
		}
	}
}

void CTurret::TraceAim( CAIUnit *pUnit, CBasicGun *pGun )
{
	if ( !IsLocked( pGun ) )
	{
		pTracedUnit = pUnit;
	}
}

void CTurret::StopTracing()
{
	if ( pTracedUnit != 0 )
	{
		pTracedUnit = 0;
		StopTurning();
	}
}

void CTurret::StopHorTurning()
{
	TurnHor( GetHorCurAngle() );
}

void CTurret::StopVerTurning()
{
	TurnVer( GetVerCurAngle() );
}

void CTurret::StopTurning()
{
	StopHorTurning();
	StopVerTurning();
}

void CTurret::Lock( const CBasicGun *pGun )
{
	pLockingGun = const_cast<CBasicGun *>( pGun );
}

void CTurret::Unlock( const CBasicGun *pGun )
{
	if ( pLockingGun != 0 && ( !pLockingGun->IsRefValid() || !pLockingGun->IsAlive() ) )
	{
		pLockingGun = 0;
	}
	if ( pGun == pLockingGun )
	{
		pLockingGun = 0;
	}
}

bool CTurret::IsLocked( const CBasicGun *pGun )
{
	return IsValidObj( pLockingGun ) && pLockingGun != pGun;
}

void CTurret::SetCanReturn()
{
	if ( bReturnToNULLVerAngle && GetVerCurAngle() != 16384 * 3 || GetHorCurAngle() != 0 )
	{
		bCanReturn = true;
	}
}

//*******************************************************************
//*											  CUnitTurret																*
//*******************************************************************

CUnitTurret::CUnitTurret( CAIUnit *_pOwner,
                          const int _nPlatform,
                          const uint16_t wHorRotationSpeed,
                          const uint16_t wVerRotationSpeed,
                          const uint16_t _wHorConstraint,
                          const uint16_t _wVerConstraint,
                          const bool _bBuckGunsDirection )
	: CTurret( wHorRotationSpeed, wVerRotationSpeed, _pOwner->GetStats()->etype != RPG_TYPE_ART_AAGUN )
	, pOwner( _pOwner )
	, nPlatform( _nPlatform )
	, wHorConstraint( _wHorConstraint )
	, wVerConstraint( _wVerConstraint )
	, bCanRotateTurret( true )
	, wOldHorConstraint( _wHorConstraint )
	, bBuckGunsDirection( _bBuckGunsDirection )
{
}

CTurret::SHorizontalArc CUnitTurret::GetHorizontalArc() const
{
	// The usual single limit describes symmetric travel. Keep temporary sector overrides,
	// but use both data endpoints for mounts with unequal left and right travel.
	const uint16_t wLimit = GetHorTurnConstraint();
	if ( wLimit == wOldHorConstraint && pOwner )
	{
		const auto *pStats = checked_cast<const NDb::SMechUnitRPGStats *>( pOwner->GetStats() );
		const auto &limits = pStats->GetPlatform( pOwner->GetUniqueId(), nPlatform ).constraint;
		if ( limits.fMin != -limits.fMax && limits.fMax - limits.fMin < FP_2PI )
		{
			return { limits.wMin, uint16_t( limits.wMax - limits.wMin ) };
		}
	}
	if ( wLimit >= 32768 )
	{
		return { 0, 65535 };
	}
	return { uint16_t( -wLimit ), uint16_t( 2 * wLimit ) };
}

uint16_t CUnitTurret::GetHorTurnConstraint() const
{
	if ( !bCanRotateTurret )
	{
		return 0;
	}
	else
	{
		return wHorConstraint;
	}
}

bool CUnitTurret::TurnHor( const uint16_t wHorAngle, const bool bInstantly )
{
	if ( CTurret::TurnHor( wHorAngle, bInstantly ) )
	{
		updater.AddUpdate( 0, ACTION_NOTIFY_TURRET_HOR_TURN, this, -1 );
		return true;
	}

	return false;
}

bool CUnitTurret::TurnVer( const uint16_t wVerAngle, const bool bInstantly )
{
	if ( CTurret::TurnVer( wVerAngle, bInstantly ) )
	{
		updater.AddUpdate( 0, ACTION_NOTIFY_TURRET_VERT_TURN, this, -1 );
		return true;
	}

	return false;
}

void CUnitTurret::GetHorTurretTurnInfo( SAINotifyTurretTurn *pTurretTurn )
{
	pTurretTurn->nObjUniqueID = pOwner->GetUniqueId();
	pTurretTurn->endTime = GetHorEndTime();
	pTurretTurn->nPlantform = nPlatform;
	pTurretTurn->wAngle = GetHorFinalAngle();
}

void CUnitTurret::GetVerTurretTurnInfo( SAINotifyTurretTurn *pTurretTurn )
{
	pTurretTurn->nObjUniqueID = pOwner->GetUniqueId();
	pTurretTurn->endTime = GetVerEndTime();
	pTurretTurn->nPlantform = nPlatform;
	pTurretTurn->wAngle = GetVerFinalAngle() + 16384;
}

CVec2 CUnitTurret::GetOwnerCenter()
{
	return pOwner->GetCenterPlain();
}

uint16_t CUnitTurret::GetOwnerFrontDir()
{
	return pOwner->GetFrontDirection();
}

float CUnitTurret::GetOwnerZ()
{
	return pOwner->GetCenter().z;
}

bool CUnitTurret::CanReturnToDefault() const
{
	// A slow turn can outlast the normal idle timer. Release the pending return when the order ends.
	if ( pOwner && !pOwner->IsCurCmdFinished() && pOwner->GetState() &&
	     pOwner->GetState()->GetName() == EUSN_ROTATE_TURRET && CanTurnHorizontally() )
	{
		return false;
	}
	const auto *pBinoculars = pOwner ? dynamic_cast<const CMechUseSpyglassState *>( pOwner->GetState() ) : nullptr;
	// Idle guns can request a return after the ability's update. Check ownership when executing it,
	// using the saved ability state so cancellation and save/load need no separate turret flag.
	return !pBinoculars || !pBinoculars->ControlsTurret( this );
}

bool CUnitTurret::IsOwnerOperable() const
{
	return pOwner->IsOperable();
}

const int CUnitTurret::GetOwnerParty() const
{
	return pOwner->GetParty();
}

//*******************************************************************
//*													CMountedTurret													*
//*******************************************************************

//BASIC_REGISTER_CLASS( CMountedTurret );

CMountedTurret::CMountedTurret( CBuilding *_pBuilding, const int _nSlot )
	: CTurret(
				checked_cast<const SBuildingRPGStats *>( _pBuilding->GetStats() )->aiSlots[_nSlot].wRotationSpeed, 0, true )
	, pBuilding( _pBuilding )
	, dir( checked_cast<const SBuildingRPGStats *>( _pBuilding->GetStats() )->aiSlots[_nSlot].wDirection +
         _pBuilding->GetDir() )
	, wHorTurnConstraint( checked_cast<const SBuildingRPGStats *>( _pBuilding->GetStats() )->aiSlots[_nSlot].wAngle )
	, wVerTurnConstraint( 16384 )
	, wOldHorConstraint( wHorTurnConstraint )
{
	center.x = checked_cast<const SBuildingRPGStats *>( pBuilding->GetStats() )->aiSlots[_nSlot].vPos.x;
	center.y = checked_cast<const SBuildingRPGStats *>( pBuilding->GetStats() )->aiSlots[_nSlot].vPos.y;
	center = MoveVectorByDirection( center, pBuilding->GetDir() );
	center.x += pBuilding->GetCenter().x;
	center.y += pBuilding->GetCenter().y;
}

uint16_t CMountedTurret::GetHorTurnConstraint() const
{
	return wHorTurnConstraint;
}

uint16_t CMountedTurret::GetVerTurnConstraint() const
{
	return wVerTurnConstraint;
}

const int CMountedTurret::GetOwnerParty() const
{
	return theDipl.GetNParty( pBuilding->GetPlayer() );
}
