#include "stdafx.h"

#include "Net/OnlinePassword.h"
#include "port/socket.h"
#include "Server_Client_Common/Commands.h"
#include "Terminal.h"

#include <chrono>
#include <cstdarg>
#include <fstream>
#include <future>
#include <map>

#include <openssl/err.h>
#include <openssl/ssl.h>

namespace
{
using TClock = std::chrono::steady_clock;
CTerminal *terminal = nullptr;

bool ReadConfig( std::string *user, std::string *verifier, std::string *bindAddress, std::string *salt )
{
	std::ifstream file( "../admin.ini" );
	std::string line;
	std::map<std::string, std::string> values;
	if ( !std::getline( file, line ) || line != "[admin]" )
	{
		return false;
	}
	while ( std::getline( file, line ) )
	{
		auto pos = line.find( '=' );
		if ( pos == std::string::npos || !values.emplace( line.substr( 0, pos ), line.substr( pos + 1 ) ).second )
		{
			return false;
		}
	}
	*user = values["username"];
	*salt = values["salt"];
	*verifier = values["verifier"];
	*bindAddress = values.count( "bind" ) ? values["bind"] : "127.0.0.1";
	return !user->empty() && user->size() <= 64 && verifier->find( "$argon2id$" ) == 0 && !bindAddress->empty() &&
	       salt->size() == 32 && salt->find_first_not_of( "0123456789abcdef" ) == std::string::npos && values.size() <= 4;
}
} // namespace

// Nonblocking, one management session at a time. Never forward output from
// before authentication, or carry buffered commands into a later session.
struct CTerminal::SConsole
{
	SOCKET listener = INVALID_SOCKET;
	SOCKET client = INVALID_SOCKET;
	std::unique_ptr<SSL_CTX, decltype( &SSL_CTX_free )> ctx{ nullptr, SSL_CTX_free };
	std::unique_ptr<SSL, decltype( &SSL_free )> ssl{ nullptr, SSL_free };
	std::string user, verifier, salt, input, output;
	std::future<bool> verification;
	bool authenticated = false;
	TClock::time_point deadline{}, nextAccept{};
	int writing = 0;

	~SConsole()
	{
		Disconnect();
		if ( listener != INVALID_SOCKET )
		{
			closesocket( listener );
		}
	}

	void Disconnect()
	{
		ssl.reset();
		if ( client != INVALID_SOCKET )
		{
			closesocket( client );
			client = INVALID_SOCKET;
		}
		authenticated = false;
		input.clear();
		output.clear();
		writing = 0;
		nextAccept = TClock::now() + std::chrono::seconds( 1 );
	}

	bool Start( int port )
	{
		std::string bindAddress;
		if ( port < 1 || port > 65535 || !ReadConfig( &user, &verifier, &bindAddress, &salt ) )
		{
			return false;
		}
		ctx.reset( SSL_CTX_new( TLS_server_method() ) );
		if ( !ctx || !SSL_CTX_set_min_proto_version( ctx.get(), TLS1_3_VERSION ) ||
		     !SSL_CTX_set_max_proto_version( ctx.get(), TLS1_3_VERSION ) ||
		     !SSL_CTX_set1_groups_list( ctx.get(), "X25519MLKEM768" ) ||
		     !SSL_CTX_set1_sigalgs_list( ctx.get(), "mldsa65" ) ||
		     SSL_CTX_use_certificate_file( ctx.get(), "../server.pem", SSL_FILETYPE_PEM ) != 1 ||
		     SSL_CTX_use_PrivateKey_file( ctx.get(), "../server.key", SSL_FILETYPE_PEM ) != 1 ||
		     !SSL_CTX_check_private_key( ctx.get() ) )
		{
			return false;
		}
		SSL_CTX_set_num_tickets( ctx.get(), 0 );
		SSL_CTX_set_mode( ctx.get(), SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER );
		sockaddr_in address = {};
		address.sin_family = AF_INET;
		address.sin_port = htons( static_cast<unsigned short>( port ) );
		address.sin_addr.s_addr = inet_addr( bindAddress.c_str() );
		if ( address.sin_addr.s_addr == INADDR_NONE )
		{
			return false;
		}
		listener = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
		unsigned long flag = 1;
		return listener != INVALID_SOCKET && ioctlsocket( listener, FIONBIO, &flag ) == 0 &&
		       bind( listener, reinterpret_cast<sockaddr *>( &address ), sizeof( address ) ) == 0 &&
		       listen( listener, 4 ) == 0;
	}

	bool Retry( int result )
	{
		const int error = SSL_get_error( ssl.get(), result );
		return error == SSL_ERROR_WANT_READ || error == SSL_ERROR_WANT_WRITE;
	}

