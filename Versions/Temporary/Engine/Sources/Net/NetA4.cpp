#include "stdafx.h"

#include "Misc/Win32Helper.h"
#include "NetA4.h"
#include "NetPacketType.h"
#include "System/Time.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>

// for testing

//#define LOG
#ifdef LOG
#include <iostream>
#endif

#include <fmt/format.h>

const int PACKET_SIZE = 500;

namespace NNet
{
using namespace NWin32Helper;
static std::mutex netDriverCriticalSection;
const float MIN_TIME_BETWEEN_PACKETS_PER_PEER = 0.050f;

// interaction with master server is accomplished with different object
// if so then it should be possible to start

void GetNOPStream( CMemoryStream *pNOP )
{
	pNOP->Clear();
	pNOP->Seek( 0 );
	EPacket ePacket = NOP;
	pNOP->Write( &ePacket, 1 );
}

const int N_APPLICATIONID = 0x45143100;

class CSendPacket
{
	ILinksManager *pLinks;
	const CNodeAddress &addr;
	static CMemoryStream pkt;
	static CBitLocker bits;
	static bool bLastPacket;

public:
	CSendPacket( const CNodeAddress &_addr, EPacket packet, ILinksManager *_pLinks )
		: addr( _addr )
		, pLinks( _pLinks )
	{
		pkt.Seek( 0 );
		bits.LockWrite( pkt, N_MAX_PACKET_SIZE + 1024 );
		bits.Write( &packet, 1 );
	}

	CSendPacket( const CNodeAddress &_addr, EPacket packet, CP2PTracker::UCID clientID, ILinksManager *_pLinks )
		: addr( _addr )
		, pLinks( _pLinks )
	{
		pkt.Seek( 0 );
		bits.LockWrite( pkt, N_MAX_PACKET_SIZE + 1024 );
		bits.Write( &packet, 1 );
		bits.Write( &clientID, sizeof( clientID ) );
	}

	~CSendPacket()
	{
		bits.Free();
		pkt.SetSize( pkt.GetPosition() );
		bLastPacket = pLinks->Send( addr, pkt );
	}

	CBitStream *GetBits()
	{
		return &bits;
	}

