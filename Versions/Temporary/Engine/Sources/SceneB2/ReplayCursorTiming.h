#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace NReplayCursor
{
class CViewerIdle
{
	using Clock = std::chrono::steady_clock;
	Clock::time_point lastMove;
	float x = 0;
	float y = 0;
	bool bStarted = false;

public:
	bool Update( Clock::time_point now, float fX, float fY )
	{
		if ( !bStarted || fX != x || fY != y )
		{
			bStarted = true;
			lastMove = now;
			x = fX;
			y = fY;
		}
		return now - lastMove >= std::chrono::seconds( 3 );
	}
};

// An ANI step can repeat a frame or hold it longer than the previous one.
class CAnimationTiming
{
	std::vector<int64_t> stepEnds;

public:
	void AddStep( int nMilliseconds )
	{
		const int64_t nStart = stepEnds.empty() ? 0 : stepEnds.back();
		stepEnds.push_back( nStart + (std::max)( 1, nMilliseconds ) );
	}

	size_t StepAt( std::chrono::steady_clock::duration elapsed ) const
	{
		if ( stepEnds.size() < 2 )
		{
			return 0;
		}
		const auto nTime = std::chrono::duration_cast<std::chrono::milliseconds>( elapsed ).count() % stepEnds.back();
		return std::upper_bound( stepEnds.begin(), stepEnds.end(), nTime ) - stepEnds.begin();
	}
};
} // namespace NReplayCursor
