#include "stdafx.h"

#include "clients.h"
#include "Database.h"
#include "Misc/StrProc.h"
#include "Misc/Time64.h"
#include "Net/OnlinePassword.h"
#include "Statistics.h"

const float QUERIES_CALC_INTERVAL = 2.0f;

BASIC_REGISTER_CLASS( SERVER, CClients );

// All database values are parameters, including the statistics names.
bool CClients::Query( const std::string &sql, CDbResult *result, const TDbParams &params )
{
	++nQueries;
	RecalcDBOverload();
	( *pStatisticsCollector )["QueriesPerSecond"]->Add( 1.0f );
	return pDatabase->Query( sql, result, params );
}

bool CClients::Execute( const std::string &sql, const TDbParams &params )
{
	CDbResult ignored;
	return Query( sql, &ignored, params );
}

void CClients::RecalcDBOverload()
{
	const float fTimeInterval = float( GetLongTickCount() - dwQueriesCountTime ) / 1000.0f;
	if ( fTimeInterval > QUERIES_CALC_INTERVAL )
	{
		dwQueriesCountTime = GetLongTickCount();
		fPrevQueriesPerSecond = float( nQueries ) / QUERIES_CALC_INTERVAL;
		nQueries = 0;
		fQueriesPerSecond = 0.0f;
	}
	else
	{
		fQueriesPerSecond =
				float( nQueries + fPrevQueriesPerSecond * QUERIES_CALC_INTERVAL ) / ( fTimeInterval + QUERIES_CALC_INTERVAL );
	}
}

CClients::CClients( IDatabase *_pDatabase )
{
	pDatabase = _pDatabase;
	pStatisticsCollector = NStatistics::CreateCollector( "MySQL" );
	pStatisticsCollector->SetSpecific( "QueriesPerSecond", NStatistics::CreateAverageValuePerTimeCounter() );
	nQueries = 0;
	dwQueriesCountTime = 0;
	fQueriesPerSecond = 0.0f;
	fPrevQueriesPerSecond = 0.0f;

	// A missing realm in a populated database is a configuration error.
	// Generating a replacement would silently lock out all existing accounts.
	CDbResult result;
	if ( !Query( "SELECT salt FROM login_realm WHERE id=1", &result ) )
	{
		return;
	}
	if ( !result.GetRowCount() )
	{
		const auto salt = NPassword::Token();
		if ( salt.empty() || !Query( "SELECT userID FROM accounts LIMIT 1", &result ) || result.GetRowCount() ||
		     !Execute( "INSERT INTO login_realm(id,salt) VALUES (1,?)", { salt } ) )
		{
			return;
		}
		loginRealm = salt;
	}
	else
	{
		loginRealm = result.Get( 0, 0 );
	}
	LoadIgnoreFriendList();
}

int CClients::GetDBUserIDbyNick( const std::string &_szNick )
{
	std::unordered_map<std::string, int>::const_iterator it = DBUserIDByNick.find( _szNick );
	if ( it != DBUserIDByNick.end() )
	{
		return it->second;
	}
	CDbResult result;
	Query( "SELECT userID FROM accounts WHERE nick=?", &result, { _szNick } );
	if ( result.GetRowCount() > 0 )
	{
		const CDbRow row = result.Row( 0 );
		const std::string szDBUserID = row[0];
		return NStr::ToInt( szDBUserID );
	}
	else
	{
		return -1;
	}
}

void CClients::LoadIgnoreFriendList()
{
	{
		std::string szQuery = "SELECT recipient, sender FROM ignorelist ";
		CDbResult result;
		Query( szQuery, &result );
		int nRows = result.GetRowCount();
		for ( int i = 0; i < nRows; ++i )
		{
			const CDbRow row = result.Row( i );
			ignoreList[NStr::ToInt( row[0] )].insert( NStr::ToInt( row[1] ) );
		}
		WriteMSG( "Server-side ignore list loaded.\n" );
	}

	{
		std::string szQuery = "SELECT player, notifier FROM friendlist ";
		CDbResult result;
		Query( szQuery, &result );
		int nRows = result.GetRowCount();
		for ( int i = 0; i < nRows; ++i )
		{
			const CDbRow row = result.Row( i );
			friendList[NStr::ToInt( row[0] )].insert( NStr::ToInt( row[1] ) );
		}
		WriteMSG( "Server-side friends list loaded.\n" );
	}
}

