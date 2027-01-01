#include "stdafx.h"

#include "DBMPConsts.h"
#include "Misc/StrProc.h"
#include "MPConnectionSettings.h"
#include "System/GlobalVars.h"

#include <charconv>
#include <cstdlib>
#include <cstring>

namespace NGameX
{
int GetMPGameVersion( const NDb::SMultiplayerConsts *pConsts )
{
	// Zero is a valid explicit protocol identifier; only negative values mean unset.
	if ( pConsts && pConsts->nNetGameVersion >= 0 )
	{
		return pConsts->nNetGameVersion;
	}
	return NGlobal::GetVar( "NetGameVersion", 1 );
}

SMPConnectionSettings GetMPConnectionSettings( const NDb::SMultiplayerConsts *pConsts )
{
	// The local launcher selects the bundled lobby for this process only. Leave LAN settings alone.
	if ( const char *port = std::getenv( "OPENBK2_LOCAL_LOBBY_PORT" ) )
	{
		const char *end = port + std::strlen( port );
		int value = 0;
		const auto parsed = std::from_chars( port, end, value );
		if ( parsed.ec == std::errc() && parsed.ptr == end && value > 0 && value <= 65535 )
		{
			return { "127.0.0.1", value, 3 };
		}
	}

	const std::string szAddress = pConsts && !pConsts->szNivalNetIP.empty()
	                                  ? pConsts->szNivalNetIP
	                                  : NStr::ToMBCS( NGlobal::GetVar( "NivalNetIP", "localhost" ) );
	const int nPort = pConsts && pConsts->nNivalNetPort > 0 ? pConsts->nNivalNetPort
	                                                        : static_cast<int>( NGlobal::GetVar( "NivalNetPort", 4200 ) );
	return { szAddress, nPort, GetMPGameVersion( pConsts ) };
}
} // namespace NGameX
