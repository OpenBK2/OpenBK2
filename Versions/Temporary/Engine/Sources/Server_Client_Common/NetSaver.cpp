#include "stdafx.h"

#include "Net/NetDriver.h"
#include "NetPacket.h"
#include "NetSaver.h"

#include "Server_Client_Common_export.h"
#include "System_export.h"

// UTF16LEToWide and WideToUTF16LE, for the wide strings packets carry
#include "port/unicode.h"

#include <cstring>

//*******************************************************************
//*                     CUnknownPacket                              *
//*******************************************************************

class CUnknownPacket : public CNetPacket
{
	OBJECT_NOCOPY_METHODS( CUnknownPacket );

public:
	CMemoryStream stream;
	int nTypeID;

	ZDATA
	ZEND int operator&( IBinSaver &f ) override
	{
		NI_ASSERT( false, "can't serialize unknown packet" );
		return 0;
	}

	CUnknownPacket() {}
};

REGISTER_SAVELOAD_CLASS( SERVER_CLIENT_COMMON, UNKNOWN_PACKET_TYPE_ID, CUnknownPacket );

//*******************************************************************
//*													NetSaver                                 *
//*******************************************************************

SYSTEM_EXPORT EXTERNVAR int N_SAVELOAD_VERSION;

// uses the fact that order of chunks during save and during load is the same
// also requires no countchunks() use
class CNetSaver : public IBinSaver
{
	OBJECT_NOCOPY_METHODS( CNetSaver );
	CMemoryStream *pRes;
	ESaverMode mode;
	bool bInvalidPacket = false;
	bool fromClient = false;
	int depth = 0;
	int rootType = 0;
	size_t budget = 32 * 1024 * 1024;

	bool Available( int size )
	{
		if ( bInvalidPacket || size < 0 || size > pRes->GetSize() - pRes->GetPosition() )
		{
			bInvalidPacket = true;
			return false;
		}
		return true;
	}

	bool AllowAllocation( int count, size_t width, int rows, bool exactBytes ) override
	{
		if ( count < 0 || rows < 0 || count > 16 * 1024 * 1024 || rows > 65536 || ( !exactBytes && count > 65536 ) ||
		     !width || ( rows && size_t( count ) > budget / width / rows ) )
		{
			bInvalidPacket = true;
			return false;
		}
		const size_t cost = size_t( count ) * width * rows;
		if ( !Available( exactBytes ? static_cast<int>( cost ) : 0 ) )
		{
			return false;
		}
		budget -= cost;
		return true;
	}

	bool AllowedType( int type ) const
	{
		// Only network registrations belong on the wire. Local driver events
		// and administrative objects must never be constructed from bytes.
		if ( depth >= 8 || type == 22 || type == 23 || type < 1 ||
		     ( type > 255 && type != 0x19245C01 &&
		       ( fromClient || depth != 1 || rootType != 40 || NObjectFactory::IsRegistered( type ) ) ) )
		{
			return false;
		}
		if ( !fromClient )
		{
			return depth > 0 || type != 0x19245C01;
		}
		// IDs correspond to PacketsRegistration.cpp. The lobby forwards
		// opaque peer messages without instantiating the game's object types.
		if ( depth == 0 )
		{
			switch ( type )
			{
				case 4:
				case 5:
				case 7:
				case 10:
				case 18:
				case 19:
				case 25:
				case 26:
				case 27:
				case 28:
				case 30:
				case 32:
				case 33:
				case 34:
				case 35:
				case 36:
				case 38:
				case 40:
				case 42:
				case 43:
				case 45:
				case 48:
				case 54:
				case 57:
				case 59:
				case 61:
				case 62:
				case 63:
				case 67:
					return true;
				default:
					return false;
			}
		}
		if ( depth != 1 )
		{
			return false;
		}
		switch ( rootType )
		{
			case 36:
				return type == 0x19245C01 || type == 255;
			case 42:
				return type == 102 || type == 255;
			case 40:
				return type == 11 || type == 93 || type == 95 || type == 101 || ( type >= 104 && type <= 112 );
			case 45:
				return type == 92 || type == 94 || ( type >= 101 && type <= 112 );
			default:
				return false;
		}
	}

