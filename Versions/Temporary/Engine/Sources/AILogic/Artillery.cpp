#include "stdafx.h"

#include "Artillery.h"
#include "ArtilleryBulletStorage.h"
#include "ArtilleryStates.h"
#include "ArtRocketStates.h"
#include "B2AI.h"
#include "Common_RTS_AI/StaticMapHeights.h"
#include "DBAIConsts.h"
#include "DifficultyLevel.h"
#include "Diplomacy.h"
#include "Formation.h"
#include "FormationStates.h"
#include "General.h"
#include "GroupLogic.h"
#include "NewUpdater.h"
#include "ShootEstimatorInternal.h"
#include "Soldier.h"
#include "StaticObjects.h"
#include "Statistics.h"
#include "Stats_B2_M1/Actions.h"
#include "Stats_B2_M1/ArtillerySetup.h"
#include "Technics.h"
#include "Turret.h"
#include "UnitGuns.h"

#include "AILogic_export.h"

#include <vector>

#include <fmt/format.h>

REGISTER_SAVELOAD_CLASS( AILOGIC, 0x1108D4AB, CArtillery );
#include "Stats_B2_M1/AdditionalActions.h"
#include "UnitCreation.h"
extern CUnitCreation theUnitCreation;
// for profiling
#include "TimeCounter.h"

#include <cstdint>

extern CSupremeBeing theSupremeBeing;
extern NTimer::STime curTime;
extern CEventUpdater updater;
extern CStaticObjects theStatObjs;
extern CDiplomacy theDipl;
extern CGroupLogic theGroupLogic;
extern CStatistics theStatistics;
//extern CMultiplayerInfo theMPInfo;
extern CDifficultyLevel theDifficultyLevel;

extern NAI::CTimeCounter timeCounter;

CAIUnit *CArtillery::GetHookingTransport()
{
	if ( IsBeingHooked() )
	{
		return pHookingTransport;
	}
	return 0;
}

bool CArtillery::IsBeingHooked() const
{
	return IsValidObj( pHookingTransport );
}

void CArtillery::SetBeingHooked( class CAIUnit *pUnit )
{
	pHookingTransport = pUnit;
	if ( IsBeingHooked() )
	{
		SetSelectable( false, true );
		updater.AddUpdate( 0, ACTION_NOTIFY_STATE_CHANGED, this, ECS_HOOK_CANNON );
	}
	else
	{
		SetSelectable( GetPlayer() == theDipl.GetMyNumber(), true );
		updater.AddUpdate( 0, ACTION_NOTIFY_STATE_CHANGED, this, ECS_UNHOOK_CANNON );
	}
}

const CUnitGuns *CArtillery::GetGuns() const
{
	return pGuns;
}

CUnitGuns *CArtillery::GetGuns()
{
	return pGuns;
}

void CArtillery::CreateAmmoBox()
{
	// у пушки должен быть ящик с патронами
	const SStaticObjectRPGStats *pStats = theUnitCreation.GetShellBox();

	if ( pStats != 0 )
	{
		pBulletStorage = new CArtilleryBulletStorage( pStats, GetAmmoBoxCoordinates(), 1.0f, 0, this );
		Mem2UniqueIdObjs();
		pBulletStorage->MoveTo( GetAmmoBoxCoordinates() );
	}
	bBulletStorageVisible = false;
}

void CArtillery::UpdateAmmoBoxVisibility( const bool bVisibilityChanged, const bool bVisible )
{
	if ( !bVisibilityChanged )
	{
		return;
	}

	if ( bVisible )
	{
		ShowAmmoBox();
	}
	else
	{
		HideAmmoBox();
	}
}

void CArtillery::ShowAmmoBox()
{
	if ( !bBulletStorageVisible && pBulletStorage )
	{
		updater.AddUpdate( 0, ACTION_NOTIFY_NEW_ST_OBJ, pBulletStorage, -1 );

		const CVec3 newCenter = GetAmmoBoxCoordinates();
		if ( pBulletStorage->GetCenter() != newCenter )
		{
			pBulletStorage->MoveTo( newCenter );
		}
	}

	bBulletStorageVisible = true;
}

void CArtillery::HideAmmoBox()
{
	if ( bBulletStorageVisible && pBulletStorage )
	{
		updater.AddUpdate( 0, ACTION_NOTIFY_DELETED_ST_OBJ, pBulletStorage, -1 );
	}

	bBulletStorageVisible = false;
}

void CArtillery::TakeDamage( const float fDamage,
                             const SWeaponRPGStats::SShell *pShell,
                             const int nPlayerOfShoot,
                             CAIUnit *pShotUnit )
{
	CAIUnit::TakeDamage( fDamage, pShell, nPlayerOfShoot, pShotUnit );
	if ( GetHitPoints() <= 0.0f )
	{
		if ( pBulletStorage && bBulletStorageVisible )
		{
			HideAmmoBox();
		}
		pBulletStorage = 0;
		// пушка умерла, убить артиллеристов
		if ( HasServeCrew() )
		{
			// Death callbacks mutate the formation, but an already dead member does not.
			// Visit the original roster once so a stale first member cannot stall the simulation.
			CPtr<CFormation> pDyingCrew = pCrew;
			std::vector<CPtr<CSoldier>> crewMembers;
			for ( int i = 0; i < pCrew->Size(); ++i )
			{
				crewMembers.push_back( ( *pCrew )[i] );
			}
			for ( const CPtr<CSoldier> &pSoldier : crewMembers )
			{
				if ( !IsValidObj( pCrew ) || pCrew != pDyingCrew )
				{
					break;
				}
				if ( !IsValidObj( pSoldier ) || !pSoldier->IsAlive() ||
				     ( pSoldier->GetFormation() != pDyingCrew && pSoldier->GetMemFormation() != pDyingCrew ) )
				{
					continue;
				}
				if ( pShotUnit )
				{
					// Only the surviving members still assigned to this gun die with it.
					pShotUnit->CreditKilledOccupant( pSoldier );
					theStatistics.UnitKilled( nPlayerOfShoot,
					                          pSoldier->GetPlayer(),
					                          pSoldier->GetStats()->fExpPrice,
					                          pShotUnit->GetReinforcementType(),
					                          GetReinforcementType(),
					                          true );
				}
				//theMPInfo.UnitsKilled( nPlayerOfShoot, (*pCrew)[0]->GetStats()->fPrice, (*pCrew)[0]->GetPlayer() );

				pSoldier->Die( false, 0 );
			}
			if ( IsValidObj( pCrew ) && pCrew == pDyingCrew && pCrew->Size() != 0 )
			{
				// Dead or missing members left behind no death callback to retire their formation.
				pCrew->Disappear();
			}
			if ( IsValidObj( pCrew ) )
			{
				pCrew->SetSelectable( pCrew->GetPlayer() == theDipl.GetMyNumber(), true );
			}
		}
	}
}

