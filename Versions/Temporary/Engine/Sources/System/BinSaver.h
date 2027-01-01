#pragma once

// Defensive member defaults; explicit constructor values still take precedence.

#include "det_map.h"
#include "det_set.h"
#include "port/cdecl.h"
#include "System/Basic.h"   // CObjectBase and CPtrBase
#include "System/Streams.h" // CDataStream and CMemoryStream
#include "System/System.h"  // SInt2Type

#include "System_export.h"

#include <map>
#include <queue>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#define REGISTER_SAVELOAD_CLASS( module, N, name ) \
	BASIC_REGISTER_CLASS( module, name )             \
	static struct name##Register##N                  \
	{                                                \
		name##Register##N()                            \
		{                                              \
			REGISTER_CLASS( N, name )                    \
		}                                              \
	} init##name##N;
#define REGISTER_SAVELOAD_TEMPL_CLASS( module, N, name, className ) \
	BASIC_REGISTER_CLASS( module, name )                              \
	static struct className##Register##N                              \
	{                                                                 \
		className##Register##N()                                        \
		{                                                               \
			REGISTER_TEMPL_CLASS( N, name, className )                    \
		}                                                               \
	} init##className##N;
#define REGISTER_SAVELOAD_CLASS_NM( module, N, name, nmspace ) \
	BASIC_REGISTER_CLASS( module, nmspace::name )                \
	static struct name##Register##N                              \
	{                                                            \
		name##Register##N()                                        \
		{                                                          \
			REGISTER_CLASS_NM( N, name, nmspace )                    \
		}                                                          \
	} init##name##N;
#define START_REGISTER( a )      \
	void StartRegisterHook##a() {} \
	static struct a##Init          \
	{                              \
		a##Init()                    \
		{
#define FINISH_REGISTER \
	}                     \
	}                     \
	init;

#define ZDATA_( a )
#define ZDATA
#define ZPARENT( a )
#define ZEND
#define ZSKIP
#define ZONSERIALIZE

//#define CHECK_VALID_SERIALIZED_POINTERS

template <class T>
class CArray2D;

enum ESaverMode
{
	// always reads/writes pointers as 32-bit (4 bytes)
	SAVER_MODE_READ = 1,
	SAVER_MODE_WRITE = 2,
	SAVER_MODE_WRITE_COMPRESSED = 3,
	// on x64, reads/writes pointers as 64-bit (8 bytes)
	SAVER_MODE_READ_64 = 4,
	SAVER_MODE_WRITE_64 = 5,
	SAVER_MODE_WRITE_COMPRESSED_64 = 6,
};

// ************************************************************************************************************************ //
// **
// ** binary saver
// **
// **
// **
// ************************************************************************************************************************ //

namespace NBinSaverDetail
{
// Is T a type whose width differs between the platforms this engine ships on?
//
// The question is not what the standard permits, which is far more than this:
// every target here is x86 or x64, little endian, CHAR_BIT 8, int 32 bits and
// IEEE 754 floats. What actually differs between a Windows build and a Linux
// one is long, unsigned long and wchar_t, and that is enough to make a save or
// a packet unreadable, because the scalar path writes sizeof( T ) bytes.
//
// bLongDiffers is a parameter rather than a #if inside the body so that both
// answers can be pinned by a test on one platform, which is the only way to
// cover the Windows half from here. It defaults to what the current compiler
// sees:
//
//  - On MSVC, long is four bytes and is a distinct type from both int32_t
//    (int) and int64_t (long long), so refusing it catches exactly the
//    accidental uses and nothing deliberate.
//  - On LP64 Linux, long IS int64_t and unsigned long IS uint64_t and size_t.
//    Refusing them there would reject every deliberate 64-bit member, and no
//    compile on that platform can tell the spellings apart, so the MSVC build
//    is what gates this class. That is also why size_t cannot be refused
//    anywhere: it is an alias of a legitimate fixed-width type on both.
//
// wchar_t and long double are distinct types on every target, so those two are
// refused unconditionally. Wide strings do not go through here; they have their
// own DataChunkString, which converts to UTF-16LE.
#if defined( _MSC_VER )
constexpr bool bLongIsNarrowerThanInt64 = true;
#else
constexpr bool bLongIsNarrowerThanInt64 = false;
#endif

template <class T, bool bLongDiffers = bLongIsNarrowerThanInt64>
struct TIsWidthVarying
{
	typedef typename std::remove_cv<T>::type TPlain;

