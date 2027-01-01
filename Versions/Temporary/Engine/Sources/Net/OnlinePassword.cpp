#include "stdafx.h"

#include "OnlinePassword.h"

#include <memory>

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

namespace NPassword
{
namespace
{
	// PHC encoding shared with argon2-cffi. Only accept this bounded policy.
	constexpr char PREFIX[] = "$argon2id$v=19$m=65536,t=3,p=1$";

	std::string Encode( const unsigned char *data, int size )
	{
		unsigned char output[45] = {};
		int count = EVP_EncodeBlock( output, data, size );
		while ( count > 0 && output[count - 1] == '=' )
		{
			--count;
		}
		return std::string( reinterpret_cast<char *>( output ), count );
	}

	std::string Derive( const std::string &password, unsigned char *salt )
	{
		std::unique_ptr<EVP_KDF, decltype( &EVP_KDF_free )> algorithm( EVP_KDF_fetch( nullptr, "ARGON2ID", nullptr ),
		                                                               EVP_KDF_free );
		if ( !algorithm )
		{
			return {};
		}
		std::unique_ptr<EVP_KDF_CTX, decltype( &EVP_KDF_CTX_free )> ctx( EVP_KDF_CTX_new( algorithm.get() ),
		                                                                 EVP_KDF_CTX_free );
		unsigned int memory = 65536, iterations = 3, lanes = 1;
		OSSL_PARAM params[] = { OSSL_PARAM_construct_octet_string(
																OSSL_KDF_PARAM_PASSWORD, const_cast<char *>( password.data() ), password.size() ),
		                        OSSL_PARAM_construct_octet_string( OSSL_KDF_PARAM_SALT, salt, 16 ),
		                        OSSL_PARAM_construct_uint( OSSL_KDF_PARAM_ARGON2_MEMCOST, &memory ),
		                        OSSL_PARAM_construct_uint( OSSL_KDF_PARAM_ITER, &iterations ),
		                        OSSL_PARAM_construct_uint( OSSL_KDF_PARAM_ARGON2_LANES, &lanes ),
		                        OSSL_PARAM_construct_end() };
		unsigned char hash[32];
		if ( !ctx || EVP_KDF_derive( ctx.get(), hash, sizeof( hash ), params ) != 1 )
		{
			return {};
		}
		std::string encoded = Encode( hash, sizeof( hash ) );
		OPENSSL_cleanse( hash, sizeof( hash ) );
		return encoded;
	}
} // namespace

std::string ClientSecret( const std::string &password, const std::string &realm, const std::string &nick )
{
	if ( password.size() < 12 || password.size() > 256 || realm.size() != 43 || nick.empty() || nick.size() > 64 )
	{
		return {};
	}
	// The public realm is fixed-length, generated once per database, and
	// independent of certificate renewal. Domain-separate the account salts.
	const std::string account = "OpenBK2 game login v1\n" + realm + nick;
	unsigned char salt[SHA256_DIGEST_LENGTH];
	if ( !SHA256( reinterpret_cast<const unsigned char *>( account.data() ), account.size(), salt ) )
	{
		return {};
	}
	return Derive( password, salt );
}

std::string Hash( const std::string &password )
{
	unsigned char salt[16];
	if ( RAND_bytes( salt, sizeof( salt ) ) != 1 )
	{
		return {};
	}
	const std::string hash = Derive( password, salt );
	return hash.empty() ? std::string() : PREFIX + Encode( salt, 16 ) + "$" + hash;
}

bool Verify( const std::string &password, const std::string &encoded )
{
	constexpr size_t offset = sizeof( PREFIX ) - 1;
	if ( encoded.size() != offset + 66 || encoded.compare( 0, offset, PREFIX ) || encoded[offset + 22] != '$' )
	{
		return false;
	}
	const std::string text = encoded.substr( offset, 22 ) + "==";
	unsigned char salt[18];
	if ( EVP_DecodeBlock( salt, reinterpret_cast<const unsigned char *>( text.data() ), 24 ) != 18 )
	{
		return false;
	}
	const std::string actual = PREFIX + Encode( salt, 16 ) + "$" + Derive( password, salt );
	return actual.size() == encoded.size() && CRYPTO_memcmp( actual.data(), encoded.data(), actual.size() ) == 0;
}

std::string Token()
{
	unsigned char bytes[32];
	return RAND_bytes( bytes, sizeof( bytes ) ) == 1 ? Encode( bytes, 32 ) : std::string();
}
} // namespace NPassword