void CArtillery::Disappear()
{
	CAIUnit::Disappear();
	if ( HasServeCrew() && !IsCarriedByCrew() )
	{
		pCrew->Disappear();
	}

	if ( pBulletStorage && bBulletStorageVisible )
	{
		HideAmmoBox();
	}
}

const CVec3 CArtillery::GetAmmoBoxCoordinates()
{
	const bool b360DegreesRotate = pStats->GetPlatform( GetUniqueID(), 1 ).constraint.wMax >= 65535;
	CVec2 vGunDir;

	if ( b360DegreesRotate && GetStats()->etype != RPG_TYPE_ART_AAGUN )
	{
		CTurret *pTurret = GetTurret( 0 );
		const uint16_t wCurTurretHorDir = pTurret->GetHorCurAngle();
		vGunDir = GetVectorByDirection( GetFrontDirection() + wCurTurretHorDir );
	}
	else
	{
		vGunDir = GetDirectionVector();
	}

	const CVec2 vAmmoPoint( pStats->vAmmoPoint.y, -pStats->vAmmoPoint.x );
	return CVec3( GetCenterPlain() + ( vAmmoPoint ^ vGunDir ), 0.0f );
}

const bool CArtillery::TurnToTarget( const CVec2 &vTarget )
{
	lastCheckToInstall = curTime;
	if ( !MustHaveCrewToOperate() || fOperable != 0.0f )
	{
		pStaticPathToSend = 0;
		pIPathToSend = 0;

		if ( !IsInstalled() && !IsInInstallAction() )
		{
			return CAIUnit::TurnToTarget( vTarget );
		}
		InstallAction( ACTION_NOTIFY_UNINSTALL_ROTATE );
	}
	return false;
}

bool CArtillery::TurnToDir( const uint16_t &newDir, const bool bCanBackward, const bool bForward )
{
	lastCheckToInstall = curTime;
	if ( !MustHaveCrewToOperate() || fOperable != 0.0f )
	{
		pStaticPathToSend = 0;
		pIPathToSend = 0;

		if ( !IsInstalled() && !IsInInstallAction() )
		{
			return CAIUnit::TurnToDirection( newDir, bCanBackward, true );
		}
		InstallAction( ACTION_NOTIFY_UNINSTALL_ROTATE );
	}
	return false;
}

bool CArtillery::TurnToUnit( const CVec2 &targCenter )
{
	lastCheckToInstall = curTime;
	if ( !MustHaveCrewToOperate() || fOperable != 0.0f )
	{
		pStaticPathToSend = 0;
		pIPathToSend = 0;

		if ( !IsInstalled() && !IsInInstallAction() )
		{
			return CAIUnit::TurnToTarget( targCenter );
		}
		InstallAction( ACTION_NOTIFY_UNINSTALL_ROTATE );
	}

	return false;
}

bool CArtillery::IsBeingCaptured() const
{
	return IsValidObj( pCapturingUnit );
}

void CArtillery::StartCrewApproach( CFormation *pFormation )
{
	// The source squad already passed the player command checks. The new crew has its own
	// stats and must approach this exact gun even if it cannot issue a public capture order.
	pCapturingUnit = pFormation;
	pFormation->BalanceCenter();
	pFormation->KillStatesAndCmdsInfo();
	pFormation->SetCurState( CFormationCaptureArtilleryState::Instance( pFormation, this, false ) );
	// Match the queue's activation of a new state, including scheduling the individual soldiers.
	pFormation->FreezeByState( false );
}

void CArtillery::CancelCrewApproach( CFormation *pFormation )
{
	// A late interruption must not release another squad's reservation.
	if ( pCapturingUnit == pFormation )
	{
		pCapturingUnit = nullptr;
		if ( IsValidObj( pFormation ) && pCrew != pFormation )
		{
			pFormation->SetSelectable( pFormation->GetPlayer() == theDipl.GetMyNumber(), true );
		}
	}
}

void CArtillery::DelCrew()
{
	NI_ASSERT( MustHaveCrewToOperate(), "del crew from gun without possible crew" );

	const int nGuns = GetNGuns();
	for ( int i = 0; i < nGuns; ++i )
	{
		GetGun( i )->StopFire();
	}
	if ( !pCrew || !pCrew->IsRefValid() || !pCrew->IsAlive() )
	{
		theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_COMMAND_STOP_THIS_ACTION ), this, false );
	}
	// Older saves may still have the serving crew registered as approaching.
	if ( pCapturingUnit == pCrew )
	{
		pCapturingUnit = nullptr;
	}
	pCrew = 0;
}

void CArtillery::ChangePlayer( const uint8_t cPlayer )
{
	CAIUnit::ChangePlayer( cPlayer );
	if ( IsValidObj( pCrew ) && pCrew->GetPlayer() != cPlayer )
	{
		pCrew->ChangePlayer( cPlayer );
	}
	//register this artillery to supremeBeing again
	theSupremeBeing.AddReinforcement( this );
}