	static constexpr bool value =
			std::is_same<TPlain, wchar_t>::value || std::is_same<TPlain, long double>::value ||
			( bLongDiffers && ( std::is_same<TPlain, long>::value || std::is_same<TPlain, unsigned long>::value ) );
};
} // namespace NBinSaverDetail

struct IBinSaver : public CObjectBase
{
public:
	typedef unsigned char chunk_id;
	typedef std::string stdString;
	typedef std::wstring stdWString;

private:
	char PORT_CDECL TestDataPath( ... )
	{
		return 0;
	}

	int PORT_CDECL TestDataPath( stdString * )
	{
		return 0;
	}

	int PORT_CDECL TestDataPath( stdWString * )
	{
		return 0;
	}

	int PORT_CDECL TestDataPath( CMemoryStream * )
	{
		return 0;
	}

	template <class T1>
	int PORT_CDECL TestDataPath( CArray2D<T1> * )
	{
		return 0;
	}

	template <class T1>
	int PORT_CDECL TestDataPath( std::vector<T1> * )
	{
		return 0;
	}

	template <class T1>
	int PORT_CDECL TestDataPath( std::list<T1> * )
	{
		return 0;
	}

	template <class T1, class T2, class T3>
	int PORT_CDECL TestDataPath( std::unordered_map<T1, T2, T3> * )
	{
		return 0;
	}

	template <class T1, class T2>
	int PORT_CDECL TestDataPath( std::unordered_set<T1, T2> * )
	{
		return 0;
	}

	template <class T1, class T2, class T3, class T4>
	int PORT_CDECL TestDataPath( det_map<T1, T2, T3, T4> * )
	{
		return 0;
	}

	template <class T1, class T2, class T3>
	int PORT_CDECL TestDataPath( det_set<T1, T2, T3> * )
	{
		return 0;
	}

	template <class T1, class T2, class T3>
	int PORT_CDECL TestDataPath( std::priority_queue<T1, T2, T3> * )
	{
		return 0;
	}

	template <class T1, class T2>
	int PORT_CDECL TestDataPath( std::set<T1, T2> * )
	{
		return 0;
	}

	template <class T1, class T2>
	int PORT_CDECL TestDataPath( std::pair<T1, T2> * )
	{
		return 0;
	}

