#include "stdafx.h"

#include "ZipPacket.h"

#include <zlib.h>

const int COMPRESSION_LEVEL = ( Z_BEST_SPEED + Z_BEST_COMPRESSION ) / 2;

void CZipPacket::Zip( const CMemoryStream &inStream )
{
	const float fConst = 1.1f;
	uLongf nSize = fConst * inStream.GetSize() + 12;
	buffer.SetSize( nSize );
	nUnzippedSize = inStream.GetSize();
	compress2( buffer.GetBufferForWrite(), &nSize, inStream.GetBuffer(), nUnzippedSize, COMPRESSION_LEVEL );
	buffer.SetSize( nSize );
}

bool CZipPacket::UnZip( CMemoryStream *output ) const
{
	if ( !nUnzippedSize || nUnzippedSize > 16 * 1024 * 1024 || !buffer.GetSize() )
	{
		return false;
	}
	output->SetSize( nUnzippedSize );
	uLongf actual = nUnzippedSize;
	return uncompress( output->GetBufferForWrite(), &actual, buffer.GetBuffer(), buffer.GetSize() ) == Z_OK &&
	       actual == nUnzippedSize;
}