	bool StartChunk( const chunk_id idChunk, int nChunkNumber ) override
	{
		return true;
	}

	void FinishChunk() override {}

	int CountChunks( const chunk_id idChunk ) override
	{
		ASSERT( 0 );
		return 0;
	}

	void DataChunk( const chunk_id idChunk, void *pData, int nSize, int nChunkNumber ) override
	{
		if ( mode == SAVER_MODE_READ )
		{
			if ( !Available( nSize ) )
			{
				if ( nSize > 0 )
				{
					std::memset( pData, 0, nSize );
				}
				return;
			}
			pRes->Read( pData, nSize );
		}
		else
		{
			if ( !pRes )
			{
				return;
			}
			pRes->Write( pData, nSize );
		}
	}

	void DataChunkString( std::string &data ) override
	{
		int nSize;
		if ( mode == SAVER_MODE_READ )
		{
			if ( !Available( 4 ) )
			{
				return;
			}
			pRes->Read( &nSize, 4 );
			if ( nSize > 65536 || !AllowAllocation( nSize, 1, 1, true ) )
			{
				bInvalidPacket = true;
				return;
			}
			data.resize( nSize );
			if ( nSize != 0 )
			{
				pRes->Read( &data[0], nSize );
			}
		}
		else
		{
			if ( !pRes )
			{
				return;
			}
			nSize = data.size();
			pRes->Write( &nSize, 4 );
			if ( !data.empty() )
			{
				pRes->Write( &data[0], nSize );
			}
		}
	}

	// Two bytes per character on the wire, which is UTF-16LE and not wchar_t,
	// the same way CStructureSaver writes it to a file. The two are the same
	// type on Windows and the conversion is the copy this used to do; off
	// Windows wchar_t is four bytes, and the old code wrote the first half of
	// the buffer's bytes and read two bytes into each four-byte character, so
	// every chat message, system broadcast, server name and map name was
	// corrupt and no Linux client could talk to a Windows one.
	//
	// The count stays a count of UTF-16 code units, which is what a Windows
	// wstring's size was, so the packet layout is unchanged on both platforms.
	void DataChunkString( std::wstring &data ) override
	{
		int nSize;
		if ( mode == SAVER_MODE_READ )
		{
			if ( !Available( 4 ) )
			{
				return;
			}
			pRes->Read( &nSize, 4 );
			if ( nSize > 65536 || !AllowAllocation( nSize, 2, 1, true ) )
			{
				bInvalidPacket = true;
				return;
			}
			if ( nSize > 0 )
			{
				std::string utf16( size_t( nSize ) * 2, '\0' );
				pRes->Read( &utf16[0], nSize * 2 );
				data = UTF16LEToWide( utf16.data(), utf16.size() );
			}
			else
			{
				data.clear();
			}
		}
		else
		{
			if ( !pRes )
			{
				return;
			}
			const std::string utf16 = WideToUTF16LE( data );
			nSize = int( utf16.size() / 2 );
			pRes->Write( &nSize, 4 );

			if ( nSize != 0 )
			{
				pRes->Write( utf16.data(), nSize * 2 );
			}
		}
	}

