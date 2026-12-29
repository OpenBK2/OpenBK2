#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

struct IBinSaver;

namespace NGameX
{
// One frame of the game camera, in the camera's own coordinates: what
// ICamera::GetAnchor, GetDistance, GetPitch and GetYaw report and what the
// matching setters take back, so a playback puts the camera exactly where it
// was rather than converting through degrees.
//
// Plain floats and no operator&, so a vector of these is written as a single
// block, the way SReplayCheckSums writes its samples. Six floats, no padding,
// so the bytes are the same on Windows and Linux.
struct SReplayCameraPlacement
{
	float fAnchorX = 0.0f;
	float fAnchorY = 0.0f;
	float fAnchorZ = 0.0f;
	float fDistance = 0.0f;
	float fPitch = 0.0f;
	float fYaw = 0.0f;
};

// One frame of the mouse cursor. The position is a fraction of the screen, so a
// replay recorded at one resolution plays back at another; the mode is the
// cursor's shape as ICursor numbers it (the user action it shows, or one of the
// interface's own). Written as a block like the camera, three 32-bit fields.
struct SReplayCursorPlacement
{
	float fX = 0.0f;
	float fY = 0.0f;
	int nMode = 0;
};

// One-shot feedback and changes to persistent panel state share the same
// timeline. Plain fields and no operator&, written as a block like the camera.
// What the fields mean depends on the type; see EReplayUIEvent.
struct SReplayUIEvent
{
	int nType = 0;
	int nParam = 0;
	float fX1 = 0.0f;
	float fY1 = 0.0f;
	float fX2 = 0.0f;
	float fY2 = 0.0f;
	float fX3 = 0.0f;
	float fY3 = 0.0f;
};

// The numbers are in replays, so they are never renumbered or reused.
enum EReplayUIEvent
{
	// The marker an order leaves where it was given. fX1, fY1: the point.
	RUIE_MAP_ACK = 1,
	// Direction marker. The first point is the tip, the second is the origin.
	RUIE_MAP_ACK_DIR = 2,
	// Where the selected units are going. fX1, fY1: the point.
	RUIE_SELECTION_DST = 3,
	// The same with a facing, while it is dragged and once it is set.
	// fX1, fY1: where to; fX2, fY2 and fX3, fY3: the facing's start and end;
	// nParam: 1 if the circles fade out.
	RUIE_SELECTION_DST_DIR = 4,
	RUIE_SELECTION_DST_CLEAR = 5,
	// A command panel button. nParam is the user action. Only a left click
	// plays the UI sound (fX1 == 0). Hotkeys and right clicks only animate.
	RUIE_ACTION_BUTTON = 6,
	// The reinforcement panel. nParam: the reinforcement type selected in it;
	// fX1: 1 if it is open.
	RUIE_REINF_PANEL = 7,
	// The actual tab, including cancellation and the formation submenu.
	RUIE_ACTION_TAB = 8,
	// A manual click, separate from automatic opening and closing.
	// nParam is the reinforcement type, or _RT_NONE for the toggle button.
	RUIE_REINF_BUTTON = 9,
	// nParam is visibility. The origin is normalized, the moving corner follows the cursor track.
	RUIE_SELECTION_RECT = 10,
	// nParam holds the visible overlays for the current selection.
	RUIE_UNIT_AREAS = 11,
	// One left click on a notification. Its camera movement is already in the camera track.
	// A positive nParam identifies a dismissed button (creation index + 1), fX1 its notification type.
	// fY1 suppresses the click sound for a right-click dismissal or silent restoration.
	RUIE_NOTIFICATION_CLICK = 12,
	// The resolved object shown in the hover panel, or -1 when the cursor left it.
	RUIE_HOVER_OBJECT = 13,
};

// Distinguish a legacy track with no hover information from an explicitly empty hover.
constexpr int REPLAY_HOVER_UNRECORDED = -2;

enum EReplayUnitArea
{
	REPLAY_AREA_SHOOT = 1,
	REPLAY_AREA_DETECTION = 2
};

// What the player saw and pointed at in one frame.
struct SReplayViewFrame
{
	SReplayCameraPlacement camera;
	SReplayCursorPlacement cursor;
};

// The recording player's camera and cursor over a mission, keyed by game time.
//
// Game time rather than real time, because a playback runs at whatever speed
// the viewer picks, and game time is what ties a frame to the simulation the
// viewer is watching. A pause stops game time, so everything the player did
// during one collapses onto a single moment: only where the camera and cursor
// were when the pause ended is kept, and a playback jumps there. Replays do not
// reproduce the recorder's pauses, so this is the same thing the simulation does.
//
// Only frames where something moved are kept, and no more often than every
// MIN_SAMPLE_INTERVAL ms of game time; a playback interpolates between them.
// When the view starts to move after standing still, the frame it stood at is
// written once more at the last moment it stood there, so the interpolation
// does not turn the whole standstill into a slow drift.
struct SReplayCameraTrack
{
	enum
	{
		MIN_SAMPLE_INTERVAL = 33
	};

