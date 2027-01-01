#include "stdafx.h"

#include "Connection.h"
#include "ConnectionEffort.h"
#include "ConnectionEffortInternal.h"
#include "ConnectionInternal.h"
#include "ConnectServerProcessor.h"
#include "DirectUDPLog.h"
#include "Net/NetLowest.h"
#include "PeerPathProbePacket.h"
#include "PlayGameProcessor.h"
#include "port/time.h"
#include "Server_Client_Common/CommonPackets.h"
#include "Server_Client_Common/GamePackets.h"
#include "Server_Client_Common/Net.h"
#include "Server_Client_Common/NetLogger.h"

#include "Client_export.h"

#include <cstdint>

#include <fmt/format.h>

static const uint32_t dwWaitingPacketTimeout = 300000;
const int CONNECTION_TIMEOUT = 20;
// Registration (20s), discovery (1s), two direct attempts (30s), and relay
// confirmation (15s) each need their budget even on an unreachable direct path.
static const uint32_t JOIN_TIMEOUT = 70000;
static const uint32_t ROUTE_CONFIRM_TIMEOUT = 15000;

CPlayGameProcessor::CPlayGameProcessor(
		CNet *_pNet, const char *pszServerIP, const int _nNetGameVersion, const int _nServerPort, const int _nTimeOut )
	: pNet( _pNet )
	, nNetGameVersion( _nNetGameVersion )
	, szServerIP( pszServerIP )
	, nServerPort( _nServerPort )
	, nTimeOut( _nTimeOut )
{
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessCreateGame );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessConnectGame );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessMyIDPacket );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessGameConnectingClientAccepted );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessLeaveGame );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessClientWantToConnect );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessGameKilled );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessAnswerConnectGame );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessKickClient );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessClientWasKicked );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessConnectedGameID );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessConnectGameFailed );
	REGISTER_PACKET_PROCESSOR( &CPlayGameProcessor::ProcessGameClientDead );

	NEffortsFactory::SetServerInfo( szServerIP, nServerPort, nNetGameVersion );
}

void CPlayGameProcessor::StartServerConnect()
{
	pAcceptGamersNet = new CNet( nNetGameVersion, nServerPort, 60 );
	CNet::SetTimeOut( CONNECTION_TIMEOUT );
	pLinksManager = new NNet::CGameLinksManager();
	pLinksManager->Init( 0 );
	// Registration uses the lobby's trust policy. Keep the UDP port for direct play.
	if ( pNet->IsOnline() )
	{
		pLinksManager->StartOnline( false );
	}
	TRACE_UDP_LOG( "accepting socket={} registering with {}:{} net_version={}",
	               pLinksManager->GetTracePort(),
	               szServerIP,
	               nServerPort,
	               nNetGameVersion );
	pAcceptGamersNet->InitAsClient( pLinksManager, pNet->IsOnline() );
	pConnectServerProcessor = new CConnectServerProcessor( pAcceptGamersNet, false );
	if ( serverAddress.SetInetName( szServerIP.c_str(), nServerPort ) )
	{
		CMemoryStream pwd;
		pAcceptGamersNet->ConnectGame( serverAddress, pwd );
	}
	else
	{
		TRACE_UDP_LOG( "could not resolve accepting socket registration server {}:{}", szServerIP, nServerPort );
	}
}

bool CPlayGameProcessor::ProcessCreateGame( CCreateGamePacket *pPacket )
{
	TRACE_UDP_LOG( "host requested room creation" );
	Clear();
	pConnectGamePacket = pPacket;
	StartServerConnect();

	return true;
}

bool CPlayGameProcessor::ProcessConnectGame( CConnectGamePacket *pPacket )
{
	TRACE_UDP_LOG( "player requested to join room={}", pPacket->nGameID );
	Clear();
	pConnectGamePacket = pPacket;
	nOurGameID = pPacket->nGameID;
	StartServerConnect();

	return true;
}

bool CPlayGameProcessor::ProcessAnswerConnectGame( CAnswerConnectGame *pPacket )
{
	// The lobby sends the game ID first. Ignore a cancelled join's trailing roster.
	if ( nOurGameID < 0 || pConnectGamePacket || bAwaitingGameID )
	{
		return true;
	}

	// GameX needs these identities too. The host can have assigned fewer slots
	// than the number of people already admitted by the lobby.
	PushPacket( pPacket );
	for ( std::list<int>::iterator iter = pPacket->clients.begin(); iter != pPacket->clients.end(); ++iter )
	{
		joiningPeers.insert( *iter );
		static uint32_t nextSetupID = GetCurrentTimeMilliseconds();
		SPeerSetup &setup = peerSetups[*iter];
		setup.bInitiator = true;
		setup.nSetupID = ++nextSetupID;
		setup.dwStartTime = GetCurrentTimeMilliseconds();
		setup.pClientEffort = new CSimpleClientEffort(
				nMyServerID, *iter, pNet, szServerIP, nServerPort, nNetGameVersion, nTimeOut, nOurGameID, setup.nSetupID );
		CreateConnectionEffort( setup.pClientEffort, *iter );
	}
	dwJoinStartTime = GetCurrentTimeMilliseconds();

	return true;
}

bool CPlayGameProcessor::ProcessConnectGameFailed( CConnectGameFailed *pPacket )
{
	if ( !bAwaitingGameID )
	{
		return true;
	}
	PushPacket( pPacket );
	Clear();

	return true;
}

