#include "../ReplayCameraTrack.h"

#include <limits>

#include <gtest/gtest.h>

using NGameX::SReplayCameraPlacement;
using NGameX::SReplayCameraTrack;
using NGameX::SReplayCursorPlacement;
using NGameX::SReplayViewFrame;

namespace
{
SReplayViewFrame At( const float fX, const float fYaw = 0.0f )
{
	SReplayViewFrame frame;
	frame.camera.fAnchorX = fX;
	frame.camera.fAnchorY = 2.0f * fX;
	frame.camera.fDistance = 100.0f;
	frame.camera.fPitch = 3.5f;
	frame.camera.fYaw = fYaw;
	frame.cursor.fX = 0.5f;
	frame.cursor.fY = 0.5f;
	return frame;
}

SReplayViewFrame Pointing( const float fCameraX, const float fCursorX, const int nMode )
{
	SReplayViewFrame frame = At( fCameraX );
	frame.cursor.fX = fCursorX;
	frame.cursor.nMode = nMode;
	return frame;
}

// Feeds frames the way CReplayCameraView does: each frame carries the one
// before it.
class CFrames
{
	bool bHavePrevious = false;
	int nPreviousTime = 0;
	SReplayViewFrame previous;

public:
	SReplayCameraTrack track;

	void Frame( const int nTime, const SReplayViewFrame &frame )
	{
		track.Record( nTime, frame, bHavePrevious, nPreviousTime, previous );
		bHavePrevious = true;
		nPreviousTime = nTime;
		previous = frame;
	}

	// What the view does on each frame of a script movie.
	void MovieFrame()
	{
		track.HoldPrevious( bHavePrevious, nPreviousTime, previous );
		bHavePrevious = false;
	}
};

SReplayViewFrame SampleAt( const SReplayCameraTrack &track, const int nTime )
{
	SReplayViewFrame frame;
	EXPECT_TRUE( track.Sample( nTime, &frame ) );
	return frame;
}

float SampleX( const SReplayCameraTrack &track, const int nTime )
{
	return SampleAt( track, nTime ).camera.fAnchorX;
}
} // namespace

TEST( ReplayCameraTrack, LoadingRejectsInvalidTimesAndNonFiniteCameraValues )
{
	CFrames frames;
	frames.Frame( 0, At( 1 ) );
	frames.Frame( 100, At( 2 ) );
	auto &track = frames.track;
	track.nRecorderPlayer = 0;
	track.RecordEvent( 0, { NGameX::RUIE_ACTION_TAB, 1 } );
	auto unordered = track;
	unordered.times.front() = 200;
	unordered.ValidateAfterLoad();
	EXPECT_EQ( unordered.Size(), 0u );
	EXPECT_FALSE( unordered.HasCursor() );
	EXPECT_EQ( unordered.EventCount(), 1u );
	track.placements.back().fPitch = std::numeric_limits<float>::quiet_NaN();
	track.ValidateAfterLoad();
	EXPECT_EQ( track.Size(), 0u );
	EXPECT_EQ( track.nRecorderPlayer, -1 );
}

TEST( ReplayCameraTrack, LoadingDropsOnlyBrokenOptionalTracks )
{
	CFrames frames;
	frames.Frame( 0, Pointing( 1, 1.1f, 0 ) );
	auto &track = frames.track;
	track.nRecorderPlayer = 1;
	track.RecordSelection( 0, { 8, 9 } );
	track.RecordSelection( 30, {} );
	track.RecordSelection( 60, { 1, 2 } );
	track.RecordEvent( 0, { NGameX::RUIE_MAP_ACK, 0, std::numeric_limits<float>::infinity() } );
	track.ValidateAfterLoad();
	EXPECT_FALSE( track.HasCursor() );
	EXPECT_EQ( track.EventCount(), 0u );
	EXPECT_TRUE( track.HasSelection() );
	EXPECT_FLOAT_EQ( SampleX( track, 0 ), 1.0f );

	for ( int nOffset : { -1, 3, 10 } )
	{
		auto broken = track;
		broken.selectionOffsets[1] = nOffset;
		broken.ValidateAfterLoad();
		EXPECT_FALSE( broken.HasSelection() );
		EXPECT_TRUE( broken.selectionIDs.empty() );
	}
	auto unordered = track;
	unordered.selectionTimes[1] = 90;
	unordered.ValidateAfterLoad();
	EXPECT_FALSE( unordered.HasSelection() );
	track.selectionIDs.back() = 0;
	track.ValidateAfterLoad();
	EXPECT_FALSE( track.HasSelection() );
	EXPECT_EQ( track.Size(), 1u );
}

