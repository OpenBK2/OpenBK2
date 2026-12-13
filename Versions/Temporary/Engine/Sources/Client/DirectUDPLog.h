#pragma once

#if BK2_DIRECT_UDP_TRACE

#include "PeerConnectionRoute.h"

#include <cstdint>
#include <string>
#include <utility>

#include <fmt/format.h>

namespace NDirectUDP
{

bool Enabled();
void Write( const std::string &message, bool datagram = false );
const char *RouteName( EPeerConnectionRoute route );

template <typename... Args>
void Log( fmt::format_string<Args...> format, Args &&...args )
{
	if ( Enabled() )
	{
		Write( fmt::format( format, std::forward<Args>( args )... ) );
	}
}

// The lobby forwards the same setup ID and attempt number to both players.
template <typename... Args>
void Peer( int peer, uint32_t setup, int attempt, fmt::format_string<Args...> format, Args &&...args )
{
	if ( Enabled() )
	{
		Write( fmt::format( "peer={} setup={} attempt={} {}",
		                    peer,
		                    setup,
		                    attempt,
		                    fmt::format( format, std::forward<Args>( args )... ) ) );
	}
}

} // namespace NDirectUDP

#define TRACE_UDP_LOG( ... ) NDirectUDP::Log( __VA_ARGS__ )
#define TRACE_UDP_PEER( ... ) NDirectUDP::Peer( __VA_ARGS__ )
#else
// Discard the arguments too, including endpoint lookups and diagnostic strings.
#define TRACE_UDP_LOG( ... ) ( (void)0 )
#define TRACE_UDP_PEER( ... ) ( (void)0 )
#endif