void CArtillery::SetCrew( class CFormation *_pCrew, const bool bCapture )
{
	NI_ASSERT( _pCrew != 0, "wrong crew !" );

	pCapturingUnit = nullptr;
	pCrew = _pCrew;
	ChangePlayer( pCrew->GetPlayer() ); // принять сторону команды
	// Serving soldiers inherit the gun's visibility instead of recalculating their own.
	// A newly attached crew needs an update even when the already-visible gun does not change visibility.
	CalcVisibility( true );
	for ( uint8_t party = 0; party < 3; ++party )
	{
		UpdateCrewAndTruckVisibility( party, IsVisible( party ) );
	}
	if ( bCapture )
	{
		theGroupLogic.UnitCommand( SAIUnitCmd( ACTION_MOVE_GUNSERVE, GetUniqueId() ), pCrew, false );
	}

	if ( GetPlayer() != theDipl.GetNeutralPlayer() )
	{
		theSupremeBeing.UnitAskedForResupply( this, ERT_HUMAN_RESUPPLY, false );
	}
}

CFormation *CArtillery::GetCrew() const
{
	return pCrew;
}

bool CArtillery::MustHaveCrewToOperate() const
{
	return !pStats->gunners.empty() && !pStats->gunners[0].gunners.empty();
}

bool CArtillery::HasServeCrew() const
{
	return IsValidObj( pCrew );
}

void CArtillery::InitGuns()
{
	if ( pStats->GetPlatformsSize( GetUniqueId() ) > 1 )
	{
		const int nTurrets = pStats->GetPlatformsSize( GetUniqueId() ) - 1;
		turrets.resize( nTurrets );

		for ( int i = 0; i < nTurrets; ++i )
		{
			const SMechUnitRPGStats::SPlatform &platform = pStats->GetPlatform( GetUniqueId(), i + 1 );
			bool bBackGuns = true;
			for ( int n = 0; n < platform.guns.size() && bBackGuns; ++n )
			{
				if ( platform.guns[n].wDirection < 16384 || platform.guns[n].wDirection > 49152 )
				{
					bBackGuns = false;
				}
			}
			turrets[i] = new CUnitTurret( this,
			                              i + 1,
			                              platform.wHorizontalRotationSpeed,
			                              platform.wVerticalRotationSpeed,
			                              platform.constraint.wMax,
			                              platform.constraintVertical.wMax,
			                              bBackGuns );

			if ( GetStats()->etype == RPG_TYPE_ART_AAGUN )
			{
				turrets[i]->Turn( 0, 16384 * 3 + 16384 / 2, true );
			}
		}
	}

	pGuns = new CMechUnitGuns();
	pGuns->Init( this );

	SetShootEstimator( new CTankShootEstimator( this ) );

	if ( GetFirstArtilleryGun() != 0 )
	{
		behUpdateDuration = SConsts::LONG_RANGE_ARTILLERY_UPDATE_DURATION;
	}
}

void CArtillery::Init( const CVec2 &center,
                       const int z,
                       const SUnitBaseRPGStats *_pStats,
                       const float fHP,
                       const uint16_t dir,
                       const uint8_t player,
                       ICollisionsCollector *pCollisionsCollector )
{
	nInitialPlayer = player;
	pStats = checked_cast<const SMechUnitRPGStats *>( _pStats );
	bInstalled = true;
	installActionTime = 0;
	eCurInstallAction = ACTION_NOTIFY_NONE;
	eNextInstallAction = ACTION_NOTIFY_NONE;

	lastCheckToInstall = 0;
	eCurrentStateOfInstall = ACTION_NOTIFY_INSTALL_TRANSPORT;
	fOperable = 1.0f;

	bInstallActionInstant = false;
	vShift = VNULL2;

	behUpdateDuration =
			GetStats()->etype == RPG_TYPE_ART_AAGUN ? SConsts::AA_BEH_UPDATE_DURATION : SConsts::BEH_UPDATE_DURATION;

	CAIUnit::Init( center, z, fHP, dir, player, pCollisionsCollector );

	if ( fHP != 0.0f )
	{
		CreateAmmoBox();
	}
}

IStatesFactory *CArtillery::GetStatesFactory() const
{
	if ( GetStats()->etype == RPG_TYPE_ART_ROCKET )
	{
		return CArtRocketStatesFactory::Instance();
	}

	return CArtilleryStatesFactory::Instance();
}

static bool CutSetupTimesEnabled()
{
	const IAILogic *pAI = Singleton<IAILogic>();
	const NDb::SAIGameConsts *pConsts = pAI ? pAI->GetAIConsts() : nullptr;
	return pConsts && pConsts->bCutSetupTimes;
}

bool CArtillery::ShouldAutoInstall( bool bCutSetupTimes ) const
{
	if ( !bCutSetupTimes )
	{
		// Legacy timing draws once per eligible segment, even before the minimum delay.
		return ( curTime - lastCheckToInstall >= 1500 + NRandom::Random( 0, 500 ) ) & RecordRandomCall();
	}

	// Give queued orders the first chance to keep moving through a waypoint.
	if ( IsCurCmdFinished() )
	{
		return IsEmptyCmdQueue();
	}

	// The path is still idle between packing and the first move or turn. Other states
	// also refresh lastCheckToInstall while they turn the hull, even without a path.
	if ( !GetState() )
	{
		return false;
	}
	const EUnitStateNames eState = GetState()->GetName();
	return eState != EUSN_MOVE && eState != EUSN_TURN_TO_POINT && lastCheckToInstall != curTime;
}

bool IsInstallAction( const EActionNotify &eAction )
{
	return eAction == ACTION_NOTIFY_INSTALL_TRANSPORT || eAction == ACTION_NOTIFY_INSTALL_MOVE ||
	       eAction == ACTION_NOTIFY_INSTALL_ROTATE;
}

