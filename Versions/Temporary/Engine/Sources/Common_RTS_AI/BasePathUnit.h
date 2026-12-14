#pragma once

// Defensive member defaults; explicit constructor values still take precedence.

#include "Collision.h"
#include "Common_RTS_AI/Terrain.h"
#include "Path.h"
#include "StaticPath.h"

#include "Common_RTS_AI_export.h"

#include <cstdint>

class CAIMap;
class CStaticMapHeights;
class CCollisionsCollector;
class CCommonPathFinder;
struct IPointChecking;

//! параметры для выравнивания скорости
enum EAdjustSpeedParam
{
	ADJUST_SLOW, //! уменьшить скорость в указанное количество раз
	ADJUST_FAST, //! увеличить скорость в указанное количество раз
	ADJUST_SET,  //! задать скорость
};

//! "плоскость" движения юнита
enum EMovementPlane
{
	PLANE_TERRAIN,
	PLANE_WATER,
	PLANE_AIR,
};

//! варианты с кем может коллизиться юнит
enum ECollidingType
{
	ECT_ALL,
	ECT_INTERNAL,
	ECT_NONE,
};

class CBasePathUnit;

//! callback для итерирования по юнитам
struct SIterateUnitsCallback
{
	virtual ~SIterateUnitsCallback() = default;
	virtual bool Iterate( CBasePathUnit *unit ) const = 0;
};

//! Абстрактный класс, представляющий "перемещаемые" юниты. Все что может двигаться в AI, должно наследоваться от
//! CBasePathUnit. Также предоставляет необходимую статическую информации о юните для функций поиска пути.
class COMMON_RTS_AI_EXPORT CBasePathUnit
{
	CBasePathUnit *pLastPushUnit = nullptr;
	CBasePathUnit *pLastPusherUnit = nullptr;
	CPtr<CCommonPathFinder> pPathFinder;

	ZDATA
	ZONSERIALIZE
	ZSKIP

	SAIAngle wDirection;      //! направление куда едем
	SAIAngle wFrontDirection; //! направление переда

	SAIAngle wLastDirection; //! предыдущее направление
	bool bGoForward = false; //! едем передом

	bool bTurning = false;    //! поворачиваем
	bool bTurnCalled = false; //! на этом сегменте поворачивались

	CVec3 vCenter; //! положение юнита (с учетом высоты)
	SVector vTile; //! положение юнита на плоскости карты в AI тайлах
	SVector vLastKnownGoodTile;

	float fSpeed = 0.0f;        //! скорость юнита
	float fDesiredSpeed = 0.0f; //! желаемая скорость движения

	bool bLocking = false;       //! юнит залокал тайлы под собой
	bool bOnLockedTiles = false; //! юнит на залоканых тайлах
	bool bIdle = false;          //! нет пути по которому нужно ехать
	bool bFixUnlocking = false;

	int nCollisionsCount = 0;

	CPtr<ISmoothPath> pSmoothPath;
	CPtr<ISmoothPath> pDefaultPath;

	CPtr<IMemento> pPathMemento;

	CPtr<ICollision> pCurrentCollision;
	CPtr<ICollision> pInterruptedCollision;
	bool bNoCollision = false;

	NTimer::STime stayTime = 0;
	NTimer::STime collStayTime = 0;
	NTimer::STime nextSecondPathSegmTime = 0;
	NTimer::STime checkOnLockedTime = 0;

	bool bMaxSlowed = false, bMinSlowed = false, bNotified = false;

	bool bTurningToDirContinuesly = false;
	SAIAngle wDirToContinueslyTurn;

	EMovementPlane eMovementPlane{};
	CPtr<CAIMap> pAIMap;
	CPtr<CStaticMapHeights> pHeights;
	CPtr<ICollisionsCollector> pCollisionsCollector;