bool CPlayGameProcessor::ProcessClientWantToConnect( CClientWantToConnect *pPacket )
{
	const int nClientID = pPacket->nWantedClient;
	if ( nOurGameID < 0 || pConnectGamePacket || bAwaitingGameID || pPacket->nClientID != 0 ||
	     connections.count( nClientID ) || peerSessions.count( nClientID ) || joiningPeers.count( nClientID ) )
	{
		return true;
	}
	// A player can cancel before its old tentative setup subscribed to departure. The lobby orders the
	// new introduction after that player's old setup controls, even when the persistent client ID is reused.
	connectionEfforts.erase( nClientID );
	SPeerSetup &setup = peerSetups.insert_or_assign( nClientID, SPeerSetup() ).first->second;
	setup.szIP = pPacket->szIP;
	setup.nPort = pPacket->nPort;
	setup.dwStartTime = GetCurrentTimeMilliseconds();
	TRACE_UDP_LOG( "room={} acceptor self={} introduced to peer={} at {}:{} on socket={}",
	               nOurGameID,
	               nMyServerID,
	               nClientID,
	               setup.szIP,
	               setup.nPort,
	               pLinksManager ? pLinksManager->GetTracePort() : 0 );

	// Use the existing server-forwarded packet format for setup only. The peer
	// needs the bound local endpoint before login, not after the UDP handshake.
	NNet::CNodeAddressSet localAddresses;
	if ( pLinksManager && pLinksManager->GetSelfAddress( &localAddresses ) )
	{
		NNet::CNodeAddress address;
		for ( int i = 0; localAddresses.GetAddress( i, &address ); ++i )
		{
			pNet->SendPacket( new CDirectPacketToClient(
					0,
					pPacket->nWantedClient,
					new CClientGameConnectInfo( 0, address.GetIP(), address.GetPort(), nMyServerID ) ) );
		}
	}

	return true;
}

bool CPlayGameProcessor::ProcessMyIDPacket( CMyIDPacket *pPacket )
{
	nMyServerID = pPacket->nMyID;
	PushPacket( pPacket );
	return true;
}

void CPlayGameProcessor::ProcessConnectServerProcessor()
{
	if ( pConnectServerProcessor )
	{
		pConnectServerProcessor->Segment();
		CPtr<CNetPacket> pPacket = 0;
		while ( pConnectServerProcessor && ( pPacket = pConnectServerProcessor->GetPacket() ) )
		{
			if ( CConnectServerPacket *pConnectPacket = dynamic_cast_ptr<CConnectServerPacket *>( pPacket ) )
			{
				ProcessConnectServerPacket( pConnectPacket );
			}
		}
	}
}

void CPlayGameProcessor::DispatchAcceptingGamersPackets()
{
	while ( pAcceptGamersNet )
	{
		CPtr<CNetPacket> pPacket = pAcceptGamersNet->ReceivePacket();
		if ( !pPacket )
		{
			break;
		}
		GetNetLogger()->Log( "client", fmt::format( "receive acceptgamers net {}", GetPacketInfo( pPacket ) ) );
		// Only the registration server uses ID zero. Accepted peers have their
		// own physical IDs and cannot dispatch lobby events during a departure drain.
		bool bProcessed = pPacket->nClientID == 0 && ProcessPacket( pPacket );
		if ( !bProcessed && pConnectServerProcessor )
		{
			bProcessed = pConnectServerProcessor->ProcessPacket( pPacket );
		}

		for ( const auto &entry : connectionEfforts )
		{
			if ( bProcessed )
			{
				break;
			}
			bProcessed = entry.second->ProcessPacket( pPacket );
		}

		if ( !bProcessed )
		{
			for ( const auto &connection : GetConnections() )
			{
				if ( connection->GetNet() == pAcceptGamersNet && connection->ProcessPacketFromPlayersNet( pPacket ) )
				{
					bProcessed = true;
					break;
				}
			}
		}
		// Identity and the first game packet can arrive before a connection is installed.
		if ( !bProcessed && pPacket->nClientID != 0 )
		{
			waitingPackets.emplace_back( pPacket, GetCurrentTimeMilliseconds() );
		}
	}
}

void CPlayGameProcessor::DrainDepartingConnections( int nClientID )
{
	// The lobby can report departure before this frame's shared UDP receive pass.
	// Route already received frames to their owners while the peer IDs still exist.
	DispatchAcceptingGamersPackets();
	for ( const auto &connection : GetConnections( nClientID ) )
	{
		DrainConnectionPackets( connection, true );
	}
}