	// Who recorded it, as the scenario tracker numbers players. Only that
	// player's view is in the track, so a playback watching anyone else must not
	// follow it. -1 when nothing was recorded.
	int nRecorderPlayer = -1;
	// Parallel and only ever appended together, in nondecreasing game time.
	// Two entries can share a time: the held frame and the first one after.
	std::vector<int> times;
	std::vector<SReplayCameraPlacement> placements;
	// The cursor came after the camera, in its own chunk so that a replay
	// recorded before it still reads: such a track has placements and no
	// cursors, and HasCursor says so.
	std::vector<SReplayCursorPlacement> cursors;
	// The player's selection, as the map object IDs it held, written only when
	// it changes: it is a set of units rather than a position, so there is
	// nothing to interpolate and nothing to sample. Event i holds
	// selectionIDs[selectionOffsets[i]] up to the next event's offset, sorted.
	// Its own chunks again, so older replays read with no selection.
	std::vector<int> selectionTimes;
	std::vector<int> selectionOffsets;
	std::vector<int> selectionIDs;
	// One-off interface events, in the order they happened, all of them: unlike
	// the camera, nothing is dropped within a pause, since each one was seen.
	std::vector<int> eventTimes;
	std::vector<SReplayUIEvent> events;

	// Defined in ReplayCameraTrack.cpp, which has the saver. Everything else is
	// here so it can be tested without the engine.
	int operator&( IBinSaver &f );

	// Validate once before sampling. The cursor shares camera times, while selection
	// and UI feedback have independent timelines. None of these own game commands.
	void ValidateAfterLoad()
	{
		if ( nRecorderPlayer < 0 || Size() == 0 || !ValidTimes( times ) ||
		     !std::all_of( placements.begin(), placements.end(), ValidCamera ) )
		{
			nRecorderPlayer = -1;
			times.clear();
			placements.clear();
		}
		if ( !HasCursor() || !std::all_of( cursors.begin(), cursors.end(), ValidCursor ) )
		{
			cursors.clear();
		}
		if ( !ValidSelection() )
		{
			selectionTimes.clear();
			selectionOffsets.clear();
			selectionIDs.clear();
		}
		if ( eventTimes.size() != events.size() || !ValidTimes( eventTimes ) ||
		     !std::all_of( events.begin(), events.end(), ValidEvent ) )
		{
			eventTimes.clear();
			events.clear();
		}
	}

	void Clear()
	{
		nRecorderPlayer = -1;
		times.clear();
		placements.clear();
		cursors.clear();
		selectionTimes.clear();
		selectionOffsets.clear();
		selectionIDs.clear();
		eventTimes.clear();
		events.clear();
	}

	// A file could carry mismatched lengths; treat that as nothing recorded
	// rather than index past the shorter one.
	size_t Size() const
	{
		return times.size() == placements.size() ? times.size() : 0;
	}

	bool HasCursor() const
	{
		return Size() > 0 && cursors.size() == Size();
	}