	CPtr<ISmoothPath> pInterruptedPath;
	ZSKIP
	bool bPlacementUpdated = false;
	bool bStoppedSent = false;
	ZSKIP
	CVec3 vOldPlacement;
	uint16_t wOldDirection = 0;

public:
	ZEND int operator&( IBinSaver &f )
	{
		OnSerialize( f );
		f.Add( 3, &wDirection );
		f.Add( 4, &wFrontDirection );
		f.Add( 5, &wLastDirection );
		f.Add( 6, &bGoForward );
		f.Add( 7, &bTurning );
		f.Add( 8, &bTurnCalled );
		f.Add( 9, &vCenter );
		f.Add( 10, &vTile );
		f.Add( 11, &vLastKnownGoodTile );
		f.Add( 12, &fSpeed );
		f.Add( 13, &fDesiredSpeed );
		f.Add( 14, &bLocking );
		f.Add( 15, &bOnLockedTiles );
		f.Add( 16, &bIdle );
		f.Add( 17, &bFixUnlocking );
		f.Add( 18, &nCollisionsCount );
		f.Add( 19, &pSmoothPath );
		f.Add( 20, &pDefaultPath );
		f.Add( 21, &pPathMemento );
		f.Add( 22, &pCurrentCollision );
		f.Add( 23, &pInterruptedCollision );
		f.Add( 24, &bNoCollision );
		f.Add( 25, &stayTime );
		f.Add( 26, &collStayTime );
		f.Add( 27, &nextSecondPathSegmTime );
		f.Add( 28, &checkOnLockedTime );
		f.Add( 29, &bMaxSlowed );
		f.Add( 30, &bMinSlowed );
		f.Add( 31, &bNotified );
		f.Add( 32, &bTurningToDirContinuesly );
		f.Add( 33, &wDirToContinueslyTurn );
		f.Add( 34, &eMovementPlane );
		f.Add( 35, &pAIMap );
		f.Add( 36, &pHeights );
		f.Add( 37, &pCollisionsCollector );
		f.Add( 38, &pInterruptedPath );
		f.Add( 40, &bPlacementUpdated );
		f.Add( 41, &bStoppedSent );
		f.Add( 43, &vOldPlacement );
		f.Add( 44, &wOldDirection );
		return 0;
	}

private:
	void OnSerialize( IBinSaver &f );
	const bool MakeTurnToDirection( const uint16_t wDirection );

	const bool IterateUnitsProc( const CBasePathUnit *unit ) const;
	const SRect GetUnitModifiedRect( const float fCompress ) const;
	void CalculateIdle();

	void SetNextSecondPathSegmTime( const NTimer::STime time )
	{
		nextSecondPathSegmTime = time;
	}

protected:
	//! обновить позицию юнита, это должен делать кто-то из AI
	//virtual void UpdatePlacement( const CVec3 &vOldPosition )	{ NI_ASSERT( false, "Illegal call of CBasePathUnit::UpdatePlacement" ); }
	virtual void UpdatePlacement( const CVec3 &vOldPosition, const uint16_t wOldDirection, const bool bNeedUpdate ) = 0;
	virtual void UpdateTile() = 0;
	//! создать путь при инициализации юнита (для формации создаются свои пути)
	virtual ISmoothPath *CreateSmoothPath();
	//! проверить, не сломали ли чего-нибудь
	virtual void CheckForDestroyedObjects( const CVec2 &vCenter ) const = 0;
	virtual void NullSegmTime() = 0;
	virtual void AdjustSpeed();

	// Path users without unit stats keep the original two-second acceleration time.
	virtual float GetAccelerationTime() const
	{
		return 2.0f;
	}

	// called when path finished
	virtual void OnIdle() {}

	// called when unit stopped (no placement update)
	virtual void OnStopped() {}

public:
	CBasePathUnit();
	// Virtual, because every movable unit derives from this and the collision
	// and path code holds them by CBasePathUnit pointer.
	virtual ~CBasePathUnit() = default;
	void Init( const CVec3 &vCenter,
	           const uint16_t wDirection,
	           CAIMap *pAIMap,
	           ICollisionsCollector *pCollisionsCollector,
	           CCommonPathFinder *pPathFinder );