const EActionNotify GetOppositeInstallState( const EActionNotify &eAction )
{
	switch ( eAction )
	{
		case ACTION_NOTIFY_INSTALL_TRANSPORT:
			return ACTION_NOTIFY_UNINSTALL_TRANSPORT;
		case ACTION_NOTIFY_INSTALL_ROTATE:
			return ACTION_NOTIFY_UNINSTALL_ROTATE;
		case ACTION_NOTIFY_INSTALL_MOVE:
			return ACTION_NOTIFY_UNINSTALL_MOVE;
		case ACTION_NOTIFY_UNINSTALL_TRANSPORT:
			return ACTION_NOTIFY_INSTALL_TRANSPORT;
		case ACTION_NOTIFY_UNINSTALL_MOVE:
			return ACTION_NOTIFY_INSTALL_MOVE;
		case ACTION_NOTIFY_UNINSTALL_ROTATE:
			return ACTION_NOTIFY_INSTALL_ROTATE;
		default:
			return ACTION_NOTIFY_NONE;
	}
}

const float CArtillery::GetRotateSpeed() const
{
	if ( !MustHaveCrewToOperate() )
	{
		return CAIUnit::GetTurnSpeed();
	}
	else if ( fOperable == 0.0f )
	{
		return 0.00001f;
	}
	return fOperable * CAIUnit::GetTurnSpeed();
}

const float CArtillery::GetMaxSpeedHere( const CVec2 &point, bool bAdjust ) const
{
	if ( !MustHaveCrewToOperate() )
	{
		return CAIUnit::GetMaxSpeedHere( point, bAdjust );
	}

	float fSpeed = fOperable * CAIUnit::GetMaxSpeedHere( point, false );
	if ( bAdjust )
	{
		AdjustWithDesirableSpeed( &fSpeed );
	}

	return fSpeed;
}

void CArtillery::SetOperable( float _fOperable )
{
	// если зенитка инсталлирована, была без расчёта, а он появился, то повернуть ствол
	if ( fOperable == 0.0f && _fOperable != 0.0f && GetStats()->etype == RPG_TYPE_ART_AAGUN && IsInstalled() )
	{
		for ( int i = 0; i < GetNTurrets(); ++i )
		{
			if ( GetTurret( i )->GetVerCurAngle() == 16384 * 3 )
			{
				GetTurret( i )->TurnVer( 16384 * 3 + 16384 / 2 );
			}
		}
	}

	fOperable = _fOperable;
	if ( fOperable == 0.0f || !HasServeCrew() )
	{
		for ( int i = 0; i < GetNGuns(); ++i )
		{
			GetGun( i )->StopFire();
		}
	}
}

void CArtillery::SetCamoulfage()
{
	CAIUnit::SetCamoulfage();
	if ( HasServeCrew() )
	{
		const int nSold = pCrew->Size();
		for ( int i = 0; i < nSold; ++i )
		{
			( *pCrew )[i]->SetCamoulfage();
		}
	}
}

void CArtillery::RemoveCamouflage( ECamouflageRemoveReason eReason )
{
	CAIUnit::RemoveCamouflage( eReason );
	if ( HasServeCrew() )
	{
		int nSold = pCrew->Size();
		for ( int i = 0; i < nSold; ++i )
		{
			( *pCrew )[i]->RemoveCamouflage( eReason );
		}
	}
}

void CArtillery::SetSelectable( bool bSelectable, bool bSendToWorld )
{
	CAIUnit::SetSelectable( bSelectable, bSendToWorld );
}

