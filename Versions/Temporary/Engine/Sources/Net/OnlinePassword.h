#pragma once

#include "Net_export.h"

#include <string>

namespace NPassword
{
// Only ClientSecret's output is sent over DTLS. The server applies a
// separate random-salt Argon2id hash to that password-equivalent value.
NET_EXPORT std::string ClientSecret( const std::string &password, const std::string &realm, const std::string &nick );
NET_EXPORT std::string Hash( const std::string &password );
NET_EXPORT bool Verify( const std::string &password, const std::string &encoded );
NET_EXPORT std::string Token();
} // namespace NPassword