	static bool GetResult()
	{
		return bLastPacket;
	}
};

CMemoryStream CSendPacket::pkt;
CBitLocker CSendPacket::bits;
bool CSendPacket::bLastPacket;

// packet to/from stream

static bool WritePacket( std::list<CMemoryStream> *pDst, CMemoryStream &pkt )
{
	if ( pkt.GetSize() <= 0 || pkt.GetSize() > N_MAX_FRAME_SIZE )
	{
		return false;
	}
	CMemoryStream &b = pDst->emplace_back();
	uint32_t nSize = pkt.GetSize();
	// Exact allocation avoids the generic stream growth doubling a maximum
	// payload plus its header past the signed size range.
	b.SetSizeDiscard( nSize + ( nSize >= 128 ? 4 : 1 ) );
	if ( nSize >= 128 )
	{
		nSize <<= 1;
		b.Write( &nSize, 4 );
	}
	else
	{
		nSize <<= 1;
		nSize |= 1;
		b.Write( &nSize, 1 );
	}
	b.Write( pkt.GetBuffer(), pkt.GetSize() );
	return true;
}

// ************************************************************************************************************************ //
// **
// ** net driver
// **
// **
// **
// ************************************************************************************************************************ //

static void TheThreadProc( CNetDriver *pNet )
{
	// run finction
	pNet->StartThread();
	while ( pNet->CanWork() )
	{
		std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
		pNet->Step();
	}
	pNet->FinishThread();
}

IDriver::EState CNetDriver::GetState() const
{
	// Тут не локаем треды, так как большой погоды это не делает, а производительность ест и мешает работать с сетью
	//	std::lock_guard criticalSectionLock( netDriverCriticalSection );
	return state;
}

void CNetDriver::StartThread()
{
	threadStarted.set_value();
}

bool CNetDriver::CanWork()
{
	return IsValid( this ) && !bStopRequested;
}

void CNetDriver::FinishThread()
{
	// Nothing to report. The waiter is KillThread, and it joins, which waits for
	// the thread to have returned rather than for a signal raised just before it
	// does.
}

CNetDriver::CNetDriver()
	: serverInfo( 0 )
	, login( 0 )
	, state( INACTIVE )
{
	bIsBroadcast = true;
}

CNetDriver::CNetDriver( const SNetDriverConsts &_consts, bool _bIsBroadcast )
	: serverInfo( 0 )
	, login( 0 )
	, state( INACTIVE )
	, consts( _consts )
	, bIsBroadcast( _bIsBroadcast )
{
}

void CNetDriver::KillThread()
{
	if ( thread.joinable() )
	{
		bStopRequested = true;
		thread.join();
	}
}

CNetDriver::~CNetDriver()
{
	KillThread();

	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	switch ( state )
	{
		case ACTIVE:
		{
			if ( ( !bIsClient ) || ( bIsBroadcast ) )
			{
				for ( CPeerList::iterator i = clients.begin(); i != clients.end(); ++i )
				{
					// LOGOUT identifies the departing client, never the recipient.
					CSendPacket p( i->second.currentAddr, LOGOUT, login.GetSelfClientID(), pLinks );
				}
			}
			else
			{
				//sends message to server only
				for ( CPeerList::iterator i = clients.begin(); i != clients.end(); ++i )
				{
					if ( i->second.clientID == 0 )
					{
						CSendPacket p( i->second.currentAddr, LOGOUT, login.GetSelfClientID(), pLinks );
					}
				}
			}
			break;
		}
		case CONNECTING:
		{
			CSendPacket p( login.GetLoginTarget(), LOGOUT, -1, pLinks );
		}
		break;
		default:
			break;
	}
}

void CNetDriver::Init( const APPLICATION_ID nApplicationID,
                       const int _nGamePort,
                       bool bClientOnly,
                       ILinksManager *pLinksManager )
{
	NI_ASSERT( pLinksManager != 0, "Can't initialize by 0 linksManager" );
	pLinks = pLinksManager;

	serverInfo.Init( nApplicationID );
	login.Init( nApplicationID );
	nGamePort = _nGamePort;
	//
	state = INACTIVE;
	lastReject = NONE;
	bAcceptNewClients = true;
	NHPTimer::GetTime( &lastTime );
	//
	bIsClient = bClientOnly;

#ifdef __TEST_LAGS__
	lastSendTime = 0;
	lastReceiveTime = 0;
	nMsgCanReceive = 0;
	lagPeriod = 0;
	bPaused = false;
	bSendNow = false;
	bReceiveNow = false;
#endif // __TEST_LAGS__

	// Init is reached again on a driver that has already run, so the previous
	// thread is stopped first and the promise remade: a promise is satisfied once.
	KillThread();
	bStopRequested = false;
	threadStarted = std::promise<void>();
	std::future<void> started = threadStarted.get_future();
	thread = std::thread( TheThreadProc, this );
	started.wait();
}

CNetDriver::SPeer *CNetDriver::GetClientByAddr( const CNodeAddress &addr )
{
	for ( CPeerList::iterator i = clients.begin(); i != clients.end(); ++i )
	{
		if ( i->second.currentAddr == addr )
		{
			return &( i->second );
		}
	}
	return 0;
}

CNetDriver::SPeer *CNetDriver::GetClient( CP2PTracker::UCID nID )
{
	CPeerList::iterator i = clients.find( nID );
	if ( i != clients.end() )
	{
		return &( i->second );
	}
	return 0;
}

void CNetDriver::AddClient( const SClientAddressInfo &addr, CP2PTracker::UCID clientID )
{
	NI_ASSERT( clients.find( clientID ) == clients.end(), "Duplicate peer" );
	SPeer &peer = clients[clientID];
	peer.currentAddr = addr.inetAddress;
	peer.clientID = clientID;
	peer.addrInfo = addr;
	CNodeAddress test;
	addr.localAddress.GetAddress( 0, &test );
	peer.bTryShortcut = !addr.inetAddress.SameIP( test );
	peer.bTryShortcut |= !addr.localAddress.GetAddress( 1, &test );
}

void CNetDriver::AddNewP2PClient( const SClientAddressInfo &addr, CP2PTracker::UCID clientID )
{
	CMemoryStream addrInfo;
	addrInfo.Write( &addr, sizeof( addr ) );
	p2p.AddNewClient( clientID, addrInfo, bIsBroadcast );
}

void CNetDriver::RemoveClient( CP2PTracker::UCID nID )
{
	if ( consts.online && !bIsClient )
	{
		if ( SPeer *peer = GetClient( nID ) )
		{
			pLinks->ReleaseConnection( peer->currentAddr );
		}
	}
	clients.erase( nID );
}

bool CNetDriver::SendBroadcast( const CMemoryStream &_pkt )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	// P2P adds a type byte and a four-byte broadcast sequence number.
	if ( state != ACTIVE || _pkt.GetSize() > N_MAX_FRAME_SIZE - 5 )
	{
		return false;
	}
	//
	CMemoryStream pkt = _pkt;
	// CRAP{ for traffic measurement
	nSent += pkt.GetSize();
	// CRAP}

	p2p.SendBroadcast( pkt );
	return true;
}

bool CNetDriver::SendDirect( int nClient, const CMemoryStream &_pkt )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );
	// Check before the P2P type byte is added or the encoded length can overflow.
	if ( _pkt.GetSize() > consts.MaxFrameSize() - 1 ||
	     ( consts.online && ( p2p.packets.size() >= 2048 || sendingBytes + _pkt.GetSize() > 32 * 1024 * 1024 ) ) )
	{
		return false;
	}
	CMemoryStream pkt = _pkt;

	// CRAP{ for traffic measurement
	nSent += pkt.GetSize();
	// CRAP}

	SPeer *pDst = GetClient( nClient );
	if ( pDst == 0 || state != ACTIVE )
	{
		return false;
	}

	if ( pDst )
	{
		if ( consts.online )
		{
			sendingBytes += pkt.GetSize();
		}
		p2p.SendDirect( pDst->clientID, pkt );
	}

	return true;
}

