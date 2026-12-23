#include "../ReplayCursorTiming.h"

#include <chrono>

#include <gtest/gtest.h>

using namespace std::chrono_literals;

TEST( ReplayCursorTiming, HidesOnlyAfterThreeSecondsWithoutViewerMovement )
{
	NReplayCursor::CViewerIdle idle;
	const std::chrono::steady_clock::time_point start{};
	EXPECT_FALSE( idle.Update( start, 0, 0 ) );
	EXPECT_FALSE( idle.Update( start + 2999ms, 0, 0 ) );
	EXPECT_TRUE( idle.Update( start + 3s, 0, 0 ) );
	EXPECT_FALSE( idle.Update( start + 4s, 1, 0 ) );
	EXPECT_FALSE( idle.Update( start + 6s, 1, 1 ) );
	EXPECT_TRUE( idle.Update( start + 9s, 1, 1 ) );
	// Returning from the menu starts a fresh idle interval at the same position.
	idle = {};
	EXPECT_FALSE( idle.Update( start + 10s, 1, 1 ) );
}

TEST( ReplayCursorTiming, RespectsFrameDelaysAndWrapsAfterLongStalls )
{
	NReplayCursor::CAnimationTiming timing;
	timing.AddStep( 20 );
	EXPECT_EQ( timing.StepAt( 1h ), 0u );
	timing.AddStep( 80 );
	EXPECT_EQ( timing.StepAt( 19ms ), 0u );
	EXPECT_EQ( timing.StepAt( 20ms ), 1u );
	EXPECT_EQ( timing.StepAt( 99ms ), 1u );
	EXPECT_EQ( timing.StepAt( 100ms ), 0u );
	EXPECT_EQ( timing.StepAt( 1h + 30ms ), 1u );
}