	//! информация о позиции юнита в пространстве (3D)
	const CVec3 &GetCenter() const
	{
		return vCenter;
	}

	//! информация о позиции юнита на плоскости (2D)
	// hack to increase FPS :)
	//
	// GCC's -Wstrict-aliasing=3 flags this cast, and since the pathfinder is
	// simulation code the question was whether it can produce an ASYNC. It
	// cannot, measured rather than argued, so leave it alone:
	//
	// Both CVec3 and CVec2 are unions of anonymous structs, and clang tags a
	// union member access with "omnipotent char", i.e. may-alias-anything, so
	// there is no non-aliasing assumption for the optimiser to act on. Every
	// real access through either view is a float at offset 0 or 4, which GCC
	// cannot separate by type either. A probe of the three shapes that could go
	// wrong - reading the punned CVec2 whole across a write of the whole CVec3,
	// the same at member level, and the write-then-read order this accessor
	// actually runs in - answers correctly on clang -O0 to -O3 and g++ -O0 to
	// -O3, with and without -fno-strict-aliasing, while its positive control,
	// the textbook int-over-float pun, is folded by both compilers at -O2. So
	// the probe can see the effect and there is none here.
	//
	// TypeSanitizer is silent on it for the same reason, so a run cannot
	// confirm this and the probe is the evidence: .diag-tmp/tysan-control.
	//
	// It is still formally undefined - no CVec2 object lives at those bytes -
	// and the fix if that ever matters is to return CVec2( vCenter.x,
	// vCenter.y ) by value, which needs the ~675 call sites checked for ones
	// that hold or return the reference.
	//
	// So the diagnostic is suppressed here rather than the cast being changed,
	// and the suppression is kept to this one accessor so that
	// -Wstrict-aliasing=3 can stay on for the rest of the tree; see
	// cmake/warnings.cmake. MSVC is left out of the pragma the way
	// System/Basic.h and MapEditorLib/BuildDetailsWx.cpp leave it out: an
	// unrecognised pragma there is C4068 at warning level 1.
#if defined( __GNUC__ )
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
#endif
	const CVec2 &GetCenterPlain() const
	{
		return *( reinterpret_cast<const CVec2 *>( &vCenter ) );
	}
#if defined( __GNUC__ )
#pragma GCC diagnostic pop
#endif

	CCommonPathFinder *GetPathFinder() const
	{
		return pPathFinder;
	}

	//! информация о позиции юнита в AI тайлах
	const SVector GetCenterTile() const
	{
		return vTile;
	}

	//! последнйи тайл, на котором юнит ни кому не мешался
	const SVector GetLastKnownGoodTile() const
	{
		return vLastKnownGoodTile;
	}

	//! проверить, что юнит не будет выходить за пределы карты в новой позиции
	const bool IsValidCenter( const CVec3 &vCenter );
	//! изменить центр юнита, bNeedUpdate - показывает необходимость вызова UpdatePlacement
	virtual void SetCenter( const CVec3 &vCenter, const bool bNeedUpdate = true );

	//! проверить, что юнит не будет выходить за пределы карты в новом направлении
	const bool IsValidDirection( const uint16_t wDirection );

	//! проверить, что юнит не будет выходить за пределы карты в новом направлении (направление задается вектором)
	const bool IsValidDirection( const CVec2 &vDirection )
	{
		return IsValidDirection( GetDirectionByVector( vDirection ) );
	}

	//! получить направление движения юнита,
	const uint16_t GetDirection() const
	{
		return wDirection;
	}

	const float GetDir() const
	{
		return float( wFrontDirection ) / 65536.0f * FP_2PI;
	}

	//! куда смотрит перед юнита
	const uint16_t GetFrontDirection() const
	{
		return wFrontDirection;
	}

	//! получить напраление движения юнита в векторе
	const CVec2 GetDirectionVector() const
	{
		return GetVectorByDirection( GetDirection() );
	}

	//! получить, куда собирается ехать юнит (например на поворотах может несколько отличаться от направления движения)
	const CVec2 GetMoveDirection() const;

