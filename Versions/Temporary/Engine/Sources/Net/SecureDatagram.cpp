#include "stdafx.h"

#include "SecureDatagram.h"
#include "System/PlatformPaths.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <list>
#include <mutex>
#include <string>
#include <vector>

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>

#if OPENSSL_VERSION_NUMBER < 0x40100010L
#error OpenBK2 requires OpenSSL 4.1.1 or later for DTLS 1.3
#endif

namespace NNet
{
namespace
{
	using TClock = std::chrono::steady_clock;
	using TSession = std::unique_ptr<SSL, decltype( &SSL_free )>;

	struct SConnection
	{
		TSession ssl{ nullptr, SSL_free };
		CNodeAddress address;
		TClock::time_point last = TClock::now();
		std::vector<unsigned char> first;
		bool established = false;
		bool bound = false;
	};

	bool Retry( SSL *ssl, int result )
	{
		int error = SSL_get_error( ssl, result );
		return error == SSL_ERROR_WANT_READ || error == SSL_ERROR_WANT_WRITE;
	}

	bool PeerAddress( SSL *ssl, CNodeAddress *address )
	{
		std::unique_ptr<BIO_ADDR, decltype( &BIO_ADDR_free )> peer( BIO_ADDR_new(), BIO_ADDR_free );
		if ( !peer || !SSL_get_peer_addr( ssl, peer.get() ) || BIO_ADDR_family( peer.get() ) != AF_INET )
		{
			return false;
		}
		auto *ip = reinterpret_cast<sockaddr_in *>( address->GetSockAddr() );
		ip->sin_family = AF_INET;
		ip->sin_port = BIO_ADDR_rawport( peer.get() );
		size_t size = sizeof( ip->sin_addr );
		return BIO_ADDR_rawaddress( peer.get(), &ip->sin_addr, &size ) == 1;
	}
} // namespace

struct CSecureDatagram::SState
{
	SOCKET socket;
	bool server;
	bool ready = false;
	std::mutex mutex;
	std::unique_ptr<SSL_CTX, decltype( &SSL_CTX_free )> ctx{ nullptr, SSL_CTX_free };
	std::unique_ptr<X509, decltype( &X509_free )> pin{ nullptr, X509_free };
	TSession listener{ nullptr, SSL_free };
	std::list<SConnection> peers;

	bool Initialize()
	{
		ctx.reset( SSL_CTX_new( server ? DTLS_server_method() : DTLS_client_method() ) );
		if ( !ctx || !SSL_CTX_set_min_proto_version( ctx.get(), DTLS1_3_VERSION ) ||
		     !SSL_CTX_set_max_proto_version( ctx.get(), DTLS1_3_VERSION ) ||
		     !SSL_CTX_set1_groups_list( ctx.get(), "X25519MLKEM768" ) ||
		     !SSL_CTX_set1_sigalgs_list( ctx.get(), "mldsa65" ) )
		{
			return false;
		}
		SSL_CTX_set_options( ctx.get(), SSL_OP_NO_COMPRESSION | SSL_OP_NO_TICKET );
		SSL_CTX_set_session_cache_mode( ctx.get(), SSL_SESS_CACHE_OFF );
		SSL_CTX_set_num_tickets( ctx.get(), 0 );
		if ( !server )
		{
			// Read the installation's pin directly, independent of the working directory and mod VFS.
			const char *file = std::getenv( "BK2_SERVER_PIN" );
			const std::string path = file ? file : NSettings::GetInstallationDirectory() + "/Data/server.pem";
			std::unique_ptr<BIO, decltype( &BIO_free )> input( BIO_new_file( path.c_str(), "r" ), BIO_free );
			if ( !input )
			{
				return false;
			}
			pin.reset( PEM_read_bio_X509( input.get(), nullptr, nullptr, nullptr ) );
			SSL_CTX_set_verify( ctx.get(), SSL_VERIFY_PEER, nullptr );
			return pin && X509_STORE_add_cert( SSL_CTX_get_cert_store( ctx.get() ), pin.get() ) == 1;
		}

		if ( SSL_CTX_use_certificate_file( ctx.get(), "../server.pem", SSL_FILETYPE_PEM ) != 1 ||
		     SSL_CTX_use_PrivateKey_file( ctx.get(), "../server.key", SSL_FILETYPE_PEM ) != 1 ||
		     SSL_CTX_check_private_key( ctx.get() ) != 1 ||
		     !EVP_PKEY_is_a( SSL_CTX_get0_privatekey( ctx.get() ), "ML-DSA-65" ) )
		{
			return false;
		}
		// The listener validates addresses using DTLS 1.3 cookies before handing
		// connections to the game. It owns the demultiplexer, never the socket.
		listener.reset( SSL_new_listener( ctx.get(), SSL_LISTENER_FLAG_ADDRESS_VALIDATION ) );
		if ( !listener )
		{
			return false;
		}
		BIO *bio = BIO_new_dgram( static_cast<int>( socket ), BIO_NOCLOSE );
		if ( !bio )
		{
			return false;
		}
		SSL_set_bio( listener.get(), bio, bio );
		return SSL_set_blocking_mode( listener.get(), 0 ) == 1 && SSL_listen( listener.get() ) == 1;
	}

