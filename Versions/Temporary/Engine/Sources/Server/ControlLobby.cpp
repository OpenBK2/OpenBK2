#include "stdafx.h"

#include "clients.h"
#include "ControlLobby.h"
#include "Misc/Time64.h"
#include "Net/OnlinePassword.h"
#include "Server_Client_Common/CommonPackets.h"
#include "Server_Client_Common/GamePackets.h"
#include "Server_Client_Common/LoginPackets.h"
#include "Server_Client_Common/Net.h"
#include "Statistics.h"
#include "System/XmlSaver.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <utility>

#include <fmt/format.h>

CControlLobby::CControlLobby( CClients *_pClients, CNet *_pNet, const std::string &_szCfgFile )
{
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessNewClient );
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessCheckConnectAnswer );
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessRemoveClient );
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessCommonClientStatePacket );
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessNewConnectingClient );
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessDirectClientPacket );
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessThroughServerGamePacket );
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessPingPacket );
	REGISTER_PACKET_PROCESSOR( &CControlLobby::ProcessForgottenPasswordPacket );
	pClients = _pClients;
	pNet = _pNet;
	szCfgFile = _szCfgFile;

	ReloadConfig();
	NStatistics::SetGlobalCounter( "TotalLogins", NStatistics::CreateEventsCounter() );
}

void CControlLobby::ReloadConfig()
{
	CFileStream stream( szCfgFile, CFileStream::WIN_READ_ONLY );
	CPtr<IXmlSaver> pSaver = CreateXmlSaver( &stream, SAVER_MODE_READ );
	if ( !pSaver )
	{
		// Checked rather than asserted: NI_ASSERT compiles to nothing in every
		// build that exists, so this went on to dereference the null. Leaving
		// the previous settings in place is the right answer for a reload.
		WriteMSG( "Cannot read the configuration file: %s\n", szCfgFile.c_str() );
		return;
	}
	pSaver->Add( "CheckCDKeyIsValid", &bCheckCDKeyIsValid );
}

bool CControlLobby::ProcessNewClient( CNetNewClient *pPacket )
{
	const int client = pPacket->nClientID;
	auto token = NPassword::Token();
	if ( token.empty() )
	{
		pNet->Kick( client );
		return true;
	}
	connecting[client] = GetLongTickCount();
	tokens[client] = token;
	auto *request = new CCheckConnectPacket( pClients->GetLoginRealm() );
	request->nClientID = client;
	request->registrationToken = token;
	PushPacket( request );
	return true;
}

void CControlLobby::Reject( int client )
{
	auto *response =
			new CConnectServerPacket( CConnectServerPacket::ECS_FAILED, CConnectServerPacket::ERR_WRONG_PASSWORD );
	response->nClientID = client;
	PushPacket( response );
}

bool CControlLobby::ProcessCheckConnectAnswer( CCheckConnectAnswerPacket *packet )
{
	const int client = packet->nClientID;
	if ( !tokens.erase( client ) )
	{
		return true;
	}
	const bool registration = packet->eConnectType == CCheckConnectAnswerPacket::ECT_REGISTER;
	const auto &nick = packet->szNick;
	auto valid = []( const std::string &text, size_t limit )
	{
		return text.size() <= limit &&
		       std::none_of( text.begin(), text.end(), []( unsigned char c ) { return c < 32 || c == 127; } );
	};
	const auto now = GetLongTickCount();
	if ( now >= resetTime )
	{
		resetTime = now + 60000;
		attempts.clear();
		total = 0;
	}
	if ( ( !registration && packet->eConnectType != CCheckConnectAnswerPacket::ECT_LOGIN ) || nick.empty() ||
	     !valid( nick, 64 ) || packet->clientSecret.size() != 43 ||
	     packet->clientSecret.find_first_not_of( "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+/" ) !=
	         std::string::npos ||
	     ( registration &&
	       ( packet->szCDKey.empty() || !valid( packet->szCDKey, 96 ) || !valid( packet->szEmail, 254 ) ) ) ||
	     jobs.size() >= 2 || total >= 120 || ++attempts["ip/" + pNet->GetIP( client )] > 20 ||
	     ++attempts["account/" + nick] > 6 )
	{
		Reject( client );
		return true;
	}
	++total;
	std::string verifier;
	const bool found = !registration && pClients->GetVerifier( nick, &verifier );
	SLogin job{ client, ++serial, nick, packet->szCDKey, packet->szEmail, registration, {} };
	// Missing accounts also consume one KDF invocation. Never send a verifier to a client.
	try
	{
		job.result = std::async( std::launch::async,
		                         [password = std::move( packet->clientSecret ), verifier, found, registration]()
		                         {
															 if ( found )
															 {
																 return NPassword::Verify( password, verifier ) ? verifier : std::string();
															 }
															 auto hash = NPassword::Hash( password );
															 return registration ? hash : std::string();
														 } );
		pending[client] = job.serial;
		jobs.push_back( std::move( job ) );
	}
	catch ( const std::exception & )
	{
		pending.erase( client );
		Reject( client );
	}
	return true;
}