void CArtillery::SegmentInstallAction( bool bCutSetupTimes )
{
	const bool bStarting = eCurInstallAction == ACTION_NOTIFY_NONE;
	if ( bStarting )
	{
		eCurInstallAction = eNextInstallAction;
		eNextInstallAction = ACTION_NOTIFY_NONE;
		lastCheckToInstall = curTime;
		installActionTime = 0;

		// Only packing requires returning the turrets to their default position.
		if ( !IsInstallAction( eCurInstallAction ) )
		{
			for ( int i = 0; i < GetNTurrets(); ++i )
			{
				GetTurret( i )->SetDefaultHorAngle( 0 );
				GetTurret( i )->Turn( 0, 16384 * 3 );
			}
		}
	}

	// Start the move or turn timer on the first eligible segment. Towing and explicitly
	// pre-completed actions keep their original sequence of updates.
	const bool bFastAction = bCutSetupTimes && !bInstallActionInstant &&
	                         eCurInstallAction != ACTION_NOTIFY_INSTALL_TRANSPORT &&
	                         eCurInstallAction != ACTION_NOTIFY_UNINSTALL_TRANSPORT;
	if ( !bStarting || bFastAction )
	{
		const int nActionTime =
				GetArtillerySetupTime( eCurInstallAction, pStats->nUninstallTransport, pStats->nUninstallRotate );
		// идёт поворот пушки в позицию для корректного выполнения installAction
		if ( installActionTime == 0 && ( !bFastAction || nActionTime != 0 ) )
		{
			// все пушки повёрнуты или нужно нулевое время на инсталляцию
			bool bCanDoInstallAction = true;
			for ( int i = 0; i < GetNTurrets(); ++i )
			{
				bool bFiring = false;
				if ( !GetTurret( i )->IsHorFinished() )
				{
					bCanDoInstallAction = false;
				}
				else
				{
					for ( int j = 0; j < GetNGuns() && !bFiring; ++j )
					{
						if ( GetGun( j )->IsFiring() && GetGun( j )->GetTurret() == GetTurret( i ) )
						{
							bFiring = true;
							bCanDoInstallAction = false;
						}
					}

					if ( bCanDoInstallAction && !bFiring && GetTurret( i )->GetHorCurAngle() != 0 )
					{
						GetTurret( i )->SetDefaultHorAngle( 0 );
						GetTurret( i )->TurnHor( 0 );
						bCanDoInstallAction = false;
					}
				}

				if ( !GetTurret( i )->IsVerFinished() )
				{
					bCanDoInstallAction = false;
				}
				else if ( !bFiring && GetTurret( i )->GetVerCurAngle() != 16384 * 3 )
				{
					GetTurret( i )->TurnVer( 16384 * 3 );
					bCanDoInstallAction = false;
				}
				// A second "++i" stood here, on top of the one in the loop header,
				// so this walked only the even-numbered turrets; clang's
				// -Wfor-loop-analysis reports the index as incremented twice. Odd
				// turrets were neither waited for nor told to return to their
				// install angle, so the install action could finish with one still
				// aimed away. Of the shipped units only BM-8-48 has two turrets,
				// three platforms, so it is the only one that behaved differently.
			}

			if ( bCanDoInstallAction || nActionTime == 0 )
			{
				installActionTime = bInstallActionInstant ? 1 : curTime;
				if ( nActionTime != 0 && !bInstallActionInstant )
				{
					updater.AddUpdate( 0, eCurInstallAction, this, -1 );
				}
			}
		}
		else if ( bInstallActionInstant || curTime - installActionTime >= nActionTime )
		{
			bInstalled = IsInstallAction( eCurInstallAction );
			updater.AddUpdate( 0, GetFinishInstallUpdate( eCurInstallAction ), this, 0 );

			// нужно повернуть в default position инсталлиравонного орудия
			if ( bInstalled && ( pStats->etype == RPG_TYPE_ART_AAGUN || pStats->etype == RPG_TYPE_SPG_AAGUN ) &&
			     IsOperable() )
			{
				for ( int i = 0; i < GetNTurrets(); ++i )
				{
					GetTurret( i )->TurnVer( 16384 * 3 + 16384 / 2 );
				}
			}

			eCurrentStateOfInstall = eCurInstallAction;
			eCurInstallAction = eNextInstallAction;
			eNextInstallAction = ACTION_NOTIFY_NONE;
			lastCheckToInstall = curTime;

			if ( bInstalled && !IsInstallAction( eCurInstallAction ) || !bInstalled && IsInstallAction( eCurInstallAction ) )
			{
				installActionTime = curTime;
			}
			else
			{
				eCurInstallAction = ACTION_NOTIFY_NONE;
			}
		}
	}
}

void CArtillery::Segment()
{
	CAIUnit::Segment();

	if ( IsAlive() )
	{
		for ( int i = 0; i < GetNTurrets(); ++i )
		{
			GetTurret( i )->Segment();
		}
	}

	const bool bCutSetupTimes = CutSetupTimesEnabled();
	if ( IsInInstallAction() )
	{
		SegmentInstallAction( bCutSetupTimes );
		// SendAlongPath can receive a new order during automatic deployment. It saves the
		// path, but cannot request packing until that deployment has finished.
		if ( bCutSetupTimes && IsInstalled() && eCurrentStateOfInstall != ACTION_NOTIFY_INSTALL_TRANSPORT &&
		     ( IsValid( pStaticPathToSend ) || IsValid( pIPathToSend ) ) )
		{
			InstallAction( ACTION_NOTIFY_UNINSTALL_MOVE );
		}
	}

	if ( IsUninstalled() && IsOperable() )
	{
		if ( pStaticPathToSend != 0 )
		{
			CAIUnit::SendAlongPath( pStaticPathToSend, vShift, true );
			pStaticPathToSend = 0;
			lastCheckToInstall = curTime;
		}
		else if ( pIPathToSend != 0 )
		{
			CAIUnit::SendAlongPath( pIPathToSend );
			pIPathToSend = 0;
			lastCheckToInstall = curTime;
		}
	}

	const bool bBoxMustBeShown = GetNGuns() > 0 && GetNAmmo( 0 ) != 0 &&          // есть ли патроны
	                             IsInstalled() && pStats->vAmmoPoint != VNULL2 && // есть ли ящик вообще
	                             IsVisible( theDipl.GetMyParty() );               // видит эту пушку игрок
	if ( bBoxMustBeShown )
	{
		if ( bBulletStorageVisible && pBulletStorage )
		{
			const CVec3 vAmmoBoxCoordinates( GetAmmoBoxCoordinates() );
			if ( pBulletStorage->GetCenter() != vAmmoBoxCoordinates )
			{
				updater.AddUpdate( 0, ACTION_NOTIFY_PLACEMENT, pBulletStorage, -1 );
				pBulletStorage->MoveTo( vAmmoBoxCoordinates );
			}
		}
		else if ( !bBulletStorageVisible )
		{
			ShowAmmoBox();
		}
	}
	else if ( bBulletStorageVisible && !bBoxMustBeShown )
	{
		HideAmmoBox();
	}

	// артиллеристы должны быть но их нет.
	// пушка в этом случае нейтральная.
	if ( MustHaveCrewToOperate() && !HasServeCrew() &&
	     ( IsOperable() || IsSelectable() || GetPlayer() != theDipl.GetNeutralPlayer() ) )
	{
		SetSelectable( false, true );
		if ( EUSN_BEING_TOWED != GetState()->GetName() )
		{
			ChangePlayer( theDipl.GetNeutralPlayer() );
		}
		//		const int nGuns = GetNGuns();
		SetOperable( 0 );
	}

	if ( !MustHaveCrewToOperate() || fOperable > 0.0f )
	{
		pGuns->Segment();
	}

	if ( !IsIdle() || eCurrentStateOfInstall == ACTION_NOTIFY_UNINSTALL_TRANSPORT )
	{
		lastCheckToInstall = curTime;
	}
	else if ( IsUninstalled() && IsOperable() )
	{
		if ( ShouldAutoInstall( bCutSetupTimes ) )
		{
			NI_ASSERT( IsInstallAction( GetOppositeInstallState( eCurrentStateOfInstall ) ),
			           fmt::format( "Wrong current install state ({})", int( eCurrentStateOfInstall ) ) );
			InstallAction( GetOppositeInstallState( eCurrentStateOfInstall ) );
			// Auto-installation is queued after the usual installation pass above.
			if ( bCutSetupTimes && IsInInstallAction() )
			{
				SegmentInstallAction( bCutSetupTimes );
			}
		}
	}
	else
	{
		lastCheckToInstall = curTime;
	}
}