void CNetDriver::Kick( int nClient )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	SPeer *pDst = GetClient( nClient );
	//	NI_ASSERT( pDst != 0, "pDst == 0 " );
	NI_ASSERT( state == ACTIVE, "Wrong state of the game" );
	if ( pDst )
	{
		p2p.KickClient( nClient, bIsBroadcast );
	}
}

#ifdef __TEST_LAGS__
bool CNetDriver::AnalyzeLags()
{
	if ( bPaused )
	{
		return false;
	}

	if ( bReceiveNow )
	{
		return true;
	}

	if ( Singleton<IGameTimer>() )
	{
		const NTimer::STime curTime = Singleton<IGameTimer>()->GetAbsTime();
		// all messages are received and it's lag now
		if ( nMsgCanReceive == 0 && lastReceiveTime + lagPeriod > curTime )
		{
			return false;
		}
		// lag finished
		if ( lastReceiveTime + lagPeriod <= curTime )
		{
			lastReceiveTime = curTime;
			if ( bMultiChannel )
			{
				for ( int i = 0; i < channelMsgs.size(); ++i )
				{
					nMsgCanReceive += channelMsgs[i].size();
				}
			}
			else
			{
				nMsgCanReceive += msgQueue.size();
			}
		}

		if ( nMsgCanReceive > 0 )
		{
			--nMsgCanReceive;
		}
	}

	return true;
}
#endif // __TEST_LAGS__

bool CNetDriver::GetMessage( EMessage *pMsg, int *pClientID, std::vector<int> *pReceived, CMemoryStream *pPkt )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

#ifdef __TEST_LAGS__
	if ( !AnalyzeLags() )
	{
		return false;
	}
#endif // __TEST_LAGS__

	if ( msgQueue.empty() )
	{
		return false;
	}
	else
	{
		SMessage &msg = msgQueue.front();
		*pMsg = msg.msg;
		*pClientID = msg.nClientID;
		if ( pReceived )
		{
			*pReceived = msg.received;
		}
		*pPkt = msg.pkt;
		//
		if ( consts.online && ( msg.msg == DIRECT || msg.msg == BROADCAST ) )
		{
			queuedBytes -= msg.pkt.GetSize();
		}
		msgQueue.pop_front();
	}

	return true;
}

void CNetDriver::ProcessLogin( const CNodeAddress &addr, CBitStream &bits )
{
	// if can accept login requests only
	CLoginSupport::SLoginInfo info;
	if ( login.ProcessLogin( addr, bits, &info ) )
	{
		bool bAddp2pClient = false;
		EReject reject = NONE;
		if ( info.bWrongVersion )
		{
			reject = WRONG_VERSION;
		}
		else
		{
			SPeer *pPeer = GetClientByAddr( addr );
			if ( pPeer )
			{
				if ( !login.HasAccepted( addr, info ) )
				{
					return; // ignore obsolete or too new request
				}
			}
			else if ( info.pwd.GetSize() ) // wrong password
			{
				reject = PASSWORD_FAILED;
			}
			else
			{
				if ( !bAcceptNewClients )
				{
					reject = FORBIDDEN;
				}
				else
				{
					if ( consts.online && !pLinks->BindConnection( addr ) )
					{
						return;
					}
					bAddp2pClient = true;
				}
			}
		}
		if ( reject != NONE )
		{
			CSendPacket pkt( addr, REJECTED, pLinks );
			login.RejectLogin( addr, pkt.GetBits(), info, (int)reject );
		}
		else
		{
			int nClientID;
#ifdef LOG
			cout << "client " << addr.GetFastName() << " logged in" << endl;
#endif
			CSendPacket pkt( addr, ACCEPTED, pLinks );
			CNodeAddressSet localAddr;
			bool bGetSelf = pLinks->GetSelfAddress( &localAddr );
			ASSERT( bGetSelf );
			login.AcceptLogin( addr, pkt.GetBits(), info, &nClientID, localAddr );

			if ( bAddp2pClient )
			{
				AddNewP2PClient( SClientAddressInfo( addr, info.localAddr ), nClientID );
			}
		}
	}
}

void CNetDriver::SetPeerTransport( int nClientID, bool bReceiveBundles, bool bSendBundles )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );
	if ( SPeer *peer = GetClient( nClientID ) )
	{
		peer->bReceiveBundles = bReceiveBundles;
		peer->bSendBundles = bSendBundles && bReceiveBundles;
	}
}