void CClients::AddIgnoreFriendPair( const int nRecipient, const std::string &szSender, EIgnoreFriendList eList )
{
	if ( IsOnLine( nRecipient ) )
	{
		std::string szNick;
		GetNick( nRecipient, &szNick );
		const int nRecipientDBUserID = GetDBUserIDbyNick( szNick );
		const int nSenderDBUserID = GetDBUserIDbyNick( szSender );
		if ( nRecipientDBUserID == -1 || nSenderDBUserID == -1 ||
		     !AddIgnoreFriendPairToDB( nRecipientDBUserID, nSenderDBUserID, eList ) )
		{
			return;
		}
		switch ( eList )
		{
			case IGNORE_LIST:
				ignoreList[nRecipientDBUserID].insert( nSenderDBUserID );
				break;
			case FRIEND_LIST:
				friendList[nRecipientDBUserID].insert( nSenderDBUserID );
		}
	}
}

void CClients::DeleteIgnoreFriendPair( const int nRecipient, const std::string &szSender, EIgnoreFriendList eList )
{
	if ( IsOnLine( nRecipient ) )
	{
		std::string szNick;
		GetNick( nRecipient, &szNick );
		const int nRecipientDBUserID = GetDBUserIDbyNick( szNick );
		const int nSenderDBUserID = GetDBUserIDbyNick( szSender );
		if ( nRecipientDBUserID == -1 || nSenderDBUserID == -1 ||
		     !DeleteIgnoreFriendPairFromDB( nRecipientDBUserID, nSenderDBUserID, eList ) )
		{
			return;
		}
		switch ( eList )
		{
			case IGNORE_LIST:
				ignoreList[nRecipientDBUserID].erase( nSenderDBUserID );
				break;
			case FRIEND_LIST:
				friendList[nRecipientDBUserID].erase( nSenderDBUserID );
		}
	}
}

bool CClients::AddIgnoreFriendPairToDB( const int nRecipientDBUserID,
                                        const int nSenderDBUserID,
                                        EIgnoreFriendList eList )
{
	const char *sql = eList == IGNORE_LIST ? "INSERT INTO ignorelist (recipient,sender) VALUES (?,?)"
	                                       : "INSERT INTO friendlist (player,notifier) VALUES (?,?)";
	return Execute( sql, { std::to_string( nRecipientDBUserID ), std::to_string( nSenderDBUserID ) } );
}

bool CClients::DeleteIgnoreFriendPairFromDB( const int nRecipientDBUserID,
                                             const int nSenderDBUserID,
                                             EIgnoreFriendList eList )
{
	const char *sql = eList == IGNORE_LIST ? "DELETE FROM ignorelist WHERE recipient=? AND sender=?"
	                                       : "DELETE FROM friendlist WHERE player=? AND notifier=?";
	return Execute( sql, { std::to_string( nRecipientDBUserID ), std::to_string( nSenderDBUserID ) } );
}

