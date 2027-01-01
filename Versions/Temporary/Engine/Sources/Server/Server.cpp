#include "stdafx.h"

#include "Chat.h"
#include "clients.h"
#include "ControlLobby.h"
#include "Database.h"
#include "InternalPackets.h"
#include "libdb/Logger.h"
#include "Misc/StrProc.h"
#include "Misc/Time64.h"
#include "Server.h"
#include "Server_Client_Common/Commands.h"
#include "Server_Client_Common/CommonPackets.h"
#include "Server_Client_Common/LobbiesIDs.h"
#include "Server_Client_Common/Net.h"
#include "Statistics.h"
#include "System/XmlSaver.h"
#include "Terminal.h"

#include <cstdlib>

#include <fmt/format.h>

// The ## was a no-op that only MSVC accepted: FuncName is already a complete
// token here, and a conforming preprocessor rejects a ## with nothing on its
// left to paste onto.
#define REGISTER_CMD_FUNC( cmd, FuncName ) processCmdsFuncs[cmd] = &CGameServer::FuncName;

void ForcePacketRegistration(); // For too smart linker

CGameServer::CGameServer( CCommands *_pCommands,
                          const std::string &szCfgFile,
                          const std::string &szBackendOverride,
                          const std::string &szDatabaseFileOverride )
	: pCommands( _pCommands )
{
	REGISTER_CMD_FUNC( ESC_CLIENTS, CommandClientsList );
	REGISTER_CMD_FUNC( ESC_CLIENT_STATE, CommandClientState );
	REGISTER_CMD_FUNC( ESC_KICK, CommandKick );
	REGISTER_CMD_FUNC( ESC_GAMES, CommandGames );
	REGISTER_CMD_FUNC( ESC_RELOAD_CONFIG, CommandReloadConfig );
	REGISTER_CMD_FUNC( ESC_SHOW_STATISTICS, CommandShowStatistics );
	REGISTER_CMD_FUNC( ESC_BROADCAST, CommandBroadcast );

	// Initialised, because a configuration file that opens but does not parse
	// leaves every one of these untouched, and they were being read anyway.
	int nNetVersion = 0, nPort = 0;
	std::string szServerName, szDBName;
	int nTerminalPort = 0;

	std::string szBackend = "sqlite";
	std::string szDatabaseFile = "../nivalnet-secure.db";
	{
		CFileStream stream( szCfgFile, CFileStream::WIN_READ_ONLY );
		CPtr<IXmlSaver> pSaver = CreateXmlSaver( &stream, SAVER_MODE_READ );
		if ( !pSaver )
		{
			// This used to dereference the null and take the process with it,
			// with nothing printed: an access violation before any of the
			// output below could run. main checks the file before getting
			// here, so reaching this means it went away in between.
			WriteMSG( "Cannot read the configuration file: %s\n", szCfgFile.c_str() );
			return;
		}

		pSaver->Add( "NetVersion", &nNetVersion );
		pSaver->Add( "Port", &nPort );
		pSaver->Add( "MySQLServer", &szServerName );
		pSaver->Add( "MySQLDBName", &szDBName );
		pSaver->Add( "ServerLogPeriod", &nServerStatisticsLogPeriod );
		pSaver->Add( "TerminalPort", &nTerminalPort );
		pSaver->Add( "DatabaseBackend", &szBackend );
		pSaver->Add( "DatabaseFile", &szDatabaseFile );
	}

	// The command line wins over the file, so a server configured for a daemon
	// can be started against a file without editing the configuration it
	// normally runs with.
	if ( !szBackendOverride.empty() )
	{
		szBackend = szBackendOverride;
	}
	if ( !szDatabaseFileOverride.empty() )
	{
		szDatabaseFile = szDatabaseFileOverride;
	}

	if ( ( szBackend != "mysql" && szBackend != "sqlite" ) || nPort <= 0 || nPort > 65535 || nTerminalPort < 0 ||
	     nTerminalPort > 65535 )
	{
		WriteMSG( "Invalid database backend or listener port.\n" );
		return;
	}
	const bool bUseSqlite = ( szBackend == "sqlite" );
	pDatabase = bUseSqlite ? CreateSqliteDatabase() : CreateMariaDbDatabase();

	SDbConnection connection;
	if ( bUseSqlite )
	{
		// The file is the whole of it; the rest of SDbConnection describes a
		// daemon there is not one of.
		connection.szDatabase = szDatabaseFile;
	}
	else
	{
		connection.szHost = szServerName;
		const char *user = std::getenv( "BK2_DB_USER" );
		const char *secret = std::getenv( "BK2_DB_PASSWORD" );
		if ( !user || !*user || !secret || !*secret )
		{
			WriteMSG( "Set BK2_DB_USER and BK2_DB_PASSWORD for MariaDB.\n" );
			return;
		}
		connection.szUser = user;
		connection.szPassword = secret;
		connection.szDatabase = szDBName;
	}
	if ( !pDatabase->Connect( connection ) )
	{
		WriteMSG( "Database connection FAILED: %s\n", pDatabase->GetLastError().c_str() );
		return;
	}
	WriteMSG( "Database connection established.\n" );
	pClients = new CClients( pDatabase );
	if ( pClients->GetLoginRealm().size() != 43 )
	{
		WriteMSG( "Missing or invalid login realm. Check the secure database and permissions.\n" );
		return;
	}

	pNet = new CNet( nNetVersion, nPort, 30 );
	CNet::SetTimeOut( 20.0f );
	const bool bSuccess = pNet->InitAsServer();
	if ( !bSuccess )
	{
		WriteMSG( "Cannot initialize DTLS on port %d. Check server.pem and server.key.\n", nPort );
		return;
	}

	pNet->StartGame();
	pNet->StartNewPlayerAccept();

	AddLobby( new CControlLobby( pClients, pNet, szCfgFile ) );

	AddLobby( new CChatLobby( pClients, szCfgFile ) );

	WriteMSG( "Server started, port %d, gameversion %d\n", nPort, nNetVersion );

	nDatabasePingTime = GetLongTickCount();
	nLastStatisticsLogTime = GetLongTickCount() - nServerStatisticsLogPeriod;
	pTerminal = new CTerminal( pCommands, nTerminalPort );
	bReady = true;
}