CVec2 CArtillery::GetTowPoint()
{
	const CVec2 vTurn( GetDirectionVector().y, -GetDirectionVector().x );
	const CVec2 vTow( ( pStats->vTowPoint ) ^ vTurn );
	return vTow + GetCenterPlain();
}

void CArtillery::InstallBack( bool bAlreadyDone )
{
	switch ( eCurrentStateOfInstall )
	{
		case ACTION_NOTIFY_UNINSTALL_ROTATE:
			InstallAction( ACTION_NOTIFY_INSTALL_ROTATE, bAlreadyDone );
			break;
		case ACTION_NOTIFY_UNINSTALL_TRANSPORT:
			InstallAction( ACTION_NOTIFY_INSTALL_TRANSPORT, bAlreadyDone );
			break;
		case ACTION_NOTIFY_UNINSTALL_MOVE:
			InstallAction( ACTION_NOTIFY_INSTALL_MOVE, bAlreadyDone );
			break;
		default:
			break;
	}
}

void CArtillery::InstallAction( const EActionNotify eInstallAction, bool bAlreadyDone )
{
	//bAlreadyDone = true, значит действие сразу должно закончится.
	if ( eInstallAction == ACTION_NOTIFY_INSTALL_ROTATE || eInstallAction == ACTION_NOTIFY_INSTALL_TRANSPORT ||
	     eInstallAction == ACTION_NOTIFY_INSTALL_MOVE )
	{
		if ( IsUninstalled() )
		{
			eNextInstallAction = eInstallAction;
		}
		else
		{
			eNextInstallAction = ACTION_NOTIFY_NONE;
		}
	}
	else if ( eInstallAction == ACTION_NOTIFY_UNINSTALL_ROTATE || eInstallAction == ACTION_NOTIFY_UNINSTALL_TRANSPORT ||
	          eInstallAction == ACTION_NOTIFY_UNINSTALL_MOVE )
	{
		if ( IsInstalled() )
		{
			if ( IsInTankPit() )
			{
				// Leaving a pit is a movement prerequisite, even if the ability is no longer available.
				theGroupLogic.InsertUnitCommand( SAIUnitCmd( ACTION_MOVE_LEAVE_SELF_ENTRENCH ), this );
			}
			else
			{
				eNextInstallAction = eInstallAction;
			}
		}
		else
		{
			eNextInstallAction = ACTION_NOTIFY_NONE;
		}
	}
	else
	{
		NI_ASSERT( false, "Wrong install action" );
	}

	if ( eInstallAction == eNextInstallAction )
	{
		bInstallActionInstant = bAlreadyDone;
	}

	if ( bInstallActionInstant )
	{
		updater.AddUpdate( 0, eNextInstallAction, this, 0 );
	}

	for ( int i = 0; i < GetNTurrets(); ++i )
	{
		GetTurret( i )->StopTracing();
	}
}

void CArtillery::ForceInstallAction()
{
	lastCheckToInstall = 0;

	for ( int i = 0; i < GetNTurrets(); ++i )
	{
		GetTurret( i )->StopTracing();
	}
}

const bool CArtillery::IsIdle() const
{
	return !IsValid( pStaticPathToSend ) && !IsValid( pIPathToSend ) && CAIUnit::IsIdle();
}

const bool CArtillery::SendAlongPath( IStaticPath *pStaticPath, const CVec2 &_vShift, bool bSmoothTurn )
{
	if ( IsInstalled() || IsInInstallAction() )
	{
		InstallAction( ACTION_NOTIFY_UNINSTALL_MOVE );
	}

	pStaticPathToSend = pStaticPath;
	vShift = _vShift;
	lastCheckToInstall = curTime;

	return true;
}

void CArtillery::SendAcknowledgement( EUnitAckType ack, bool bForce )
{
	SendAcknowledgement( GetCurCmd(), ack, bForce );
}

void CArtillery::SendAcknowledgement( CAICommand *pCommand, EUnitAckType ack, bool bForce )
{
	if ( HasServeCrew() )
	{
		pCrew->SendAcknowledgement( pCommand, ack, bForce );
	}
	else if ( !MustHaveCrewToOperate() )
	{
		CAIUnit::SendAcknowledgement( pCommand, ack, bForce );
	}
}

const bool CArtillery::SendAlongPath( IPath *pPath )
{
	if ( IsInstalled() || IsInInstallAction() )
	{
		InstallAction( ACTION_NOTIFY_UNINSTALL_MOVE );
	}

	pIPathToSend = pPath;
	lastCheckToInstall = curTime;

	return true;
}

bool CArtillery::IsLightGun() const
{
	return pStats->etype == RPG_TYPE_ART_GUN || pStats->etype == RPG_TYPE_ART_AAGUN;
}

void CArtillery::AwardPersonalExperience( float fReward )
{
	// Carried weapons are destroyed and recreated with a new identity on deployment.
	if ( !IsCarriedByCrew() )
	{
		personalExperience.Award( this, pStats->pPersonalExpLevels, fReward );
	}
}

void CArtillery::GetRPGStats( SAINotifyRPGStats *pRPGStats )
{
	CAIUnit::GetRPGStats( pRPGStats );

	// Publish the gun's rank independently of its current crew.
	const NDb::SPersonalExpLevels *pLevels = pStats && !IsCarriedByCrew() ? pStats->pPersonalExpLevels.GetPtr() : nullptr;
	pRPGStats->nPersonalExpLevel = pLevels && !pLevels->levels.empty() ? personalExperience.GetLevel() : -1;
	pRPGStats->fPersonalExperience = personalExperience.GetExperience();
}