void CNetDriver::ProcessNormal( const CNodeAddress &addr, CBitStream &bits, int nSize, bool bBundled )
{
	// Validate the entire datagram before accepting its ACKs or stream bytes.
	// CBitStream's release build does not bounds-check reads.
	if ( nSize < 12 + ( bBundled ? 1 : 5 ) )
	{
		return;
	}
	const unsigned char *bytes = bits.GetCurrentPtr();
	const unsigned count = bBundled ? bytes[12] : 1;
	if ( count < 1 || count > 2 )
	{
		return;
	}
	int offset = 12 + ( bBundled ? 1 : 0 );
	bool hasData = false;
	for ( unsigned i = 0; i < count; ++i )
	{
		if ( offset + 5 > nSize || offset + 5 + bytes[offset + 4] > nSize )
		{
			return;
		}
		hasData = hasData || bytes[offset + 4] != 0;
		offset += 5 + bytes[offset + 4];
	}
	if ( offset != nSize )
	{
		return;
	}
	CP2PTracker::UCID clientID = -1;
	bits.Read( clientID );
	if ( !p2p.IsActive( clientID ) )
	{
		return;
	}
	SPeer *peer = GetClient( clientID );
	if ( !peer || ( consts.online && peer->currentAddr != addr ) || ( bBundled && !peer->bReceiveBundles ) )
	{
		return;
	}
	if ( consts.online && peer->data.HasExcessPendingBlocks() )
	{
		RejectFrame( peer );
		return;
	}
	peer->currentAddr = addr;
	peer->bTryShortcut = false;
	std::vector<PACKET_ID> acknowledged;
	const bool canReceive = !hasData || peer->data.CanReadMsg( count );
	const bool fresh = peer->acks.ReadAcks( &acknowledged, bits, canReceive );
	peer->data.Commit( acknowledged );
	if ( hasData && canReceive )
	{
		// Duplicates must elicit another ACK if the preceding ACK was lost.
		peer->acks.RequestAck();
	}
	if ( fresh && hasData )
	{
		if ( bBundled )
		{
			unsigned char ignoredCount;
			bits.Read( ignoredCount );
		}
		for ( unsigned i = 0; i < count; ++i )
		{
			peer->data.ReadMsg( bits );
		}
		PollMessages( peer );
	}
}

void CNetDriver::ProcessIncomingMessages()
{
	// process incoming packets
	//	CNodeAddress addr;
	static CMemoryStream pkts;
	bool bContinue = true;
	int remaining = 512;
	while ( bContinue && ( !consts.online || remaining-- > 0 ) && pLinks->Recv( &addr, &pkts ) )
	{
		if ( pkts.GetSize() == 0 )
		{
			//if (pCSLog) (*pCSLog) << "ZERO length packet received from " << addr.GetFastName() << endl;
			continue;
		}
		EPacket cmd = (EPacket)0;
		pkts.Read( &cmd, 1 );

		CBitStream bits( pkts.GetBufferForWrite() + 1, CBitStream::read, pkts.GetSize() - 1 );
		if ( consts.online )
		{
			// The authenticated lobby link only carries a password-free driver
			// login and direct frames. LAN discovery and shortcuts are peer-only.
			const int size = pkts.GetSize() - 1;
			constexpr int header = sizeof( APPLICATION_ID ) + sizeof( int ) + sizeof( CNodeAddressSet );
			const bool loginRequest = !bIsClient && cmd == LOGIN && size == header + 2 && bits.GetCurrentPtr()[header] == 0 &&
			                          bits.GetCurrentPtr()[header + 1] == 0;
			const bool serverReply = bIsClient && ( ( cmd == ACCEPTED && size == header + 4 ) ||
			                                        ( cmd == REJECTED && size == 8 ) || ( cmd == KICK && size == 4 ) );
			if ( !loginRequest && !serverReply && cmd != NORMAL && !( cmd == LOGOUT && size == 4 ) )
			{
				continue;
			}
		}
		switch ( cmd )
		{
			case NORMAL:
				ProcessNormal( addr, bits, pkts.GetSize() - 1 );
				break;
			case NORMAL_BUNDLE:
				ProcessNormal( addr, bits, pkts.GetSize() - 1, true );
				break;
			case LOGIN:
				ProcessLogin( addr, bits );
				break;
			case REQUEST_SERVER_INFO:
				if ( serverInfo.DoReplyRequest() )
				{
					CSendPacket pkt( addr, SERVER_INFO, pLinks );
					serverInfo.ReplyServerInfoRequest( bits, pkt.GetBits() );
				}
				break;
			case SERVER_INFO:
				serverInfo.ProcessServerInfo( addr, bits, consts.fServerListTimeout );
				break;
			case ACCEPTED:
				login.ProcessAccepted( addr, bits );
				bContinue = false;
				break;
			case REJECTED:
				login.ProcessRejected( addr, bits );
				bContinue = false;
				break;
			case LOGOUT:
			{
				CP2PTracker::UCID clientID = -1;
				bits.Read( &clientID, sizeof( clientID ) );
				// Older clients wrote the recipient ID here. Resolve the departing
				// connection by its address so another peer cannot be removed as well.
				SPeer *pPeer = GetClientByAddr( addr );
				if ( pPeer )
				{
					p2p.KickClient( pPeer->clientID, bIsBroadcast );
				}
			}
			break;
			case TRY_SHORTCUT:
			{
				CP2PTracker::UCID clientID = -1;
				bits.Read( &clientID, sizeof( clientID ) );
				CLoginSupport::TServerID uniqueServerID;
				bits.Read( uniqueServerID );
				if ( uniqueServerID == login.GetUniqueServerID() )
				{
					if ( !p2p.IsActive( clientID ) )
					{
						return;
					}
					SPeer *pPeer = GetClient( clientID );
					if ( pPeer )
					{
						pPeer->currentAddr = addr;
						pPeer->bTryShortcut = false;
					}
				}
			}
			break;
			case NOP:
				break;
			case KICK:
				// was kicked
				{
					CMemoryStream fake;
					std::vector<CP2PTracker::UCID> fake1;

					AddOutputMessage( KICKED, 0, fake, fake1 );
					while ( !clients.empty() )
					{
						CP2PTracker::UCID clientID = clients.begin()->first;
						AddOutputMessage( REMOVE_CLIENT, clientID, fake, fake1 );
						if ( clientID == 0 )
						{
							AddOutputMessage( SERVER_DEAD, 0, fake, fake1 );
						}
						RemoveClient( clientID );
					}
				}
				break;
			default:
				// Unknown UDP packet. Maybe a remote spam. The packet should be ignored.
				//NI_ASSERT( 0 && "Unknown command", "Unknown command" );
				break;
		}
	}
}

