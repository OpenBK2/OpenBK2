#include "stdafx.h"

#include "ConnectServerProcessor.h"
#include "Net/NetDriver.h"
#include "Net/OnlinePassword.h"
#include "Server_Client_Common/CommonPackets.h"
#include "Server_Client_Common/LoginPackets.h"
#include "Server_Client_Common/Net.h"

#include <chrono>
#include <cstdint>
#include <utility>

#include <fmt/format.h>

CConnectServerProcessor::CConnectServerProcessor( CNet *_pServer, bool _bCheckConnect )
{
	pServer = _pServer;
	bCheckConnect = _bCheckConnect;
	eConnectState = ECS_CONNECTING;

	REGISTER_PACKET_PROCESSOR( &CConnectServerProcessor::ProcessCheckConnect );
	REGISTER_PACKET_PROCESSOR( &CConnectServerProcessor::ProcessLoginPacket );
	REGISTER_PACKET_PROCESSOR( &CConnectServerProcessor::ProcessRegisterPacket );
	REGISTER_PACKET_PROCESSOR( &CConnectServerProcessor::ProcessNewClient );
	REGISTER_PACKET_PROCESSOR( &CConnectServerProcessor::ProcessForgottenPasswordPacket );
}

bool CConnectServerProcessor::Segment()
{
	switch ( eConnectState )
	{
		case ECS_INACTIVE:
			break;
		case ECS_CONNECTING:
			if ( pServer->GetState() == NNet::IDriver::ACTIVE )
			{
				eConnectState = ECS_ACTIVE;
				return true;
			}
			else if ( pServer->GetState() == NNet::IDriver::INACTIVE )
			{
				CConnectServerPacket::ERejectReason eRejectReason = CConnectServerPacket::ERR_UNKNOWN;
				switch ( pServer->GetRejectReason() )
				{
					case NNet::IDriver::EReject::TIMEOUT:
						eRejectReason = CConnectServerPacket::ERR_LOGIN_TIMEOUT;
						break;
					case NNet::IDriver::EReject::WRONG_VERSION:
						eRejectReason = CConnectServerPacket::ERR_WRONG_NET_VERSION;
						break;
				}

				PushPacket( new CConnectServerPacket( CConnectServerPacket::ECS_FAILED, eRejectReason ) );
				eConnectState = ECS_INACTIVE;
				return false;
			}

			break;
		case ECS_ACTIVE:
			if ( pServer->GetState() == NNet::IDriver::INACTIVE )
			{
				PushPacket( new CConnectServerPacket( CConnectServerPacket::ECS_FAILED, CConnectServerPacket::ERR_UNKNOWN ) );
				eConnectState = ECS_INACTIVE;
				return false;
			}

			break;
		default:
			NI_ASSERT( false, fmt::format( "Uknown connection state {}", (int)eConnectState ) );
	}

	if ( bCheckConnect && challengeReceived && eConnectType != ECT_NONE )
	{
		if ( !SendCredentials() )
		{
			PushPacket(
					new CConnectServerPacket( CConnectServerPacket::ECS_FAILED, CConnectServerPacket::ERR_WRONG_PASSWORD ) );
			return false;
		}
	}
	return true;
}

bool CConnectServerProcessor::ProcessCheckConnect( CCheckConnectPacket *packet )
{
	if ( !bCheckConnect && !challengeReceived && pServer->IsOnline() )
	{
		challengeReceived = true;
		pServer->SetRegistrationToken( packet->registrationToken );
		PushPacket( new CConnectServerPacket( CConnectServerPacket::ECS_SUCCESS, CConnectServerPacket::ERR_UNKNOWN ) );
		return true;
	}
	// Wait for both the authenticated server's realm and the local login request.
	if ( bCheckConnect && !challengeReceived )
	{
		challengeReceived = true;
		realm = packet->realm;
	}
	return true;
}

bool CConnectServerProcessor::SendCredentials()
{
	if ( eConnectType == ECT_FORGOT_PASSWORD )
	{
		bCheckConnect = false;
		pServer->SendPacket( new CForgottenPasswordPacket( szNick, szEMail ) );
		return true;
	}
	try
	{
		if ( !derivation.valid() )
		{
			// Leave the UI responsive while Argon2id runs. Only the derived secret
			// is serializable, and the worker owns its copy of the input.
			derivation = std::async( std::launch::async, NPassword::ClientSecret, std::move( szPassword ), realm, szNick );
			return true;
		}
		if ( derivation.wait_for( std::chrono::seconds( 0 ) ) != std::future_status::ready )
		{
			return true;
		}
		auto secret = derivation.get();
		if ( secret.empty() )
		{
			return false;
		}
		auto type =
				eConnectType == ECT_LOGIN ? CCheckConnectAnswerPacket::ECT_LOGIN : CCheckConnectAnswerPacket::ECT_REGISTER;
		pServer->SendPacket( new CCheckConnectAnswerPacket( type, szNick, secret, szCDKey, szEMail ) );
		bCheckConnect = false;
		szCDKey.clear();
		return true;
	}
	catch ( const std::exception & )
	{
		return false;
	}
}

bool CConnectServerProcessor::ProcessLoginPacket( CLoginPacket *pLoginPacket )
{
	if ( !bCheckConnect || eConnectType != ECT_NONE )
	{
		return true;
	}
	eConnectType = ECT_LOGIN;
	szNick = pLoginPacket->szNick;
	szPassword = pLoginPacket->szPassword;

	return true;
}

bool CConnectServerProcessor::ProcessRegisterPacket( CRegisterPacket *pRegisterPacket )
{
	if ( !bCheckConnect || eConnectType != ECT_NONE )
	{
		return true;
	}
	eConnectType = ECT_REGISTER;
	szNick = pRegisterPacket->szNick;
	szPassword = pRegisterPacket->szPassword;
	szCDKey = pRegisterPacket->szCDKey;
	szEMail = pRegisterPacket->szEmail;

	return true;
}

bool CConnectServerProcessor::ProcessForgottenPasswordPacket( CForgottenPasswordPacket *pPacket )
{
	if ( !bCheckConnect || eConnectType != ECT_NONE )
	{
		return true;
	}
	eConnectType = ECT_FORGOT_PASSWORD;
	szNick = pPacket->szNick;
	szEMail = pPacket->szEMail;

	return true;
}

bool CConnectServerProcessor::ProcessNewClient( CNetNewClient *pPacket )
{
	if ( !bCheckConnect && !pServer->IsOnline() )
	{
		PushPacket( new CConnectServerPacket( CConnectServerPacket::ECS_SUCCESS, CConnectServerPacket::ERR_UNKNOWN ) );
	}

	return pPacket->nClientID == 0;
}