	// storing/loading pointers to objects
	void StoreObject( CObjectBase *pObject ) override
	{
		ASSERT( pObject == 0 || IsValid( pObject ) );
		if ( !pRes )
		{
			return;
		}

		if ( pObject == 0 )
		{
			TPACKET_ID cTypeID = 255;
			pRes->Write( &cTypeID, sizeof( cTypeID ) );
		}
		else
		{
			const int nTypeID = NObjectFactory::GetObjectTypeID( pObject );
			if ( nTypeID == UNKNOWN_PACKET_TYPE_ID )
			{
				CUnknownPacket *pPacket = dynamic_cast<CUnknownPacket *>( pObject );

				TPACKET_ID cTypeID = pPacket->nTypeID;
				pRes->Write( &cTypeID, sizeof( cTypeID ) );
				pRes->WriteFrom( pPacket->stream );
			}
			else
			{
				//				NI_ASSERT( nTypeID >= 0 && nTypeID < 255, StrFmt( "wrong packet type id (%d), range should be [0..254]", nTypeID ) );
				//				if ( nTypeID >= 0 && nTypeID < 255 )
				{
					TPACKET_ID cTypeID = nTypeID;
					pRes->Write( &cTypeID, sizeof( cTypeID ) );
					pObject->operator&( *this );
				}
			}
		}
	}

	CObjectBase *LoadObject() override
	{
		TPACKET_ID cTypeID;
		if ( !Available( sizeof( cTypeID ) ) )
		{
			return nullptr;
		}
		pRes->Read( &cTypeID, sizeof( cTypeID ) );
		if ( !AllowedType( cTypeID ) )
		{
			bInvalidPacket = true;
			return nullptr;
		}
		if ( depth == 0 )
		{
			rootType = cTypeID;
		}
		if ( cTypeID == 255 )
		{
			return 0;
		}
		else
		{
			if ( NObjectFactory::IsRegistered( cTypeID ) )
			{
				CPtr<CObjectBase> pObject = MakeObject<CObjectBase>( cTypeID );
				if ( pObject )
				{
					++depth;
					pObject->operator&( *this );
					--depth;
				}

				// Discard the outer relay envelope too if its nested peer packet failed to decode.
				return bInvalidPacket ? nullptr : pObject.Extract();
			}
			// not registered packet, load as raw stream
			else
			{
				CUnknownPacket *pPacket = new CUnknownPacket();
				pPacket->nTypeID = cTypeID;
				pRes->ReadTo( &( pPacket->stream ), pRes->GetSize() - pRes->GetPosition() );

				return pPacket;
			}
		}
	}

public:
	void ReadPacketBytes( std::vector<char> *pData )
	{
		pData->clear();
		int32_t nSize = 0;
		if ( pRes->GetSize() - pRes->GetPosition() < static_cast<int>( sizeof( nSize ) ) )
		{
			bInvalidPacket = true;
			return;
		}
		pRes->Read( &nSize, sizeof( nSize ) );
		if ( nSize < 0 || nSize > NNet::N_MAX_FRAME_SIZE || nSize > pRes->GetSize() - pRes->GetPosition() )
		{
			bInvalidPacket = true;
			return;
		}
		if ( nSize > 0 )
		{
			pData->resize( nSize );
			pRes->Read( pData->data(), nSize );
		}
	}

	bool IsReading() override
	{
		return mode == SAVER_MODE_READ;
	}

	int GetVersion() const override
	{
		return N_SAVELOAD_VERSION;
	}

	CNetSaver()
		: pRes( 0 )
	{
	}

	CNetSaver( CMemoryStream *_pRes, ESaverMode _mode, bool client )
		: pRes( _pRes )
		, mode( _mode )
		, fromClient( client )
	{
	}
};

IBinSaver *CreateNetSaver( CMemoryStream *pStream, ESaverMode mode, bool fromClient )
{
	return new CNetSaver( pStream, mode, fromClient );
}

void AddNetPacketBytes( IBinSaver &saver, IBinSaver::chunk_id id, std::vector<char> *pData )
{
	if ( auto *pNetSaver = dynamic_cast<CNetSaver *>( &saver ); pNetSaver && pNetSaver->IsReading() )
	{
		pNetSaver->ReadPacketBytes( pData );
	}
	else
	{
		// Preserve the existing count and bytes on the wire and normal chunking for other savers.
		saver.Add( id, pData );
	}
}