	//
	template <class T>
	void PORT_CDECL CallObjectSerialize( const chunk_id idChunk, int nChunkNumber, T *p, ... )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		p->T::operator&( *this );
		FinishChunk();
	}

	template <class T>
	void PORT_CDECL CallObjectSerialize( const chunk_id idChunk, int nChunkNumber, T *p, SInt2Type<1> *pp )
	{
		DataChunk( idChunk, p, sizeof( T ), nChunkNumber );
	}

	//
	// vector
	template <class T>
	void DoVector( std::vector<T> &data )
	{
		int i, nSize;
		if ( IsReading() )
		{
			data.clear();
			if ( GetVersion() < 2 )
			{
				nSize = CountChunks( 1 );
			}
			else
			{
				Add( 2, &nSize );
			}
			if ( !AllowAllocation( nSize, sizeof( T ) ) )
			{
				return;
			}
			data.resize( nSize );
		}
		else
		{
			nSize = data.size();
			Add( 2, &nSize );
		}
		for ( i = 0; i < nSize; i++ )
		{
			Add( 1, &data[i], i + 1 );
		}
	}

	template <class T>
	void DoDataVector( std::vector<T> &data )
	{
		int nSize = data.size();
		Add( 1, &nSize );
		if ( IsReading() )
		{
			data.clear();
			if ( !AllowAllocation( nSize, sizeof( T ), 1, true ) )
			{
				return;
			}
			data.resize( nSize );
		}
		if ( nSize > 0 )
		{
			DataChunk( 2, &data[0], sizeof( T ) * nSize, 1 );
		}
	}

	// hash_map
	template <class T1, class T2, class T3>
	void DoHashMap( std::unordered_map<T1, T2, T3> &data )
	{
		if ( IsReading() )
		{
			data.clear();
			int nSize, i;
			if ( GetVersion() < 2 )
			{
				nSize = CountChunks( 1 );
			}
			else
			{
				Add( 3, &nSize );
			}
			if ( GetVersion() > 3 )
			{
				int nBuckets;
				Add( 4, &nBuckets );
				if ( !AllowAllocation( nBuckets, sizeof( void * ) ) )
				{
					return;
				}
				data.rehash( nBuckets );
			}
			std::vector<T1> indices;
			if ( !AllowAllocation( nSize, sizeof( T1 ) + sizeof( T2 ) ) )
			{
				return;
			}
			indices.resize( nSize );
			for ( i = 0; i < nSize; ++i )
			{
				Add( 1, &indices[i], i + 1 );
			}
			for ( i = 0; i < nSize; ++i )
			{
				Add( 2, &data[indices[i]], i + 1 );
			}
		}
		else
		{
			int nSize = data.size(), nBuckets = data.bucket_count();
			Add( 3, &nSize );
			Add( 4, &nBuckets );

			std::vector<T1> indices;
			indices.resize( nSize );
			int i = 1;
			for ( typename std::unordered_map<T1, T2, T3>::iterator pos = data.begin(); pos != data.end(); ++pos, ++i )
			{
				indices[nSize - i] = pos->first;
			}
			for ( i = 0; i < nSize; ++i )
			{
				Add( 1, &indices[i], i + 1 );
			}
			for ( i = 0; i < nSize; ++i )
			{
				Add( 2, &data[indices[i]], i + 1 );
			}
		}
	}

	template <class T1, class T2>
	void DoHashSet( std::unordered_set<T1, T2> &data )
	{
		if ( IsReading() )
		{
			std::vector<T1> vectorData;
			Add( 1, &vectorData );

			data.clear();
			data.insert( vectorData.begin(), vectorData.end() );
		}
		else
		{
			std::vector<T1> vectorData( data.begin(), data.end() );
			Add( 1, &vectorData );
		}
	}

	// Deterministic containers use the same chunk layout as unordered containers,
	// but save and restore their remembered insertion order.
	template <class T1, class T2, class T3, class T4>
	void DoDetMap( det_map<T1, T2, T3, T4> &data )
	{
		if ( IsReading() )
		{
			data.clear();
			int nSize, i;
			if ( GetVersion() < 2 )
			{
				nSize = CountChunks( 1 );
			}
			else
			{
				Add( 3, &nSize );
			}
			if ( GetVersion() > 3 )
			{
				// Keep the chunk compatible with unordered_map saves. The exact
				// bucket layout is irrelevant because iteration comes from the list.
				int nBuckets;
				Add( 4, &nBuckets );
			}
			if ( !AllowAllocation( nSize, sizeof( T1 ) + sizeof( T2 ) ) )
			{
				return;
			}
			data.reserve( nSize );

			std::vector<T1> indices;
			indices.resize( nSize );
			for ( i = 0; i < nSize; ++i )
			{
				Add( 1, &indices[i], i + 1 );
			}
			for ( i = 0; i < nSize; ++i )
			{
				Add( 2, &data[indices[i]], i + 1 );
			}
		}
		else
		{
			// The element count where unordered_map saves write bucket_count().
			// A det_map's reader ignores the value, and an unordered_map reading
			// the chunk, which is how the engine loads FontGen's blobs, only
			// rehashes by it, so any sensible hint loads the same. bucket_count()
			// is the standard library's own business, though: libstdc++ grows
			// through primes and MSVC through powers of two, so writing it made a
			// file differ by platform, 257 against 512 for the same 225 glyphs.
			int nSize = data.size();
			int nBuckets = nSize;
			Add( 3, &nSize );
			Add( 4, &nBuckets );

			std::vector<T1> indices;
			indices.reserve( nSize );
			for ( typename det_map<T1, T2, T3, T4>::iterator pos = data.begin(); pos != data.end(); ++pos )
			{
				indices.push_back( pos->first );
			}

			for ( int i = 0; i < nSize; ++i )
			{
				Add( 1, &indices[i], i + 1 );
			}

			int i = 1;
			for ( typename det_map<T1, T2, T3, T4>::iterator pos = data.begin(); pos != data.end(); ++pos, ++i )
			{
				Add( 2, &pos->second, i );
			}
		}
	}

	template <class T1, class T2, class T3>
	void DoDetSet( det_set<T1, T2, T3> &data )
	{
		if ( IsReading() )
		{
			std::vector<T1> vectorData;
			Add( 1, &vectorData );

			data.clear();
			data.reserve( vectorData.size() );
			for ( typename std::vector<T1>::const_iterator it = vectorData.begin(); it != vectorData.end(); ++it )
			{
				data.insert( *it );
			}
		}
		else
		{
			// det_set iteration already follows insertion order.
			std::vector<T1> vectorData( data.begin(), data.end() );
			Add( 1, &vectorData );
		}
	}

	template <class T, class Container, class Compare>
	struct PriorityQueueAccessor : public std::priority_queue<T, Container, Compare>
	{
		using Base = std::priority_queue<T, Container, Compare>;
		using Base::c;
		using Base::comp;
	};

	template <class T1, class T2, class T3>
	void DoPriorityQueue( std::priority_queue<T1, T2, T3> &data )
	{
		auto &c = static_cast<PriorityQueueAccessor<T1, T2, T3> &>( data ).c;

		Add( 1, &c );
	}

	template <class T1, class T2>
	void DoSet( std::set<T1, T2> &data )
	{
		if ( IsReading() )
		{
			std::vector<T1> vectorData;
			Add( 1, &vectorData );

			data.clear();
			data.insert( vectorData.begin(), vectorData.end() );
		}
		else
		{
			std::vector<T1> vectorData( data.begin(), data.end() );
			Add( 1, &vectorData );
		}
	}

	template <class T>
	void Do2DArray( CArray2D<T> &a )
	{
		int nXSize = a.GetSizeX(), nYSize = a.GetSizeY();
		Add( 1, &nXSize );
		Add( 2, &nYSize );
		if ( IsReading() )
		{
			if ( !AllowAllocation( nXSize, sizeof( T ), nYSize ) )
			{
				return;
			}
			a.SetSizes( nXSize, nYSize );
		}
		for ( int i = 0; i < nXSize * nYSize; i++ )
		{
			Add( 3, &a[i / nXSize][i % nXSize], i + 1 );
		}
	}

	template <class T>
	void Do2DArrayData( CArray2D<T> &a )
	{
		int nXSize = a.GetSizeX(), nYSize = a.GetSizeY();
		Add( 1, &nXSize );
		Add( 2, &nYSize );
		if ( IsReading() )
		{
			if ( !AllowAllocation( nXSize, sizeof( T ), nYSize ) )
			{
				return;
			}
			a.SetSizes( nXSize, nYSize );
		}
		if ( nXSize * nYSize > 0 )
		{
			DataChunk( 3, &a[0][0], sizeof( T ) * nXSize * nYSize, 1 );
		}
	}

	// Network readers validate counts before any container allocation. File
	// readers retain their existing formats and limits.
	virtual bool AllowAllocation( int count, size_t width, int rows = 1, bool exactBytes = false )
	{
		return true;
	}

	virtual bool StartChunk( const chunk_id idChunk, int nChunkNumber ) = 0;
	virtual void FinishChunk() = 0;
	virtual int CountChunks( const chunk_id idChunk ) = 0;

	virtual void DataChunk( const chunk_id idChunk, void *pData, int nSize, int nChunkNumber ) = 0;
	virtual void DataChunkString( std::string &data ) = 0;
	virtual void DataChunkString( std::wstring &data ) = 0;
	// storing/loading pointers to objects
	virtual void StoreObject( CObjectBase *pObject ) = 0;
	virtual CObjectBase *LoadObject() = 0;