void CGameServer::AddLobby( CPacketProcessor *pLobby )
{
	lobbies.push_back( pLobby );
}

void CGameServer::ProcessCommands()
{
	SCommand cmd;
	while ( pCommands->GetCommand( &cmd ) )
	{
		std::unordered_map<int, PROCESS_CMD_FUNC>::iterator iter = processCmdsFuncs.find( cmd.nCmd );
		//		NI_ASSERT( iter != processCmdsFuncs.end(), fmt::format( "Can't process cmd {}", cmd.nCmd ) );

		if ( iter == processCmdsFuncs.end() )
		{
			continue;
		}

		// Record administrative actions without logging raw command arguments.
		WriteMSG( "Admin command %d\n", static_cast<int>( cmd.nCmd ) );
		PROCESS_CMD_FUNC pfnFunc = iter->second;
		( this->*pfnFunc )( cmd );
	}

	while ( !consoleCommandPackets.empty() )
	{
		CPtr<CNetPacket> pPacket = consoleCommandPackets.front();
		consoleCommandPackets.pop_front();

		int i = 0;
		while ( i < lobbies.size() && !lobbies[i]->ProcessPacket( pPacket ) )
		{
			++i;
		}
	}
}

void CGameServer::RecievePackets()
{
	const uint64_t now = GetLongTickCount();
	if ( now >= resetTraffic )
	{
		traffic.clear();
		resetTraffic = now + 1000;
	}
	// Only wire frames pass through this gate. Local connection and removal events
	// are driver-owned and must be processed even if the client exceeded its budget.
	const CNet::TAdmission admit = [&]( int client, int type, int size )
	{
		// Packet IDs are defined in Server_Client_Common/PacketsRegistration.cpp.
		const bool authentication = type == 4 || type == 63;
		const bool relay = type == 40 || type == 45;
		const bool chat = type == 27 || type == 28 || ( type >= 54 && type <= 62 );
		auto &rate = traffic[client];
		if ( ++rate.packets > 1024 || ( !relay && ++rate.control > 100 ) || ( chat && ++rate.chat > 10 ) ||
		     ( authentication && size > 2048 ) || ( !relay && size > 65536 ) )
		{
			pNet->Kick( client );
			return false;
		}
		return authentication != pClients->IsOnLine( client );
	};
	// Keep packet floods from starving authentication, timeouts and the console.
	for ( int iPacket = 0; iPacket < 512; ++iPacket )
	{
		CPtr<CNetPacket> pPacket = pNet->ReceivePacket( admit );
		if ( !pPacket )
		{
			break;
		}
		const bool bOnline = pClients->IsOnLine( pPacket->nClientID );
		const bool bControlProcessed = lobbies[0]->ProcessPacket( pPacket );

		int i = 1;
		if ( bOnline && !bControlProcessed )
		{
			while ( i < lobbies.size() && !lobbies[i]->ProcessPacket( pPacket ) )
			{
				++i;
			}
		}
	}
}

