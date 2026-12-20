#include "stdafx.h"

#include "Client/ServerClientInterface.h"
#include "DBConsts.h"
#include "DBMPConsts.h"
#include "GameXClassIDs.h"
#include "GetConsts.h"
#include "InterfaceState.h"
#include "Main/MainLoop.h"
#include "Main/MainLoopCommands.h"
#include "Misc/StringConversions.h"
#include "Misc/StrProc.h"
#include "MPCoopRules.h"
#include "MPManagerMode.h"
#include "MPPacketTraceLog.h"
#include "MPTransceiver.h"
#include "MultiplayerNetPackets.h"
#include "port/unicode.h"
#include "ScenarioTracker.h"
#include "Server_Client_Common/ChatPackets.h"

#include <algorithm>
#include <cstdint>

#include <fmt/format.h>

// CMPManagerMode - UI->MP message handlers

bool CMPManagerMode::OnCreateGameMessage( SMPUICreateGameMessage *pMsg )
{
	// Store info
	gameDesc = pMsg->specificInfo;
	manualPlacement.clear();
	szSessionName = pMsg->info.szSessionName;
	if ( pMsg->info.bPwdReq )
	{
		szPassword = pMsg->szPassword;
	}
	else
	{
		szPassword = "";
	}
	gameDesc.nPlayers = pMsg->info.nPlayersMax;
	std::string szError;
	if ( !NGameX::ResolveMultiplayerMapRules( &gameDesc, &szError ) )
	{
		auto *pFailure = new SMPUIGameRoomInitMessage( SMPUIGameRoomInitMessage::ERR_CONNECT_FAILED );
		pFailure->szDetail = szError;
		PushMessage( pFailure );
		return true;
	}

	// Arrange slots
	slots.clear();
	slots.resize( NGameX::GetMultiplayerSlotCount( gameDesc ) );
	nOwnSlot = -1;
	for ( int i = 0; i < slots.size(); ++i )
	{
		// Map AI/neutral slots keep their simulation IDs, but cannot accept a peer.
		slots[i].bAccept = !NGameX::IsHumanMultiplayerSlot( gameDesc, i );
		if ( !slots[i].bAccept && nOwnSlot < 0 )
		{
			nOwnSlot = i;
		}
	}
	slots[nOwnSlot].szName = szMPName;
	slots[nOwnSlot].bPresent = true;
	slots[nOwnSlot].nClientID = GetOwnClientID();
	slots[nOwnSlot].nCountry = NGameX::GetAllowedMultiplayerNationsForSlot( gameDesc, nOwnSlot ).front();
	if ( NGameX::IsMultiplayerNationSelectionDisabled( gameDesc ) )
	{
		slots[nOwnSlot].bRandomCountry = false;
	}
	nHostClientID = slots[nOwnSlot].nClientID;
	nSlotsUsed = 1;

	bGameRoomInit = false;

	// Start a new compatibility snapshot for each hosting attempt.
	NGameX::GetGameConsts()->RecalculateMPDataVersionChecksum();
	ulGameCheckSum = NGameX::GetGameConsts()->GetMPDataVersionChecksumWithMap( gameDesc.pMPMap );
	ulHostCheckSum = ulGameCheckSum;

	TryToCreateGame();
	return true;
}

bool CMPManagerMode::OnJoinGameMessage( SMPUIJoinGameMessage *pMsg )
{
	bool bFound = false;
	for ( CNetGameList::iterator it = games.begin(); it != games.end(); ++it )
	{
		SNetGameInfo &game = *it;
		if ( game.nGameID == pMsg->nGameID )
		{
			if ( game.nMaxPlayers < 2 ||
			     game.nMaxPlayers - game.nPlayers < 1 ) // Do not join games with less than 2 players, or full games
			{
				break;
			}

			bFound = true;
			// Init all necessary data
			gameDesc = SB2GameSpecificData();
			manualPlacement.clear();
			gameDesc.nPlayers = game.nMaxPlayers;
			gameDesc.eType = static_cast<SB2GameSpecificData::EGameType>( game.nGameType );
			slots.clear();
			slots.resize( game.nMaxPlayers );
			nOwnSlot = -1;
			nSlotsUsed = 0;

			szSessionName = game.szSessionName;
			if ( game.bPasswordRequired )
			{
				szPassword = pMsg->szPassword;
			}
			else
			{
				szPassword = "";
			}

			ulGameCheckSum = 0;

			// Refresh once now; repeated LAN/online handshake checks reuse this data.
			NGameX::GetGameConsts()->RecalculateMPDataVersionChecksum();
			TryToJoinGame( game );

			//games.clear();
			gamesUpdate.bUpdating = false;
			break;
		}
	}

	if ( !bFound )
	{
		PushMessage( new SMPUIGameRoomInitMessage( SMPUIGameRoomInitMessage::ERR_CONNECT_FAILED ) );
		return true;
	}

	pendingClients.clear();
	bGameRoomInit = false;

	return true;
}

