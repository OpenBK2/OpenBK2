#pragma once

#include <string>
#include <utility>
#include <vector>

// All values are bound separately from the fixed SQL statements.
using TDbParams = std::vector<std::string>;

//! One row of a result set, indexed by column the way the C API's MYSQL_ROW is.
//!
class CDbRow
{
	const std::vector<std::string> *pValues;

public:
	explicit CDbRow( const std::vector<std::string> &values )
		: pValues( &values )
	{
	}

	const std::string &operator[]( const int nColumn ) const
	{
		return ( *pValues )[nColumn];
	}
};

//! One fully read result set.
//!
class CDbResult
{
	std::vector<std::vector<std::string>> rows;

public:
	void Clear()
	{
		rows.clear();
	}

	void AddRow( std::vector<std::string> row )
	{
		rows.push_back( std::move( row ) );
	}

	int GetRowCount() const
	{
		return static_cast<int>( rows.size() );
	}

	const std::string &Get( const int nRow, const int nColumn ) const
	{
		return rows[nRow][nColumn];
	}

	CDbRow Row( const int nRow ) const
	{
		return CDbRow( rows[nRow] );
	}
};

//! Where to connect. Ignored by an embedded backend apart from the database
//! name, which is the file it opens.
struct SDbConnection
{
	std::string szHost;
	std::string szUser;
	std::string szPassword;
	std::string szDatabase;
	int nPort;

	SDbConnection()
		: nPort( 0 )
	{
	}
};

struct IDatabase : public CObjectBase
{
	~IDatabase() override {}

	virtual bool Connect( const SDbConnection &connection ) = 0;
	virtual void Close() = 0;

	//! True if the connection is still usable, reconnecting if the backend can.
	//! The server calls this once a minute; an embedded backend has nothing to
	//! check and says yes.
	virtual bool IsAlive() = 0;

	virtual bool Query( const std::string &sql, CDbResult *result, const TDbParams &params = {} ) = 0;

	//! The backend's last error, for the caller's log line.
	virtual std::string GetLastError() const = 0;
};

//! The MariaDB and MySQL backend. Talks to either, being wire compatible.
IDatabase *CreateMariaDbDatabase();

//! The embedded backend. SDbConnection::szDatabase is the file it opens, and
//! the rest of that struct describes a daemon and does not apply. It creates
//! its schema on first open, so a server can be run with nothing installed.
IDatabase *CreateSqliteDatabase();