bool CClients::InIgnoreFriendList( const int nRecipient, const std::string &szSender, EIgnoreFriendList eList )
{
	if ( IsOnLine( nRecipient ) )
	{
		std::unordered_map<int, std::string>::const_iterator it = nickByID.find( nRecipient );
		const int nRecipientDBID = GetDBUserIDbyNick( it->second );
		const int nSenderDBID = GetDBUserIDbyNick( szSender );
		{
			std::unordered_map<int, std::unordered_set<int>>::const_iterator it;
			switch ( eList )
			{
				case IGNORE_LIST:
				{
					it = ignoreList.find( nRecipientDBID );
					if ( it == ignoreList.end() )
					{
						return false;
					}
					const std::unordered_set<int> &recipientsIgnoreList = it->second;
					return recipientsIgnoreList.find( nSenderDBID ) != recipientsIgnoreList.end();
				}
				case FRIEND_LIST:
				{
					it = friendList.find( nRecipientDBID );
					if ( it == friendList.end() )
					{
						return false;
					}
					const std::unordered_set<int> &recipientsFriendList = it->second;
					return recipientsFriendList.find( nSenderDBID ) != recipientsFriendList.end();
				}
			}
			return false;
		}
	}
	else
	{
		return false;
	}
}

std::list<std::string> CClients::GetIgnoreFriendList( const int nClient, EIgnoreFriendList eList )
{
	if ( IsOnLine( nClient ) )
	{
		const char *sql = eList == IGNORE_LIST
		                      ? "SELECT nick FROM accounts JOIN ignorelist ON userID=sender WHERE recipient=?"
		                      : "SELECT nick FROM accounts JOIN friendlist ON userID=notifier WHERE player=?";
		CDbResult result;
		Query( sql, &result, { std::to_string( GetDBUserIDbyNick( nickByID[nClient] ) ) } );
		int nRows = result.GetRowCount();
		std::list<std::string> clientsIgnoreFriendList;
		for ( int i = 0; i < nRows; ++i )
		{
			const CDbRow row = result.Row( i );
			clientsIgnoreFriendList.push_back( row[0] );
		}
		return clientsIgnoreFriendList;
	}
	else
	{
		return std::list<std::string>();
	}
}

bool CClients::GetVerifier( const std::string &nick, std::string *verifier )
{
	CDbResult result;
	if ( !Query( "SELECT verifier FROM accounts WHERE nick=? AND banned=0", &result, { nick } ) ||
	     result.GetRowCount() != 1 )
	{
		return false;
	}
	*verifier = result.Get( 0, 0 );
	return true;
}

bool CClients::Register( const std::string &nick,
                         const std::string &verifier,
                         const std::string &key,
                         const std::string &email,
                         bool checkKey )
{
	// A single atomic insert replaces the old MAX(id) sequence. The unique
	// constraints decide concurrent registrations, even across server processes.
	if ( checkKey )
	{
		CDbResult result;
		if ( !Query( "SELECT cdkey FROM validcdkeys WHERE cdkey=?", &result, { key } ) || result.GetRowCount() != 1 )
		{
			return false;
		}
	}
	return Execute( "INSERT INTO accounts(nick,verifier,cdkey,email) VALUES (?,?,?,?)", { nick, verifier, key, email } );
}

bool CClients::SameRoom( int first, int second ) const
{
	SCommonClientInfo a, b;
	return first != second && GetCommonClientInfo( first, &a ) && GetCommonClientInfo( second, &b ) && a.nGameID >= 0 &&
	       a.nGameID == b.nGameID && a.cLobbyID == b.cLobbyID;
}

bool CClients::IsOnLine( const std::string &szNick ) const
{
	std::string szNickLowerCase;
	NStr::ToLower( &szNickLowerCase, szNick );

	return onLineNicks.find( szNickLowerCase ) != onLineNicks.end();
}

bool CClients::IsOnLine( const int nClientID ) const
{
	return onLine.find( nClientID ) != onLine.end();
}

bool CClients::SetOnLine( const std::string &szNick, const int nClientID )
{
	const int user = GetDBUserIDbyNick( szNick );
	if ( user <= 0 || IsOnLine( szNick ) || IsOnLine( nClientID ) )
	{
		return false;
	}
	std::string szNickLowerCase;
	NStr::ToLower( &szNickLowerCase, szNick );
	onLineNicks.insert( szNickLowerCase );
	onLine.erase( nClientID );
	gameConnections.erase( nClientID );
	onLine[nClientID].eState = ES_ONLINE;
	onLine[nClientID].bWant2ReceiveChat = true;

	DBUserIDByNick[szNick] = user;
	idByNick[szNick] = nClientID;
	nickByID[nClientID] = szNick;

	return true;
}