void CNetDriver::StepInactive()
{
	// The broadcast addresses are worked out only when a request is due: this
	// runs every millisecond, and they come from enumerating the interfaces.
	if ( serverInfo.CanSendRequest() )
	{
		std::vector<CNodeAddress> dest;
		pLinks->MakeBroadcastAddrs( &dest, nGamePort );
		for ( int i = 0; i < dest.size(); ++i )
		{
			CSendPacket pkt( dest[i], REQUEST_SERVER_INFO, pLinks );
			serverInfo.WriteRequest( pkt.GetBits() );
		}
	}
}

void CNetDriver::StepConnecting()
{
	switch ( login.GetState() )
	{
		case CLoginSupport::INACTIVE:
			lastReject = TIMEOUT;
			state = INACTIVE;
			break;
		case CLoginSupport::LOGIN:
			if ( login.CanSend() )
			{
				CNodeAddressSet localAddr;
				if ( !pLinks->GetSelfAddress( &localAddr ) )
				{
					CSendPacket pkt( login.GetLoginTarget(), NOP, pLinks );
				}
				bool bGetSelf = pLinks->GetSelfAddress( &localAddr );
				ASSERT( bGetSelf );
				CSendPacket pkt( login.GetLoginTarget(), LOGIN, pLinks );
				login.WriteLogin( pkt.GetBits(), localAddr );
			}
			break;
		case CLoginSupport::ACCEPTED:
			AddNewP2PClient( SClientAddressInfo( login.GetLoginTarget(), login.GetTargetLocalAddr() ), 0 );
			state = ACTIVE;
			StepActive( 0 );
			break;
		case CLoginSupport::REJECTED:
			lastReject = (EReject)login.GetRejectReason();
			state = INACTIVE;
			break;
		default:
			NI_ASSERT( 0, "Unknown message" );
			break;
	}
}

void CNetDriver::AddOutputMessage( EMessage msg,
                                   const CP2PTracker::UCID _from,
                                   CMemoryStream &data,
                                   const std::vector<CP2PTracker::UCID> &received )
{
	if ( msg == KICKED )
	{
		SMessage &res = msgQueue.emplace_back();
		res.msg = msg;
		// This is a local connection event, without a remote packet sender.
		res.nClientID = -1;
		return;
	}
	SPeer *pPeer = GetClient( _from );
	NI_ASSERT( pPeer != 0, "NULL peer" );
	if ( !pPeer )
	{
		return;
	}
	// Disconnect a slow online consumer instead of queuing unbounded data.
	if ( consts.online && ( msg == DIRECT || msg == BROADCAST ) )
	{
		if ( msgQueue.size() >= 2048 || queuedBytes + data.GetSize() > 32 * 1024 * 1024 )
		{
			RejectFrame( pPeer );
			return;
		}
		queuedBytes += data.GetSize();
	}
	SMessage &res = msgQueue.emplace_back();
	res.msg = msg;
	res.pkt = data;
	res.nClientID = pPeer->clientID;
	for ( int i = 0; i < received.size(); ++i )
	{
		SPeer *pTest = GetClient( received[i] );
		NI_ASSERT( pTest != 0, "NULL pTest" );
		if ( pTest )
		{
			res.received.push_back( pTest->clientID );
		}
	}
}

void CNetDriver::RejectFrame( SPeer *pPeer )
{
	// An invalid length cannot be resynchronized in this byte stream. Publish
	// the ordinary connection failure instead of keeping a permanently full ring.
	pPeer->bInvalidFrame = true;
	DebugTrace( "Invalid network frame from client %u", pPeer->clientID );
	p2p.KickClient( pPeer->clientID, bIsBroadcast );
}