TEST( ReplayCameraTrack, EmptyTrackHasNothingToFollow )
{
	SReplayCameraTrack track;
	SReplayViewFrame frame;
	EXPECT_EQ( track.Size(), 0u );
	EXPECT_FALSE( track.HasCursor() );
	EXPECT_FALSE( track.Sample( 100, &frame ) );
}

TEST( ReplayCameraTrack, MismatchedLengthsReadAsEmpty )
{
	SReplayCameraTrack track;
	track.times = { 0, 50 };
	track.placements = { At( 1.0f ).camera };
	SReplayViewFrame frame;
	EXPECT_EQ( track.Size(), 0u );
	EXPECT_FALSE( track.Sample( 10, &frame ) );
}

TEST( ReplayCameraTrack, BeforeAndAfterTheRecordingHoldTheEnds )
{
	CFrames frames;
	frames.Frame( 100, At( 1.0f ) );
	frames.Frame( 200, At( 2.0f ) );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 0 ), 1.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 5000 ), 2.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 150 ), 1.5f );
}

TEST( ReplayCameraTrack, StandingStillIsNotRecordedAndDoesNotDrift )
{
	CFrames frames;
	for ( int nTime = 0; nTime <= 1000; nTime += 16 )
	{
		frames.Frame( nTime, At( 1.0f ) );
	}
	frames.Frame( 1016, At( 5.0f ) );

	// The first frame, the standstill held once at its last frame, and the move.
	ASSERT_EQ( frames.track.Size(), 3u );
	EXPECT_EQ( frames.track.times[1], 992 );
	// Still standing until the frame before the move, then straight to it.
	EXPECT_FLOAT_EQ( SampleX( frames.track, 500 ), 1.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 992 ), 1.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 1004 ), 3.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 1016 ), 5.0f );
}

TEST( ReplayCameraTrack, MovingIsSampledNoMoreOftenThanTheInterval )
{
	CFrames frames;
	for ( int nTime = 0; nTime <= 990; nTime += 10 )
	{
		frames.Frame( nTime, At( float( nTime ) ) );
	}
	const SReplayCameraTrack &track = frames.track;
	ASSERT_GT( track.Size(), 2u );
	for ( size_t i = 1; i < track.Size(); ++i )
	{
		EXPECT_GE( track.times[i] - track.times[i - 1], int( SReplayCameraTrack::MIN_SAMPLE_INTERVAL ) );
	}
	// The camera moved one unit per millisecond, and interpolation keeps that.
	EXPECT_NEAR( SampleX( track, 515 ), 515.0f, 0.01f );
}

TEST( ReplayCameraTrack, APauseKeepsOnlyWhereTheViewEndedUp )
{
	CFrames frames;
	frames.Frame( 0, At( 1.0f ) );
	frames.Frame( 184, At( 1.0f ) );
	// Paused at 200: game time stands still while the player looks around.
	frames.Frame( 200, At( 7.0f ) );
	frames.Frame( 200, At( 8.0f ) );
	frames.Frame( 200, At( 9.0f ) );
	frames.Frame( 216, At( 9.0f ) );

	// Standing until the frame before the pause, then the view the pause ended
	// on, reached over the one frame between them.
	EXPECT_FLOAT_EQ( SampleX( frames.track, 150 ), 1.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 184 ), 1.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 200 ), 9.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 210 ), 9.0f );
}

TEST( ReplayCameraTrack, TimeRunningBackwardsIsIgnored )
{
	CFrames frames;
	frames.Frame( 100, At( 1.0f ) );
	frames.Frame( 200, At( 2.0f ) );
	frames.Frame( 150, At( 3.0f ) );
	ASSERT_EQ( frames.track.Size(), 2u );
	EXPECT_EQ( frames.track.times.back(), 200 );
}

TEST( ReplayCameraTrack, AScriptMovieDoesNotStretchTheStandstillBeforeIt )
{
	CFrames frames;
	frames.Frame( 0, At( 1.0f ) );
	frames.Frame( 500, At( 1.0f ) );
	frames.MovieFrame();
	frames.MovieFrame();
	// The movie ends with the camera somewhere else.
	frames.Frame( 3000, At( 4.0f ) );

	// Standing until the movie began, rather than drifting from 0 to 3000.
	EXPECT_FLOAT_EQ( SampleX( frames.track, 500 ), 1.0f );
	EXPECT_FLOAT_EQ( SampleX( frames.track, 3000 ), 4.0f );
}