void CGameServer::SendPackets()
{
	for ( int i = 0; i < lobbies.size(); ++i )
	{
		int nPacketsPerLobbyLeft = 200;
		while ( CPtr<CNetPacket> pPacket = lobbies[i]->GetPacket() )
		{
			pNet->SendPacket( pPacket );
			--nPacketsPerLobbyLeft;
			if ( nPacketsPerLobbyLeft == 0 && lobbies[i]->CanBePaused() )
			{
				break;
			}
		}
	}
}

void CGameServer::Segment()
{
	RecievePackets();
	for ( int i = 0; i < lobbies.size(); ++i )
	{
		lobbies[i]->Segment();
	}
	SendPackets();

	ProcessCommands();
	pClients->RecalcDBOverload();

	const uint64_t nTime = GetLongTickCount();
	if ( nTime > nDatabasePingTime + 60000 ) // once per minute
	{
		nDatabasePingTime = GetLongTickCount();
		if ( !pDatabase->IsAlive() )
		{
			WriteMSG( "Database unavailable. Account operations will fail closed.\n" );
		}
	}

	if ( nTime > nLastStatisticsLogTime + nServerStatisticsLogPeriod )
	{
		nLastStatisticsLogTime = nTime;
		std::vector<std::string> names;
		std::vector<float> values;
		NStatistics::DumpToNameValueVectors( &names, &values );
		NStatistics::Reset();
		pClients->DBLogServerStatistics( names, values );
	}

	pTerminal->Segment();
}

void CGameServer::CommandClientsList( const SCommand &cmd )
{
	if ( !cmd.params.empty() )
	{
		CGetLobbyClientsListPacket *pPacket = new CGetLobbyClientsListPacket( cmd.GetInt( 0 ) );
		consoleCommandPackets.push_back( pPacket );
	}
	else
	{
		const std::unordered_map<int, SCommonClientInfo> &onLine = pClients->GetOnLine();
		std::string szList;
		if ( onLine.empty() )
		{
			szList = "no clients online\n";
		}
		else
		{
			if ( onLine.size() < 20 )
			{
				szList = "clients list: \n";
				for ( std::unordered_map<int, SCommonClientInfo>::const_iterator iter = onLine.begin(); iter != onLine.end();
				      ++iter )
				{
					std::string szNick;
					if ( !pClients->GetNick( iter->first, &szNick ) )
					{
						szList += fmt::format( "  something wrong with client {}\n", iter->first );
					}
					else
					{
						szList += "  " + szNick + "\n";
					}
				}
			}
			szList += fmt::format( "Total clients: {}\n", onLine.size() );
		}

		WriteMSG( "%s", szList.c_str() );
	}
}

void CGameServer::CommandKick( const SCommand &cmd )
{
	std::string szStr;
	const std::string szNick = cmd.GetStr( 0 );
	if ( pClients->IsOnLine( szNick ) )
	{
		int nID;
		if ( pClients->GetClientID( szNick, &nID ) )
		{
			pNet->Kick( nID );
			szStr = "kicked " + cmd.GetStr( 0 ) + "\n";
		}
		else
		{
			szStr = "something wrong with " + cmd.GetStr( 0 ) + "\n";
		}
	}
	else
	{
		szStr = "unknown client " + cmd.GetStr( 0 ) + "\n";
	}

	WriteMSG( "%s", szStr.c_str() );
}

