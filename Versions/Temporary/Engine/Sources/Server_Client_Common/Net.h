#pragma once

#include "Server_Client_Common_export.h"

#include <functional>
#include <list>
#include <string>

class CNetPacket;

namespace NNet
{
struct ILinksManager;
struct IDriver;
class CNodeAddress;
struct SNetDriverConsts;
} // namespace NNet

class SERVER_CLIENT_COMMON_EXPORT CNet : public CObjectBase
{
	OBJECT_NOCOPY_METHODS( CNet );
	friend struct CPlayGameProcessorTestAccess;

	CPtr<NNet::IDriver> pNetDriver;
	int nApplicationID;
	int nServerPort;

	static float fTimeOut;

	bool bDebugNetPaused;
	std::list<CPtr<CNetPacket>> pausePackets;
	int nTimeOut;
	bool online = false;
	bool server = false;
	std::string registrationToken;

	void SendZipped( const int nClientID, const CMemoryStream &memStream );
	CNetPacket *UnzipPacketIfNecessary( CNetPacket *pPacket );

public:
	CNet() {}

	CNet( const int nApplicationID, const int nServerPort, const int nTimeout );

	bool InitAsServer();

	bool IsOnline() const
	{
		return online;
	}

	void SetRegistrationToken( const std::string &token )
	{
		registrationToken = token;
	}

	const std::string &GetRegistrationToken() const
	{
		return registrationToken;
	}

	bool InitAsClient();
	bool InitAsClient( NNet::ILinksManager *pLinksManager, bool registration = false );
	bool InitAsServer( NNet::ILinksManager *pLinksManager );

	void StartGame();
	void StartNewPlayerAccept();
	void Kick( const int nClient );
	void ConnectGame( const NNet::CNodeAddress addr, const CMemoryStream &pwd );

	const int GetState() const;
	const int GetRejectReason() const;

	const std::string GetIP( const int nClientID ) const;
	const int GetPort( const int nClientID ) const;
	bool TryGetPeerAddress( int nClientID, NNet::CNodeAddress *pAddress ) const;
	void SetPeerTransport( int nClientID, bool bReceiveBundles, bool bSendBundles );

	void SendPacket( CNetPacket *pPacket );
	// Inspect the driver-assigned sender and frame header before allocating the body.
	using TAdmission = std::function<bool( int client, int type, int size )>;
	CNetPacket *ReceivePacket( const TAdmission &admit = {} );

	static const float GetTimeOut();
	static void SetTimeOut( const float fTimeOut );

	// debug functions
	void DebugTogglePause( bool bPause );
};