TEST( ReplayCameraTrack, YawTurnsTheShortWayAcrossTheWrap )
{
	CFrames frames;
	frames.Frame( 0, At( 1.0f, 6.2f ) );
	frames.Frame( 100, At( 2.0f, 0.1f ) );

	// Halfway between 6.2 and 0.1 + 2 pi, not between 6.2 and 0.1.
	const float fExpected = 6.2f + ( 0.1f + 6.28318530718f - 6.2f ) / 2.0f;
	EXPECT_NEAR( SampleAt( frames.track, 50 ).camera.fYaw, fExpected, 0.0001f );
}

TEST( ReplayCameraTrack, TheCursorMovingAloneIsRecorded )
{
	CFrames frames;
	frames.Frame( 0, Pointing( 1.0f, 0.1f, 0 ) );
	frames.Frame( 100, Pointing( 1.0f, 0.3f, 0 ) );

	ASSERT_TRUE( frames.track.HasCursor() );
	ASSERT_EQ( frames.track.Size(), 2u );
	const SReplayViewFrame frame = SampleAt( frames.track, 50 );
	EXPECT_FLOAT_EQ( frame.camera.fAnchorX, 1.0f );
	EXPECT_NEAR( frame.cursor.fX, 0.2f, 0.0001f );
}

TEST( ReplayCameraTrack, TheCursorShapeStepsRatherThanBlends )
{
	CFrames frames;
	frames.Frame( 0, Pointing( 1.0f, 0.5f, 3 ) );
	// Only the shape changes: an attack order picked from the panel, say.
	frames.Frame( 100, Pointing( 1.0f, 0.5f, 7 ) );

	ASSERT_EQ( frames.track.Size(), 2u );
	EXPECT_EQ( SampleAt( frames.track, 99 ).cursor.nMode, 3 );
	EXPECT_EQ( SampleAt( frames.track, 100 ).cursor.nMode, 7 );
}

TEST( ReplayCameraTrack, ATrackRecordedBeforeTheCursorHasNone )
{
	// What a replay recorded before the cursor existed reads back as: chunk 5
	// is missing, so the cursors stay empty.
	SReplayCameraTrack track;
	track.times = { 0, 100 };
	track.placements = { At( 1.0f ).camera, At( 2.0f ).camera };
	EXPECT_EQ( track.Size(), 2u );
	EXPECT_FALSE( track.HasCursor() );

	// The camera still plays, and the cursor is left as the caller had it.
	SReplayViewFrame frame;
	frame.cursor.nMode = 42;
	ASSERT_TRUE( track.Sample( 50, &frame ) );
	EXPECT_FLOAT_EQ( frame.camera.fAnchorX, 1.5f );
	EXPECT_EQ( frame.cursor.nMode, 42 );
}

TEST( ReplayCameraTrack, RecordingOnTopOfATrackWithoutCursorsLinesThemUp )
{
	// A save game written before the cursor was recorded, played on.
	SReplayCameraTrack track;
	track.times = { 0, 100 };
	track.placements = { At( 1.0f ).camera, At( 2.0f ).camera };

	track.Record( 200, Pointing( 3.0f, 0.25f, 5 ), false, 0, SReplayViewFrame() );
	ASSERT_TRUE( track.HasCursor() );
	EXPECT_EQ( track.Size(), 3u );
	EXPECT_EQ( track.cursors.back().nMode, 5 );
}

TEST( ReplayCameraTrack, ASelectionIsWrittenOnlyWhenItChanges )
{
	SReplayCameraTrack track;
	track.RecordSelection( 0, {} );
	track.RecordSelection( 16, {} );
	track.RecordSelection( 100, { 3, 7 } );
	track.RecordSelection( 116, { 3, 7 } );
	track.RecordSelection( 500, { 7 } );

	ASSERT_TRUE( track.HasSelection() );
	EXPECT_EQ( track.selectionTimes, ( std::vector<int>{ 0, 100, 500 } ) );

	std::vector<int> ids;
	EXPECT_EQ( track.SampleSelection( 50, &ids ), 0 );
	EXPECT_TRUE( ids.empty() );
	EXPECT_EQ( track.SampleSelection( 499, &ids ), 1 );
	EXPECT_EQ( ids, ( std::vector<int>{ 3, 7 } ) );
	EXPECT_EQ( track.SampleSelection( 9000, &ids ), 2 );
	EXPECT_EQ( ids, ( std::vector<int>{ 7 } ) );
}