	//! куда смотрит перед юнита в векторе
	const CVec2 GetFrontDirectionVector() const
	{
		return GetVectorByDirection( GetFrontDirection() );
	}

	//! установить направление движения юнита
	virtual void SetDirection( const uint16_t wDirection, const bool bNeedUpdate = true );

	//! установить направление движения юнита вектором
	void SetDirectionVec( const CVec2 &vDirection )
	{
		SetDirection( GetDirectionByVector( vDirection ) );
	}

	//! повернуться в указанном направлении
	virtual const bool TurnToDirection( const uint16_t wDirection, const bool bCanBackward, const bool bCanForward );
	//! повернуться на указанную точку
	virtual const bool TurnToTarget( const CVec2 &vTarget );

	//! можно ли передом повернуться в указанном направлении
	virtual const bool CanTurnToFrontDir( const uint16_t wDirection ) const;
	//! можно ли повернуться в указанном направлении
	virtual const bool CanTurnTo( const uint16_t wDirection, const bool bCanRebuildPath = true );
	//! можно ли развернуться на 180 градусов
	bool CanMake180DegreesTurn( SRect rect ) const;

	//! проверить, можно ли развернуться в направлении vDir, fRectCoeff - коеффициент "растяжения" профайла юнита
	virtual const bool
	CheckTurn( const float fRectCoeff, const CVec2 &vDir, const bool bWithUnits, const bool bCanGoBackward ) const;

	//! установить скорость
	void SetSpeed( const float _fSpeed )
	{
		fSpeed = _fSpeed;
	}

	//! установить скорость, при помощи параметры eAdjust можно определить как именно менять скорость
	void SetSpeed( const EAdjustSpeedParam eAdjust, const float fValue );

	//! получить текущую скорость
	const float GetSpeed() const
	{
		return fSpeed;
	}

	//! задать желаемую скорость
	void SetDesiredSpeed( const float _fSpeed )
	{
		fDesiredSpeed = _fSpeed;
	}

	//! желаемая скорость
	const float GetDesiredSpeed() const
	{
		return fDesiredSpeed;
	}

	//! установить желаемую скорость равную максимальной
	void ResetDesiredSpeed()
	{
		fDesiredSpeed = GetMaxPossibleSpeed();
	}

	//! максимальная скорость движения в указанной точке. bAdjust - выровнять скорость с учетом желаемой
	const float GetMaxSpeedHere( const CVec2 &vPosition, const bool bAdjust ) const;

	//! максимальная скорость движения в точке, где находиться центр юнита. Результат выравнивается с учетом желаемой скорости
	const float GetMaxSpeedHere() const
	{
		return GetMaxSpeedHere( GetCenterPlain(), true );
	}

	//! юнит никуда не собирается ехать
	virtual const bool IsIdle() const
	{
		return bIdle;
	}

	//! юнит никуда не едет
	virtual const bool IsMoving() const
	{
		return /* GetSmoothPath()->IsUnitMoving() || */ GetSpeed() != 0.0f;
	}

	//! юнит поворацивается
	virtual const bool IsTurning() const
	{
		return bTurning;
	}

	//! юнит едет передом
	virtual const bool IsGoForward() const
	{
		return bGoForward;
	}

	//! установить направление движения юнита (передом или задом)
	void SetGoForward( const bool bGoForward );

	//! принудительно заставить юнит двигаться передом
	void ForceGoForward()
	{
		bGoForward = true;
	}

	//! получить "плоскость" движения юнита (вода/земля)
	virtual const EMovementPlane GetMovementPlane() const
	{
		return eMovementPlane;
	}

	//! получить наиболее вероятную "плоскость" движения юнита в заданном AI тайле (вода/земля)
	virtual const EMovementPlane GetProbablePlane( const SVector &vPos ) const;

	//! остановить юнит
	virtual void Stop();

	//! остановить поворот юнита
	virtual void StopTurning()
	{
		bTurning = false;
	}

