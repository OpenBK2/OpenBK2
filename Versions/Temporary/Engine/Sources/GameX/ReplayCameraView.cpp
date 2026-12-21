#include "stdafx.h"

#include "AILogic/ScenarioTracker.h"
#include "CommandsHistory.h"
#include "Input/Bind.h"
#include "InterfaceState.h"
#include "Main/GameTimer.h"
#include "Misc/StrProc.h"
#include "ReplayCameraView.h"
#include "SceneB2/Camera.h"
#include "SceneB2/Cursor.h"
#include "SceneB2/Scene.h"
#include "System/GlobalVars.h"
#include "WorldClient.h"

#include <fmt/format.h>

namespace NGameX
{
namespace
{
	// The name this lock goes by among the camera's manual-control lockers. The
	// mouse translator and the end-of-game screen hold their own, independently.
	const char *const REPLAY_CAMERA_LOCKER = "replay_camera";

	SReplayCameraPlacement ReadCamera( const ICamera *pCamera )
	{
		const CVec3 vAnchor = pCamera->GetAnchor();
		SReplayCameraPlacement placement;
		placement.fAnchorX = vAnchor.x;
		placement.fAnchorY = vAnchor.y;
		placement.fAnchorZ = vAnchor.z;
		placement.fDistance = pCamera->GetDistance();
		placement.fPitch = pCamera->GetPitch();
		placement.fYaw = pCamera->GetYaw();
		return placement;
	}

	void ApplyCamera( ICamera *pCamera, const SReplayCameraPlacement &placement )
	{
		pCamera->SetAnchor( CVec3( placement.fAnchorX, placement.fAnchorY, placement.fAnchorZ ) );
		pCamera->SetDistance( placement.fDistance );
		pCamera->SetPitch( placement.fPitch );
		pCamera->SetYaw( placement.fYaw );
	}

	// The cursor in the same coordinates SetPos takes and GetPos reports, which
	// are the render target's, the ones picking uses.
	bool GetScreenSize( CVec2 *pSize )
	{
		IScene *pScene = Scene();
		if ( !pScene )
		{
			return false;
		}
		*pSize = pScene->GetScreenRect();
		return pSize->x > 0.0f && pSize->y > 0.0f;
	}

	SReplayCursorPlacement ReadCursor( const ICursor *pCursor, const CVec2 &vScreen )
	{
		const CVec2 vPos = pCursor->GetPos();
		SReplayCursorPlacement placement;
		placement.fX = vPos.x / vScreen.x;
		placement.fY = vPos.y / vScreen.y;
		placement.nMode = pCursor->GetMode();
		return placement;
	}

	void ApplyCursor( ICursor *pCursor, const SReplayCursorPlacement &placement, const CVec2 &vScreen )
	{
		// Only when it differs by a pixel or more: moving the cursor is moving
		// the mouse, and every move is an input event the interface reacts to.
		const CVec2 vPos( placement.fX * vScreen.x, placement.fY * vScreen.y );
		const CVec2 vCurrent = pCursor->GetPos();
		if ( std::fabs( vPos.x - vCurrent.x ) >= 1.0f || std::fabs( vPos.y - vCurrent.y ) >= 1.0f )
		{
			pCursor->SetPos( int( std::lround( vPos.x ) ), int( std::lround( vPos.y ) ) );
		}
		if ( pCursor->GetMode() != placement.nMode )
		{
			pCursor->SetMode( placement.nMode );
		}
	}

	int GetLocalPlayer()
	{
		const IAIScenarioTracker *pTracker = Singleton<IAIScenarioTracker>();
		return pTracker ? pTracker->GetLocalPlayer() : -1;
	}

	void Say( const std::string &szText )
	{
		if ( IInterfaceState *pState = InterfaceState() )
		{
			pState->WriteToMissionConsole( NStr::ToUnicode( szText ) );
		}
	}

