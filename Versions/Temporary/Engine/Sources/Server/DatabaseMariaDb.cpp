#include "stdafx.h"

#include "Database.h"

#include <array>
#include <cstdlib>
#include <memory>
#include <vector>

#include <mysql.h>

// The MariaDB and MySQL backend for IDatabase.
//
// mysql.h here comes from MariaDB Connector/C, which is wire and API
// compatible with the MySQL client the server was written against; see
// cmake/mariadb.cmake for why that one. The sources used to include
// "vendor/MySQL/include/mysql.h", a vendored copy that is not in this tree and
// never was.

namespace
{

class CMariaDbDatabase : public IDatabase
{
	OBJECT_NOCOPY_METHODS( CMariaDbDatabase );

	MYSQL *pMySQL;
	SDbConnection connection;
	std::string szLastError;

public:
	CMariaDbDatabase()
		: pMySQL( 0 )
	{
	}

	~CMariaDbDatabase() override
	{
		Close();
	}

	bool Connect( const SDbConnection &connection ) override;
	void Close() override;
	bool IsAlive() override;
	bool Query( const std::string &sql, CDbResult *result, const TDbParams &params = {} ) override;

	std::string GetLastError() const override
	{
		return szLastError;
	}
};

bool CMariaDbDatabase::Connect( const SDbConnection &_connection )
{
	Close();
	connection = _connection;

	pMySQL = mysql_init( 0 );
	if ( pMySQL == 0 )
	{
		szLastError = "mysql_init failed";
		return false;
	}

	// Never replay a write on a new connection. Require verified TLS off the local host.
	unsigned int timeout = 2;
	mysql_options( pMySQL, MYSQL_OPT_CONNECT_TIMEOUT, &timeout );
	mysql_options( pMySQL, MYSQL_OPT_READ_TIMEOUT, &timeout );
	mysql_options( pMySQL, MYSQL_OPT_WRITE_TIMEOUT, &timeout );
	const bool remote = connection.szHost != "localhost" && connection.szHost != "127.0.0.1";
	if ( remote )
	{
		my_bool enabled = 1;
		const char *ca = std::getenv( "BK2_DB_CA" );
		if ( !ca || !*ca || mysql_options( pMySQL, MYSQL_OPT_SSL_ENFORCE, &enabled ) ||
		     mysql_options( pMySQL, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &enabled ) ||
		     mysql_options( pMySQL, MYSQL_OPT_SSL_CA, ca ) )
		{
			szLastError = "Remote database requires verified TLS and BK2_DB_CA";
			Close();
			return false;
		}
	}

	if ( mysql_real_connect( pMySQL,
	                         connection.szHost.c_str(),
	                         connection.szUser.c_str(),
	                         connection.szPassword.c_str(),
	                         connection.szDatabase.c_str(),
	                         connection.nPort,
	                         0,
	                         0 ) == 0 )
	{
		szLastError = mysql_error( pMySQL );
		mysql_close( pMySQL );
		pMySQL = 0;
		return false;
	}

	CDbResult check;
	if ( ( remote && !mysql_get_ssl_cipher( pMySQL ) ) || !Query( "SELECT verifier FROM accounts WHERE 1=0", &check ) ||
	     !Query( "SELECT TABLE_NAME FROM information_schema.TABLES WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='users'",
	             &check ) ||
	     check.GetRowCount() )
	{
		szLastError = "Expected a fresh secure MariaDB schema";
		Close();
		return false;
	}
	return true;
}

void CMariaDbDatabase::Close()
{
	if ( pMySQL )
	{
		mysql_close( pMySQL );
		pMySQL = 0;
	}
}

bool CMariaDbDatabase::IsAlive()
{
	// Only the once-a-minute health check may reconnect. Never retry a statement.
	return ( pMySQL && mysql_ping( pMySQL ) == 0 ) || Connect( connection );
}

bool CMariaDbDatabase::Query( const std::string &sql, CDbResult *result, const TDbParams &params )
{
	result->Clear();
	if ( !pMySQL )
	{
		return false;
	}
	std::unique_ptr<MYSQL_STMT, decltype( &mysql_stmt_close )> statement( mysql_stmt_init( pMySQL ), mysql_stmt_close );
	MYSQL_STMT *stmt = statement.get();
	if ( !stmt || mysql_stmt_prepare( stmt, sql.data(), static_cast<unsigned long>( sql.size() ) ) ||
	     mysql_stmt_param_count( stmt ) != params.size() )
	{
		return false;
	}
	std::vector<MYSQL_BIND> input( params.size() );
	std::vector<unsigned long> inputLengths( params.size() );
	for ( size_t i = 0; i < params.size(); ++i )
	{
		input[i].buffer_type = MYSQL_TYPE_STRING;
		input[i].buffer = const_cast<char *>( params[i].data() );
		inputLengths[i] = static_cast<unsigned long>( params[i].size() );
		input[i].length = &inputLengths[i];
		input[i].buffer_length = inputLengths[i];
	}
	if ( ( !input.empty() && mysql_stmt_bind_param( stmt, input.data() ) ) || mysql_stmt_execute( stmt ) )
	{
		return false;
	}
	const auto count = mysql_stmt_field_count( stmt );
	if ( !count )
	{
		return true;
	}
	// All columns in this schema are short. Reject truncation and unexpected NULLs.
	std::vector<std::array<char, 1024>> buffers( count );
	std::vector<unsigned long> lengths( count );
	std::vector<my_bool> nulls( count );
	std::vector<MYSQL_BIND> output( count );
	for ( size_t i = 0; i < count; ++i )
	{
		output[i].buffer_type = MYSQL_TYPE_STRING;
		output[i].buffer = buffers[i].data();
		output[i].buffer_length = static_cast<unsigned long>( buffers[i].size() );
		output[i].length = &lengths[i];
		output[i].is_null = &nulls[i];
	}
	if ( mysql_stmt_bind_result( stmt, output.data() ) )
	{
		return false;
	}
	CDbResult rows;
	int status;
	while ( ( status = mysql_stmt_fetch( stmt ) ) == 0 )
	{
		std::vector<std::string> row;
		for ( size_t i = 0; i < count; ++i )
		{
			if ( nulls[i] || lengths[i] > buffers[i].size() )
			{
				return false;
			}
			row.emplace_back( buffers[i].data(), lengths[i] );
		}
		rows.AddRow( std::move( row ) );
	}
	if ( status != MYSQL_NO_DATA )
	{
		return false;
	}
	*result = std::move( rows );
	return true;
}

} // namespace

IDatabase *CreateMariaDbDatabase()
{
	return new CMariaDbDatabase();
}