void CNetDriver::PollMessages( SPeer *pPeer )
{
	// seek for packets through incoming traffic
	// Drain complete frames before a following LOGOUT can retire this connection.
	while ( !pPeer->bInvalidFrame )
	{
		// Closing an out-of-order gap can fill the ring before all acknowledged
		// blocks fit. Consume partial frames too, including frames larger than it.
		pPeer->data.PumpIncoming();
		auto &input = pPeer->data.channelInBuf;
		if ( pPeer->nIncomingPacketSize < 0 )
		{
			uint32_t nEncodedSize = 0;
			if ( input.Peek( &nEncodedSize, 1 ) == 0 )
			{
				break;
			}
			const int nHeaderSize = ( nEncodedSize & 1 ) ? 1 : 4;
			if ( input.GetSize() < nHeaderSize )
			{
				break;
			}
			input.Read( &nEncodedSize, nHeaderSize );
			const uint32_t nSize = nEncodedSize >> 1;
			// Every P2P frame has at least a type byte. Reject negative legacy
			// lengths without converting them to a huge allocation or stalled read.
			if ( nSize == 0 || nSize > static_cast<uint32_t>( consts.MaxFrameSize() ) )
			{
				RejectFrame( pPeer );
				return;
			}
			pPeer->nIncomingPacketSize = nSize;
		}
		CMemoryStream &pkt = pPeer->incomingPacket;
		const int nReceived = pkt.GetSize();
		const int nRead = (std::min)( input.GetSize(), pPeer->nIncomingPacketSize - nReceived );
		if ( nRead == 0 )
		{
			break;
		}
		// Allocate only bytes actually received, not the advertised frame size.
		pkt.SetSize( nReceived + nRead );
		input.Read( pkt.GetBufferForWrite() + nReceived, nRead );
		if ( pkt.GetSize() != pPeer->nIncomingPacketSize )
		{
			continue;
		}
#ifdef LOG
		cout << "receive packet from " << pPeer->addr.GetFastName() << " size=" << pkt.GetSize() << endl;
#endif
		pkt.Seek( 0 );
		p2p.ProcessPacket( pPeer->clientID, pkt, bIsBroadcast, consts.online );
		pkt.SetSizeDiscard( 0 );
		pPeer->nIncomingPacketSize = -1;
	}
}

void CNetDriver::ProcessP2PMessages()
{
	CP2PTracker::SMessage msg;
	while ( p2p.GetMessage( &msg ) )
	{
		switch ( msg.msg )
		{
			case CP2PTracker::NEW_CIENT:
			{
				SClientAddressInfo addr;
				msg.pkt.Seek( 0 );
				msg.pkt.Read( &addr, sizeof( addr ) );
				AddClient( addr, msg.from );
				AddOutputMessage( NEW_CLIENT, msg.from, msg.pkt, msg.received );
			}

			break;
			case CP2PTracker::REMOVE_CLIENT:
				AddOutputMessage( REMOVE_CLIENT, msg.from, msg.pkt, msg.received );

				if ( msg.from == 0 )
				{
					AddOutputMessage( SERVER_DEAD, msg.from, msg.pkt, msg.received );
				}

				RemoveClient( msg.from );

				break;
			case CP2PTracker::DIRECT:
				AddOutputMessage( DIRECT, msg.from, msg.pkt, msg.received );
				break;
			case CP2PTracker::BROADCAST:
				AddOutputMessage( BROADCAST, msg.from, msg.pkt, msg.received );
				break;
		}
	}
}

void CNetDriver::StepPeerTimers( float fDeltaTime )
{
	// rollback outdated packets
	for ( CPeerList::iterator i = clients.begin(); i != clients.end(); ++i )
	{
		std::vector<PACKET_ID> rolled, erased;
		i->second.acks.Step( &rolled, &erased, fDeltaTime, consts.fServerListTimeout );
		i->second.data.Rollback( rolled );
		i->second.data.Erase( erased );
	}
}