bool CMPManagerMode::OnStartGameMessage( SMPUIMessage *pMsg )
{
	// This happens only on the host side, so send StartGame packets to all
	NI_VERIFY( IsGameHost(), "PRG: Should be a host to start the game", return true );
	std::string szError;
	if ( !NGameX::ValidateMultiplayerLobby( gameDesc, slots, &szError ) )
	{
		// Recheck authoritative state: UI controls are not a map-rule boundary.
		PushMessage( new SMPUIChatMessage( "", NStr::ToUnicode( szError ) ) );
		auto *pUpdate = new SMPUIUpdateSlotMessage;
		pUpdate->nSlot = nOwnSlot;
		pUpdate->info = slots[nOwnSlot];
		PushMessage( pUpdate );
		return true;
	}
	nSlotsUsed = NGameX::GetPresentMultiplayerPlayerCount( slots );
	SendStartGamePacket();
	StartGame();
	return true;
}

bool CMPManagerMode::OnUpdateGameListMessage( SMPUIGameListMessage *pMsg )
{
	if ( gamesUpdate.bUpdating != pMsg->bSendUpdates )
	{
		// When turning on, do NOT do complete refresh, to minimize traffic
		//gamesUpdate.dwVersion = 0;
		//games.clear();
		gamesUpdate.timeNextUpdate = 0;

		if ( pMsg->bSendUpdates && games.size() > 0 )
		{
			SMPUIGameListMessage *pGamesMsg = new SMPUIGameListMessage;
			for ( CNetGameList::iterator it = games.begin(); it != games.end(); ++it )
			{
				SNetGameInfo &ownGame = *it;
				AddGameInfoForUI( &( pGamesMsg->gamesAddChange ), ownGame );
			}
			PushMessage( pGamesMsg );
		}
	}
	gamesUpdate.bUpdating = pMsg->bSendUpdates;
	return true;
}

bool CMPManagerMode::OnManualPlacementMessage( SMPUIManualPlacementMessage *pMsg )
{
	if ( IsInGameRoom() && IsGameHost() && SetManualPlacement( pMsg->manualPlacement ) )
	{
		pClient->SendGamePacket( new CB2ManualPlacementPacket( 0, manualPlacement ), true );
	}
	return true;
}

bool CMPManagerMode::OnUpdateSlotMessage( SMPUIUpdateSlotMessage *pMsg )
{
	NI_VERIFY( pMsg->nSlot >= 0 && pMsg->nSlot < slots.size(), "PRG: Player slot index out of bounds", return true );

	SMPSlot &oldSlot = slots[pMsg->nSlot];
	SMPSlot &newSlot = pMsg->info;
	if ( !NGameX::IsHumanMultiplayerSlot( gameDesc, pMsg->nSlot ) )
	{
		return true;
	}
	if ( NGameX::IsCoopGame( gameDesc ) )
	{
		newSlot.nTeam = 0;
	}
	const auto nations = NGameX::GetAllowedMultiplayerNationsForSlot( gameDesc, pMsg->nSlot );
	if ( newSlot.bPresent && std::find( nations.begin(), nations.end(), newSlot.nCountry ) == nations.end() )
	{
		return true;
	}
	if ( NGameX::IsMultiplayerNationSelectionDisabled( gameDesc ) )
	{
		newSlot.bRandomCountry = false;
	}

	if ( IsInGameRoom() )
	{
		// Process slot open/close
		if ( IsGameHost() && newSlot.bPresent == false )
		{
			if ( oldSlot.bPresent ) // Kick player
			{
				KickPlayerFromSlot( pMsg->nSlot );
				RemoveClient( oldSlot.nClientID, true );
				// RemoveClient already removes this peer from the room count.
			}
		}
		uint16_t wOldConnectMask = oldSlot.wConnectedTo;
		oldSlot = newSlot;
		oldSlot.wConnectedTo = wOldConnectMask;
		if ( IsGameHost() && !newSlot.bPresent )
		{
			// A kick queued the removed player's old ready/closed state. Publish the
			// host's final open/closed choice afterwards so its own UI agrees too.
			auto *pUpdate = new SMPUIUpdateSlotMessage;
			pUpdate->nSlot = pMsg->nSlot;
			pUpdate->info = oldSlot;
			PushMessage( pUpdate );
		}
		// The UI copy predates peers joining or leaving. Broadcast the live mask
		// restored above so a team or colour change cannot block a pending join.
		pClient->SendGamePacket( new CB2SlotInfoPacket( 0, pMsg->nSlot, oldSlot ), true );
	}
	else
	{
		NI_ASSERT( 0, "PRG: Wrong state to receive slot info message" );
	}

	return true;
}

