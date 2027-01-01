#pragma once

#include "NetAddress.h"

#include <memory>

class CMemoryStream;

namespace NNet
{
// One nonblocking endpoint per online socket. LAN and direct peer sockets use raw UDP.
class CSecureDatagram
{
	struct SState;
	std::unique_ptr<SState> state;

public:
	CSecureDatagram( SOCKET socket, bool server );
	~CSecureDatagram();
	bool Ready() const;
	bool Bind( const CNodeAddress &address );
	void Release( const CNodeAddress &address );
	bool Send( const CNodeAddress &address, CMemoryStream &packet );
	bool Receive( CNodeAddress *address, CMemoryStream *packet );
};
} // namespace NNet