	static bool IsSame( const SReplayCameraPlacement &a, const SReplayCameraPlacement &b )
	{
		const float fEpsilon = 0.001f;
		return std::fabs( a.fAnchorX - b.fAnchorX ) < fEpsilon && std::fabs( a.fAnchorY - b.fAnchorY ) < fEpsilon &&
		       std::fabs( a.fAnchorZ - b.fAnchorZ ) < fEpsilon && std::fabs( a.fDistance - b.fDistance ) < fEpsilon &&
		       std::fabs( a.fPitch - b.fPitch ) < fEpsilon && std::fabs( a.fYaw - b.fYaw ) < fEpsilon;
	}

	// A tenth of a pixel on a screen a few thousand pixels wide.
	static bool IsSame( const SReplayCursorPlacement &a, const SReplayCursorPlacement &b )
	{
		const float fEpsilon = 0.0001f;
		return a.nMode == b.nMode && std::fabs( a.fX - b.fX ) < fEpsilon && std::fabs( a.fY - b.fY ) < fEpsilon;
	}

	static bool IsSame( const SReplayViewFrame &a, const SReplayViewFrame &b )
	{
		return IsSame( a.camera, b.camera ) && IsSame( a.cursor, b.cursor );
	}

	// Called with the view of every frame. nPreviousTime and previous are the
	// frame before this one, which the caller keeps; bHavePrevious is false for
	// the first frame and after a stretch that was not recorded.
	void Record( const int nTime,
	             const SReplayViewFrame &frame,
	             const bool bHavePrevious,
	             const int nPreviousTime,
	             const SReplayViewFrame &previous )
	{
		if ( Size() == 0 )
		{
			times.assign( 1, nTime );
			placements.assign( 1, frame.camera );
			cursors.assign( 1, frame.cursor );
			return;
		}
		// A save game written before the cursor was recorded carries a track
		// without one. Give its old frames the current cursor, so the lists line
		// up again from here on.
		if ( cursors.size() != Size() )
		{
			cursors.resize( Size(), frame.cursor );
		}

		const int nLastTime = times.back();
		// Game time does not run backwards within one mission. Ignoring such a
		// frame keeps the times sorted, which is all a playback relies on.
		if ( nTime < nLastTime )
		{
			return;
		}
		// Game time is standing still, which is a pause: keep only where the
		// view ends up.
		if ( nTime == nLastTime )
		{
			placements.back() = frame.camera;
			cursors.back() = frame.cursor;
			return;
		}
		if ( IsSame( frame, Back() ) || nTime - nLastTime < MIN_SAMPLE_INTERVAL )
		{
			return;
		}

		HoldPrevious( bHavePrevious, nPreviousTime, previous );
		Push( nTime, frame );
	}

	// Writes the frame the view stood at once more, at the last moment it stood
	// there, if it stood still since the last sample. Also called when
	// recording stops for a while, a script movie, so the standstill before it
	// does not become a drift towards wherever the view is after it.
	void HoldPrevious( const bool bHavePrevious, const int nPreviousTime, const SReplayViewFrame &previous )
	{
		if ( !HasCursor() || !bHavePrevious || nPreviousTime <= times.back() || !IsSame( previous, Back() ) )
		{
			return;
		}
		const SReplayViewFrame held = Back();
		Push( nPreviousTime, held );
	}