bool CMPManagerMode::OnLagMessage( SMPUILagMessage *pMsg )
{
	// A queued report must not reopen the wait screen after ending the match.
	if ( !IsGameRunning() || !IsValid( pTransceiver ) || pTransceiver->IsGameEnded() )
	{
		return true;
	}

	const uint32_t dwLaggersBefore = dwLaggers;
	const uint32_t dwNetworkLaggersBefore = dwNetworkLaggers;
	const bool bLoadingBefore = bInitialLoadInProgress;
	if ( bInitialLoadInProgress && !pMsg->bInitialWait )
	{
		dwLaggersOld = 0;
		bInitialLoadInProgress = false;
	}
	// Receipt reports and explicit pauses are independent reasons to wait. An
	// older receipt report must not erase any player's already announced pause.
	dwNetworkLaggers = pMsg->dwLaggingPlayers;
	if ( !bInitialLoadInProgress )
	{
		dwNetworkLaggers &= pTransceiver->GetCurrentMissingPlayers();
	}
	UpdateLagState();
	if ( dwLaggersBefore != dwLaggers || dwNetworkLaggersBefore != dwNetworkLaggers ||
	     bLoadingBefore != bInitialLoadInProgress )
	{
		NGameX::MatchPacketTrace_Log( IsValid( pTransceiver ) ? pTransceiver->GetCurrentCommonSegment() : -1,
		                              "STATE",
		                              "OnLagMessage",
		                              GetOwnClientID(),
		                              fmt::format( "initial={} pre_laggers={:08X} post_laggers={:08X}",
		                                           pMsg->bInitialWait ? 1 : 0,
		                                           dwLaggersBefore,
		                                           dwLaggers ) );
	}
	//DebugTrace( "*** LAG STATUS: %x ", pMsg->dwLaggingPlayers );

	return true;
}

void CMPManagerMode::BroadcastDeparturePackets( const char *szReason )
{
	// Repeat the last actual commands before the departing client tears down its peer connections.
	for ( const CPtr<CNetPacket> &pPacket : pTransceiver->GetDeparturePackets() )
	{
		BroadcastGameControlPacket( pPacket );
	}
	const int nDropSegment = pTransceiver->GetDepartureSegment();
	if ( GetMode() == ENM_NIVAL_NET && nDropSegment >= 0 )
	{
		// The online lobby stream delivers the tail and its normal transport cutoff in order, even after EndGame.
		// A survivor can still shorten this cutoff when it independently verifies a reinforcement verdict.
		NGameX::MatchPacketTrace_Log( pTransceiver->GetCurrentCommonSegment(),
		                              "TX",
		                              "CB2DropPlayerAtSegmentPacket",
		                              GetOwnClientID(),
		                              fmt::format( "slot={} target_seg={} reason={}", nOwnSlot, nDropSegment, szReason ) );
		BroadcastGameControlPacket( new CB2DropPlayerAtSegmentPacket( 0, nOwnSlot, nDropSegment ) );
	}
}

bool CMPManagerMode::OnLeaveGameMessage( SMPUIMessage *pMsg )
{
	NGameX::MatchPacketTrace_Log( IsValid( pTransceiver ) ? pTransceiver->GetCurrentCommonSegment() : -1,
	                              "DECISION",
	                              "OnLeaveGameMessage",
	                              GetOwnClientID(),
	                              fmt::format( "running={}", IsGameRunning() ? 1 : 0 ) );
	if ( IsGameRunning() )
	{
		if ( GetMode() == ENM_NIVAL_NET && IsValid( pTransceiver ) && !pTransceiver->HasPlayerDropError() )
		{
			BroadcastDeparturePackets( "voluntary_leave" );
		}
		else if ( IsGameControlHost() && IsValid( pTransceiver ) )
		{
			BroadcastSynchronizedPlayerDrop( nOwnSlot, pTransceiver->GetCurrentCommonSegment(), "control_host_leave" );
		}
		OnSurrender();
		LoseGame();
	}
	return true;
}

bool CMPManagerMode::OnInterruptMessage( SMPUIMessage *pMsg )
{
	NGameX::MatchPacketTrace_Log( IsValid( pTransceiver ) ? pTransceiver->GetCurrentCommonSegment() : -1,
	                              "DECISION",
	                              "OnInterruptMessage",
	                              GetOwnClientID(),
	                              "interrupt=1" );
	OnLeaveGame();
	return true;
}

