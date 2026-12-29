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

#include <algorithm>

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

	// Cursor positions and both rectangle corners use render target pixels.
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
		// A windowed game can briefly report the mouse outside the client area.
		placement.fX = std::clamp( vPos.x / vScreen.x, 0.0f, 1.0f );
		placement.fY = std::clamp( vPos.y / vScreen.y, 0.0f, 1.0f );
		placement.nMode = pCursor->GetMode();
		return placement;
	}

	// Find the actual selection control once, regardless of the HUD layout or window name.
	ISelection *FindSelectionWindow( IWindow *pWindow )
	{
		if ( !pWindow )
		{
			return nullptr;
		}
		if ( auto *pSelection = dynamic_cast<ISelection *>( pWindow ) )
		{
			return pSelection;
		}
		for ( int i = 0; i < pWindow->GetNumChildren(); ++i )
		{
			if ( auto *pSelection = FindSelectionWindow( pWindow->GetChild( i ) ) )
			{
				return pSelection;
			}
		}
		return nullptr;
	}

	bool IsScreenPoint( float x, float y )
	{
		return x >= 0.0f && x <= 1.0f && y >= 0.0f && y <= 1.0f;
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

	std::string GetReplayCameraPrompt()
	{
		std::list<NInput::SBind> binds;
		NInput::GetBind( "replay_camera_toggle", &binds, true );
		for ( const auto &bind : binds )
		{
			std::string szShortcut;
			for ( const auto &szKey : bind.controlsSet )
			{
				if ( !szShortcut.empty() )
				{
					szShortcut += "+";
				}
				const auto szName = NInput::GetControlLocalName( NInput::GetControlID( szKey ) );
				szShortcut += szName.empty() ? szKey : szName;
			}
			if ( !szShortcut.empty() )
			{
				return "Press " + szShortcut;
			}
		}
		// The default can be unavailable when another command already uses F9.
		return "Run replay_camera in the console";
	}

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
                              IScreen *pScreen,
                              bool bShowPointer,
                              std::vector<SReplayUIEvent> *pInterfaceEvents )
{
	ICamera *pCamera = Camera();
	if ( !pHistory || !pCamera )
	{
		HidePointer();
		return;
	}
	if ( pScreen && !bCheckedWindow )
	{
		pSelectionWindow = FindSelectionWindow( pScreen );
		bCheckedWindow = true;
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
		// Sample the visible state, including clears on focus loss and the first frame after a load.
		const int nAreas = pWorld->GetUnitAreaMask();
		if ( nAreas != nRecordedUnitAreas )
		{
			pHistory->GetCameraTrack().RecordEvent( nTime, { RUIE_UNIT_AREAS, nAreas } );
			nRecordedUnitAreas = nAreas;
		}
		const int nHover = pWorld->GetHoverObjectID();
		if ( nHover != nRecordedHover )
		{
			pHistory->GetCameraTrack().RecordEvent( nTime, { RUIE_HOVER_OBJECT, nHover } );
			nRecordedHover = nHover;
		}
	}

	// A script movie drives the camera itself, in the recording and in the
	// playback alike, since the script runs in the simulation. While one runs
	// the camera's getters report the movie's camera, not the player's.
	const bool bScriptMovie = NGlobal::GetVar( "temp.script_movie", false ) != 0;

	if ( pHistory->IsPlayingReplay() )
	{
		Play( pHistory->GetCameraTrack(), pWorld, nTime, bScriptMovie, bShowPointer, pInterfaceEvents );
	}
	else
	{
		Record( &pHistory->GetCameraTrack(), pWorld, nTime, bScriptMovie );
	}
}

