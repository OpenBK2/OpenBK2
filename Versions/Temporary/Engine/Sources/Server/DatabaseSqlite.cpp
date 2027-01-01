#include "stdafx.h"

#include "Database.h"

#include <string>
#include <vector>

#include <sqlite3.h>

namespace
{
// Only the new account schema may be opened for writes.
const char *const SZ_SCHEMA =
#include "SqliteSchema.inc"
		;

class CSqliteDatabase : public IDatabase
{
	OBJECT_NOCOPY_METHODS( CSqliteDatabase );

	sqlite3 *pDb;
	std::string szLastError;

	bool Exec( const char *pszSql );
	bool CreateSchema();

public:
	CSqliteDatabase()
		: pDb( 0 )
	{
	}

	~CSqliteDatabase() override
	{
		Close();
	}

	bool Connect( const SDbConnection &connection ) override;
	void Close() override;
	bool IsAlive() override;
	bool Query( const std::string &szQuery, CDbResult *pResult, const TDbParams &params = {} ) override;

	std::string GetLastError() const override
	{
		return szLastError;
	}
};

bool CSqliteDatabase::Exec( const char *pszSql )
{
	char *pszError = 0;
	if ( sqlite3_exec( pDb, pszSql, 0, 0, &pszError ) != SQLITE_OK )
	{
		szLastError = pszError ? pszError : "unknown error";
		sqlite3_free( pszError );
		return false;
	}
	return true;
}

bool CSqliteDatabase::CreateSchema()
{
	// IF NOT EXISTS throughout, so this is a no-op on an existing file and the
	// server does not have to know which case it is in.
	return Exec( SZ_SCHEMA );
}

bool CSqliteDatabase::Connect( const SDbConnection &connection )
{
	Close();

	// szDatabase is the file name here. Everything else in SDbConnection
	// describes a daemon and has nothing to say to this backend.
	const std::string szFile =
			connection.szDatabase.empty() ? std::string( "nivalnet-secure.db" ) : connection.szDatabase;

	if ( sqlite3_open( szFile.c_str(), &pDb ) != SQLITE_OK )
	{
		szLastError = pDb ? sqlite3_errmsg( pDb ) : "cannot open database file";
		sqlite3_close( pDb );
		pDb = 0;
		return false;
	}

	sqlite3_busy_timeout( pDb, 250 );
	CDbResult tables;
	if ( !Query( "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'", &tables ) ||
	     ( tables.GetRowCount() &&
	       ( sqlite3_table_column_metadata(
							 pDb, nullptr, "accounts", "verifier", nullptr, nullptr, nullptr, nullptr, nullptr ) != SQLITE_OK ||
	         sqlite3_table_column_metadata(
							 pDb, nullptr, "users", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr ) == SQLITE_OK ) ) )
	{
		szLastError = "Use a fresh secure database. Legacy databases cannot be upgraded in place.";
		Close();
		return false;
	}
	if ( !Exec( "PRAGMA foreign_keys=ON" ) || !CreateSchema() )
	{
		Close();
		return false;
	}

	return true;
}

void CSqliteDatabase::Close()
{
	if ( pDb )
	{
		sqlite3_close( pDb );
		pDb = 0;
	}
}

bool CSqliteDatabase::IsAlive()
{
	// A file that is open is a file that is there. Nothing can have gone away
	// between two calls the way a connection to a daemon can.
	return pDb != 0;
}

bool CSqliteDatabase::Query( const std::string &szQuery, CDbResult *pResult, const TDbParams &params )
{
	pResult->Clear();

	if ( pDb == 0 )
	{
		szLastError = "not connected";
		return false;
	}

	sqlite3_stmt *pStatement = 0;
	if ( sqlite3_prepare_v2( pDb, szQuery.c_str(), -1, &pStatement, 0 ) != SQLITE_OK )
	{
		szLastError = sqlite3_errmsg( pDb );
		return false;
	}

	if ( !pStatement || sqlite3_bind_parameter_count( pStatement ) != static_cast<int>( params.size() ) )
	{
		sqlite3_finalize( pStatement );
		return false;
	}
	int index = 1;
	for ( const auto &param : params )
	{
		if ( sqlite3_bind_text( pStatement, index++, param.data(), static_cast<int>( param.size() ), SQLITE_STATIC ) !=
		     SQLITE_OK )
		{
			sqlite3_finalize( pStatement );
			return false;
		}
	}
	const int nColumns = sqlite3_column_count( pStatement );
	for ( ;; )
	{
		const int nStep = sqlite3_step( pStatement );
		if ( nStep == SQLITE_ROW )
		{
			std::vector<std::string> values;
			values.reserve( nColumns );
			for ( int i = 0; i < nColumns; ++i )
			{
				const unsigned char *pValue = sqlite3_column_text( pStatement, i );
				const int nBytes = sqlite3_column_bytes( pStatement, i );
				if ( !pValue )
				{
					sqlite3_finalize( pStatement );
					pResult->Clear();
					return false;
				}
				values.emplace_back( reinterpret_cast<const char *>( pValue ), nBytes );
			}
			pResult->AddRow( std::move( values ) );
			continue;
		}

		if ( nStep == SQLITE_DONE )
		{
			break;
		}

		szLastError = sqlite3_errmsg( pDb );
		sqlite3_finalize( pStatement );
		return false;
	}

	sqlite3_finalize( pStatement );
	return true;
}

} // namespace

IDatabase *CreateSqliteDatabase()
{
	return new CSqliteDatabase();
}
