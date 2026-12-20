#pragma once

#include "UpdatableObject.h"

#include "AILogic_export.h"

class CObjectBase *GetObjectByCmd( const struct SAIUnitCmd &cmd );

class CLinkObject : public CUpdatableObj
{
public:
	ZDATA_( CUpdatableObj )
	// Defaults cover construction before Init/load; explicit constructor values still take precedence.
	int nLink = {};
	int nUniqueID = {};

public:
	ZEND int operator&( IBinSaver &f ) override
	{
		f.Add( 1, (CUpdatableObj *)this );
		f.Add( 2, &nLink );
		f.Add( 3, &nUniqueID );
		return 0;
	}

public:
	CLinkObject();

	CLinkObject( const int _nLink )
	{
		SetLink( _nLink );
	}

	~CLinkObject() override;

	void SetUniqueIdForObjects();
	void SetUniqueIdForUnits( const int nUniqueID );
	AILOGIC_EXPORT void SetLink( const int _nLink );

	const int GetLink() const
	{
		return nLink;
	}

	// запомнит ли объект в unitsID2Object
	AILOGIC_EXPORT void Mem2UniqueIdObjs();

	const int GetUniqueId() const override
	{
		return nUniqueID;
	}

	AILOGIC_EXPORT static void Clear();
	static void ClearLinks();
	static CLinkObject *GetObjectByLink( const int nLink );
	static void Segment();
	// падает, если передан некорректный nUniqueID
	static CLinkObject *GetObjectByUniqueId( const int nUniqueID );

	// возвращает 0, если передан некорректный nUniqueID
	static CLinkObject *GetObjectByUniqueIdSafe( const int nUniqueID );

	//
	static bool IsLinkObjectExists( const int nUniqueID );

	// даёт nSize свободных линков
	static void GetFreeLinks( std::list<int> *pLinks, const int nSize );

	// for Saving/Loading of static members
	friend class CStaticMembers;
};

// возвращает 0, если передан некорректный nUniqueID
template <class T>
inline T *GetObjectByUniqueIdSafe( const int nUniqueID )
{
	CLinkObject *pLinkObject = CLinkObject::GetObjectByUniqueIdSafe( nUniqueID );
	return pLinkObject ? checked_cast<T *>( pLinkObject ) : 0;
}

struct SLinkObjData
{
	std::vector<CObj<CLinkObject>> link2object;
	std::list<int> deletedObjects;
	std::list<int> deletedUniqueObjects;

	det_map<int, CObj<CLinkObject>> unitsID2object;
	int nCurUniqueID = {};

	SLinkObjData()
		: nCurUniqueID( 0 )
	{
	}
};

struct SLinkObjDataAutoMagic
{
	static SLinkObjData *pLinkObjData;

	SLinkObjDataAutoMagic()
	{
		pLinkObjData = new SLinkObjData;
	}

	~SLinkObjDataAutoMagic()
	{
		delete pLinkObjData;
		pLinkObjData = 0;
	}
};