	// The view at game time nTime: the last sample at or before it, moved
	// towards the next one by how far nTime is between the two. Before the
	// first sample that is the first one, after the last the last one. The
	// cursor is left alone when the track has none; check HasCursor.
	bool Sample( const int nTime, SReplayViewFrame *pResult ) const
	{
		const size_t nSize = Size();
		if ( nSize == 0 )
		{
			return false;
		}
		const size_t nNext =
				static_cast<size_t>( std::upper_bound( times.begin(), times.begin() + nSize, nTime ) - times.begin() );
		const size_t nPrev = nNext == 0 ? 0 : nNext - 1;
		if ( nNext == 0 || nNext >= nSize )
		{
			pResult->camera = placements[nPrev];
			if ( HasCursor() )
			{
				pResult->cursor = cursors[nPrev];
			}
			return true;
		}

		// upper_bound found the first time after nTime, so this is never zero.
		const float t = float( nTime - times[nPrev] ) / float( times[nNext] - times[nPrev] );
		const SReplayCameraPlacement &a = placements[nPrev];
		const SReplayCameraPlacement &b = placements[nNext];
		pResult->camera.fAnchorX = a.fAnchorX + ( b.fAnchorX - a.fAnchorX ) * t;
		pResult->camera.fAnchorY = a.fAnchorY + ( b.fAnchorY - a.fAnchorY ) * t;
		pResult->camera.fAnchorZ = a.fAnchorZ + ( b.fAnchorZ - a.fAnchorZ ) * t;
		pResult->camera.fDistance = a.fDistance + ( b.fDistance - a.fDistance ) * t;
		pResult->camera.fPitch = a.fPitch + AngleDifference( a.fPitch, b.fPitch ) * t;
		pResult->camera.fYaw = a.fYaw + AngleDifference( a.fYaw, b.fYaw ) * t;
		if ( HasCursor() )
		{
			// The position glides, the shape does not: it is the earlier one
			// until the later sample is reached.
			const SReplayCursorPlacement &ca = cursors[nPrev];
			const SReplayCursorPlacement &cb = cursors[nNext];
			pResult->cursor.fX = ca.fX + ( cb.fX - ca.fX ) * t;
			pResult->cursor.fY = ca.fY + ( cb.fY - ca.fY ) * t;
			pResult->cursor.nMode = ca.nMode;
		}
		return true;
	}

	// Whether the selection lists agree with each other, which a damaged or
	// partly written file need not. Cheap, because it is asked every frame; the
	// one event actually read is bounds-checked again where it is read.
	bool HasSelection() const
	{
		return !selectionTimes.empty() && selectionTimes.size() == selectionOffsets.size() &&
		       selectionOffsets.back() >= 0 && selectionOffsets.back() <= int( selectionIDs.size() );
	}

	// Called every frame with the player's selection, sorted. Writes an event
	// only when it differs from the last one. Within one moment of game time,
	// which is a pause, only the last selection is kept, as for the camera.
	void RecordSelection( const int nTime, const std::vector<int> &ids )
	{
		if ( !selectionTimes.empty() && !HasSelection() )
		{
			selectionTimes.clear();
			selectionOffsets.clear();
			selectionIDs.clear();
		}
		if ( !selectionTimes.empty() )
		{
			const int nLastTime = selectionTimes.back();
			const int nLastOffset = selectionOffsets.back();
			if ( nTime < nLastTime ||
			     std::equal( ids.begin(), ids.end(), selectionIDs.begin() + nLastOffset, selectionIDs.end() ) )
			{
				return;
			}
			if ( nTime == nLastTime )
			{
				selectionIDs.resize( nLastOffset );
				selectionIDs.insert( selectionIDs.end(), ids.begin(), ids.end() );
				return;
			}
		}
		selectionTimes.push_back( nTime );
		selectionOffsets.push_back( int( selectionIDs.size() ) );
		selectionIDs.insert( selectionIDs.end(), ids.begin(), ids.end() );
	}

	// The selection in force at game time nTime: the last event at or before
	// it. Returns the event's index, or -1 when there is none yet, in which
	// case nothing was selected. The index lets a caller skip an unchanged one.
	int SampleSelection( const int nTime, std::vector<int> *pIDs ) const
	{
		pIDs->clear();
		if ( !HasSelection() )
		{
			return -1;
		}
		const int nEvent =
				int( std::upper_bound( selectionTimes.begin(), selectionTimes.end(), nTime ) - selectionTimes.begin() ) - 1;
		if ( nEvent < 0 )
		{
			return -1;
		}
		const int nBegin = selectionOffsets[nEvent];
		const int nEnd =
				nEvent + 1 < int( selectionOffsets.size() ) ? selectionOffsets[nEvent + 1] : int( selectionIDs.size() );
		if ( nBegin < 0 || nBegin > nEnd || nEnd > int( selectionIDs.size() ) )
		{
			return -1;
		}
		pIDs->assign( selectionIDs.begin() + nBegin, selectionIDs.begin() + nEnd );
		return nEvent;
	}

