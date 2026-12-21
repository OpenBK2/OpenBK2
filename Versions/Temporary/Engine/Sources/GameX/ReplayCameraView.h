#pragma once

#include "ReplayCameraTrack.h"

#include <cstddef>
#include <vector>

class CCommandsHistory;
class CWorldClient;

namespace NGameX
{
// The player's camera, cursor and selection in a replay.
//
// While a mission is played it writes the local camera, mouse cursor and
// selection into the commands history every frame, so the replay saved from it
// carries them. While a replay is watched it puts all three where the recording
// player had them, for as long as the viewer follows that player; the
// replay_camera_toggle input event switches between following and a free camera
// with the viewer's own mouse and no selection. Only the recording player's view
// is in a replay, so watching anyone else is always free.
//
// Entirely client side: nothing here reaches the simulation, so it cannot
// affect determinism. Not saved: a savegame keeps the track inside the commands
// history, and the frame-to-frame state here starts over after a load.
class CReplayCameraView
{
	// Recording: the frame before the current one.
	bool bHavePrevious = false;
	int nPreviousTime = 0;
	SReplayViewFrame previous;

	// Playback.
	bool bFollow = false; // Start with a free camera until the viewer opts in with F9.
	bool bLocked = false; // whether this holds the camera's manual-control lock
	bool bAnnounced = false;
	// The selection event last applied, so an unchanged one is not applied
	// again every frame; -2 when none is, and whether anything is shown.
	int nAppliedSelection = -2;
	bool bSelectionShown = false;
	// The camera lock can be released by F9 before the next frame.
	bool bFollowing = false;
	CReplayUIPlayback playback;

	void Record( SReplayCameraTrack *pTrack, CWorldClient *pWorld, int nTime, bool bScriptMovie );
	void Play( const SReplayCameraTrack &track,
	           CWorldClient *pWorld,
	           int nTime,
	           bool bScriptMovie,
	           std::vector<SReplayUIEvent> *pInterfaceEvents );
	void PlaySelection( const SReplayCameraTrack &track, CWorldClient *pWorld, int nTime );
	void HideSelection( CWorldClient *pWorld );
	void SetLocked( bool bLock );
	static bool CanFollow( const SReplayCameraTrack &track );

public:
	// Once per frame. The mission screen presents the events after the
	// recorded selection is applied, in the order they were shown in play.
	void Step( CCommandsHistory *pHistory, CWorldClient *pWorld, std::vector<SReplayUIEvent> *pInterfaceEvents );

	bool IsFollowing() const
	{
		return bFollowing;
	}

	// Follow the recording player or leave the camera to the viewer.
	void Toggle( const CCommandsHistory *pHistory );
	// Gives the camera back to the viewer. The lock lives in the camera, which
	// outlives the mission, so it must not be left behind.
	void Release();
};
} // namespace NGameX