	// A console spelling of the toggle, for a profile whose input.cfg was copied
	// before the key binding existed.
	void CmdReplayCamera( const std::string &szID, const std::vector<std::wstring> &paramsSet )
	{
		NInput::PostEvent( "replay_camera_toggle", 0, 0 );
	}
} // namespace

bool CReplayCameraView::CanFollow( const SReplayCameraTrack &track )
{
	return track.Size() > 0 && track.nRecorderPlayer >= 0 && track.nRecorderPlayer == GetLocalPlayer();
}

void CReplayCameraView::Step( CCommandsHistory *pHistory,
                              CWorldClient *pWorld,
                              std::vector<SReplayUIEvent> *pInterfaceEvents )
{
	ICamera *pCamera = Camera();
	if ( !pHistory || !pCamera )
	{
		return;
	}

	const int nTime = static_cast<int>( GameTimer()->GetGameTime() );

	// The world and mission screen share a queue, preserving the order of
	// mouse, hotkey and map feedback even when game time stands still.
	if ( pWorld && !pHistory->IsPlayingReplay() )
	{
		std::vector<SReplayUIEvent> shown;
		pWorld->TakeReplayUIEvents( &shown );
		for ( const SReplayUIEvent &event : shown )
		{
			pHistory->GetCameraTrack().RecordEvent( nTime, event );
		}
	}

	// A script movie drives the camera itself, in the recording and in the
	// playback alike, since the script runs in the simulation. While one runs
	// the camera's getters report the movie's camera, not the player's.
	const bool bScriptMovie = NGlobal::GetVar( "temp.script_movie", false ) != 0;

	if ( pHistory->IsPlayingReplay() )
	{
		Play( pHistory->GetCameraTrack(), pWorld, nTime, bScriptMovie, pInterfaceEvents );
	}
	else
	{
		Record( &pHistory->GetCameraTrack(), pWorld, nTime, bScriptMovie );
	}
}

void CReplayCameraView::Record( SReplayCameraTrack *pTrack,
                                CWorldClient *pWorld,
                                const int nTime,
                                const bool bScriptMovie )
{
	if ( bScriptMovie )
	{
		// Close the standstill before the movie, then record nothing until it
		// ends: the first frame after it is then a new start, not the far end of
		// an interpolation reaching back to before the movie.
		pTrack->HoldPrevious( bHavePrevious, nPreviousTime, previous );
		bHavePrevious = false;
		return;
	}

	SReplayViewFrame frame;
	frame.camera = ReadCamera( Camera() );
	// Without a screen size or a cursor there is no position to divide; record
	// the cursor where it was last, so a missing frame does not read as a move.
	CVec2 vScreen;
	ICursor *pCursor = Cursor();
	if ( pCursor && GetScreenSize( &vScreen ) )
	{
		frame.cursor = ReadCursor( pCursor, vScreen );
	}
	else
	{
		frame.cursor = previous.cursor;
	}
	pTrack->nRecorderPlayer = GetLocalPlayer();
	pTrack->Record( nTime, frame, bHavePrevious, nPreviousTime, previous );
	bHavePrevious = true;
	nPreviousTime = nTime;
	previous = frame;

	// Polled rather than hooked: the selection changes from a dozen places,
	// clicks, frames, keys, panel slots and deaths, and comparing a short list
	// once a frame catches all of them.
	if ( pWorld )
	{
		std::vector<int> ids;
		pWorld->GetSelectionIDs( &ids );
		pTrack->RecordSelection( nTime, ids );
	}
}

void CReplayCameraView::Play( const SReplayCameraTrack &track,
                              CWorldClient *pWorld,
                              const int nTime,
                              const bool bScriptMovie,
                              std::vector<SReplayUIEvent> *pInterfaceEvents )
{
	const bool bCanFollow = CanFollow( track );
	if ( !bAnnounced )
	{
		bAnnounced = true;
		if ( bCanFollow )
		{
			Say( track.HasCursor() ? "Replay camera: free. Press F9 (replay_camera_toggle) to follow the player's "
			                         "view, cursor and selection"
			                       : "Replay camera: free. Press F9 (replay_camera_toggle) to follow the player's view" );
		}
		else if ( track.Size() > 0 )
		{
			Say( fmt::format( "Replay camera: only player {}'s camera was recorded, the camera is free",
			                  track.nRecorderPlayer ) );
		}
	}

	const bool bWasFollowing = bFollowing;
	bFollowing = bCanFollow && bFollow;
	playback.Advance( track, nTime, bFollowing, pInterfaceEvents );
	if ( !bFollowing )
	{
		SetLocked( false );
		// A free viewer looks at things for themselves, and the recorded
		// selection changing under them would fight that, so none is shown.
		if ( bWasFollowing && pWorld )
		{
			pWorld->ClearReplayMarkers();
		}
		HideSelection( pWorld );
		return;
	}

	// Held for as long as the viewer follows, so the arrows, the wheel and the
	// screen edge do not move a camera that is about to be put back.
	SetLocked( true );
	PlaySelection( track, pWorld, nTime );
	if ( bScriptMovie )
	{
		return;
	}

	SReplayViewFrame frame;
	if ( !track.Sample( nTime, &frame ) )
	{
		return;
	}
	// Only when it differs, because every set marks the camera updated, and what
	// depends on the view would then be redone on every frame of a standstill.
	// Comparing with the camera rather than with the last sample also puts it
	// back after a minimap click moved it.
	ICamera *pCamera = Camera();
	if ( !SReplayCameraTrack::IsSame( ReadCamera( pCamera ), frame.camera ) )
	{
		ApplyCamera( pCamera, frame.camera );
	}

	// The cursor is the system one, so following it means moving the mouse:
	// while following, the viewer's own mouse is taken over, and F9 gives it
	// back. A replay recorded before the cursor was leaves it alone.
	CVec2 vScreen;
	ICursor *pCursor = Cursor();
	if ( track.HasCursor() && pCursor && GetScreenSize( &vScreen ) )
	{
		ApplyCursor( pCursor, frame.cursor, vScreen );
	}
}

void CReplayCameraView::PlaySelection( const SReplayCameraTrack &track, CWorldClient *pWorld, const int nTime )
{
	if ( !pWorld || !track.HasSelection() )
	{
		return;
	}
	std::vector<int> ids;
	const int nEvent = track.SampleSelection( nTime, &ids );
	if ( nEvent == nAppliedSelection )
	{
		return;
	}
	pWorld->ApplyReplaySelection( ids );
	nAppliedSelection = nEvent;
	bSelectionShown = true;
}

void CReplayCameraView::HideSelection( CWorldClient *pWorld )
{
	if ( !bSelectionShown || !pWorld )
	{
		return;
	}
	pWorld->ApplyReplaySelection( std::vector<int>() );
	nAppliedSelection = -2;
	bSelectionShown = false;
}

void CReplayCameraView::Toggle( const CCommandsHistory *pHistory )
{
	if ( !pHistory || !pHistory->IsPlayingReplay() )
	{
		return;
	}
	if ( !CanFollow( pHistory->GetCameraTrack() ) )
	{
		Say( "Replay camera: this replay has no recorded camera for the player being watched" );
		return;
	}

	bFollow = !bFollow;
	if ( bFollow )
	{
		Say( "Replay camera: following the player's view" );
	}
	else
	{
		// Left where the player had them, so the free camera and the mouse start
		// from there.
		SetLocked( false );
		Say( "Replay camera: free" );
	}
}

void CReplayCameraView::Release()
{
	SetLocked( false );
}

void CReplayCameraView::SetLocked( const bool bLock )
{
	if ( bLock == bLocked )
	{
		return;
	}
	if ( ICamera *pCamera = Camera() )
	{
		// The argument says whether manual control is on, so it is the inverse.
		pCamera->SwitchManualScrolling( REPLAY_CAMERA_LOCKER, !bLock );
		bLocked = bLock;
	}
}
} // namespace NGameX

START_REGISTER( ReplayCameraView )
REGISTER_CMD( "replay_camera", NGameX::CmdReplayCamera );
FINISH_REGISTER