void CPlayGameProcessor::DrainConnectionPackets( IConnection *pConnection, bool bServerConfirmed )
{
	if ( bServerConfirmed )
	{
		// Departure can overtake route confirmation. Deliver the already received
		// session prefix before the ordered server removal, including during recovery.
		for ( auto &entry : peerSetups )
		{
			if ( entry.second.pConnection.GetPtr() == pConnection ||
			     ( !entry.second.pConnection && connections.count( entry.first ) &&
			       connections.at( entry.first ).GetPtr() == pConnection ) )
			{
				for ( const auto &packet : entry.second.packets )
				{
					ReceiveSessionPacket( packet );
				}
				entry.second.packets.clear();
			}
		}
	}
	while ( CPtr<CNetPacket> pPacket = pConnection->GetPacket() )
	{
		if ( CGameClientRemoved *pRemoved = dynamic_cast<CGameClientRemoved *>( pPacket.GetPtr() ) )
		{
			if ( peerSessions.find( pRemoved->nClientID ) != peerSessions.end() && !bServerConfirmed )
			{
				const auto pending = peerSetups.find( pRemoved->nClientID );
				if ( pending != peerSetups.end() && pending->second.pConnection.GetPtr() == pConnection )
				{
					pending->second.bTested = false;
					continue;
				}
				SPeerSession &session = peerSessions.at( pRemoved->nClientID );
				if ( session.pStandby.GetPtr() == pConnection )
				{
					session.bStandbyReady = false;
				}
				else if ( pConnection->GetRoute() == EPeerConnectionRoute::Direct )
				{
					failedDirectPeers.insert( pRemoved->nClientID );
				}
				continue;
			}
			const auto setup = peerSetups.find( pRemoved->nClientID );
			if ( setup != peerSetups.end() )
			{
				setup->second.bTested = false;
				continue;
			}
			// LOGOUT on a direct channel can overtake the final command prefix
			// and self-departure relayed through the lobby. Subscribe to the same
			// server stream instead of choosing a fallback cutoff prematurely.
			if ( !bServerConfirmed && pendingServerRemovals.insert( pRemoved->nClientID ).second )
			{
				pNet->SendPacket( new CThroughServerConnectionPacket( 0, pRemoved->nClientID, nOurGameID ) );
			}
			continue;
		}
		if ( dynamic_cast<CNewGameClient *>( pPacket.GetPtr() ) )
		{
			const auto session = peerSessions.find( pPacket->nClientID );
			if ( session != peerSessions.end() && session->second.pStandby.GetPtr() == pConnection )
			{
				session->second.bStandbyReady = true;
			}
			const auto setup = peerSetups.find( pPacket->nClientID );
			// A standby can finish its relay test while the next direct candidate still has no connection.
			if ( setup != peerSetups.end() && setup->second.pConnection.GetPtr() == pConnection )
			{
				TRACE_UDP_PEER( pPacket->nClientID,
				                setup->second.nSetupID,
				                setup->second.nAttempt,
				                "{} connection test received",
				                NDirectUDP::RouteName( pConnection->GetRoute() ) );
				setup->second.bTested = true;
				continue;
			}
			if ( session != peerSessions.end() )
			{
				continue;
			}
			joiningPeers.erase( pPacket->nClientID );
		}
		const auto setup = peerSetups.find( pPacket->nClientID );
		if ( setup != peerSetups.end() && !bServerConfirmed &&
		     ( ( !setup->second.pConnection && !peerSessions.count( pPacket->nClientID ) ) ||
		       setup->second.pConnection.GetPtr() == pConnection ) )
		{
			setup->second.packets.push_back( pPacket );
			continue;
		}
		ReceiveSessionPacket( pPacket );
	}
}

void CPlayGameProcessor::ProcessEfforts()
{
	std::list<CPtr<CConnectionEffort>> success, failed;

	for ( TConnectionEfforts::iterator iter = connectionEfforts.begin(); iter != connectionEfforts.end(); ++iter )
	{
		CConnectionEffort *pEffort = iter->second;
		pEffort->Segment();

		const CConnectionEffort::EState eState = pEffort->GetState();
		if ( eState == CConnectionEffort::ES_SUCCESS )
		{
			success.push_back( pEffort );
		}
		if ( eState == CConnectionEffort::ES_FAILED )
		{
			failed.push_back( pEffort );
		}
	}

	for ( std::list<CPtr<CConnectionEffort>>::iterator iter = success.begin(); iter != success.end(); ++iter )
	{
		CPtr<CConnectionEffort> pEffort = *iter;
		const int nClientServerID = pEffort->GetClientServerID();
		connectionEfforts.erase( nClientServerID );

		CPtr<IConnection> pConnection = pEffort->CreateConnection();
		const auto setup = peerSetups.find( nClientServerID );
		if ( setup != peerSetups.end() )
		{
			setup->second.pConnection = pConnection;
		}
		else
		{
			connections[nClientServerID] = pConnection;
		}

		// The identity and the first game packets can arrive in one receive batch.
		// Replay buffered packets in order as soon as the accepting connection exists.
		if ( pConnection->GetNet() == pAcceptGamersNet )
		{
			for ( auto packet = waitingPackets.begin(); packet != waitingPackets.end(); )
			{
				if ( pConnection->ProcessPacketFromPlayersNet( packet->pPacket ) )
				{
					packet = waitingPackets.erase( packet );
				}
				else
				{
					++packet;
				}
			}
			DrainConnectionPackets( pConnection );
		}
	}

	for ( std::list<CPtr<CConnectionEffort>>::iterator iter = failed.begin(); iter != failed.end(); ++iter )
	{
		CPtr<CConnectionEffort> pEffort = *iter;
		// Taken before the next effort is made, because it is the id this
		// failed effort was for and CreateConnectionEffort needs it to report
		// the client as removed when there is no next effort to try.
		const int nClientServerID = pEffort->GetClientServerID();
		connectionEfforts.erase( nClientServerID );
		if ( peerSetups.find( nClientServerID ) != peerSetups.end() )
		{
			// Retry/fallback belongs to the initiating setup state machine.
			continue;
		}

		CPtr<CConnectionEffort> pNextEffort = pEffort->CreateNextEffort( nOurGameID );
		if ( !pNextEffort && joiningPeers.find( nClientServerID ) != joiningPeers.end() )
		{
			// A failed join is not a departure of an already assigned player.
			// Release the server room and send the UI's actual failure event.
			pNet->SendPacket( new CLeaveGamePacket( 0, nOurGameID ) );
			Clear();
			PushPacket( new CConnectGameFailed() );
			return;
		}
		CreateConnectionEffort( pNextEffort, nClientServerID );
	}
}

