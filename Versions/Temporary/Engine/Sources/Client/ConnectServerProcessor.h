#pragma once

#include "Server_Client_Common/PacketProcessor.h"

#include <future>
#include <string>

class CConnectServerProcessor : public CPacketProcessor
{
	OBJECT_NOCOPY_METHODS( CConnectServerProcessor );

	enum EConnectState
	{
		ECS_INACTIVE,
		ECS_CONNECTING,
		ECS_ACTIVE,
	};

	EConnectState eConnectState;
	CPtr<class CNet> pServer;
	bool bCheckConnect = false;
	bool challengeReceived = false;
	std::string realm;
	std::future<std::string> derivation;
	bool SendCredentials();

	std::string szNick, szPassword;
	std::string szCDKey;
	std::string szEMail;

	enum EConnectType
	{
		ECT_NONE,
		ECT_LOGIN,
		ECT_REGISTER,
		ECT_FORGOT_PASSWORD
	};

	EConnectType eConnectType = ECT_NONE;

public:
	CConnectServerProcessor()
		: eConnectState( ECS_INACTIVE )
	{
	}

	CConnectServerProcessor( class CNet *pServer, bool bCheckConnect );

	bool Segment() override;

	//
	bool ProcessCheckConnect( class CCheckConnectPacket *pCheckConnectPacket );
	bool ProcessLoginPacket( class CLoginPacket *pLoginPacket );
	bool ProcessRegisterPacket( class CRegisterPacket *pRegisterPacket );
	bool ProcessForgottenPasswordPacket( class CForgottenPasswordPacket *pPacket );
	bool ProcessNewClient( class CNetNewClient *pPacket );
};