	size_t EventCount() const
	{
		return eventTimes.size() == events.size() ? eventTimes.size() : 0;
	}

	void RecordEvent( const int nTime, const SReplayUIEvent &event )
	{
		if ( eventTimes.size() != events.size() )
		{
			eventTimes.clear();
			events.clear();
		}
		// Kept in order, which is all a playback relies on.
		if ( !eventTimes.empty() && nTime < eventTimes.back() )
		{
			return;
		}
		eventTimes.push_back( nTime );
		events.push_back( event );
	}

	// The first event after game time nTime, or EventCount if none is.
	size_t FirstEventAfter( const int nTime ) const
	{
		const size_t nCount = EventCount();
		return static_cast<size_t>( std::upper_bound( eventTimes.begin(), eventTimes.begin() + nCount, nTime ) -
		                            eventTimes.begin() );
	}

	// The camera keeps its angles wrapped to a full turn, so two neighbouring
	// samples can sit either side of the wrap; turn the short way round.
	static float AngleDifference( const float fFrom, const float fTo )
	{
		const float fFullTurn = 6.28318530718f;
		return std::remainder( fTo - fFrom, fFullTurn );
	}

private:
	static bool ValidTimes( const std::vector<int> &values )
	{
		// Repeated timestamps are allowed, including multiple events during a pause.
		return values.empty() || ( values.front() >= 0 && std::is_sorted( values.begin(), values.end() ) );
	}

	static bool ValidCamera( const SReplayCameraPlacement &camera )
	{
		return std::isfinite( camera.fAnchorX ) && std::isfinite( camera.fAnchorY ) && std::isfinite( camera.fAnchorZ ) &&
		       std::isfinite( camera.fDistance ) && std::isfinite( camera.fPitch ) && std::isfinite( camera.fYaw );
	}

	static bool ValidCursor( const SReplayCursorPlacement &cursor )
	{
		return cursor.fX >= 0.0f && cursor.fX <= 1.0f && cursor.fY >= 0.0f && cursor.fY <= 1.0f;
	}

	static bool ValidEvent( const SReplayUIEvent &event )
	{
		return std::isfinite( event.fX1 ) && std::isfinite( event.fY1 ) && std::isfinite( event.fX2 ) &&
		       std::isfinite( event.fY2 ) && std::isfinite( event.fX3 ) && std::isfinite( event.fY3 );
	}

	bool ValidSelection() const
	{
		if ( selectionTimes.empty() || selectionTimes.size() != selectionOffsets.size() ||
		     selectionTimes.size() > ( std::numeric_limits<int>::max )() ||
		     selectionIDs.size() > ( std::numeric_limits<int>::max )() || selectionOffsets.front() != 0 ||
		     !ValidTimes( selectionTimes ) )
		{
			return false;
		}
		// Validate each range before forming iterators. IDs restart at every selection,
		// and an empty selection can share the next one's offset.
		int nBegin = 0;
		for ( size_t i = 1; i <= selectionOffsets.size(); ++i )
		{
			const int nEnd = i == selectionOffsets.size() ? int( selectionIDs.size() ) : selectionOffsets[i];
			if ( nEnd < nBegin || nEnd > int( selectionIDs.size() ) ||
			     !std::is_sorted( selectionIDs.begin() + nBegin, selectionIDs.begin() + nEnd ) )
			{
				return false;
			}
			nBegin = nEnd;
		}
		return true;
	}

	// Only while HasCursor holds, which Record makes true before using these.
	SReplayViewFrame Back() const
	{
		SReplayViewFrame frame;
		frame.camera = placements.back();
		frame.cursor = cursors.back();
		return frame;
	}