TEST( ReplayCameraTrack, BeforeTheFirstSelectionNothingIsSelected )
{
	SReplayCameraTrack track;
	track.RecordSelection( 100, { 1 } );
	std::vector<int> ids = { 42 };
	EXPECT_EQ( track.SampleSelection( 50, &ids ), -1 );
	EXPECT_TRUE( ids.empty() );
}

TEST( ReplayCameraTrack, APauseKeepsOnlyTheLastSelection )
{
	SReplayCameraTrack track;
	track.RecordSelection( 0, { 1 } );
	// Paused at 200, selecting one group after another.
	track.RecordSelection( 200, { 2 } );
	track.RecordSelection( 200, { 2, 3 } );
	track.RecordSelection( 200, { 4 } );

	EXPECT_EQ( track.selectionTimes.size(), 2u );
	std::vector<int> ids;
	EXPECT_EQ( track.SampleSelection( 200, &ids ), 1 );
	EXPECT_EQ( ids, ( std::vector<int>{ 4 } ) );
	EXPECT_EQ( track.selectionIDs, ( std::vector<int>{ 1, 4 } ) );
}

TEST( ReplayCameraTrack, ADamagedSelectionReadsAsNone )
{
	SReplayCameraTrack track;
	track.selectionTimes = { 0, 100 };
	track.selectionOffsets = { 0, 5 };
	track.selectionIDs = { 1, 2 };
	std::vector<int> ids;
	EXPECT_FALSE( track.HasSelection() );
	EXPECT_EQ( track.SampleSelection( 200, &ids ), -1 );

	// Recording over it starts the selection afresh rather than appending to it.
	track.RecordSelection( 300, { 9 } );
	ASSERT_TRUE( track.HasSelection() );
	EXPECT_EQ( track.SampleSelection( 300, &ids ), 0 );
	EXPECT_EQ( ids, ( std::vector<int>{ 9 } ) );
}

TEST( ReplayCameraTrack, UIEventsAtTheSameTimePlayOnceInOrder )
{
	SReplayCameraTrack track;
	track.RecordEvent( 0, { NGameX::RUIE_ACTION_BUTTON, 7 } );
	track.RecordEvent( 50, { NGameX::RUIE_MAP_ACK, 0, 12.0f, 35.0f } );
	track.RecordEvent( 50, { NGameX::RUIE_SELECTION_DST_CLEAR } );
	track.RecordEvent( 49, { NGameX::RUIE_ACTION_BUTTON, 42 } );
	track.RecordEvent( 200, { NGameX::RUIE_REINF_BUTTON, 3 } );

	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 0, true, &due );
	ASSERT_EQ( due.size(), 1u );
	EXPECT_EQ( due.front().nParam, 7 );
	playback.Advance( track, 100, true, &due );
	ASSERT_EQ( due.size(), 2u );
	EXPECT_EQ( due[0].nType, NGameX::RUIE_MAP_ACK );
	EXPECT_EQ( due[0].fY1, 35.0f );
	EXPECT_EQ( due[1].nType, NGameX::RUIE_SELECTION_DST_CLEAR );
	playback.Advance( track, 100, true, &due );
	EXPECT_TRUE( due.empty() );
	playback.Advance( track, 200, true, &due );
	ASSERT_EQ( due.size(), 1u );
	EXPECT_EQ( due.front().nType, NGameX::RUIE_REINF_BUTTON );
}

TEST( ReplayCameraTrack, ReattachingRestoresOnlyTheLatestPanelStates )
{
	SReplayCameraTrack track;
	track.RecordEvent( 0, { NGameX::RUIE_REINF_PANEL, -1 } );
	track.RecordEvent( 0, { NGameX::RUIE_ACTION_TAB, 0 } );
	track.RecordEvent( 10, { NGameX::RUIE_REINF_BUTTON, 4 } );
	track.RecordEvent( 10, { NGameX::RUIE_REINF_PANEL, 4, 1.0f } );
	track.RecordEvent( 15, { NGameX::RUIE_ACTION_TAB, 3 } );
	track.RecordEvent( 20, { NGameX::RUIE_MAP_ACK } );
	track.RecordEvent( 30, { NGameX::RUIE_ACTION_BUTTON, 12 } );

	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 0, true, &due );
	playback.Advance( track, 10, false, &due );
	EXPECT_TRUE( due.empty() );
	playback.Advance( track, 20, true, &due );
	ASSERT_EQ( due.size(), 2u );
	EXPECT_NE( due[0].nType, due[1].nType );
	for ( const auto &event : due )
	{
		if ( event.nType == NGameX::RUIE_ACTION_TAB )
		{
			EXPECT_EQ( event.nParam, 3 );
		}
		else
		{
			EXPECT_EQ( event.nType, NGameX::RUIE_REINF_PANEL );
			EXPECT_EQ( event.nParam, 4 );
			EXPECT_EQ( event.fX1, 1.0f );
		}
	}
	playback.Advance( track, 30, true, &due );
	ASSERT_EQ( due.size(), 1u );
	EXPECT_EQ( due.front().nParam, 12 );
}