void CNetDriver::StepActive( float fDeltaTime )
{
	for ( CPeerList::iterator i = clients.begin(); i != clients.end(); ++i )
	{
		PollMessages( &( i->second ) );
	}

	// give out kicks
	for ( int k = 0; k < p2p.kicks.size(); ++k )
	{
		SPeer *pPeer = GetClient( p2p.kicks[k] );
		if ( pPeer )
		{
			CSendPacket pkt( pPeer->currentAddr, KICK, login.GetSelfClientID(), pLinks );
		}
	}
	p2p.kicks.clear();

	ProcessP2PMessages();

	// form output packets
	std::vector<CP2PTracker::UCID> invalidFrames;
	for ( int pi = 0; pi < p2p.packets.size(); ++pi )
	{
		CP2PTracker::SPacket &p = p2p.packets[pi];
		SPeer *pPeer = GetClient( p.addr );
		if ( pPeer )
		{
			auto &queue = pPeer->data.outList;
			bool full = false;
			if ( consts.online )
			{
				int bytes = p.pkt.GetSize() + 4;
				for ( const auto &frame : queue )
				{
					bytes += frame.GetSize();
				}
				full = queue.size() >= 512 || bytes > 8 * 1024 * 1024;
			}
			if ( full || !WritePacket( &queue, p.pkt ) )
			{
				invalidFrames.push_back( pPeer->clientID );
			}

#ifdef LOG
			cout << "output packet to " << p.addr.GetFastName() << " size=" << p.pkt.GetSize() << endl;
#endif
		}
		else
		{
#ifdef LOG
			cout << "DISCARD packet to " << p.addr.GetFastName() << " size=" << p.pkt.GetSize() << endl;
#endif
		}
	}
	p2p.packets.resize( 0 );
	sendingBytes = 0;
	// Kicking can enqueue P2P control messages, so do it after consuming the
	// outgoing vector instead of invalidating the frame currently being inspected.
	for ( CP2PTracker::UCID clientID : invalidFrames )
	{
		if ( SPeer *pPeer = GetClient( clientID ) )
		{
			RejectFrame( pPeer );
		}
	}

	int nKicksLeft = 5; // limit the number of timeout kicks per step
	// send updates & check for timeouts
	for ( CPeerList::iterator it = clients.begin(); it != clients.end(); ++it )
	{
		if ( it->second.acks.GetTimeSinceLastRecv() > consts.fTimeout && nKicksLeft > 0 )
		{
			p2p.KickClient( it->second.clientID, bIsBroadcast );
			--nKicksLeft;
			break;
		}
	}

	for ( CPeerList::iterator it = clients.begin(); it != clients.end(); ++it )
	{
		if ( p2p.IsActive( it->second.clientID ) )
		{
			SPeer &peer = it->second;
			peer.fTimeToSendData -= fDeltaTime;
			const bool hasData = peer.data.HasOutData() || ( peer.bSendBundles && peer.data.HasRedundantData() );
			const bool sendData = hasData && peer.acks.CanSend() && peer.fTimeToSendData <= 0;
			if ( !sendData && !peer.acks.AckDue() && !peer.acks.NeedSend() )
			{
				continue;
			}
			if ( sendData && !consts.online && peer.bTryShortcut )
			{
				for ( int k = 0;; ++k )
				{
					CNodeAddress destination;
					if ( !peer.addrInfo.localAddress.GetAddress( k, &destination ) )
					{
						break;
					}
					CSendPacket packet( destination, TRY_SHORTCUT, login.GetSelfClientID(), pLinks );
					packet.GetBits()->Write( login.GetUniqueServerID() );
				}
			}
			// Even two full blocks produce only 534 UDP payload bytes. Count both
			// against the congestion window; redundant bytes are not free capacity.
			unsigned char body[521];
			CBitStream bodyBits( body, CBitStream::write, sizeof( body ) );
			const PACKET_ID id = peer.acks.GetNextPacketID();
			const bool bundled = sendData && peer.bSendBundles;
			int units = 0;
			if ( sendData )
			{
				peer.fTimeToSendData = MIN_TIME_BETWEEN_PACKETS_PER_PEER;
				if ( bundled )
				{
					units = peer.data.WriteBundle( id, &bodyBits, peer.acks.CanSend( 2 ) );
				}
				else
				{
					peer.data.WriteMsg( id, &bodyBits, PACKET_SIZE );
					units = body[4] != 0 ? 1 : 0;
				}
			}
			else
			{
				// A legacy zero-length block is also understood by the existing server.
				// ACK-only packets bypass the data window/pacer and never request ACKs.
				peer.data.Erase( { id } );
				bodyBits.Write( uint32_t( 0 ) );
				bodyBits.Write( static_cast<unsigned char>( 0 ) );
			}
			{
				CSendPacket packet( peer.currentAddr, bundled ? NORMAL_BUNDLE : NORMAL, login.GetSelfClientID(), pLinks );
				peer.acks.WrtieAcks( packet.GetBits(), PACKET_SIZE, units );
				packet.GetBits()->Write( body, static_cast<unsigned>( bodyBits.GetCurrentPtr() - body ) );
			}
			if ( !CSendPacket::GetResult() )
			{
				if ( units )
				{
					peer.acks.PacketLost( id );
					peer.data.Rollback( { id } );
					peer.data.Erase( { id } );
				}
				// Retry a failed ACK without a tight socket-error loop.
				peer.acks.RequestAck();
				break;
			}
		}
	}
}

// CRAP{
int nTrafficPackets;
int nTrafficTotalSize;

// CRAP}

void CNetDriver::Step()
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	if ( !CanWork() )
	{
		return;
	}

	{
		// CRAP{

		// for traffic to winsock measurement
		// use external code to do this
		// doing this here puck ups due to Step() calls from other thread
		// if ( Singleton<IGameTimer>() != 0  )
		//{
		//	NTimer::STime curTime = Singleton<IGameTimer>()->GetAbsTime();
		//	if ( lastTrafficCheckTime > curTime )
		//		lastTrafficCheckTime = curTime;

		//	if ( lastTrafficCheckTime + 1000 < curTime )
		//	{
		//		lastTrafficCheckTime = curTime;
		//		if ( Singleton<IConsoleBuffer>() != 0 )
		//			Singleton<IConsoleBuffer>()->WriteASCII
		//				( CONSOLE_STREAM_CONSOLE,
		//					StrFmt( "Packets %d, total size %d, sent to driver %d", nTrafficPackets, nTrafficTotalSize, nSent ),
		//					0xffff0000, true
		//				);

		//		nTrafficPackets = 0;
		//		nTrafficTotalSize = 0;
		//		nSent = 0;
		//	}
		//}
		// CRAP}
		//

		float fSeconds = NHPTimer::GetTimePassed( &lastTime );
		serverInfo.Step( fSeconds );
		login.Step( fSeconds );
		// Age existing peers before incoming packets reset their receive timers.
		// Otherwise returning from a stalled frame can time out a peer just heard from.
		if ( state == ACTIVE )
		{
			StepPeerTimers( fSeconds );
		}
		ProcessIncomingMessages();
		//
		switch ( state )
		{
			case INACTIVE:
				StepInactive();
				break;
			case ACTIVE:
				StepActive( fSeconds );
				break;
			case CONNECTING:
				StepConnecting();
				break;
		}
	}
}

