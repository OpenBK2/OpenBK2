#pragma once

#include "Server_Client_Common/PacketProcessor.h"

#include <cstdint>
#include <future>
#include <list>
#include <map>
#include <string>

class CControlLobby : public CPacketProcessor
{
	OBJECT_NOCOPY_METHODS( CControlLobby )

	CPtr<class CClients> pClients;
	CPtr<class CNet> pNet;

	std::string szCfgFile;
	bool bCheckCDKeyIsValid = true;

	struct SLogin
	{
		int client;
		uint64_t serial;
		std::string nick, key, email;
		bool registration;
		std::future<std::string> result;
	};

	// Only the KDF runs on a worker. Client state and SQL stay on the lobby thread.
	std::list<SLogin> jobs;
	std::map<int, uint64_t> connecting, pending;
	std::map<int, std::string> tokens;
	std::map<std::string, unsigned> attempts;
	uint64_t resetTime = 0;
	uint64_t serial = 0;
	unsigned total = 0;
	void Reject( int client );

public:
	CControlLobby() {}

	CControlLobby( class CClients *pClients, class CNet *pNet, const std::string &szCfgFile );

	bool Segment() override;

	void ReloadConfig() override;
	//
	bool ProcessNewClient( class CNetNewClient *pPacket );
	bool ProcessCheckConnectAnswer( class CCheckConnectAnswerPacket *pPacket );
	bool ProcessRemoveClient( class CNetRemoveClient *pNetRemoveClient );
	bool ProcessCommonClientStatePacket( class CCommonClientStatePacket *pPacket );
	bool ProcessNewConnectingClient( class CNewGameConnectingClient *pPacket );
	bool ProcessDirectClientPacket( class CDirectPacketToClient *pPacket );
	bool ProcessThroughServerGamePacket( class CThroughServerGamePacket *pPacket );
	bool ProcessPingPacket( class CPingPacket *pPacket );
	bool ProcessForgottenPasswordPacket( class CForgottenPasswordPacket *pPacket );

	bool CanBePaused() override
	{
		return false;
	}
};