void CGameServer::CommandGames( const SCommand &cmd )
{
	CShowLobbyGamesPacket *pPacket = new CShowLobbyGamesPacket( ERID_CUSTOM );
	consoleCommandPackets.push_back( pPacket );
}

void CGameServer::CommandClientState( const SCommand &cmd )
{
	std::string szStr;

	int nID;
	if ( !pClients->GetClientID( cmd.GetStr( 0 ), &nID ) )
	{
		szStr = fmt::format( "Nick {} isn't online", cmd.GetStr( 0 ) );
	}
	else
	{
		SCommonClientInfo clientInfo;
		if ( !pClients->GetCommonClientInfo( nID, &clientInfo ) )
		{
			szStr = fmt::format( "Something wrong with nick {}", cmd.GetStr( 0 ) );
		}
		else
		{
			szStr = fmt::format( "client {}: ", cmd.GetStr( 0 ) );
			if ( clientInfo.bWant2ReceiveChat )
			{
				szStr += "chat open, ";
			}
			else
			{
				szStr += "chat closed, ";
			}

			switch ( clientInfo.eState )
			{
				case ES_ONLINE:
					szStr += "online";
					break;
				case ES_AWAY:
					szStr += "away";
					break;
				case ES_INGAME:
					szStr += "ingame";
					break;
			}

			switch ( clientInfo.cLobbyID )
			{
				case ERID_CUSTOM:
					szStr += ", in custom lobby";
					break;
				case ERID_NO_LOBBY:
					szStr += ", not in a lobby";
					break;
				default:
					szStr += ", unknown lobby: something wrong with the lobby info";
			}

			if ( clientInfo.nGameID == -1 )
			{
				szStr += ", not in a game";
			}
			else
			{
				szStr += fmt::format( ", in game {}", clientInfo.nGameID );
			}

			WriteMSG( "%s", ( szStr + "\n" ).c_str() );
		}
	}
}

void CGameServer::CommandReloadConfig( const SCommand &cmd )
{
	for ( std::vector<CPtr<CPacketProcessor>>::iterator it = lobbies.begin(); it != lobbies.end(); ++it )
	{
		CPacketProcessor *pLobby = *it;
		pLobby->ReloadConfig();
	}
	WriteMSG( "%s", "Configuration reloaded.\n" );
}

void CGameServer::CommandShowStatistics( const SCommand &cmd )
{
	WriteMSG( "%s", NStatistics::DumpToString().c_str() );
	WriteMSG( "Current database load is %f QPS.\n", pClients->GetQPS() );
}

void CGameServer::CommandBroadcast( const SCommand &cmd )
{
	if ( cmd.params.empty() || cmd.params[0].empty() ||
	     cmd.params[0].find_first_not_of( "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-." ) !=
	         std::string::npos ||
	     cmd.params[0].find( ".." ) != std::string::npos )
	{
		return;
	}
	const std::string szFileName = "../Messages/" + cmd.params[0];
	std::string szText;
	{
		CFileStream stream( szFileName, CFileStream::WIN_READ_ONLY );
		CPtr<IXmlSaver> pSaver = CreateXmlSaver( &stream, SAVER_MODE_READ );
		if ( pSaver )
		{
			pSaver->Add( "Text", &szText );
		}
	}
	std::wstring wszText = NStr::ToUnicode( szText );
	CChatLobby::SetWelcomeText( wszText );
	const std::unordered_map<int, SCommonClientInfo> &onlineClients = pClients->GetOnLine();
	for ( std::unordered_map<int, SCommonClientInfo>::const_iterator it = onlineClients.begin();
	      it != onlineClients.end();
	      ++it )
	{
		const int nID = it->first;
		pNet->SendPacket( new CSystemBroadcastPacket( nID, wszText ) );
	}
}

CGameServer::~CGameServer()
{
	// CObj closes and releases the database; the lobbies and CClients that
	// hold it are released before this runs.
}

#undef REGISTER_CMD_FUNC
