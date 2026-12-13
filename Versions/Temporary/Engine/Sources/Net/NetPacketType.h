#pragma once

namespace NNet
{
// The first byte of a driver datagram, shared with the client's handshake trace.
enum EPacket
{
	NORMAL,
	LOGIN,
	REQUEST_SERVER_INFO,
	SERVER_INFO,
	ACCEPTED,
	REJECTED,
	LOGOUT,
	TRY_SHORTCUT,
	NOP,
	KICK,
	NORMAL_BUNDLE, // Negotiated direct-peer format: at most two stream blocks.
};
} // namespace NNet
