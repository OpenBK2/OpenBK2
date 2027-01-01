#pragma once

#include "Server_Client_Common/CommonClientState.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct IDatabase;
class CDbResult;
struct IStatisticsCollector;

struct SCommonClientInfo
{
	ECommonClientState eState;
	bool bWant2ReceiveChat;
	uint8_t cLobbyID;
	int nGameID;

	SCommonClientInfo()
		: eState( ES_ONLINE )
		, bWant2ReceiveChat( true )
		, cLobbyID( 255 )
		, nGameID( -1 )
	{
	}
};

struct SGameConnection
{
	struct SAddressInfo
	{
		std::string szIP;
		int nPort;

		SAddressInfo()
			: nPort( 0 )
		{
		}
	};

	std::unordered_map<int, SAddressInfo> connections;
};

enum EIgnoreFriendList
{
	IGNORE_LIST = 0,
	FRIEND_LIST = 1
};

class CClients : public CObjectBase
{
	OBJECT_NOCOPY_METHODS( CClients );

	CPtr<IDatabase> pDatabase;
	std::string loginRealm;
	CObj<IStatisticsCollector> pStatisticsCollector;
	std::unordered_map<int, std::string> nickByID;
	std::unordered_map<std::string, int> idByNick;
	std::unordered_map<std::string, int> DBUserIDByNick; // cache for online users. use GetDBUserIDByNick instead!!

	std::unordered_set<std::string> onLineNicks;

	std::unordered_map<int, SCommonClientInfo> onLine;
	std::unordered_map<int, SGameConnection> gameConnections;

	std::unordered_map<int, std::unordered_set<int>> ignoreList; // <recipient, sender>
	std::unordered_map<int, std::unordered_set<int>> friendList; // <player, list of friends >
	int nQueries;
	uint64_t dwQueriesCountTime;
	float fQueriesPerSecond;
	float fPrevQueriesPerSecond;

	bool Query( const std::string &sql, CDbResult *result, const std::vector<std::string> &params = {} );
	bool Execute( const std::string &sql, const std::vector<std::string> &params );

	void LoadIgnoreFriendList();
	bool AddIgnoreFriendPairToDB( const int nRecipientDBUserID, const int nSenderDBUserID, EIgnoreFriendList eList );
	bool DeleteIgnoreFriendPairFromDB( const int nRecipientDBUserID, const int nSenderDBUserID, EIgnoreFriendList eList );
	int GetDBUserIDbyNick( const std::string &szNick );

public:
	CClients() {}

	CClients( IDatabase *pDatabase );

	float GetQPS() const
	{
		return fQueriesPerSecond;
	}

	void RecalcDBOverload();

	const std::string &GetLoginRealm() const
	{
		return loginRealm;
	}

	bool GetVerifier( const std::string &nick, std::string *verifier );
	bool Register( const std::string &nick,
	               const std::string &verifier,
	               const std::string &key,
	               const std::string &email,
	               bool checkKey );
	bool IsOnLine( const std::string &szNick ) const;
	bool IsOnLine( const int nClientID ) const;
	bool SameRoom( int first, int second ) const;

	bool SetOnLine( const std::string &szNick, const int nClientID );
	void SetOffLine( const int nClientID );
	void
	SetGameConnectInfo( const int nClientID, const int nConnection, const std::string &szIP, const int nGameConnectPort );
	bool
	GetGameConnectInfo( const int nClientID, const int nConnection, SGameConnection::SAddressInfo *pAddressInfo ) const;

	const bool GetNick( const int nClientID, std::string *pszNick ) const;
	const bool GetClientID( const std::string &szNick, int *pnClientID ) const;
	const bool GetCommonClientInfo( const int nClientID, SCommonClientInfo *pCommonClientInfo ) const;
	void SetCommonClientInfo( const int nClientID, const SCommonClientInfo &commonClientInfo );

	const std::unordered_map<int, SCommonClientInfo> &GetOnLine() const
	{
		return onLine;
	}

	void AddIgnoreFriendPair( const int nRecipient, const std::string &szSender, EIgnoreFriendList eList );
	void DeleteIgnoreFriendPair( const int nRecipient, const std::string &szSender, EIgnoreFriendList eList );
	bool InIgnoreFriendList( const int nRecipient, const std::string &szSender, EIgnoreFriendList eList );
	std::list<std::string> GetIgnoreFriendList( const int nClient, EIgnoreFriendList eList );

	void DBLogServerStatistics( const std::vector<std::string> &names, const std::vector<float> &values );
};