TEST( ReplayCameraTrack, UnitAreasRestoreBothHeldKeysAndReleaseIndependently )
{
	SReplayCameraTrack track;
	const int both = NGameX::REPLAY_AREA_SHOOT | NGameX::REPLAY_AREA_DETECTION;
	track.RecordEvent( 10, { NGameX::RUIE_UNIT_AREAS, NGameX::REPLAY_AREA_SHOOT } );
	track.RecordEvent( 10, { NGameX::RUIE_UNIT_AREAS, both } );
	track.RecordEvent( 20, { NGameX::RUIE_UNIT_AREAS, NGameX::REPLAY_AREA_DETECTION } );
	track.RecordEvent( 30, { NGameX::RUIE_UNIT_AREAS, 0 } );
	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 10, true, &due );
	EXPECT_EQ( playback.GetUnitAreas(), both );
	playback.Advance( track, 11, false, &due );
	EXPECT_EQ( playback.GetUnitAreas(), -1 );
	playback.Advance( track, 15, true, &due );
	EXPECT_EQ( playback.GetUnitAreas(), both );
	EXPECT_TRUE( due.empty() );
	playback.Advance( track, 20, true, &due );
	EXPECT_EQ( playback.GetUnitAreas(), NGameX::REPLAY_AREA_DETECTION );
	playback.Advance( track, 30, true, &due );
	EXPECT_EQ( playback.GetUnitAreas(), 0 );
	playback.Advance( track, 0, true, &due );
	EXPECT_EQ( playback.GetUnitAreas(), -1 );
}

TEST( ReplayCameraTrack, NotificationClicksPlayOnceAndOnlyWhileFollowing )
{
	SReplayCameraTrack track;
	for ( int nTime : { 10, 20, 30 } )
	{
		track.RecordEvent( nTime, { NGameX::RUIE_NOTIFICATION_CLICK } );
	}
	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 10, true, &due );
	ASSERT_EQ( due.size(), 1u );
	EXPECT_EQ( due.front().nType, NGameX::RUIE_NOTIFICATION_CLICK );
	playback.Advance( track, 10, true, &due );
	EXPECT_TRUE( due.empty() );
	playback.Advance( track, 20, false, &due );
	EXPECT_TRUE( due.empty() );
	playback.Advance( track, 25, true, &due );
	EXPECT_TRUE( due.empty() );
	playback.Advance( track, 30, true, &due );
	ASSERT_EQ( due.size(), 1u );
	EXPECT_EQ( due.front().nType, NGameX::RUIE_NOTIFICATION_CLICK );
}

TEST( ReplayCameraTrack, ReattachingAppliesSkippedDismissalsSilentlyAndRestoresHover )
{
	SReplayCameraTrack track;
	track.RecordEvent( 0, { NGameX::RUIE_HOVER_OBJECT, -1 } );
	track.RecordEvent( 5, { NGameX::RUIE_HOVER_OBJECT, 17 } );
	track.RecordEvent( 6, { NGameX::RUIE_NOTIFICATION_CLICK, 4, 2.0f } );
	track.RecordEvent( 7, { NGameX::RUIE_NOTIFICATION_CLICK } ); // Legacy sound-only click.
	track.RecordEvent( 8, { NGameX::RUIE_HOVER_OBJECT, 31 } );
	track.RecordEvent( 9, { NGameX::RUIE_HOVER_OBJECT, -1 } );
	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 5, true, &due );
	EXPECT_EQ( playback.GetHoverObject(), 17 );
	playback.Advance( track, 6, false, &due );
	EXPECT_EQ( playback.GetHoverObject(), NGameX::REPLAY_HOVER_UNRECORDED );
	playback.Advance( track, 8, true, &due );
	EXPECT_EQ( playback.GetHoverObject(), 31 );
	ASSERT_EQ( due.size(), 1u );
	EXPECT_EQ( due.front().nParam, 4 );
	EXPECT_EQ( due.front().fX1, 2.0f );
	EXPECT_EQ( due.front().fY1, 1.0f );
	playback.Advance( track, 9, true, &due );
	EXPECT_EQ( playback.GetHoverObject(), -1 );
	EXPECT_TRUE( due.empty() );
	playback.Advance( track, 9, false, &due );
	playback.Advance( track, 9, true, &due );
	EXPECT_TRUE( due.empty() );
}