bool CPlayGameProcessor::Segment()
{
	ProcessConnectServerProcessor();
	DispatchAcceptingGamersPackets();
	for ( const auto &connection : GetConnections() )
	{
		DrainConnectionPackets( connection );
	}

	ProcessEfforts();
	ProcessPeerSetups();
	ProcessPeerSessions();
	if ( !joiningPeers.empty() && GetCurrentTimeMilliseconds() - dwJoinStartTime > JOIN_TIMEOUT )
	{
		TRACE_UDP_LOG( "room={} overall join timed out after {} ms with {} peer(s) pending",
		               nOurGameID,
		               JOIN_TIMEOUT,
		               joiningPeers.size() );
		// Also bound the final connection-test exchange, after identity succeeds.
		pNet->SendPacket( new CLeaveGamePacket( 0, nOurGameID ) );
		Clear();
		PushPacket( new CConnectGameFailed() );
	}

	uint32_t dwCurTime = GetCurrentTimeMilliseconds();
	std::list<SWaitingPacket>::iterator iter = waitingPackets.begin();
	while ( iter != waitingPackets.end() )
	{
		const SWaitingPacket &packet = *iter;
		if ( dwCurTime - packet.dwStartTime > dwWaitingPacketTimeout )
		{
			iter = waitingPackets.erase( iter );
		}
		else
		{
			++iter;
		}
	}

	std::list<int> deadConnections;
	for ( TConnections::iterator conn_iter = connections.begin(); conn_iter != connections.end(); ++conn_iter )
	{
		IConnection *pConnection = conn_iter->second;
		if ( !pConnection->IsAlive() )
		{
			deadConnections.push_back( conn_iter->first );
		}
	}

	for ( std::list<int>::iterator iter = deadConnections.begin(); iter != deadConnections.end(); ++iter )
	{
		connections.erase( *iter );
	}

	return true;
}

void CPlayGameProcessor::SendPeerSetup( int nClientID, CPeerSetupPacket::EAction action )
{
	const SPeerSetup &setup = peerSetups.at( nClientID );
	CPtr<CPeerSetupPacket> packet = new CPeerSetupPacket( nOurGameID, setup.nSetupID, setup.nAttempt, action );
	packet->bRecovery = setup.bRecovery;
	pNet->SendPacket( new CDirectPacketToClient( 0, nClientID, packet ) );
}

void CPlayGameProcessor::SelectRelay( int nClientID )
{
	SPeerSetup &setup = peerSetups.at( nClientID );
	TRACE_UDP_PEER( nClientID,
	                setup.nSetupID,
	                setup.nAttempt,
	                "selecting server relay: {}",
	                setup.bInitiator ? "direct attempts exhausted" : "initiator requested relay" );
	setup.route = EPeerConnectionRoute::Relay;
	setup.bTested = false;
	setup.bConfirmed = false;
	setup.packets.clear();
	setup.dwStartTime = GetCurrentTimeMilliseconds();
	connectionEfforts.erase( nClientID );
	setup.pConnection = nullptr;
	// Retain the registered socket/effort so direct can be probed and restored.
	if ( connections.count( nClientID ) && connections.at( nClientID )->GetRoute() == EPeerConnectionRoute::Relay )
	{
		setup.pConnection = connections.at( nClientID );
		setup.bTested = true;
	}
	else if ( peerSessions.count( nClientID ) )
	{
		SPeerSession &session = peerSessions.at( nClientID );
		if ( session.pStandby && session.pStandby->GetRoute() == EPeerConnectionRoute::Relay )
		{
			setup.pConnection = session.pStandby;
			setup.bTested = session.bStandbyReady;
		}
	}
	if ( setup.bInitiator )
	{
		// Selection precedes the relay test on the same ordered lobby stream.
		SendPeerSetup( nClientID, CPeerSetupPacket::SelectRelay );
	}
	pNet->SendPacket( new CThroughServerConnectionPacket( 0, nClientID, nOurGameID ) );
	if ( !setup.pConnection )
	{
		setup.pConnection = new CThroughServerConnection( nClientID, pNet );
	}
	GetNetLogger()->Log(
			"client", fmt::format( "peer {} selecting server relay after {} direct attempts", nClientID, setup.nAttempt ) );
}

