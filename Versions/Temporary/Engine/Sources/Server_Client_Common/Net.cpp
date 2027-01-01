#include "stdafx.h"

#include "CommonPackets.h"
#include "Net.h"
#include "Net/LinksManager.h"
#include "Net/NetAddress.h"
#include "Net/NetDriver.h"
#include "NetSaver.h"
#include "ZipPacket.h"

const int MIN_PACKET_SIZE_TO_ZIP = 50;

BASIC_REGISTER_CLASS( SERVER_CLIENT_COMMON, CNet );

float CNet::fTimeOut = 60;

CNet::CNet( const int _nApplicationID, const int _nServerPort, const int _nTimeOut )
	: nApplicationID( _nApplicationID )
	, nServerPort( _nServerPort )
	, bDebugNetPaused( false )
	, nTimeOut( _nTimeOut )
{
}

bool CNet::InitAsServer()
{
	NNet::SNetDriverConsts limits( nTimeOut );
	limits.online = true;
	pNetDriver = NNet::CreateNetDriver( limits, false );
	CPtr<NNet::ILinksManager> pLinksManager = NNet::CreateServerLinksManager( nServerPort );
	online = true;
	server = true;
	if ( pLinksManager && static_cast<NNet::CLinksManagerCommon *>( pLinksManager.GetPtr() )->StartOnline( server ) )
	{
		pNetDriver->Init( nApplicationID, nServerPort, false, pLinksManager );
		return true;
	}
	else
	{
		return false;
	}
}

bool CNet::InitAsClient()
{
	NNet::SNetDriverConsts limits( nTimeOut );
	limits.online = true;
	pNetDriver = NNet::CreateNetDriver( limits, false );
	CPtr<NNet::ILinksManager> pLinksManager = NNet::CreateClientLinksManager();
	online = true;
	server = false;
	if ( pLinksManager && static_cast<NNet::CLinksManagerCommon *>( pLinksManager.GetPtr() )->StartOnline( server ) )
	{
		pNetDriver->Init( nApplicationID, nServerPort, true, pLinksManager );
		return true;
	}
	else
	{
		return false;
	}
}

bool CNet::InitAsClient( NNet::ILinksManager *pLinksManager, bool registration )
{
	if ( pLinksManager )
	{
		NNet::SNetDriverConsts limits( nTimeOut );
		online = limits.online = registration;
		pNetDriver = NNet::CreateNetDriver( limits, false );
		pNetDriver->Init( nApplicationID, nServerPort, true, pLinksManager );
		return true;
	}
	else
	{
		return false;
	}
}

bool CNet::InitAsServer( NNet::ILinksManager *pLinksManager )
{
	if ( pLinksManager )
	{
		pNetDriver = NNet::CreateNetDriver( NNet::SNetDriverConsts( nTimeOut ), false );
		pNetDriver->Init( nApplicationID, nServerPort, false, pLinksManager );
		return true;
	}
	else
	{
		return false;
	}
}

void CNet::StartGame()
{
	pNetDriver->StartGame();
}

void CNet::StartNewPlayerAccept()
{
	pNetDriver->StartNewPlayerAccept();
}

void CNet::Kick( const int nClient )
{
	pNetDriver->Kick( nClient );
}

void CNet::ConnectGame( const NNet::CNodeAddress addr, const CMemoryStream &pwd )
{
	pNetDriver->ConnectGame( addr, pwd );
}

const int CNet::GetState() const
{
	return pNetDriver->GetState();
}

const int CNet::GetRejectReason() const
{
	return pNetDriver->GetRejectReason();
}

CNetPacket *CNet::ReceivePacket( const TAdmission &admit )
{
	if ( !bDebugNetPaused && pNetDriver )
	{
		CMemoryStream memStream;
		NNet::IDriver::EMessage eMsgID;
		int nClientID;

		int attempts = 16;
		while ( ( !online || attempts-- > 0 ) && pNetDriver &&
		        pNetDriver->GetMessage( &eMsgID, &nClientID, 0, &memStream ) )
		{
			CPtr<CNetPacket> pNetPacket;
			{
				switch ( eMsgID )
				{
					case NNet::IDriver::DIRECT:
					case NNet::IDriver::BROADCAST:
					{
						memStream.Seek( 0 );
						if ( server )
						{
							TPACKET_ID type = 0;
							if ( !admit || memStream.GetSize() < sizeof( type ) )
							{
								continue;
							}
							memStream.Read( &type, sizeof( type ) );
							if ( !admit( nClientID, type, memStream.GetSize() ) )
							{
								continue;
							}
							memStream.Seek( 0 );
						}
						{
							CPtr<IBinSaver> pSaver = CreateNetSaver( &memStream, SAVER_MODE_READ, server );
							pSaver->Add( 1, &pNetPacket );
						}
						if ( !pNetPacket || memStream.GetPosition() != memStream.GetSize() )
						{
							continue;
						}
						pNetPacket = UnzipPacketIfNecessary( pNetPacket );
						break;
					}
					case NNet::IDriver::NEW_CLIENT:
						pNetPacket = new CNetNewClient();

						break;
					case NNet::IDriver::REMOVE_CLIENT:
						pNetPacket = new CNetRemoveClient();

						break;
					case NNet::IDriver::KICKED:
						pNetPacket = new CConnectServerPacket( CConnectServerPacket::ECS_FAILED, CConnectServerPacket::ERR_KICKED );

						break;
					case NNet::IDriver::SERVER_DEAD:
						pNetPacket =
								new CConnectServerPacket( CConnectServerPacket::ECS_FAILED, CConnectServerPacket::ERR_CONNECTION_LOST );

						break;
					default:
						break;
				}
			}
			if ( pNetPacket )
			{
				pNetPacket->nClientID = nClientID;
				return pNetPacket.Extract();
			}
		}
	}

	return 0;
}

