#include "stdafx.h"

#include "DirectUDPLog.h"
#include "System/FileUtils.h"
#include "System/PlatformPaths.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>

#include <fmt/chrono.h>

namespace NDirectUDP
{
namespace
{
	std::ofstream OpenTraceIn( const std::filesystem::path &directory )
	{
		const auto path = directory / "direct-udp.log";
		std::error_code error;
		const auto type = std::filesystem::status( path, error ).type();
		if ( type == std::filesystem::file_type::regular || type == std::filesystem::file_type::not_found )
		{
			return std::ofstream( path, std::ios::app );
		}
		return {};
	}

	std::ofstream OpenTrace()
	{
		const auto executable = std::filesystem::u8path( NFile::GetExecutablePath() );
		if ( executable.is_absolute() )
		{
			auto file = OpenTraceIn( executable.parent_path() );
			if ( file.is_open() )
			{
				return file;
			}
		}
		// A game installed in a read-only directory can still collect the playtest in its profile data root.
		try
		{
			const auto directory = std::filesystem::u8path( NSettings::GetApplicationDataDirectory() );
			std::error_code error;
			std::filesystem::create_directories( directory, error );
			if ( !error )
			{
				return OpenTraceIn( directory );
			}
		}
		catch ( const std::runtime_error & )
		{
			// Failure to locate a writable user directory must not prevent online play.
		}
		return {};
	}

	std::ofstream &TraceFile()
	{
		static std::ofstream file = OpenTrace();
		return file;
	}
} // namespace

bool Enabled()
{
	static const bool enabled = TraceFile().is_open();
	return enabled;
}

void Write( const std::string &message, bool datagram )
{
	// Socket events run on the driver thread, route decisions on the room thread.
	static std::mutex mutex;
	std::lock_guard<std::mutex> lock( mutex );
	// A noisy socket must not fill the trace with unauthenticated datagrams or hide route decisions.
	constexpr unsigned maxDatagramsPerSecond = 64;
	static std::chrono::steady_clock::time_point window;
	static unsigned count = 0;
	bool suppressed = false;
	if ( datagram )
	{
		const auto tick = std::chrono::steady_clock::now();
		if ( tick - window >= std::chrono::seconds( 1 ) )
		{
			window = tick;
			count = 0;
		}
		if ( count > maxDatagramsPerSecond )
		{
			return;
		}
		suppressed = ++count > maxDatagramsPerSecond;
	}
	const auto now = std::chrono::system_clock::now();
	const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>( now.time_since_epoch() ).count() % 1000;
	auto &file = TraceFile();
	file << fmt::format( "{:%Y-%m-%dT%H:%M:%S}.{:03}Z {}\n",
	                     fmt::gmtime( std::chrono::system_clock::to_time_t( now ) ),
	                     ms,
	                     suppressed ? "datagram trace limit reached for this second" : message );
	file.flush();
}

const char *RouteName( EPeerConnectionRoute route )
{
	switch ( route )
	{
		case EPeerConnectionRoute::Direct:
			return "direct UDP";
		case EPeerConnectionRoute::Relay:
			return "server relay";
		default:
			return "undecided";
	}
}

} // namespace NDirectUDP