	//! залокать тайлы под юнитом
	void LockTiles();
	//! залокать тайлы под юнитом (в том числе и под пехотой)
	void ForceLockTiles();
	//! разлокать тайлы под юнитом
	void UnlockTiles();
	void StaticLockTiles() const;

	//! блокирует ли юнит тайлы под собой
	const bool IsLockingTiles() const
	{
		return bLocking;
	}

	//! запретить залокивание тайлов (не работает для ForceLockTiles)
	void FixUnlocking()
	{
		bFixUnlocking = true;
	}

	//! разрешить залокивание тайлов (не работает для ForceLockTiles)
	void UnfixUnlocking()
	{
		bFixUnlocking = false;
	}

	//! может ли юнит локать тайлы
	virtual const bool CanLockTiles() const
	{
		return !bLocking;
	}

	//! проверить, будет ли указанный профайл (profile) стоять на залоканных тайлах
	const bool IsOnLockedTiles( const SUnitProfile &profile ) const;
	//! восстановить залоканость тайлов, вызывается после load'а
	void RestoreLock();

	//! первый сегмент перемещения юнита: разрешение коллизий
	virtual void FirstSegment( const NTimer::STime timeDiff );
	//! второй сегмент перемещения юнита: движение вдоль пути
	virtual void SecondSegment( const NTimer::STime timeDiff );

	//! промежуток времени, через который стоит вызвать второй сегмент для юнита
	virtual const NTimer::STime GetNextSecondPathSegmTime() const
	{
		return nextSecondPathSegmTime;
	}

	void CallUpdatePlacement();

	//! гладкий путь, полученный при создании юнита
	virtual ISmoothPath *GetDefaultPath() const
	{
		return pDefaultPath;
	}

	//! гладкий путь, по которому движется юнит в данный момент
	virtual ISmoothPath *GetSmoothPath() const
	{
		return pSmoothPath;
	}

	//! коллизия в которой участвует юнит
	virtual ICollision *GetCollision() const
	{
		return pCurrentCollision;
	}

	//! задать коллизию для юнита
	virtual void SetCollision( ICollision *pCollision, IPath *pPath );

	virtual void SetCollisionOld( ICollisionOld *pCollision, IPath *pPath ) {}

	const int GetStayTime() const
	{
		return stayTime;
	}

	void UpdateCollisionStayTime( const NTimer::STime time )
	{
		collStayTime = (std::max)( collStayTime, (std::min)( stayTime, time ) );
	}

	void SetLastPushUnit( CBasePathUnit *pUnit )
	{
		pLastPushUnit = pUnit;
	}

	CBasePathUnit *GetLastPushUnit() const
	{
		return pLastPushUnit;
	}

	CBasePathUnit *GetLastPusherUnit() const
	{
		return pLastPusherUnit;
	}

	void IncCollisionsCount()
	{
		++nCollisionsCount;
	}

	void ResetCollisionsCount()
	{
		nCollisionsCount = 0;
	}

	const int GetCollisionsCount()
	{
		return nCollisionsCount;
	}

	virtual void SetSmoothPath( ISmoothPath *_pSmoothPath )
	{
		pSmoothPath = _pSmoothPath;
	}

	virtual void RestoreSmoothPath();

	const bool IsPathFinished() const
	{
		return GetSmoothPath()->IsFinished();
	}

	//! эта функция ДОЛЖНА быть переопределена в классах - потомках
	virtual const int GetUniqueID() const = 0;

	//! различные статы юнита, по необходимости (т.е. скорее всего) переопределяются потомками
	virtual const float GetMaxPossibleSpeed() const = 0;
	virtual const EAIClasses GetAIPassabilityClass() const = 0;
	virtual const float GetTurnRadius() const = 0;
	virtual const float GetTurnSpeed() const = 0;
	virtual const SUnitProfile &GetUnitProfile() const = 0;
	virtual const SRect &GetUnitRect() const = 0;
	virtual const CVec2 &GetAABBHalfSize() const = 0;
	virtual const CVec2 GetCenterShift() const = 0;
	virtual const bool CanGoBackward() const = 0;
	virtual const bool CanTurnRound() const = 0;
	virtual const bool IsRound() const = 0;
	virtual const int GetBoundTileRadius() const = 0;
	virtual const float GetSmoothTurnThreshold() const = 0;
	virtual const float GetPassability() const = 0;
	virtual const bool CanGoToPoint( const CVec2 &point ) const = 0;