void CNetDriver::StartGame()
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	NI_ASSERT( state == INACTIVE, "Wrong state of the game" );
	state = ACTIVE;
}

void CNetDriver::ConnectGame( const CNodeAddress &addr, const CMemoryStream &pwd )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	state = CONNECTING;
	login.StartLogin( addr, pwd );

	gameHostAddress.Clear();
	gameHostAddress.SetInetName( addr.GetFastName().c_str(), 0 );
}

void CNetDriver::StartGameInfoSend( const CMemoryStream &pkt )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );
	serverInfo.StartReply( pkt );
}

void CNetDriver::StartGameInfoSend( const SGameInfo &_gameInfo )
{
	CMemoryStream memStream;
	{
		CObj<IBinSaver> p = CreateBinSaver( &memStream, SAVER_MODE_WRITE );
		SGameInfo gameInfo = _gameInfo;
		gameInfo.gameSettings.Seek( 0 );
		p->Add( 1, &gameInfo );
	}
	StartGameInfoSend( memStream );
}

void CNetDriver::StopGameInfoSend()
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	serverInfo.StopReply();
}

bool CNetDriver::GetGameInfo( int nIdx, CNodeAddress *pAddr, bool *pWrongVersion, float *pPing, SGameInfo *pGameInfo )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	CServerInfoSupport::CServerInfoList &servers = serverInfo.GetServers();
	CServerInfoSupport::CServerInfoList::iterator k = servers.begin();

	for ( ; k != servers.end(); ++k, --nIdx )
	{
		if ( nIdx <= 0 )
		{
			*pAddr = k->addr;
			*pWrongVersion = k->bWrongVersion;
			*pPing = k->fPing;
			{
				CObj<IBinSaver> p = CreateBinSaver( &k->info, SAVER_MODE_READ );
				p->Add( 1, &( *pGameInfo ) );
			}

			if ( pGameInfo->nMaxPlayers * pGameInfo->nCurPlayers == 0 )
			{
				++nIdx;
				continue;
			}

			return true;
		}
	}

	return false;
}

void CNetDriver::StartNewPlayerAccept()
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	bAcceptNewClients = true;
}

void CNetDriver::StopNewPlayerAccept()
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	bAcceptNewClients = false;
}

const float CNetDriver::GetPing( int nClientID )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	CPeerList::const_iterator iter = clients.find( nClientID );
	if ( iter == clients.end() )
	{
		return -1.0f;
	}
	else
	{
		return iter->second.acks.GetPing();
	}
}

const float CNetDriver::GetTimeSinceLastRecv( const int nClientID )
{
	std::lock_guard criticalSectionLock( netDriverCriticalSection );

	CPeerList::const_iterator iter = clients.find( nClientID );
	if ( iter == clients.end() )
	{
		return -1.0f;
	}
	else
	{
		return iter->second.acks.GetTimeSinceLastRecv();
	}
}

const std::string CNetDriver::GetIP( const int nClientID )
{
	CNodeAddress address;
	return TryGetPeerAddress( nClientID, &address ) ? address.GetIP() : std::string();
}

const int CNetDriver::GetPort( const int nClientID )
{
	CNodeAddress address;
	return TryGetPeerAddress( nClientID, &address ) ? address.GetPort() : 0;
}

bool CNetDriver::TryGetPeerAddress( int nClientID, CNodeAddress *pAddress ) const
{
	// A logout on the worker thread can retire the peer while the game configures probes.
	std::lock_guard criticalSectionLock( netDriverCriticalSection );
	const auto it = clients.find( nClientID );
	if ( it == clients.end() )
	{
		return false;
	}
	*pAddress = it->second.currentAddr;
	return true;
}

void CNetDriver::PauseNet()
{
#ifdef __TEST_LAGS__
	bPaused = true;
#endif // __TEST_LAGS__
}

void CNetDriver::UnpauseNet()
{
#ifdef __TEST_LAGS__
	bPaused = false;
#endif // __TEST_LAGS__
}

void CNetDriver::SetLag( const NTimer::STime period )
{
#ifdef __TEST_LAGS__
	lagPeriod = period;
#endif // __TEST_LAGS__
}

IDriver *CreateNetDriver( const SNetDriverConsts &consts, bool bIsBroadcast )
{
	return new NNet::CNetDriver( consts, bIsBroadcast );
}

} // namespace NNet