public:
	virtual bool IsReading() = 0;

	// Optional fields can retain their constructor default when an older save omits them.
	bool HasChunk( const chunk_id idChunk )
	{
		return CountChunks( idChunk ) != 0;
	}

	virtual bool IsChecksum()
	{
		return false;
	}

	virtual int GetVersion() const = 0;

	//
	void AddRawData( const chunk_id idChunk, void *pData, int nSize, int nChunkNumber = 1 )
	{
		DataChunk( idChunk, pData, nSize, nChunkNumber );
	}

	//
	template <class T>
	void Add( const chunk_id idChunk, T *p, int nChunkNumber = 1 )
	{
		// The scalar path below is DataChunk( id, p, sizeof( T ) ), so the width
		// of T is part of the save, the replay and the packet. A type whose
		// width differs between the platforms this engine ships on therefore
		// makes a file one of them cannot read, which is what twelve members in
		// this tree were quietly doing. See NBinSaverDetail::TIsWidthVarying.
		static_assert( !NBinSaverDetail::TIsWidthVarying<T>::value,
		               "this type's width differs between the platforms this engine ships on, so the bytes written "
		               "here cannot be read back by the other one: declare the member int32_t, uint32_t, int64_t or "
		               "uint64_t, whichever matches what the shipped build wrote" );
		const int N_HAS_SERIALIZE_TEST = sizeof( ( *p ) & ( *this ) );
		SInt2Type<N_HAS_SERIALIZE_TEST> separator;
		CallObjectSerialize( idChunk, nChunkNumber, p, &separator );
	}

	void Add( const chunk_id idChunk, stdString *pStr, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		DataChunkString( *pStr );
		FinishChunk();
	}

	void Add( const chunk_id idChunk, stdWString *pStr, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		DataChunkString( *pStr );
		FinishChunk();
	}

	void Add( const chunk_id idChunk, CMemoryStream *pStr, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		int nSize = pStr->GetSize();
		Add( 1, &nSize );
		if ( !StartChunk( 2, 1 ) )
		{
			FinishChunk();
			return;
		}
		if ( IsReading() )
		{
			if ( !AllowAllocation( nSize, 1, 1, true ) )
			{
				return;
			}
			pStr->SetSize( nSize );
		}
		DataChunk( 1, pStr->GetBufferForWrite(), nSize, 1 );
		FinishChunk();
		FinishChunk();
	}

	template <class T1>
	void Add( const chunk_id idChunk, std::vector<T1> *pVec, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		if ( sizeof( TestDataPath( &( *pVec )[0] ) ) == 1 && sizeof( ( *pVec )[0] & ( *this ) ) == 1 )
		{
			DoDataVector( *pVec );
		}
		else
		{
			DoVector( *pVec );
		}
		FinishChunk();
	}

	template <class T1, class T2, class T3>
	void Add( const chunk_id idChunk, std::unordered_map<T1, T2, T3> *pHash, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		DoHashMap( *pHash );
		FinishChunk();
	}

	template <class T1, class T2>
	void Add( const chunk_id idChunk, std::unordered_set<T1, T2> *pHash, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		DoHashSet( *pHash );
		FinishChunk();
	}

	template <class T1, class T2, class T3, class T4>
	void Add( const chunk_id idChunk, det_map<T1, T2, T3, T4> *pMap, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		DoDetMap( *pMap );
		FinishChunk();
	}

	template <class T1, class T2, class T3>
	void Add( const chunk_id idChunk, det_set<T1, T2, T3> *pSet, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		DoDetSet( *pSet );
		FinishChunk();
	}

	template <class T1, class T2, class T3>
	void Add( const chunk_id idChunk, std::priority_queue<T1, T2, T3> *pQueue, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		DoPriorityQueue( *pQueue );
		FinishChunk();
	}