void CReplayCameraView::RecordRect( SReplayCameraTrack *pTrack, int nTime )
{
	// A save can resume during a drag. Start from the last recorded state.
	if ( !bCheckedRect )
	{
		for ( auto it = pTrack->events.rbegin(); it != pTrack->events.rend(); ++it )
		{
			if ( it->nType == RUIE_SELECTION_RECT )
			{
				recordedRect = *it;
				break;
			}
		}
		bCheckedRect = true;
	}
	CVec2 vOrigin, vScreen;
	SReplayUIEvent rect{ RUIE_SELECTION_RECT };
	if ( IsValid( pSelectionWindow ) && pSelectionWindow->GetSelectionOrigin( &vOrigin ) && GetScreenSize( &vScreen ) )
	{
		rect.nParam = 1;
		rect.fX1 = vOrigin.x / vScreen.x;
		rect.fY1 = vOrigin.y / vScreen.y;
	}
	if ( rect.nParam != recordedRect.nParam || rect.fX1 != recordedRect.fX1 || rect.fY1 != recordedRect.fY1 )
	{
		pTrack->RecordEvent( nTime, rect );
		recordedRect = rect;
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
	RecordRect( pTrack, nTime );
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
                              const bool bShowPointer,
                              std::vector<SReplayUIEvent> *pInterfaceEvents )
{
	const bool bCanFollow = CanFollow( track );
	if ( !bAnnounced )
	{
		bAnnounced = true;
		if ( bCanFollow )
		{
			Say( fmt::format( "Replay camera: free. {} to follow the player's view{}",
			                  GetReplayCameraPrompt(),
			                  track.HasCursor() ? ", cursor and selection" : "" ) );
		}
		else if ( track.Size() > 0 )
		{
			Say( fmt::format( "Replay camera: only player {}'s camera was recorded, the camera is free",
			                  track.nRecorderPlayer ) );
		}
	}

	const bool bWasFollowing = bFollowing;
	bFollowing = bCanFollow && bFollow;
	const bool bHadAreas = playback.GetUnitAreas() >= 0;
	playback.Advance( track, nTime, bFollowing, pInterfaceEvents );
	if ( pWorld && bHadAreas && playback.GetUnitAreas() < 0 )
	{
		pWorld->ApplyReplayUnitAreas( 0 );
	}
	if ( !bFollowing )
	{
		HidePointer();
		SetLocked( false );
		// A free viewer looks at things for themselves, and the recorded
		// selection changing under them would fight that, so none is shown.
		if ( bWasFollowing && pWorld )
		{
			pWorld->ClearReplayMarkers();
		}
		HideSelection( pWorld );
		if ( bWasFollowing && pWorld )
		{
			pWorld->ApplyReplayHover( REPLAY_HOVER_UNRECORDED );
		}
		return;
	}

	// Held for as long as the viewer follows, so the arrows, the wheel and the
	// screen edge do not move a camera that is about to be put back.
	SetLocked( true );
	PlaySelection( track, pWorld, nTime );
	if ( pWorld )
	{
		pWorld->ApplyReplayHover( playback.GetHoverObject() );
	}
	if ( pWorld && playback.GetUnitAreas() >= 0 )
	{
		pWorld->ApplyReplayUnitAreas( playback.GetUnitAreas() );
	}
	SReplayViewFrame frame;
	if ( bScriptMovie || !track.Sample( nTime, &frame ) )
	{
		HidePointer();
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

	if ( bShowPointer && track.HasCursor() )
	{
		ShowPointer( frame.cursor );
	}
	else
	{
		HidePointer();
	}
}

void CReplayCameraView::ShowPointer( const SReplayCursorPlacement &placement )
{
	CVec2 vScreen;
	ICursor *pCursor = Cursor();
	if ( !pCursor || !GetScreenSize( &vScreen ) || !IsScreenPoint( placement.fX, placement.fY ) )
	{
		HidePointer();
		return;
	}
	const CVec2 vPos( placement.fX * vScreen.x, placement.fY * vScreen.y );
	pCursor->SetReplayCursor( placement.nMode, vPos );
	bPointerShown = true;
	if ( IsValid( pSelectionWindow ) )
	{
		const auto &rect = playback.GetSelectionRect();
		if ( rect.nParam == 1 && IsScreenPoint( rect.fX1, rect.fY1 ) )
		{
			pSelectionWindow->ShowReplayRect( CVec2( rect.fX1 * vScreen.x, rect.fY1 * vScreen.y ), vPos );
		}
		else
		{
			pSelectionWindow->HideReplayRect();
		}
	}
}

void CReplayCameraView::HidePointer()
{
	if ( !bPointerShown )
	{
		return;
	}
	if ( ICursor *pCursor = Cursor() )
	{
		pCursor->HideReplayCursor();
	}
	if ( IsValid( pSelectionWindow ) )
	{
		pSelectionWindow->HideReplayRect();
	}
	bPointerShown = false;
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
		HidePointer();
		SetLocked( false );
		Say( "Replay camera: free" );
	}
}

void CReplayCameraView::Release()
{
	HidePointer();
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