void CPlayGameProcessor::ProcessPeerSetup( int nClientID, const CPeerSetupPacket &packet )
{
	if ( packet.nGameID != nOurGameID || packet.nAttempt < 1 )
	{
		return;
	}
	if ( packet.eAction == CPeerSetupPacket::SwitchRoute || packet.eAction == CPeerSetupPacket::ConfirmRoute ||
	     packet.eAction == CPeerSetupPacket::RejectRoute )
	{
		ProcessRouteSwitch( nClientID, packet );
		return;
	}
	if ( !packet.bRecovery && packet.nAttempt > CSimpleClientEffort::DIRECT_ATTEMPTS )
	{
		return;
	}
	const auto session = peerSessions.find( nClientID );
	if ( packet.bRecovery && ( session == peerSessions.end() || session->second.nSetupID != packet.nSetupID ) )
	{
		return;
	}
	if ( packet.eAction == CPeerSetupPacket::RequestRecovery )
	{
		if ( packet.bRecovery && session->second.bInitiator && packet.nAttempt == session->second.nAttempt )
		{
#if BK2_DIRECT_UDP_TRACE
			LogPeerRecovery( nClientID, "peer requested recovery" );
#endif
			BeginPeerRecovery( nClientID );
		}
		return;
	}
	if ( session != peerSessions.end() && peerSetups.count( nClientID ) == 0 )
	{
		// Our direct confirmation can cross the initiator's deadline. Its next attempt or final relay
		// selection continues this same session, including messages already sent on the first route.
		const SPeerSession &active = session->second;
		if ( active.bInitiator || active.nSetupID != packet.nSetupID ||
		     ( !packet.bRecovery && active.route != EPeerConnectionRoute::Direct ) )
		{
			return;
		}
		const bool bRetry = packet.eAction == CPeerSetupPacket::BeginAttempt && packet.nAttempt == active.nAttempt + 1;
		const bool bFallback = packet.eAction == CPeerSetupPacket::SelectRelay && packet.nAttempt == active.nAttempt &&
		                       ( packet.bRecovery || packet.nAttempt == CSimpleClientEffort::DIRECT_ATTEMPTS );
		if ( !bRetry && !bFallback )
		{
			return;
		}
		PreparePeerRecovery( nClientID );
		peerSetups.at( nClientID ).bRecovery = packet.bRecovery;
	}
	const auto found = peerSetups.find( nClientID );
	// Only accept setup from a server-introduced room member, for this room.
	if ( found == peerSetups.end() || found->second.bRecovery != packet.bRecovery )
	{
		return;
	}
	SPeerSetup &setup = found->second;
	if ( !setup.bInitiator && packet.eAction == CPeerSetupPacket::BeginAttempt &&
	     setup.route != EPeerConnectionRoute::Relay && packet.nAttempt > setup.nAttempt &&
	     ( setup.nAttempt == 0 || setup.nSetupID == packet.nSetupID ) )
	{
		setup.nSetupID = packet.nSetupID;
		setup.nAttempt = packet.nAttempt;
		setup.dwStartTime = GetCurrentTimeMilliseconds();
		setup.route = EPeerConnectionRoute::Unknown;
		setup.bTested = false;
		setup.bConfirmed = false;
		setup.packets.clear();
		setup.pConnection = nullptr;
		connectionEfforts.erase( nClientID );
		CreateConnectionEffort( new CSimpleServerEffort( nMyServerID,
		                                                 nClientID,
		                                                 setup.szIP,
		                                                 setup.nPort,
		                                                 pNet,
		                                                 pAcceptGamersNet,
		                                                 pLinksManager,
		                                                 nOurGameID,
		                                                 setup.nSetupID,
		                                                 setup.nAttempt ),
		                        nClientID );
		SendPeerSetup( nClientID, CPeerSetupPacket::AcceptAttempt );
		return;
	}
	if ( setup.nSetupID != packet.nSetupID || setup.nAttempt != packet.nAttempt )
	{
		return;
	}
	if ( setup.bInitiator )
	{
		if ( packet.eAction == CPeerSetupPacket::AcceptAttempt && setup.pClientEffort )
		{
			setup.pClientEffort->AcceptAttempt( packet );
		}
		else if ( ( packet.eAction == CPeerSetupPacket::ConfirmDirect && setup.route == EPeerConnectionRoute::Direct ) ||
		          ( packet.eAction == CPeerSetupPacket::ConfirmRelay && setup.route == EPeerConnectionRoute::Relay ) )
		{
			setup.bConfirmed = true;
			TRACE_UDP_PEER( nClientID,
			                setup.nSetupID,
			                setup.nAttempt,
			                "peer confirmed {} via lobby",
			                NDirectUDP::RouteName( setup.route ) );
		}
	}
	else if ( setup.route != EPeerConnectionRoute::Relay )
	{
		if ( packet.eAction == CPeerSetupPacket::SelectRelay &&
		     ( setup.bRecovery || setup.nAttempt == CSimpleClientEffort::DIRECT_ATTEMPTS ) )
		{
			SelectRelay( nClientID );
		}
		else if ( packet.eAction == CPeerSetupPacket::SelectDirect )
		{
			setup.route = EPeerConnectionRoute::Direct;
			TRACE_UDP_PEER( nClientID, setup.nSetupID, setup.nAttempt, "initiator selected direct UDP via lobby" );
			setup.dwStartTime = GetCurrentTimeMilliseconds();
		}
	}
}

void CPlayGameProcessor::FinishPeerSetup( int nClientID )
{
	SPeerSetup &setup = peerSetups.at( nClientID );
	TRACE_UDP_PEER( nClientID,
	                setup.nSetupID,
	                setup.nAttempt,
	                "connected via {} ({})",
	                NDirectUDP::RouteName( setup.route ),
	                setup.bInitiator ? "initiator" : "acceptor" );
	GetNetLogger()->Log( "client",
	                     fmt::format( "peer {} connected via {}",
	                                  nClientID,
	                                  setup.route == EPeerConnectionRoute::Direct ? "direct UDP" : "server relay" ) );
	joiningPeers.erase( nClientID );
	const auto [sessionIt, bNewSession] = peerSessions.try_emplace( nClientID );
	SPeerSession &session = sessionIt->second;
	session.bInitiator = setup.bInitiator;
	session.nSetupID = setup.nSetupID;
	session.nAttempt = setup.nAttempt;
	session.szIP = setup.szIP;
	session.nPort = setup.nPort;
	session.pClientEffort = setup.pClientEffort;
	session.route = setup.route;
	const auto old = connections.find( nClientID );
	if ( old != connections.end() && old->second->GetRoute() != setup.route )
	{
		session.pStandby = old->second;
		session.bStandbyReady = true;
	}
	connections[nClientID] = setup.pConnection;
	if ( session.pStandby == setup.pConnection )
	{
		session.pStandby = nullptr;
		session.bStandbyReady = false;
	}
	session.bRecoveryRequested = false;
	session.pendingRoute = EPeerConnectionRoute::Unknown;
	session.bBetter = false;
	session.lastSwitch = GetCurrentTimeMilliseconds();
	session.dwLastReceive = session.dwLastAckProgress = session.dwLastHeartbeat = GetCurrentTimeMilliseconds();
	if ( bNewSession )
	{
		PushPacket( new CNewGameClient( nClientID ) );
	}
	for ( const auto &packet : setup.packets )
	{
		ReceiveSessionPacket( packet );
	}
	peerSetups.erase( nClientID );
	ConfigurePeerProbes( nClientID );
	FlushSessionPackets( nClientID );
}