bool CMPManagerMode::OnPauseMessage( SMPUIMessage *pMsg )
{
	if ( !IsGameRunning() || bInitialLoadInProgress || nOwnSlot < 0 || nOwnSlot >= slots.size() )
	{
		return true;
	}

	// Only an explicit local pause controls CommandTimeOut; lag reports can
	// change independently while delayed segment packets are being processed.
	const bool bPausedNow = ( dwUserPausedPlayers & ( 1UL << nOwnSlot ) ) != 0;
	if ( !bPausedNow && GetRemainingLagTime( nOwnSlot, GameTimer()->GetAbsTime() ) <= GetLagReserveMilliseconds() )
	{
		return true;
	}

	SetUserPause( !bPausedNow );
	return true;
}

void CMPManagerMode::SetUserPause( bool bPauseOn )
{
	if ( nOwnSlot < 0 || nOwnSlot >= lags.size() || !IsValid( pTransceiver ) || pTransceiver->IsGameEnded() ||
	     !IsPlayerPresent( nOwnSlot ) || ( nOwnSlot < playerDrops.size() && playerDrops[nOwnSlot].GetSegment() >= 0 ) )
	{
		return;
	}
	const uint32_t dwOwnBit = 1UL << nOwnSlot;
	if ( ( ( dwUserPausedPlayers & dwOwnBit ) != 0 ) == bPauseOn )
	{
		return;
	}
	const NTimer::STime curTime = GameTimer()->GetAbsTime();
	AccountLagTime( nOwnSlot, curTime );
	if ( bPauseOn )
	{
		dwUserPausedPlayers |= dwOwnBit;
	}
	else
	{
		dwUserPausedPlayers &= ~dwOwnBit;
	}
	// Only the owner stops producing commands. Remote clients continue through
	// their normal receipt barrier while displaying the announced pause at once.
	pTransceiver->CommandTimeOut( bPauseOn );
	UpdateLagState( true );
	// Automatic pause expiry must publish the same state change as Resume.
	pClient->SendGamePacket( new CB2UserPausePacket( 0, bPauseOn ), true );
	NGameX::MatchPacketTrace_Log(
			pTransceiver->GetCurrentCommonSegment(),
			"TX",
			"CB2UserPausePacket",
			GetOwnClientID(),
			fmt::format( "slot={} paused={} user_pause_mask={:08X}", nOwnSlot, bPauseOn ? 1 : 0, dwUserPausedPlayers ) );

	// Observers may have spent less time waiting for our input than we paused.
	// Publish the owner's charged budget so that discrepancy cannot accumulate.
	PublishLagBudget( nOwnSlot );
}

bool CMPManagerMode::OnInGameChatMessage( SMPUIInGameChatMessage *pMsg )
{
	std::wstring wszFilteredText = InterfaceState()->FilterMPChatText( pMsg->wszText );
	for ( int i = 0; i < slots.size(); ++i )
	{
		SMPSlot &slot = slots[i];
		if ( !slot.bPresent )
		{
			continue;
		}
		if ( pMsg->bTeamOnly && slot.nTeam != slots[nOwnSlot].nTeam )
		{
			continue;
		}

		pClient->SendGamePacket(
				new CChatPacket( slot.nClientID, wszFilteredText, szMPName, slot.nClientID, !pMsg->bTeamOnly ), false );
	}

	auto scenario = Singleton<IScenarioTracker>();

	int playerID = -1;
	const auto &players = scenario->GetMultiplayerInfo()->players;
	for ( int i = 0; i < players.size(); i++ )
	{
		if ( players[i].wszName == NStr::ToUnicode( szMPName ) )
		{
			playerID = players[i].nIndex;
			break;
		}
	}

	std::wstring colorStr = L"", colorEndStr = L"";
	if ( playerID >= 0 )
	{
		uint32_t color = scenario->GetPlayerColor( playerID ).dwColor;
		colorStr = L"<color = " + UTF8ToWide( string_conversion::RGBA_to_hex( color ) ) + L">";
		colorEndStr = L"<color = FFFFFFFF>";
	}

	std::wstring teamOnly = L"";
	if ( pMsg->bTeamOnly )
	{
		teamOnly = L"<val MP_CHAT_TEAM_SUFFIX>";
	}

	std::wstring txt = L"<font size = 16pt outlinesize = 1 outlinecolor = black forcefontsize = 1>" + colorStr +
	                   NStr::ToUnicode( szMPName ) + colorEndStr + teamOnly + L": " + wszFilteredText;

	InterfaceState()->AddMPChatMessage( txt );
	return true;
}