	virtual const bool CanMoveBetweenTiles( const SVector &fromTile, const SVector &toTile ) const
	{
		return true;
	}

	virtual const bool CanTurnInstant() const
	{
		return false;
	}

	virtual const bool CanChangeSpeedInstand() const
	{
		return false;
	}

	virtual const bool ShouldScatter() const
	{
		return false;
	}

	virtual const bool IsInfantry() const
	{
		return false;
	}

	virtual const bool IsAviation() const
	{
		return false;
	}

	//! может ли юнит двигаться
	virtual const bool CanMove() const
	{
		return true;
	}

	//! может ли юнит двигаться если ОЧЕНЬ надо
	virtual const bool CanMoveCritical() const
	{
		return true;
	}

	//! может ли юнит поворачиваться
	virtual const bool CanRotate() const
	{
		return true;
	}

	//! юнит задавлен другим юнитом (pTramplerUnit - юнит, который задавил this)
	virtual void UnitTrampled( const CBasePathUnit *pTramplerUnit ) = 0;

	//! юнит может быть задавлен другим юнитом (pTramplerUnit - тот кто собирается давить this)
	//! что-то вроде this - пехота и враг для pTramplerUnit
	virtual const bool CanUnitTrampled( const CBasePathUnit *pTramplerUnit ) const = 0;

	virtual const bool IsDangerousDirExist() const = 0;
	virtual const uint16_t GetDangerousDir() const = 0;

	//! с кем может коллизиться юнит
	virtual const ECollidingType GetCollidingType( CBasePathUnit *pUnit ) const
	{
		return ECT_ALL;
	}

	//! провести итерацию по юнитам CUnitsIter< 0, 0 >, для каждого юнита будет вызвана функция iterFunc,
	//! итерирование продолжается до тех пор пока есть юниты и пока iterFunc возвращает true. Возвращаемое
	//! значение равно последнему значение iterFunc, сам юнит (this) никогда не пройдет через итератор
	virtual const bool IterateUnits( const CVec2 &vCenter,
	                                 const float fRadius,
	                                 const bool bOnlyMech,
	                                 const SIterateUnitsCallback &callback ) const = 0;

	virtual void TurnToDirectionContinuesly( const uint16_t _wDirection );

	//! послать юнит вдоль пути, возвращает true, если юнит поехал
	virtual const bool SendAlongPath( IPath *pPath );
	//! послать юнит вдоль пути, возвращает true, если юнит поехал
	virtual const bool SendAlongPath( IStaticPath *pStaticPath, const CVec2 &vShift, const bool bSmoothTurn );
	//! послать юнит вдоль пути, возвращает true, если юнит поехал
	virtual void SendAlongSmoothPath( ISmoothPath *pPath );

	virtual IStaticPath *
	CreateBigStaticPath( const CVec2 &vStartPoint, const CVec2 &vFinishPoint, IPointChecking *pChecking );

	virtual const NTimer::STime GetCollStayTime()
	{
		return collStayTime;
	}

	virtual void ResetCollStayTime()
	{
		collStayTime = 0;
	}

	virtual void NotifyAboutClosestThreat( const CBasePathUnit *pUnit, const float fDistance );
	virtual const bool IsStaticUnit() const = 0;
};

//! CBasePathUnit не является потомком CObjectBase, поэтому для его сериализации нельзя использовать operator&, необходимо
//! пользоваться SerializeBasePathUnit( ... )
COMMON_RTS_AI_EXPORT void SerializeBasePathUnit( IBinSaver &saver, const int nChunkID, CBasePathUnit **pUnit );