void CNet::SendZipped( const int nClientID, const CMemoryStream &memStream )
{
	CPtr<CZipPacket> pZipPacket = new CZipPacket( nClientID );
	pZipPacket->Zip( memStream );
	CPtr<CNetPacket> pNetPacket = pZipPacket.GetPtr();
	CMemoryStream memStreamToSend;
	{
		CPtr<IBinSaver> pSaver = CreateNetSaver( &memStreamToSend, SAVER_MODE_WRITE );
		pSaver->Add( 1, &pNetPacket );
	}
	if ( memStreamToSend.GetSize() < memStream.GetSize() )
	{
		pNetDriver->SendDirect( nClientID, memStreamToSend );
	}
	else
	{
		pNetDriver->SendDirect( nClientID, memStream );
	}
}

CNetPacket *CNet::UnzipPacketIfNecessary( CNetPacket *pPacket )
{
	CDynamicCast<CZipPacket> pZipPacket = pPacket;
	if ( pZipPacket )
	{
		CPtr<CNetPacket> pNetPacket = pPacket;
		CMemoryStream unzippedStream;
		if ( online || !pZipPacket->UnZip( &unzippedStream ) )
		{
			return nullptr;
		}
		unzippedStream.Seek( 0 );
		{
			CPtr<IBinSaver> pSaver = CreateNetSaver( &unzippedStream, SAVER_MODE_READ );
			pSaver->Add( 1, &pNetPacket );
		}
		return unzippedStream.GetPosition() == unzippedStream.GetSize() ? pNetPacket.Extract() : nullptr;
	}
	return pPacket;
}

void CNet::SendPacket( CNetPacket *pPacket )
{
	if ( !pNetDriver )
	{
		return;
	}
	if ( !bDebugNetPaused )
	{
		CPtr<CNetPacket> pNetPacket = pPacket;

		CMemoryStream memStream;
		{
			memStream.Seek( 0 );
			CPtr<IBinSaver> pSaver = CreateNetSaver( &memStream, SAVER_MODE_WRITE );
			pSaver->Add( 1, &pNetPacket );
		}

		// Do not mix secrets with compressed lobby data, including socket registration.
		if ( !online && memStream.GetSize() > MIN_PACKET_SIZE_TO_ZIP && NObjectFactory::GetObjectTypeID( pPacket ) != 7 )
		{
			SendZipped( pNetPacket->nClientID, memStream );
		}
		else
		{
			pNetDriver->SendDirect( pNetPacket->nClientID, memStream );
		}
	}
	else
	{
		pausePackets.push_back( pPacket );
	}
}

const std::string CNet::GetIP( const int nClientID ) const
{
	return pNetDriver->GetIP( nClientID );
}

const int CNet::GetPort( const int nClientID ) const
{
	return pNetDriver->GetPort( nClientID );
}

bool CNet::TryGetPeerAddress( int nClientID, NNet::CNodeAddress *pAddress ) const
{
	return pNetDriver && pNetDriver->TryGetPeerAddress( nClientID, pAddress );
}

const float CNet::GetTimeOut()
{
	return fTimeOut;
}

void CNet::SetTimeOut( const float _fTimeOut )
{
	fTimeOut = _fTimeOut;
}

void CNet::DebugTogglePause( bool bPause )
{
	bDebugNetPaused = bPause;

	if ( !bDebugNetPaused )
	{
		for ( std::list<CPtr<CNetPacket>>::iterator iter = pausePackets.begin(); iter != pausePackets.end(); ++iter )
		{
			SendPacket( *iter );
		}

		pausePackets.clear();
	}
}

void CNet::SetPeerTransport( int nClientID, bool bReceiveBundles, bool bSendBundles )
{
	pNetDriver->SetPeerTransport( nClientID, bReceiveBundles, bSendBundles );
}