	bool Step( CCommands *commands )
	{
		const auto now = TClock::now();
		ERR_clear_error();
		if ( verification.valid() )
		{
			if ( verification.wait_for( std::chrono::seconds( 0 ) ) != std::future_status::ready )
			{
				return true;
			}
			if ( !verification.get() || now >= deadline )
			{
				std::fprintf( stderr, "Admin authentication failed.\n" );
				return false;
			}
			authenticated = true;
			deadline = now + std::chrono::minutes( 5 );
			output = "OK\n";
			std::fprintf( stderr, "Admin authenticated.\n" );
		}
		if ( client == INVALID_SOCKET )
		{
			if ( now < nextAccept )
			{
				return true;
			}
			client = accept( listener, nullptr, nullptr );
			if ( client == INVALID_SOCKET )
			{
				return true;
			}
			unsigned long flag = 1;
			ssl.reset( SSL_new( ctx.get() ) );
			if ( ioctlsocket( client, FIONBIO, &flag ) || !ssl || !SSL_set_fd( ssl.get(), static_cast<int>( client ) ) )
			{
				return false;
			}
			SSL_set_accept_state( ssl.get() );
			deadline = now + std::chrono::seconds( 15 );
		}
		if ( now >= deadline )
		{
			return false;
		}
		if ( !SSL_is_init_finished( ssl.get() ) )
		{
			int result = SSL_accept( ssl.get() );
			if ( result != 1 )
			{
				return Retry( result );
			}
			// Disclose the public client salt only after the pinned handshake.
			output = "SALT " + salt + "\n";
			return true;
		}
		if ( !output.empty() )
		{
			if ( !writing )
			{
				writing = static_cast<int>( output.size() );
			}
			int result = SSL_write( ssl.get(), output.data(), writing );
			if ( result <= 0 )
			{
				return Retry( result );
			}
			output.erase( 0, result );
			writing = 0;
		}
		if ( input.find( '\n' ) == std::string::npos )
		{
			char bytes[1024];
			int count = SSL_read( ssl.get(), bytes, sizeof( bytes ) );
			if ( count <= 0 )
			{
				return Retry( count );
			}
			input.append( bytes, count );
			if ( input.size() > 4096 || input.find( '\0' ) != std::string::npos )
			{
				return false;
			}
		}
		const size_t end = input.find( '\n' );
		if ( end == std::string::npos )
		{
			return input.size() <= 1024;
		}
		if ( end > 1024 )
		{
			return false;
		}
		std::string line = input.substr( 0, end );
		input.erase( 0, end + 1 );
		if ( !authenticated )
		{
			auto split = line.find( '\t' );
			if ( split == std::string::npos || !input.empty() || line.size() - split - 1 != 43 )
			{
				return false;
			}
			verification =
					std::async( std::launch::async,
			                [password = line.substr( split + 1 ), hash = verifier, match = line.substr( 0, split ) == user]()
			                { return NPassword::Verify( password, hash ) && match; } );
			return true;
		}
		deadline = now + std::chrono::minutes( 5 );
		std::string error;
		commands->LineEntered( line, &error );
		WriteMSG( "%s", error.c_str() );
		return true;
	}
};

CTerminal::CTerminal( CCommands *commands, int port )
	: pCommands( commands )
{
	auto session = std::make_shared<SConsole>();
	if ( session->Start( port ) )
	{
		console = session;
		terminal = this;
		WriteMSG( "TLS admin console enabled.\n" );
	}
	else
	{
		WriteMSG( "Admin console disabled. Check admin.ini, TLS and TerminalPort if needed.\n" );
	}
}

CTerminal::~CTerminal()
{
	if ( terminal == this )
	{
		terminal = nullptr;
	}
}

void CTerminal::Segment()
{
	if ( !console )
	{
		return;
	}
	try
	{
		if ( !console->Step( pCommands ) )
		{
			console->Disconnect();
		}
	}
	catch ( const std::exception & )
	{
		console->Disconnect();
	}
}

void CTerminal::OutString( const std::string &text )
{
	if ( console && console->authenticated && console->output.size() + text.size() <= 65536 )
	{
		console->output += text;
	}
}

void WriteMSG( const char *format, ... )
{
	char buffer[4096] = {};
	va_list args;
	va_start( args, format );
	std::vsnprintf( buffer, sizeof( buffer ), format, args );
	va_end( args );
	std::fputs( buffer, stdout );
	std::fflush( stdout );
	if ( terminal )
	{
		terminal->OutString( buffer );
	}
}