#if 0
	template<class T1, class T2>
		void Add( const chunk_id idChunk, std::unordered_set<T1,T2> *pHash, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
			return;
		DoHashMap( *pHash );
		FinishChunk();
	}
#endif
	template <class T1, class T2>
	void Add( const chunk_id idChunk, std::set<T1, T2> *pSet, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		DoSet( *pSet );
		FinishChunk();
	}

	template <class T1>
	void Add( const chunk_id idChunk, CArray2D<T1> *pArr, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		if ( sizeof( TestDataPath( &( *pArr )[0][0] ) ) == 1 && sizeof( ( *pArr )[0][0] & ( *this ) ) == 1 )
		{
			Do2DArrayData( *pArr );
		}
		else
		{
			Do2DArray( *pArr );
		}
		FinishChunk();
	}

	template <class T1>
	void Add( const chunk_id idChunk, std::list<T1> *pList, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		std::list<T1> &data = *pList;
		if ( IsReading() )
		{
			int nSize;
			if ( GetVersion() < 2 )
			{
				nSize = CountChunks( 1 );
			}
			else
			{
				Add( 2, &nSize );
			}
			data.clear();
			if ( !AllowAllocation( nSize, sizeof( T1 ) + 2 * sizeof( void * ) ) )
			{
				return;
			}
			data.insert( data.begin(), nSize, T1() );
		}
		else
		{
			int nSize = data.size();
			Add( 2, &nSize );
		}
		int i = 1;
		for ( typename std::list<T1>::iterator k = data.begin(); k != data.end(); ++k, ++i )
		{
			Add( 1, &( *k ), i );
		}
		FinishChunk();
	}

	template <class T1, class T2>
	void Add( const chunk_id idChunk, std::pair<T1, T2> *pData, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		Add( 1, &( pData->first ) );
		Add( 2, &( pData->second ) );
		FinishChunk();
	}

	void AddPolymorphicBase( chunk_id idChunk, CObjectBase *pObject, int nChunkNumber = 1 )
	{
		if ( !StartChunk( idChunk, nChunkNumber ) )
		{
			return;
		}
		( *pObject ) & ( *this );
		FinishChunk();
	}

	//
	template <class T1, class T2>
	void DoPtr( CPtrBase<T1, T2> *pData )
	{
#ifdef CHECK_VALID_SERIALIZED_POINTERS
		if ( !IsReading() )
		{
			ASSERT( !pData->GetPtr() || IsValid( *pData ) );
		}
#endif
		if ( IsReading() )
		{
			pData->Set( CastToUserObject( LoadObject(), (T1 *)0 ) );
		}
		else
		{
			StoreObject( pData->GetBarePtr() );
		}
	}