#if BK2_DIRECT_UDP_TRACE
void CPlayGameProcessor::SPeerSetup::LogAttemptEnd( int peer ) const
{
	if ( !NDirectUDP::Enabled() )
	{
		return;
	}
	const char *step = pClientEffort->GetPendingStep();
	if ( pConnection && !pConnection->IsAlive() )
	{
		step = "connection closed during setup";
	}
	else if ( pConnection )
	{
		step = bTested ? "peer route confirmation via lobby" : "peer connection test";
	}
	NDirectUDP::Peer( peer,
	                  nSetupID,
	                  nAttempt,
	                  "attempt ended: {} during {}",
	                  pClientEffort->IsAttemptExpired() ? "deadline expired" : "setup failed",
	                  step );
}
#endif

void CPlayGameProcessor::ProcessPeerSetups()
{
	std::vector<int> ready, failed;
	for ( auto &entry : peerSetups )
	{
		const int nClientID = entry.first;
		SPeerSetup &setup = entry.second;
		const bool bTested = setup.bTested && setup.pConnection && setup.pConnection->IsAlive();
		CSimpleClientEffort *effort =
				setup.bInitiator && setup.route != EPeerConnectionRoute::Relay ? setup.pClientEffort.GetPtr() : nullptr;
		if ( effort )
		{
			setup.nAttempt = effort->GetAttempt();
			if ( setup.route == EPeerConnectionRoute::Unknown && bTested &&
			     setup.pConnection->GetRoute() == EPeerConnectionRoute::Direct )
			{
				setup.route = EPeerConnectionRoute::Direct;
				setup.dwStartTime = GetCurrentTimeMilliseconds();
				SendPeerSetup( nClientID, CPeerSetupPacket::SelectDirect );
				TRACE_UDP_PEER(
						nClientID, setup.nSetupID, setup.nAttempt, "selected direct UDP, awaiting peer confirmation via lobby" );
			}
		}
		if ( bTested && setup.pConnection->GetRoute() == setup.route && setup.route != EPeerConnectionRoute::Unknown )
		{
			if ( !setup.bInitiator )
			{
				SendPeerSetup( nClientID,
				               setup.route == EPeerConnectionRoute::Direct ? CPeerSetupPacket::ConfirmDirect
				                                                           : CPeerSetupPacket::ConfirmRelay );
				setup.bConfirmed = true;
			}
			if ( setup.bConfirmed )
			{
				ready.push_back( nClientID );
				continue;
			}
		}
		// The direct attempt includes confirmation from both ends. A one-way test must still
		// advance to the next endpoint or the relay when its original deadline expires.
		if ( effort && ( effort->GetState() == CConnectionEffort::ES_FAILED || effort->IsAttemptExpired() ) )
		{
#if BK2_DIRECT_UDP_TRACE
			setup.LogAttemptEnd( nClientID );
#endif
			if ( setup.nAttempt == 0 )
			{
				// Registration/introduction failed, so no peer handshake is possible.
				failed.push_back( nClientID );
			}
			else if ( setup.nAttempt == effort->GetAttemptLimit() )
			{
				SelectRelay( nClientID );
			}
			else
			{
				setup.route = EPeerConnectionRoute::Unknown;
				setup.bTested = false;
				setup.bConfirmed = false;
				setup.pConnection = nullptr;
				setup.packets.clear();
				effort->StartNextPeerConnection();
				setup.nAttempt = effort->GetAttempt();
				CreateConnectionEffort( effort, nClientID );
			}
			continue;
		}
		// Keep a tentative acceptor around for the initiator's next direct attempt or relay choice.
		// A published session retains its queued commands under the existing lag/departure policy.
		const uint32_t timeout = setup.route == EPeerConnectionRoute::Relay ? ROUTE_CONFIRM_TIMEOUT : JOIN_TIMEOUT;
		if ( !peerSessions.count( nClientID ) && GetCurrentTimeMilliseconds() - setup.dwStartTime >= timeout )
		{
			TRACE_UDP_PEER( nClientID,
			                setup.nSetupID,
			                setup.nAttempt,
			                "setup timed out: route={} local_test={} peer_confirmed={} timeout_ms={}",
			                NDirectUDP::RouteName( setup.route ),
			                bTested,
			                setup.bConfirmed,
			                timeout );
			failed.push_back( nClientID );
		}
	}
	for ( int nClientID : ready )
	{
		FinishPeerSetup( nClientID );
	}
	for ( int nClientID : failed )
	{
		if ( joiningPeers.find( nClientID ) != joiningPeers.end() )
		{
			pNet->SendPacket( new CLeaveGamePacket( 0, nOurGameID ) );
			Clear();
			PushPacket( new CConnectGameFailed() );
			return;
		}
		peerSetups.erase( nClientID );
		connectionEfforts.erase( nClientID );
		connections.erase( nClientID );
	}
}

EPeerConnectionRoute CPlayGameProcessor::GetPeerRoute( int nClientID ) const
{
	const auto connection = connections.find( nClientID );
	return connection != connections.end() &&
	               ( peerSessions.count( nClientID ) || peerSetups.find( nClientID ) == peerSetups.end() )
	           ? connection->second->GetRoute()
	           : EPeerConnectionRoute::Unknown;
}

