#include "stdafx.h"

#include "ReplayCameraTrack.h"

#include <algorithm>

namespace NGameX
{
int SReplayCameraTrack::operator&( IBinSaver &f )
{
	f.Add( 2, &nRecorderPlayer );
	f.Add( 3, &times );
	f.Add( 4, &placements );
	// Its own chunk, so a track written before the cursor was recorded reads
	// back with no cursors rather than with the bytes misread.
	f.Add( 5, &cursors );
	// The selection, likewise in chunks of its own.
	f.Add( 6, &selectionTimes );
	f.Add( 7, &selectionOffsets );
	f.Add( 8, &selectionIDs );
	// The interface events.
	f.Add( 9, &eventTimes );
	f.Add( 10, &events );
	// Binary search needs ordered timestamps. Validate once when loading,
	// keeping the other tracks usable even if these chunks are incomplete.
	if ( f.IsReading() &&
	     ( eventTimes.size() != events.size() || !std::is_sorted( eventTimes.begin(), eventTimes.end() ) ) )
	{
		eventTimes.clear();
		events.clear();
	}
	return 0;
}
} // namespace NGameX