void CClients::SetOffLine( const int nClientID )
{
	onLine.erase( nClientID );
	const auto it = nickByID.find( nClientID );
	if ( it == nickByID.end() )
	{
		return;
	}
	const std::string szNick = it->second;

	std::string szNickLowerCase;
	NStr::ToLower( &szNickLowerCase, szNick );
	onLineNicks.erase( szNickLowerCase );

	nickByID.erase( nClientID );
	idByNick.erase( szNick );
	DBUserIDByNick.erase( szNick );
	gameConnections.erase( nClientID );
}

const bool CClients::GetNick( const int nClientID, std::string *pszNick ) const
{
	std::unordered_map<int, std::string>::const_iterator iter = nickByID.find( nClientID );
	if ( iter != nickByID.end() )
	{
		*pszNick = iter->second;
		return true;
	}
	else
	{
		return false;
	}
}

const bool CClients::GetClientID( const std::string &szNick, int *pnClientID ) const
{
	std::unordered_map<std::string, int>::const_iterator iter = idByNick.find( szNick );
	if ( iter != idByNick.end() )
	{
		*pnClientID = iter->second;
		return true;
	}
	else
	{
		return false;
	}
}

const bool CClients::GetCommonClientInfo( const int nClientID, SCommonClientInfo *pCommonClientInfo ) const
{
	std::unordered_map<int, SCommonClientInfo>::const_iterator iter = onLine.find( nClientID );
	if ( iter == onLine.end() )
	{
		return false;
	}
	else
	{
		*pCommonClientInfo = iter->second;
		return true;
	}
}

void CClients::SetCommonClientInfo( const int nClientID, const SCommonClientInfo &commonClientInfo )
{
	std::unordered_map<int, SCommonClientInfo>::iterator iter = onLine.find( nClientID );
	if ( iter != onLine.end() )
	{
		// Expire introductions to previous opponents on departure. Keep
		// connection zero, the accepting socket registered before joining.
		if ( iter->second.nGameID >= 0 && iter->second.nGameID != commonClientInfo.nGameID )
		{
			gameConnections.erase( nClientID );
		}
		iter->second = commonClientInfo;
	}
}

void CClients::SetGameConnectInfo( const int nClientID,
                                   const int nConnection,
                                   const std::string &szIP,
                                   const int nGameConnectPort )
{
	std::unordered_map<int, SCommonClientInfo>::iterator iter = onLine.find( nClientID );
	if ( iter != onLine.end() )
	{
		SGameConnection &conn = gameConnections[nClientID];

		conn.connections[nConnection].szIP = szIP;
		conn.connections[nConnection].nPort = nGameConnectPort;
	}
}

bool CClients::GetGameConnectInfo( const int nClientID,
                                   const int nConnection,
                                   SGameConnection::SAddressInfo *pAddressInfo ) const
{
	std::unordered_map<int, SGameConnection>::const_iterator iter = gameConnections.find( nClientID );
	if ( iter == gameConnections.end() )
	{
		return false;
	}

	const SGameConnection &conn = iter->second;
	std::unordered_map<int, SGameConnection::SAddressInfo>::const_iterator addr_iter =
			conn.connections.find( nConnection );
	if ( addr_iter == conn.connections.end() )
	{
		return false;
	}

	*pAddressInfo = addr_iter->second;
	return true;
}

void CClients::DBLogServerStatistics( const std::vector<std::string> &names, const std::vector<float> &values )
{
	if ( names.size() != values.size() )
	{
		return;
	}
	for ( size_t i = 0; i < names.size(); ++i )
	{
		Execute( "INSERT INTO serverlog(metric,sample) VALUES (?,?)", { names[i], std::to_string( values[i] ) } );
	}
}