bool CPlayGameProcessor::CreateConnectionEffort( CConnectionEffort *pEffort, const int nClientServerID )
{
	if ( pEffort != 0 )
	{
		// Still read off the effort rather than from the argument, so this
		// branch keeps registering exactly the id it always did.
		connectionEfforts[pEffort->GetClientServerID()] = pEffort;

		std::list<SWaitingPacket>::iterator iter = waitingPackets.begin();
		while ( iter != waitingPackets.end() )
		{
			const SWaitingPacket &packet = *iter;
			const bool bProcessed = pEffort->ProcessPacket( packet.pPacket );
			if ( bProcessed )
			{
				iter = waitingPackets.erase( iter );
			}
			else
			{
				++iter;
			}
		}

		return true;
	}
	else
	{
		// pEffort is null in this branch, which the test above has just
		// established, so the id cannot come from it. It used to be read
		// through the null pointer: GCC proved that and -Wnonnull reported it.
		// Whatever the dereference happened to return is what was announced as
		// removed and erased from both maps, so the wrong client could be
		// dropped. The caller's id is the right one.
		PushPacket( new CGameClientRemoved( nClientServerID ) );
		connectionEfforts.erase( nClientServerID );
		connections.erase( nClientServerID );

		return false;
	}
}

void CPlayGameProcessor::ProcessConnectServerPacket( CConnectServerPacket *pPacket )
{
	if ( pPacket->eConnectionState == CConnectServerPacket::ECS_SUCCESS )
	{
		CPtr<CNetPacket> pNewGameConnectPacket =
				new CNewGameConnectingClient( 0, nMyServerID, 0, pAcceptGamersNet->GetRegistrationToken() );
		// Redeem the new socket's challenge on the logged-in lobby connection.
		( pNet->IsOnline() ? pNet : pAcceptGamersNet )->SendPacket( pNewGameConnectPacket );
		GetNetLogger()->Log( "client", fmt::format( "send acceptgamers net {}", GetPacketInfo( pPacket ) ) );

		pConnectServerProcessor = 0;
	}
	else
	{
		TRACE_UDP_LOG( "accepting socket registration login failed, reason={}",
		               static_cast<int>( pPacket->eRejectReason ) );
		Clear();
		PushPacket( new CConnectGameFailed() );
	}
}

bool CPlayGameProcessor::ProcessGameConnectingClientAccepted( CGameConnectingClientAccepted *pPacket )
{
	// Only the accepting socket registers as connection zero. Late replies to
	// cancelled per-peer efforts must never submit another room request.
	if ( pPacket->nConnection != 0 || !pConnectGamePacket || pConnectServerProcessor )
	{
		return true;
	}
	pNet->SendPacket( pConnectGamePacket );
	pConnectGamePacket = nullptr;
	// This acknowledgement comes over the ordered lobby connection, after
	// any reply to the previous request, even on an immediate retry.
	bCancelledCreate = false;
	bAwaitingGameID = true;

	pAcceptGamersNet = 0;
	pLinksManager->BanAddress( *( serverAddress.GetSockAddr() ) );
	pLinksManager->EndRegistration();
	pAcceptGamersNet = new CNet( nNetGameVersion, nServerPort, 60 );
	pAcceptGamersNet->InitAsServer( pLinksManager );
	pAcceptGamersNet->StartGame();
	pAcceptGamersNet->StartNewPlayerAccept();

	return true;
}

bool CPlayGameProcessor::ProcessClientWasKicked( CGameClientWasKicked *pPacket )
{
	DrainDepartingConnections( pPacket->nKicked );
	RemovePeerProbes( pPacket->nKicked );
	connections.erase( pPacket->nKicked );
	PushPacket( pPacket );
	// A kicked room member no longer owes us a handshake, even if the kick arrived during our join.
	joiningPeers.erase( pPacket->nKicked );
	connectionEfforts.erase( pPacket->nKicked );
	pendingServerRemovals.erase( pPacket->nKicked );
	peerSetups.erase( pPacket->nKicked );
	peerSessions.erase( pPacket->nKicked );
	failedDirectPeers.erase( pPacket->nKicked );

	return true;
}

void CPlayGameProcessor::SendGamePacket( CNetPacket *pPacket, bool bBroadcast )
{
	CPtr<CNetPacket> pRemPacket = pPacket;

	if ( !bBroadcast )
	{
		if ( peerSessions.find( pPacket->nClientID ) != peerSessions.end() )
		{
			QueueSessionPacket( pPacket->nClientID, pPacket );
			return;
		}
		TConnections::iterator iter = connections.find( pPacket->nClientID );
		if ( iter != connections.end() && peerSetups.find( iter->first ) == peerSetups.end() )
		{
			iter->second->SendGamePacket( pPacket );
		}
	}
	else
	{
		for ( const auto &entry : peerSessions )
		{
			QueueSessionPacket( entry.first, pPacket );
		}
		for ( TConnections::iterator iter = connections.begin(); iter != connections.end(); ++iter )
		{
			if ( peerSetups.find( iter->first ) == peerSetups.end() &&
			     peerSessions.find( iter->first ) == peerSessions.end() )
			{
				iter->second->SendGamePacket( pPacket );
			}
		}
	}
}

void CPlayGameProcessor::Clear()
{
	for ( const auto &entry : peerSessions )
	{
		RemovePeerProbes( entry.first );
	}
	pAcceptGamersNet = 0;
	connections.clear();
	peerSetups.clear();
	peerSessions.clear();
	failedDirectPeers.clear();
	joiningPeers.clear();
	pendingServerRemovals.clear();
	connectionEfforts.clear();
	pConnectGamePacket = 0;
	bAwaitingGameID = false;
	nOurGameID = -1;
	pConnectServerProcessor = 0;
	waitingPackets.clear();
}