TEST( ReplayCameraTrack, OlderTrackLeavesViewerAreaControlsAvailable )
{
	SReplayCameraTrack track;
	track.RecordEvent( 5, { NGameX::RUIE_ACTION_TAB, 2 } );
	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 0, false, &due );
	playback.Advance( track, 10, true, &due );
	EXPECT_EQ( playback.GetUnitAreas(), -1 );
	EXPECT_EQ( playback.GetHoverObject(), NGameX::REPLAY_HOVER_UNRECORDED );
	ASSERT_EQ( due.size(), 1u );
	EXPECT_EQ( due.front().nType, NGameX::RUIE_ACTION_TAB );
}

TEST( ReplayCameraTrack, SelectionRectSurvivesReattachingMidDragWithoutReplayingInput )
{
	SReplayCameraTrack track;
	track.RecordEvent( 10, { NGameX::RUIE_SELECTION_RECT, 1, 0.75f, 0.25f } );
	track.RecordEvent( 20, { NGameX::RUIE_ACTION_BUTTON, 3 } );
	track.RecordEvent( 30, { NGameX::RUIE_SELECTION_RECT, 0 } );
	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 0, true, &due );
	EXPECT_EQ( playback.GetSelectionRect().nParam, 0 );
	playback.Advance( track, 10, true, &due );
	EXPECT_TRUE( due.empty() );
	EXPECT_EQ( playback.GetSelectionRect().nParam, 1 );
	playback.Advance( track, 15, false, &due );
	EXPECT_EQ( playback.GetSelectionRect().nParam, 0 );
	playback.Advance( track, 25, true, &due );
	EXPECT_TRUE( due.empty() );
	EXPECT_EQ( playback.GetSelectionRect().nParam, 1 );
	EXPECT_FLOAT_EQ( playback.GetSelectionRect().fX1, 0.75f );
	EXPECT_FLOAT_EQ( playback.GetSelectionRect().fY1, 0.25f );
	playback.Advance( track, 30, true, &due );
	EXPECT_EQ( playback.GetSelectionRect().nParam, 0 );
	playback.Advance( track, 5, true, &due );
	EXPECT_EQ( playback.GetSelectionRect().nParam, 0 );
}

TEST( ReplayCameraTrack, CancelDuringPauseKeepsSelectionRectHidden )
{
	SReplayCameraTrack track;
	track.RecordEvent( 10, { NGameX::RUIE_SELECTION_RECT, 1, 0.5f, 0.5f } );
	track.RecordEvent( 10, { NGameX::RUIE_SELECTION_RECT, 0 } );
	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 10, true, &due );
	EXPECT_TRUE( due.empty() );
	EXPECT_EQ( playback.GetSelectionRect().nParam, 0 );
	playback.Advance( track, 10, false, &due );
	playback.Advance( track, 10, true, &due );
	EXPECT_EQ( playback.GetSelectionRect().nParam, 0 );
}

TEST( ReplayCameraTrack, MissingOrMismatchedUIEventsAreIgnored )
{
	SReplayCameraTrack track;
	NGameX::CReplayUIPlayback playback;
	std::vector<NGameX::SReplayUIEvent> due;
	playback.Advance( track, 0, true, &due );
	EXPECT_TRUE( due.empty() );
	track.eventTimes.push_back( 100 );
	playback.Advance( track, 100, true, &due );
	EXPECT_TRUE( due.empty() );
	track.RecordEvent( 150, { NGameX::RUIE_MAP_ACK } );
	EXPECT_EQ( track.EventCount(), 1u );
	EXPECT_EQ( track.FirstEventAfter( 100 ), 0u );
	track.Clear();
	EXPECT_TRUE( track.events.empty() );
	EXPECT_TRUE( track.eventTimes.empty() );
}
