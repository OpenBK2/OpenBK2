#include "../SampleLoader.h"

#include <cstddef>
#include <cstring>
#include <vector>

#include <gtest/gtest.h>

namespace
{
// Mono 8-bit PCM with an odd-sized, padded chunk and the bytes "smpl" inside the audio itself.
std::vector<char> MakeWave( bool bSingleFrameLoop )
{
	const char wave[] = "RIFF\x7e\0\0\0WAVE"
											"fmt \x10\0\0\0\x01\0\x01\0\x40\x1f\0\0\x40\x1f\0\0\x01\0\x08\0"
											"data\x0c\0\0\0smplabcdefgh"
											"JUNK\x01\0\0\0x\0"
											"smpl\x3c\0\0\0";
	std::vector<char> data( wave, wave + sizeof( wave ) - 1 );
	const std::size_t sampler = data.size();
	data.resize( sampler + 60 );
	data[sampler + 28] = 1; // One loop, with play count zero for infinite repeats.
	data[sampler + 44] = bSingleFrameLoop ? 11 : 0;
	data[sampler + 48] = 11;
	return data;
}

TEST( SampleLoader, SkipsNonWaveDataAndStopsAtChunkBoundaries )
{
	auto data = MakeWave( false );
	data[8] = 'X';
	auto original = data;
	NSound::IgnoreWaveLoops( data );
	EXPECT_EQ( data, original );

	// A sampler chunk beyond the declared RIFF end belongs to trailing data.
	data[8] = 'W';
	data[4] = 58;
	original = data;
	NSound::IgnoreWaveLoops( data );
	EXPECT_EQ( data, original );

	// A corrupt chunk size must not wrap on 32-bit builds or reach the next chunk.
	data = MakeWave( false );
	std::memset( data.data() + 40, 0xff, 4 );
	original = data;
	NSound::IgnoreWaveLoops( data );
	EXPECT_EQ( data, original );
}

TEST( SampleLoader, WholeClipAndSingleFrameLoopsHaveFiniteLengths )
{
	ASSERT_TRUE( FSOUND_Init( 44100, 2, 0 ) );
	for ( const bool bSingleFrameLoop : { false, true } )
	{
		auto data = MakeWave( bSingleFrameLoop );
		FSOUND_SAMPLE *pSample = NSound::LoadSample( data );
		EXPECT_NE( pSample, nullptr );
		if ( pSample )
		{
			EXPECT_EQ( FSOUND_Sample_GetLength( pSample ), 12u );
			EXPECT_EQ( std::memcmp( data.data() + 44, "smplabcdefgh", 12 ), 0 );
			FSOUND_Sample_Free( pSample );
		}
	}
	FSOUND_Close();
}
} // namespace