bool CArtillery::IsCarriedByCrew() const
{
	return pStats->etype == RPG_TYPE_ART_MORTAR || pStats->etype == RPG_TYPE_ART_HEAVY_MG;
}

float CArtillery::GetMaxFireRange() const
{
	return pGuns->GetMaxFireRange( this );
}

void CArtillery::GetRangeArea( SShootAreas *pRangeArea ) const
{
	new ( pRangeArea ) SShootArea();
	if ( GetState()->GetName() == EUSN_RANGING )
	{
		CCircle rangeCircle;
		checked_cast<const CArtilleryRangeAreaState *>( GetState() )->GetRangeCircle( &rangeCircle );
		pRangeArea->areas.push_back( SShootArea() );
		SShootArea &area = pRangeArea->areas.back();
		area.eType = SShootArea::ESAT_RANGE_AREA;
		area.fMinR = 0.0f;
		area.fMaxR = rangeCircle.r;
		area.vCenter3D = CVec3( rangeCircle.center, 0.0f );
		area.wStartAngle = 65535;
		area.wFinishAngle = 65535;
	}
}

int CArtillery::GetNGuns() const
{
	return pGuns->GetNTotalGuns();
}

CBasicGun *CArtillery::GetGun( const int n ) const
{
	return pGuns->GetGun( n );
}

const NTimer::STime CArtillery::GetBehUpdateDuration() const
{
	return behUpdateDuration;
}

CBasicGun *CArtillery::ChooseGunForStatObj( CStaticObject *pObj, NTimer::STime *pTime )
{
	return pGuns->ChooseGunForStatObj( this, pObj, pTime );
}

CBasicGun *CArtillery::GetFirstArtilleryGun() const
{
	return pGuns->GetFirstArtilleryGun();
}

const bool CArtillery::CanShootToPlanes() const
{
	return pGuns->CanShootToPlanes();
}

bool CArtillery::HasSlaveTransport()
{
	return pSlaveTransport && pSlaveTransport->IsRefValid() && pSlaveTransport->IsAlive();
}

void CArtillery::DoAllowShoot( bool allow )
{
	for ( int i = 0; i < GetNGuns(); ++i )
	{
		allow ? GetGun( i )->CanShoot() : GetGun( i )->DontShoot();
	}
}

void CArtillery::ClearWaitForReload()
{
	for ( int i = 0; i < GetNGuns(); ++i )
	{
		CBasicGun *pGun = GetGun( i );
		if ( pGun->IsWaitForReload() )
		{
			pGun->ClearWaitForReload();
			break;
		}
	}
}

const ECollidingType CArtillery::GetCollidingType( CBasePathUnit *pUnit ) const
{
	return ( GetState()->GetName() != EUSN_BEING_TOWED ) ? ECT_ALL : ECT_NONE;
}

void CArtillery::Stop()
{
	// With immediate redeployment, entering rest must preserve the move or turn timer.
	if ( pStats->nUninstallTransport == 0 &&
	     ( eCurrentStateOfInstall == ACTION_NOTIFY_UNINSTALL_TRANSPORT || !CutSetupTimesEnabled() ) )
	{
		InstallAction( ACTION_NOTIFY_INSTALL_TRANSPORT );
	}

	CAIUnit::Stop();
}

const CVec3 Multi( const SHMatrix &matrix, const CVec3 &vec )
{
	CVec3 vResult;

	// The element names, not the array arm of SHMatrix's union: the names are
	// the arm a constructed matrix keeps alive, and reading the array while
	// they are active is the undefined case. Same four elements, same order.
	vResult.x = matrix._11 * vec.x + matrix._12 * vec.y;
	vResult.y = matrix._21 * vec.x + matrix._22 * vec.y;
	vResult.z = vec.z;

	return vResult;
}

const uint32_t CArtillery::GetNormale( const CVec2 &vArtCenter ) const
{
	if ( GetState() && GetState()->GetName() == EUSN_BEING_TOWED )
	{
		CAITransportUnit *pTransport = checked_cast<CArtilleryBeingTowedState *>( GetState() )->GetTowingTransport();
		const CVec2 vTraCenter = pTransport->GetCenterPlain();
		CVec3 vTraCenter3D( vTraCenter, GetHeights()->GetVisZ( vTraCenter.x, vTraCenter.y ) );

		// This was called vArtCenter until 2026-10-25 and so shadowed the
		// parameter, which is why the branch reads as though it used it. It
		// does not: the towed normal is built from the gun's own centre and
		// the transport's current hook point, both of this frame, so a caller
		// asking for the normal at a past placement (CCommonUnit does, with
		// vOldPlacement) gets the current one. Open question recorded rather
		// than changed, the behaviour being what shipped.
		const CVec2 vOwnCenter = GetCenterPlain();
		const CVec3 vArtCenter3D( vOwnCenter, GetHeights()->GetVisZ( vOwnCenter.x, vOwnCenter.y ) );
		const SMechUnitRPGStats *pArt = checked_cast<const SMechUnitRPGStats *>( GetStats() );
		NI_VERIFY( std::fabs( pArt->vTowPoint.y ) >= FP_EPSILON,
		           fmt::format( "DESIGNERS BUG: invalid tow point for unit {}", NDb::GetResName( pArt ) ),
		           return CAIUnit::GetNormale() );

		const CVec3 vTraHookPoint3D = pTransport->GetHookPoint3D();

		const CVec3 vArtNormale = DWORDToVec3( CAIUnit::GetNormale() );
		const CVec2 vArtDir = GetVectorByDirection( GetFrontDirection() );
		CVec3 vArtDir3D;
		vArtDir3D.x = vArtDir.x;
		vArtDir3D.y = vArtDir.y;
		vArtDir3D.z = ( -vArtDir3D.x * vArtNormale.x - vArtDir3D.y * vArtNormale.y ) / vArtNormale.z;
		Normalize( &vArtDir3D );

		const CVec3 vArtHookPointDir = vArtDir3D * pArt->vTowPoint.y;
		const CVec3 vAxisOfYaw = vArtNormale ^ vArtHookPointDir;

		const CVec3 vArtNewHookPointDir = vTraHookPoint3D - vArtCenter3D;
		CVec3 vNewArtNormale = vArtNewHookPointDir ^ vAxisOfYaw;

		Normalize( &vNewArtNormale );
		if ( vNewArtNormale.z < 0 )
		{
			vNewArtNormale.z = -vNewArtNormale.z;
		}

		return Vec3ToDWORD( vNewArtNormale );
	}
	else
	{
		return CAIUnit::GetNormale();
	}
}