bool CPlayGameProcessor::ProcessLeaveGame( CLeaveGamePacket *pPacket )
{
	if ( pPacket->nGameID < 0 )
	{
		// The host cancelled before it learned the room ID. Keep the cleanup
		// pending across Clear() until the lobby replies or accepts a new registration.
		bCancelledCreate = bAwaitingGameID && nOurGameID < 0;
		Clear();
		return true;
	}
	// Cancelling during socket registration has no lobby membership to release.
	const bool bUnsent = pConnectGamePacket != nullptr;
	Clear();
	return bUnsent;
}

bool CPlayGameProcessor::ProcessPacket( CNetPacket *pPacket )
{
	bool bProcessed = false;

	TConnectionEfforts::iterator iter = connectionEfforts.begin();
	while ( !bProcessed && iter != connectionEfforts.end() )
	{
		bProcessed = iter->second->ProcessPacket( pPacket );
		++iter;
	}

	for ( const auto &connection : GetConnections() )
	{
		if ( !bProcessed )
		{
			bProcessed = connection->ProcessPacketFromServer( pPacket );
		}
	}

	return bProcessed ? true : CPacketProcessor::ProcessPacket( pPacket );
}

bool CPlayGameProcessor::ProcessPeerSetupEnvelope( CNetPacket *pPacket )
{
	auto *envelope = dynamic_cast<CDirectPacketToClient *>( pPacket );
	if ( !envelope )
	{
		return false;
	}
	auto *address = dynamic_cast<CClientGameConnectInfo *>( envelope->pPacket.GetPtr() );
	if ( auto *probe = dynamic_cast<CPeerPathProbePacket *>( envelope->pPacket.GetPtr() ) )
	{
		ProcessPeerProbe( envelope->nClient, *probe );
		return true;
	}
	if ( auto *setup = dynamic_cast<CPeerSetupPacket *>( envelope->pPacket.GetPtr() ) )
	{
		ProcessPeerSetup( envelope->nClient, *setup );
		return true;
	}
	if ( !address )
	{
		return false;
	}
	// Preserve the server-authenticated sender, and consume only setup hints.
	const auto effort = connectionEfforts.find( envelope->nClient );
	if ( envelope->nClient == address->nClient2Connect && effort != connectionEfforts.end() )
	{
		effort->second->AddPeerLocalAddress( address->szIP, address->nPort );
	}
	return true;
}

bool CPlayGameProcessor::ProcessKickClient( CGameKickClient *pPacket )
{
	if ( nOurGameID == pPacket->nGameID )
	{
		pNet->SendPacket( pPacket );
	}

	return true;
}

bool CPlayGameProcessor::ProcessGameKilled( CGameKilled *pPacket )
{
	if ( nOurGameID == pPacket->nGame )
	{
		DrainDepartingConnections();
		Clear();
		PushPacket( pPacket );
	}

	return true;
}

bool CPlayGameProcessor::ProcessConnectedGameID( CConnectedGameID *pPacket )
{
	if ( bCancelledCreate )
	{
		bCancelledCreate = false;
		pNet->SendPacket( new CKillGamePacket( 0, pPacket->nGameID ) );
		return true;
	}
	if ( !bAwaitingGameID || ( nOurGameID >= 0 && nOurGameID != pPacket->nGameID ) )
	{
		return true;
	}
	bAwaitingGameID = false;
	nOurGameID = pPacket->nGameID;
	PushPacket( pPacket );

	return true;
}

bool CPlayGameProcessor::ProcessGameClientDead( CGameClientDead *pPacket )
{
	if ( peerSetups.find( pPacket->nDeadClient ) != peerSetups.end() &&
	     peerSessions.find( pPacket->nDeadClient ) == peerSessions.end() )
	{
		if ( joiningPeers.find( pPacket->nDeadClient ) != joiningPeers.end() )
		{
			pNet->SendPacket( new CLeaveGamePacket( 0, nOurGameID ) );
			Clear();
			PushPacket( new CConnectGameFailed() );
		}
		else
		{
			peerSetups.erase( pPacket->nDeadClient );
			connectionEfforts.erase( pPacket->nDeadClient );
			connections.erase( pPacket->nDeadClient );
		}
		return true;
	}
	// A retired direct connection can still have an ordered server subscription.
	if ( !connections.count( pPacket->nDeadClient ) && !pendingServerRemovals.count( pPacket->nDeadClient ) )
	{
		return false;
	}
	DrainDepartingConnections( pPacket->nDeadClient );
	connections.erase( pPacket->nDeadClient );
	RemovePeerProbes( pPacket->nDeadClient );
	pendingServerRemovals.erase( pPacket->nDeadClient );
	connectionEfforts.erase( pPacket->nDeadClient );
	peerSetups.erase( pPacket->nDeadClient );
	peerSessions.erase( pPacket->nDeadClient );
	failedDirectPeers.erase( pPacket->nDeadClient );
	PushPacket( new CGameClientRemoved( pPacket->nDeadClient ) );
	return true;
}

void CPlayGameProcessor::TogglePauseAcceptGamersNet( bool bPause )
{
	if ( pAcceptGamersNet )
	{
		pAcceptGamersNet->DebugTogglePause( bPause );
	}
}

void CPlayGameProcessor::TogglePauseConnectGamer( const int nGamer, bool bPause )
{
	TConnections::iterator iter = connections.find( nGamer );
	if ( iter != connections.end() )
	{
		iter->second->TogglePauseNet( bPause );
	}
}

BASIC_REGISTER_CLASS( CLIENT, CPlayGameProcessor )