bool CControlLobby::Segment()
{
	for ( auto it = connecting.begin(); it != connecting.end(); )
	{
		if ( GetLongTickCount() - it->second > 20000 )
		{
			pending.erase( it->first );
			tokens.erase( it->first );
			pNet->Kick( it->first );
			it = connecting.erase( it );
		}
		else
		{
			++it;
		}
	}
	for ( auto it = jobs.begin(); it != jobs.end(); )
	{
		if ( it->result.wait_for( std::chrono::seconds( 0 ) ) != std::future_status::ready )
		{
			++it;
			continue;
		}
		SLogin job = std::move( *it );
		it = jobs.erase( it );
		const int client = job.client;
		const auto active = pending.find( client );
		if ( active == pending.end() || active->second != job.serial )
		{
			continue;
		}
		pending.erase( active );
		std::string hash;
		try
		{
			hash = job.result.get();
		}
		catch ( const std::exception & )
		{
			Reject( client );
			continue;
		}
		std::string current;
		if ( hash.empty() || pClients->IsOnLine( job.nick ) ||
		     ( job.registration ? !pClients->Register( job.nick, hash, job.key, job.email, bCheckCDKeyIsValid )
		                        : ( !pClients->GetVerifier( job.nick, &current ) || current != hash ) ) ||
		     !pClients->SetOnLine( job.nick, client ) )
		{
			Reject( client );
			continue;
		}
		connecting.erase( client );
		auto *response = new CConnectServerPacket( CConnectServerPacket::ECS_SUCCESS, CConnectServerPacket::ERR_UNKNOWN );
		response->nClientID = client;
		PushPacket( response );
		PushPacket( new CMyIDPacket( client ) );
		NStatistics::GetGlobal( "TotalLogins" )->Add( 1.0f );
	}
	return true;
}

bool CControlLobby::ProcessRemoveClient( CNetRemoveClient *pNetRemoveClient )
{
	std::string szNick;
	if ( pClients->GetNick( pNetRemoveClient->nClientID, &szNick ) )
	{
#ifndef CONSOLE_LOG_SILENCE
		WriteMSG( "client %s removed\n", szNick.c_str() );
#endif
	}

	pClients->SetOffLine( pNetRemoveClient->nClientID );
	connecting.erase( pNetRemoveClient->nClientID );
	pending.erase( pNetRemoveClient->nClientID );
	tokens.erase( pNetRemoveClient->nClientID );

	return false;
}

bool CControlLobby::ProcessCommonClientStatePacket( CCommonClientStatePacket *pPacket )
{
	if ( pPacket->eState != ES_ONLINE && pPacket->eState != ES_AWAY && pPacket->eState != ES_INGAME )
	{
		return true;
	}
	SCommonClientInfo clientInfo;
	if ( pClients->GetCommonClientInfo( pPacket->nClientID, &clientInfo ) )
	{
		clientInfo.eState = pPacket->eState;
		pClients->SetCommonClientInfo( pPacket->nClientID, clientInfo );
	}

	return false;
}

bool CControlLobby::ProcessNewConnectingClient( CNewGameConnectingClient *pPacket )
{
	const int nClientID = pPacket->nClientID;
	// The driver supplies the authenticated owner. The single-use token was
	// delivered only to the separate DTLS socket whose address we advertise.
	if ( nClientID != pPacket->nServerID || pPacket->registrationToken.size() != 43 ||
	     ( pPacket->nConnection != 0 && !pClients->SameRoom( nClientID, pPacket->nConnection ) ) )
	{
		return true;
	}
	const auto token = std::find_if(
			tokens.begin(), tokens.end(), [&]( const auto &entry ) { return entry.second == pPacket->registrationToken; } );
	if ( token == tokens.end() )
	{
		return true;
	}
	const int probe = token->first;
	tokens.erase( token );
	const auto start = connecting.find( probe );
	if ( start == connecting.end() || GetLongTickCount() - start->second > 20000 )
	{
		return true;
	}
	const std::string ip = pNet->GetIP( probe );
	const int port = pNet->GetPort( probe );
	if ( ip.empty() || port <= 0 )
	{
		return true;
	}
	pClients->SetGameConnectInfo( nClientID, pPacket->nConnection, ip, port );
	PushPacket( new CGameConnectingClientAccepted( nClientID, pPacket->nConnection ) );

	return true;
}

bool CControlLobby::ProcessDirectClientPacket( CDirectPacketToClient *pPacket )
{
	if ( !pPacket->pPacket || !pClients->SameRoom( pPacket->nClientID, pPacket->nClient ) )
	{
		return true;
	}
	std::swap( pPacket->nClient, pPacket->nClientID );
	PushPacket( pPacket );

	return true;
}

bool CControlLobby::ProcessThroughServerGamePacket( CThroughServerGamePacket *pPacket )
{
	if ( !pPacket->pGamePacket || !pClients->SameRoom( pPacket->nClientID, pPacket->nClient ) )
	{
		return true;
	}
	std::swap( pPacket->nClient, pPacket->nClientID );
	PushPacket( pPacket );

	return true;
}

bool CControlLobby::ProcessPingPacket( CPingPacket *pPacket )
{
	PushPacket( pPacket );

	return true;
}

bool CControlLobby::ProcessForgottenPasswordPacket( CForgottenPasswordPacket *pPacket )
{
	// No recovery address has been verified. Give the same response for every request.
	PushPacket( new CForgottenPasswordAnswerPacket(
			pPacket->nClientID, CForgottenPasswordAnswerPacket::SORRY_SERVICE_IS_NOT_IMPLEMENTED_YET ) );
	return true;
}
