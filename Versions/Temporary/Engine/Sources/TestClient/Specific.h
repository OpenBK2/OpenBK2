#pragma once

#include <cstdarg>
#include <cstdio>

inline void WriteMSG( const char *pszFormat, ... )
{
	// Remote chat and game text can exceed a console line.
	char buff[1024] = {};

	va_list va;
	va_start( va, pszFormat );
	std::vsnprintf( buff, sizeof( buff ), pszFormat, va );
	va_end( va );

	Singleton<IConsoleBuffer>()->WriteASCII( CONSOLE_STREAM_CONSOLE, buff );
}
