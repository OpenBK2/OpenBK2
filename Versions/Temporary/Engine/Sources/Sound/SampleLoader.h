#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include <fmod.h>
#include <SDL3/SDL_endian.h>

namespace NSound
{
inline std::uint32_t ReadChunkSize( const char *pChunk )
{
	std::uint32_t nSize;
	std::memcpy( &nSize, pChunk + 4, sizeof( nSize ) );
	return SDL_Swap32LE( nSize );
}

inline void IgnoreWaveLoops( std::vector<char> &data )
{
	if ( data.size() < 12 || std::memcmp( data.data(), "RIFF", 4 ) != 0 ||
	     std::memcmp( data.data() + 8, "WAVE", 4 ) != 0 )
	{
		return;
	}

	const std::size_t nRiffSize = ReadChunkSize( data.data() );
	if ( nRiffSize < 4 || nRiffSize > data.size() - 8 )
	{
		return;
	}

	// RIFF sizes exclude the chunk header and any padding to the next even byte.
	const std::size_t nEnd = 8 + nRiffSize;
	std::size_t nPos = 12;
	while ( nEnd - nPos >= 8 )
	{
		char *pChunk = data.data() + nPos;
		const std::size_t nSize = ReadChunkSize( pChunk );
		nPos += 8;
		if ( nSize > nEnd - nPos )
		{
			return;
		}

		// SDL_mixer reports an infinite duration for embedded loops, which PlaySample treats
		// as zero milliseconds. Hide the sampler chunk in this copy and let the game loop the clip.
		if ( std::memcmp( pChunk, "smpl", 4 ) == 0 )
		{
			std::memcpy( pChunk, "JUNK", 4 );
		}
		nPos += nSize;
		if ( nPos == nEnd )
		{
			return;
		}
		nPos += nSize & 1;
	}
}

inline FSOUND_SAMPLE *LoadSample( std::vector<char> &data )
{
	if ( data.empty() )
	{
		return nullptr;
	}
	IgnoreWaveLoops( data );
	return FSOUND_Sample_Load( FSOUND_UNMANAGED, data.data(), FSOUND_LOADMEMORY, 0, static_cast<int>( data.size() ) );
}
} // namespace NSound