	void Push( const int nTime, const SReplayViewFrame &frame )
	{
		times.push_back( nTime );
		placements.push_back( frame.camera );
		cursors.push_back( frame.cursor );
	}
};

// Keep the event cursor outside the file. The first frame includes time zero.
// On returning from free view restore persistent state without replaying clicks.
class CReplayUIPlayback
{
	size_t nNext = 0;
	bool bRestoreState = false;
	SReplayUIEvent selectionRect;
	// Older tracks have no overlay state. Leave the viewer's controls alone for them.
	int nUnitAreas = -1;
	int nHoverObject = REPLAY_HOVER_UNRECORDED;

public:
	int GetHoverObject() const
	{
		return nHoverObject;
	}

	int GetUnitAreas() const
	{
		return nUnitAreas;
	}

	const SReplayUIEvent &GetSelectionRect() const
	{
		return selectionRect;
	}

	void Advance( const SReplayCameraTrack &track, int nTime, bool bFollowing, std::vector<SReplayUIEvent> *pDue )
	{
		pDue->clear();
		if ( !bFollowing )
		{
			selectionRect = {};
			nUnitAreas = -1;
			nHoverObject = REPLAY_HOVER_UNRECORDED;
			bRestoreState = true;
			return;
		}

		const size_t nEnd = track.FirstEventAfter( nTime );
		if ( bRestoreState || nEnd < nNext )
		{
			bool bHaveReinf = false;
			bool bHaveTab = false;
			bool bHaveAreas = false;
			nUnitAreas = -1;
			nHoverObject = REPLAY_HOVER_UNRECORDED;
			selectionRect = {};
			// A skipped dismissal still affects the list when following resumes. Never replay its input or sound.
			for ( size_t i = nEnd < nNext ? 0 : nNext; i < nEnd; ++i )
			{
				const auto &event = track.events[i];
				if ( event.nType == RUIE_NOTIFICATION_CLICK && event.nParam > 0 )
				{
					pDue->push_back( event );
					pDue->back().fY1 = 1.0f;
				}
			}
			for ( size_t i = nEnd; i > 0; --i )
			{
				const SReplayUIEvent &event = track.events[i - 1];
				if ( event.nType == RUIE_REINF_PANEL && !bHaveReinf )
				{
					pDue->push_back( event );
					bHaveReinf = true;
				}
				else if ( event.nType == RUIE_ACTION_TAB && !bHaveTab )
				{
					pDue->push_back( event );
					bHaveTab = true;
				}
				else if ( event.nType == RUIE_SELECTION_RECT && !selectionRect.nType )
				{
					selectionRect = event;
				}
				else if ( event.nType == RUIE_UNIT_AREAS && !bHaveAreas )
				{
					nUnitAreas = event.nParam;
					bHaveAreas = true;
				}
				else if ( event.nType == RUIE_HOVER_OBJECT && nHoverObject == REPLAY_HOVER_UNRECORDED )
				{
					nHoverObject = event.nParam;
				}
				if ( bHaveReinf && bHaveTab && selectionRect.nType && bHaveAreas && nHoverObject != REPLAY_HOVER_UNRECORDED )
				{
					break;
				}
			}
			bRestoreState = false;
		}
		else
		{
			// A drag spans frames. Only its last state matters, including changes during a pause.
			for ( size_t i = nNext; i < nEnd; ++i )
			{
				const auto &event = track.events[i];
				if ( event.nType == RUIE_SELECTION_RECT )
				{
					selectionRect = event;
				}
				else if ( event.nType == RUIE_UNIT_AREAS )
				{
					nUnitAreas = event.nParam;
				}
				else if ( event.nType == RUIE_HOVER_OBJECT )
				{
					nHoverObject = event.nParam;
				}
				else
				{
					pDue->push_back( event );
				}
			}
		}
		nNext = nEnd;
	}
};
} // namespace NGameX