const uint32_t CArtillery::GetNormale() const
{
	return GetNormale( GetCenterPlain() );
}

const CVec3 CArtillery::GetHookPoint3D() const
{
	const CVec3 vArtNormale = DWORDToVec3( GetNormale() );
	const CVec2 vArtDir = GetVectorByDirection( GetFrontDirection() );
	CVec3 vArtDir3D;
	vArtDir3D.x = vArtDir.x;
	vArtDir3D.y = vArtDir.y;
	vArtDir3D.z = ( -vArtDir3D.x * vArtNormale.x - vArtDir3D.y * vArtNormale.y ) / vArtNormale.z;
	Normalize( &vArtDir3D );

	const CVec2 vArtCenter( GetCenterPlain() );
	const CVec3 vArtCenter3D( vArtCenter.x, vArtCenter.y, GetHeights()->GetVisZ( vArtCenter.x, vArtCenter.y ) );

	return vArtCenter3D + vArtDir3D * checked_cast<const SMechUnitRPGStats *>( GetStats() )->vTowPoint.y;
}

const CVec2 CArtillery::GetHookPoint() const
{
	const CVec3 vHookPoint3D( GetHookPoint3D() );
	return CVec2( vHookPoint3D.x, vHookPoint3D.y );
}

void CArtillery::LookForTarget( CAIUnit *pCurTarget,
                                const bool bDamageUpdated,
                                CAIUnit **pBestTarget,
                                CBasicGun **pGun )
{
	CAIUnit::LookForTarget( pCurTarget, bDamageUpdated, pBestTarget, pGun );

	// в радиусе цели нет
	if ( *pBestTarget == 0 && ( pCurTarget == 0 || pCurTarget->GetStats()->IsInfantry() ) &&
	     theDipl.IsAIPlayer( GetPlayer() ) )
	{
		LookForFarTarget( pCurTarget, bDamageUpdated, pBestTarget, pGun );
	}
}

const bool CArtillery::NeedDeinstall() const
{
	return GetStats()->nUninstallRotate != 0 || GetStats()->nUninstallTransport != 0;
}

EActionNotify CArtillery::GetFinishInstallUpdate( EActionNotify eAction )
{
	switch ( eAction )
	{
		case ACTION_NOTIFY_INSTALL_TRANSPORT:
			return ACTION_NOTIFY_FINISH_INSTALL_TRANSPORT;
		case ACTION_NOTIFY_INSTALL_ROTATE:
			return ACTION_NOTIFY_FINISH_INSTALL_ROTATE;
		case ACTION_NOTIFY_INSTALL_MOVE:
			return ACTION_NOTIFY_FINISH_INSTALL_MOVE;
		case ACTION_NOTIFY_UNINSTALL_TRANSPORT:
			return ACTION_NOTIFY_FINISH_UNINSTALL_TRANSPORT;
		case ACTION_NOTIFY_UNINSTALL_MOVE:
			return ACTION_NOTIFY_FINISH_UNINSTALL_MOVE;
		case ACTION_NOTIFY_UNINSTALL_ROTATE:
			return ACTION_NOTIFY_FINISH_UNINSTALL_ROTATE;
		default:
			NI_ASSERT( false, "Wrong action for CArtillery::GetFinishInstallUpdate" );
			break;
	}
	return ACTION_NOTIFY_NONE;
}

const float CArtillery::GetMaxPossibleSpeed() const
{
	return IsBeingHooked() ? pHookingTransport->GetMaxPossibleSpeed() : CAIUnit::GetMaxPossibleSpeed();
}

const float CArtillery::GetMaxPossibleForwardSpeed() const
{
	// If this gun is currently hooked, use the transport's forward cap for group speed alignment.
	return IsBeingHooked() ? pHookingTransport->GetMaxPossibleForwardSpeed() : CAIUnit::GetMaxPossibleForwardSpeed();
}

const bool CArtillery::CanUnitTrampled( const CBasePathUnit *pTramplerUnit ) const
{
	return false;
}

const bool CArtillery::CanHook() const
{
	const NDb::SUnitBaseRPGStats *pStats = GetStats();
	if ( !pStats || !pStats->GetActions() )
	{
		return false;
	}
	// The exposure masks come in two flavours indexed by two different
	// enumerations, and both take an int, so nothing stopped this from asking
	// one with the other's constant: it used to read the user-action mask at
	// ACTION_COMMAND_TAKE_ARTILLERY, which is 31, and bit 31 of that mask is
	// USER_ACTION_FORMATION_4, which no unit ever carries. So CanHook answered
	// no for every gun, and a transport ordered to hook without a gun named
	// found no candidate and dropped the order. The command mask is where this
	// constant belongs, and CAILogic::LoadUnits already asks the same question
	// that way.
	return pStats->GetActions()->availExposures.GetData( ACTION_COMMAND_TAKE_ARTILLERY );
}