	bool StartClient( const CNodeAddress &address, CMemoryStream &packet )
	{
		SConnection peer;
		peer.ssl.reset( SSL_new( ctx.get() ) );
		if ( !peer.ssl )
		{
			return false;
		}
		peer.address = address;
		// Do not connect the OS socket. Peer registration retains the original
		// local UDP port and later transfers this socket to the peer driver.
		BIO *bio = BIO_new_dgram( static_cast<int>( socket ), BIO_NOCLOSE );
		if ( !bio )
		{
			return false;
		}
		SSL_set_bio( peer.ssl.get(), bio, bio );
		BIO_dgram_set_peer( bio, peer.address.GetSockAddr() );
		SSL_set_connect_state( peer.ssl.get() );
		SSL_set_options( peer.ssl.get(), SSL_OP_NO_QUERY_MTU );
		SSL_set_mtu( peer.ssl.get(), 1200 );
		const auto *bytes = static_cast<const unsigned char *>( packet.GetBuffer() );
		peer.first.assign( bytes, bytes + packet.GetSize() );
		peers.push_back( std::move( peer ) );
		return true;
	}

	bool Progress( SConnection &peer )
	{
		SSL *ssl = peer.ssl.get();
		if ( !server )
		{
			BIO_dgram_set_peer( SSL_get_wbio( ssl ), peer.address.GetSockAddr() );
		}
		ERR_clear_error();
		if ( !SSL_handle_events( ssl ) )
		{
			return false;
		}
		if ( !peer.established )
		{
			int result = SSL_do_handshake( ssl );
			if ( result != 1 )
			{
				return Retry( ssl, result );
			}
			if ( !server && ( SSL_get_verify_result( ssl ) != X509_V_OK || !SSL_get0_peer_certificate( ssl ) ||
			                  X509_cmp( pin.get(), SSL_get0_peer_certificate( ssl ) ) != 0 ) )
			{
				return false;
			}
			peer.established = true;
		}
		if ( !peer.first.empty() )
		{
			int result = SSL_write( ssl, peer.first.data(), static_cast<int>( peer.first.size() ) );
			if ( result <= 0 )
			{
				return Retry( ssl, result );
			}
			peer.first.clear();
		}
		return true;
	}
};

CSecureDatagram::CSecureDatagram( SOCKET socket, bool server )
	: state( std::make_unique<SState>() )
{
	state->socket = socket;
	state->server = server;
	state->ready = state->Initialize();
}

CSecureDatagram::~CSecureDatagram() = default;

bool CSecureDatagram::Ready() const
{
	return state->ready;
}

bool CSecureDatagram::Bind( const CNodeAddress &address )
{
	std::lock_guard lock( state->mutex );
	for ( auto &peer : state->peers )
	{
		if ( peer.address == address && peer.established && peer.ssl && !peer.bound )
		{
			peer.bound = true;
			return true;
		}
	}
	return false;
}

void CSecureDatagram::Release( const CNodeAddress &address )
{
	std::lock_guard lock( state->mutex );
	state->peers.remove_if( [&]( const SConnection &peer ) { return peer.address == address; } );
}

bool CSecureDatagram::Send( const CNodeAddress &address, CMemoryStream &packet )
{
	std::lock_guard lock( state->mutex );
	if ( !Ready() || packet.GetSize() <= 0 || packet.GetSize() > 1100 )
	{
		return false;
	}
	if ( !state->server && state->peers.empty() )
	{
		return state->StartClient( address, packet );
	}
	for ( auto &peer : state->peers )
	{
		if ( peer.address == address && peer.ssl && peer.established && peer.first.empty() )
		{
			if ( !state->server )
			{
				BIO_dgram_set_peer( SSL_get_wbio( peer.ssl.get() ), peer.address.GetSockAddr() );
			}
			ERR_clear_error();
			return SSL_write( peer.ssl.get(), packet.GetBuffer(), packet.GetSize() ) == packet.GetSize();
		}
	}
	return false;
}

bool CSecureDatagram::Receive( CNodeAddress *address, CMemoryStream *packet )
{
	std::lock_guard lock( state->mutex );
	if ( !Ready() )
	{
		return false;
	}
	if ( state->server && state->peers.size() < 512 )
	{
		ERR_clear_error();
		SConnection peer;
		peer.ssl.reset( SSL_accept_connection( state->listener.get(), SSL_ACCEPT_CONNECTION_NO_BLOCK ) );
		if ( peer.ssl && PeerAddress( peer.ssl.get(), &peer.address ) &&
		     std::none_of( state->peers.begin(),
		                   state->peers.end(),
		                   [&]( const SConnection &other ) { return other.address == peer.address; } ) )
		{
			state->peers.push_back( std::move( peer ) );
		}
	}

	const auto now = TClock::now();
	for ( auto it = state->peers.begin(); it != state->peers.end(); )
	{
		auto &peer = *it;
		// A new handshake from the same IP and port must never inherit an
		// existing player's reliable stream, including its queued replies.
		if ( !peer.ssl )
		{
			++it;
			continue;
		}
		const auto retire = [&]()
		{
			if ( peer.bound || !state->server )
			{
				peer.ssl.reset();
				++it;
			}
			else
			{
				it = state->peers.erase( it );
			}
		};
		if ( now - peer.last > std::chrono::seconds( peer.established ? 65 : 15 ) || !state->Progress( peer ) )
		{
			retire();
			continue;
		}
		if ( peer.established && peer.first.empty() )
		{
			unsigned char bytes[2048];
			ERR_clear_error();
			int size = SSL_read( peer.ssl.get(), bytes, sizeof( bytes ) );
			if ( size > 0 && size <= 1100 )
			{
				*address = peer.address;
				packet->SetSize( 0 );
				packet->Seek( 0 );
				packet->Write( bytes, size );
				packet->Seek( 0 );
				peer.last = now;
				state->peers.splice( state->peers.end(), state->peers, it );
				return true;
			}
			if ( size > 0 || !Retry( peer.ssl.get(), size ) )
			{
				retire();
				continue;
			}
		}
		++it;
	}
	return false;
}
} // namespace NNet