private:
	// Compile time error detection
	template <class T1, class T2, class T3>
	void Add( const chunk_id idChunk, typename std::unordered_map<T1, T2, T3>::iterator *pData, int nChunkNumber = 1 )
	{
		ASSERT( 0 && "Hash table iterator can't be serialized" );
	}

	template <class T>
	void Add( const chunk_id idChunk, T **pData, int nChunkNumber = 1 )
	{
		ASSERT( 0 && "Pointer or vector iterator can't be serialized" );
	}

	template <class T1, class T2> //, class _Traits>
	void Add( const chunk_id idChunk, typename std::list<T1, T2>::iterator *pData, int nChunkNumber = 1 )
	{
		ASSERT( 0 && "List iterator can't be serialized" );
	}
};

template <class T>
inline char operator&( T &c, IBinSaver &ss )
{
	return 0;
}

// realisation of forward declared serialisation operator
template <class TUserObj, class TRef>
int CPtrBase<TUserObj, TRef>::operator&( IBinSaver &f )
{
	f.DoPtr( this );
	return 0;
}

// specify object that can be referenced but should not be stored to save
// nID is used to restore pointers on such objects after load
struct SBinSaverExternalObject
{
	int nID = 0;
	CObjectBase *pObj = nullptr;

	SBinSaverExternalObject() {}

	SBinSaverExternalObject( int _nID, CObjectBase *_pObj )
		: nID( _nID )
		, pObj( _pObj )
	{
	}
};

// objects checker in debug mode
struct IDebugSaveCheckObj : public CObjectBase
{
	virtual bool CheckObj( CObjectBase *pObj ) = 0;
};

class CFileStream;
SYSTEM_EXPORT IBinSaver *
CreateBinSaver( CDataStream *pStream, ESaverMode mode, const std::vector<SBinSaverExternalObject> &ext );
SYSTEM_EXPORT IBinSaver *CreateBinSaverWithCheckers( CDataStream *pStream,
                                                     const std::vector<SBinSaverExternalObject> &external,
                                                     std::vector<CPtr<IDebugSaveCheckObj>> &objToCheck );

inline IBinSaver *CreateBinSaver( CDataStream *pStream, ESaverMode mode )
{
	return CreateBinSaver( pStream, mode, std::vector<SBinSaverExternalObject>() );
}
