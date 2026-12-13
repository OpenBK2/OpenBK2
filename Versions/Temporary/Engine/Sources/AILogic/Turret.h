#pragma once
/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
#include "AIUnit.h"
#include "Building.h"
#include "LinkObject.h"

#include "AILogic_export.h"

#include <cstdint>

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//class CAIUnit;
class CBasicGun;

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
class CTurret : public CLinkObject
{
	struct SRotating
	{
		// скорость вращения в горизонтальной плоскости
		// Defaults cover construction before Init/load; explicit constructor values still take precedence.
		float wRotationSpeed = {};
		// угол относ. юнита в момент начала поворота, желательный угол
		SAIAngle wCurAngle, wFinalAngle;
		// в какую сторону поворачивается - + или -
		signed char sign = {};

		// время, когда начался и закончится процесс поворачивания
		NTimer::STime startTime = {}, endTime = {};

		// поворот закончен
		bool bFinished = {};

		// Finished turrets are serialized before their first turn, too.
		SRotating()
			: wRotationSpeed( 0 )
			, wCurAngle( 0 )
			, wFinalAngle( 0 )
			, sign( 0 )
			, startTime( 0 )
			, endTime( 0 )
			, bFinished( true )
		{
		}
	};

	ZDATA_( CLinkObject )
	// горизонтальная наводка
	SRotating hor;
	// вертикальная наводка
	SRotating ver;

	// можно ли вернуть башню к default углу поворота
	bool bCanReturn = {};

	// наводится ли по вертикали
	bool bVerAiming = {};

	CPtr<CAIUnit> pTracedUnit;
	CPtr<CBasicGun> pLockingGun;

	SAIAngle wDefaultHorAngle;
	bool bReturnToNULLVerAngle = {};

public:
	ZEND int operator&( IBinSaver &f ) override;

private:
	static void SerializeRotation( IBinSaver &saver, const int nChunk, SRotating &rotation );
	//
	uint16_t GetCurAngle( const SRotating &rotateInfo ) const;
	void SetTurnParameters( SRotating *pRotateInfo, const uint16_t wAngle, const bool bInstantly );
	uint16_t ConstraintAngle( const uint16_t wDesAngle, const uint16_t wTurnConstraint ) const;

protected:
	virtual void CheckAlive() = 0;

	// A continuous interval in the game's wrapping 16-bit direction units.
	struct SHorizontalArc
	{
		uint16_t wStart;
		uint16_t wSpan;
	};

	virtual SHorizontalArc GetHorizontalArc() const
	{
		return { 0, 0 };
	}

	virtual bool CanReturnToDefault() const
	{
		return true;
	}

	virtual const bool IsBackGunsDirection() const
	{
		return false;
	}

	virtual const CVec2 &GetPlatformOffset() const
	{
		return VNULL2;
	}

public:
	CTurret() {}

	CTurret( const uint16_t wHorRotationSpeed, const uint16_t wVerRotationSpeed, bool bReturnToNULLVerAngle );

	const float GetHorRotationSpeed() const
	{
		return hor.wRotationSpeed;
	}

	bool CanTurnHorizontally() const
	{
		return GetRotateTurretState() && GetHorRotationSpeed() > 0 && GetHorizontalArc().wSpan > 0;
	}

	uint16_t GetRelativeBearing( uint16_t wDirection );
	bool TurnWithinLimits( uint16_t wAngle );

	const float GetVerRotationSpeed() const
	{
		return ver.wRotationSpeed;
	}

	virtual void Turn( const uint16_t wHorAngle, const uint16_t wVerAngle, const bool bInstantly = false );
	// возвращает - был произведён поворот, или turret уже в нужном положении
	AILOGIC_EXPORT virtual bool TurnHor( const uint16_t wHorAngle, const bool bInstantly = false );
	// возвращает - был произведён поворот, или turret уже в нужном положении
	virtual bool TurnVer( const uint16_t wVerAngle, const bool bInstantly = false );

	void StopTurning();
	void StopHorTurning();
	void StopVerTurning();

	// закончен ли поворот
	bool IsFinished() const
	{
		return hor.bFinished && ver.bFinished;
	}

	bool IsHorFinished() const
	{
		return hor.bFinished;
	}

	bool IsVerFinished() const
	{
		return ver.bFinished;
	}

	// можно вернуть пушку к нулевому углу поворота
	AILOGIC_EXPORT void SetCanReturn();

	uint16_t GetHorCurAngle() const
	{
		return GetCurAngle( hor );
	}

	uint16_t GetVerCurAngle() const
	{
		return GetCurAngle( ver );
	}

	uint16_t GetHorFinalAngle() const
	{
		return hor.wFinalAngle;
	}

	uint16_t GetVerFinalAngle() const
	{
		return ver.wFinalAngle;
	}

	const NTimer::STime &GetHorEndTime() const
	{
		return hor.endTime;
	}

	const NTimer::STime &GetVerEndTime() const
	{
		return ver.endTime;
	}

	const NTimer::STime GetEndTurnTime() const
	{
		return (std::max)( GetHorEndTime(), GetVerEndTime() );
	}

	AILOGIC_EXPORT void Segment();

	// сопровождать пушкой врага
	void TraceAim( class CAIUnit *pUnit, class CBasicGun *pGun );

	class CAIUnit *GetTracedUnit()
	{
		return pTracedUnit;
	}

	void StopTracing();

	const float GetHorRotateSpeed() const
	{
		return hor.wRotationSpeed;
	}

	const float GetVerRotateSpeed() const
	{
		return ver.wRotationSpeed;
	}

	bool DoesRotateVert() const
	{
		return ver.wRotationSpeed != 0;
	}

	virtual CVec2 GetOwnerCenter() = 0;
	virtual uint16_t GetOwnerFrontDir() = 0;
	virtual float GetOwnerZ() = 0;
	virtual const int GetOwnerParty() const = 0;

	virtual uint16_t GetHorTurnConstraint() const = 0;
	virtual void SetHorTurnConstraint( const uint16_t wLimit ) = 0;
	virtual void ResetHorTurnConstraint() = 0;
	virtual uint16_t GetVerTurnConstraint() const = 0;

	void GetHorTurretTurnInfo( struct SAINotifyTurretTurn *pTurretTurn ) override = 0;
	void GetVerTurretTurnInfo( struct SAINotifyTurretTurn *pTurretTurn ) override = 0;

	// залокать turret gun-ом ( если уже была залокана, то старый lock исчезает )
	void Lock( const class CBasicGun *pGun );
	// unlock turret ( если залокана другим gun-ом, то ничего не делается )
	void Unlock( const class CBasicGun *pGun );
	// залокана ли каким-либо gun-ом, не равным pGun
	bool IsLocked( const class CBasicGun *pGun );

	void SetDefaultHorAngle( const uint16_t wHorAngle )
	{
		wDefaultHorAngle = wHorAngle;
	}

	const uint16_t GetDefaultHorAngle() const
	{
		return wDefaultHorAngle;
	}

	virtual bool IsOwnerOperable() const = 0;

	const bool IsVisible( const uint8_t cParty ) const override
	{
		return true;
	}

	void GetTilesForVisibility( CTilesSet *pTiles ) const override
	{
		pTiles->clear();
	}

	bool ShouldSuspendAction( const EActionNotify &eAction ) const override
	{
		return false;
	}

	// можно/нельзя вращать
	virtual void SetRotateTurretState( bool bCanRotate ) {}

	virtual bool GetRotateTurretState() const
	{
		return true;
	}
};

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
class CUnitTurret : public CTurret
{
	OBJECT_BASIC_METHODS( CUnitTurret );

	ZDATA_( CTurret )
	CPtr<CAIUnit> pOwner;
	//	int nModelPart;
	int nPlatform = {};
	//	uint32_t nGunCarriageParts;
	SAIAngle wHorConstraint;
	SAIAngle wVerConstraint;
	SAIAngle wOldHorConstraint;

	bool bCanRotateTurret = {};
	bool bBuckGunsDirection = {};

public:
	ZEND int operator&( IBinSaver &f ) override
	{
		f.Add( 1, (CTurret *)this );
		f.Add( 2, &pOwner );
		f.Add( 3, &nPlatform );
		f.Add( 4, &wHorConstraint );
		f.Add( 5, &wVerConstraint );
		f.Add( 6, &wOldHorConstraint );
		f.Add( 7, &bCanRotateTurret );
		f.Add( 8, &bBuckGunsDirection );
		return 0;
	}

private:
	void CheckAlive() override
	{
		SetAlive( pOwner && pOwner->IsAlive() );
	}

protected:
	bool CanReturnToDefault() const override;
	SHorizontalArc GetHorizontalArc() const override;

	const bool IsBackGunsDirection() const override
	{
		return bBuckGunsDirection;
	}

public:
	CUnitTurret() {}

	AILOGIC_EXPORT CUnitTurret( class CAIUnit *pOwner,
	                            const int nPlatform,
	                            const uint16_t wHorRotationSpeed,
	                            const uint16_t wVerRotationSpeed,
	                            const uint16_t wHorConstraint,
	                            const uint16_t wVerConstraint,
	                            const bool bBuckGunsDirection );

	// возвращает - был произведён поворот, или turret уже в нужном положении
	bool TurnHor( const uint16_t wHorAngle, const bool bInstantly = false ) override;
	// возвращает - был произведён поворот, или turret уже в нужном положении
	bool TurnVer( const uint16_t wVerAngle, const bool bInstantly = false ) override;

	void GetHorTurretTurnInfo( struct SAINotifyTurretTurn *pTurretTurn ) override;
	void GetVerTurretTurnInfo( struct SAINotifyTurretTurn *pTurretTurn ) override;

	CVec2 GetOwnerCenter() override;
	uint16_t GetOwnerFrontDir() override;
	float GetOwnerZ() override;
	const int GetOwnerParty() const override;

	uint16_t GetHorTurnConstraint() const override;

	uint16_t GetVerTurnConstraint() const override
	{
		return wVerConstraint;
	}

	void SetHorTurnConstraint( const uint16_t wLimit ) override
	{
		wHorConstraint = wLimit;
	}

	void ResetHorTurnConstraint() override
	{
		wHorConstraint = wOldHorConstraint;
	}

	bool IsOwnerOperable() const override;

	void SetRotateTurretState( bool bCanRotate ) override
	{
		bCanRotateTurret = bCanRotate;
	}

	bool GetRotateTurretState() const override
	{
		return bCanRotateTurret;
	}
};

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
class CMountedTurret : public CTurret
{
	OBJECT_BASIC_METHODS( CMountedTurret );

	ZDATA_( CTurret )
	CPtr<CBuilding> pBuilding;
	CVec2 center;
	SAIAngle dir;
	SAIAngle wHorTurnConstraint;
	SAIAngle wVerTurnConstraint;
	SAIAngle wOldHorConstraint;

public:
	ZEND int operator&( IBinSaver &f ) override
	{
		f.Add( 1, (CTurret *)this );
		f.Add( 2, &pBuilding );
		f.Add( 3, &center );
		f.Add( 4, &dir );
		f.Add( 5, &wHorTurnConstraint );
		f.Add( 6, &wVerTurnConstraint );
		f.Add( 7, &wOldHorConstraint );
		return 0;
	}

private:
	void CheckAlive() override
	{
		SetAlive( IsValidObj( pBuilding ) );
	}

public:
	CMountedTurret() {}

	CMountedTurret( CBuilding *_pBuilding, const int _nSlot );

	void GetHorTurretTurnInfo( struct SAINotifyTurretTurn *pTurretTurn ) override {}

	void GetVerTurretTurnInfo( struct SAINotifyTurretTurn *pTurretTurn ) override {}

	CVec2 GetOwnerCenter() override
	{
		return center;
	}

	uint16_t GetOwnerFrontDir() override
	{
		return dir;
	}

	float GetOwnerZ() override
	{
		return 0;
	}

	const int GetOwnerParty() const override;

	uint16_t GetHorTurnConstraint() const override;
	uint16_t GetVerTurnConstraint() const override;

	void SetHorTurnConstraint( const uint16_t wLimit ) override
	{
		wHorTurnConstraint = wLimit;
	}

	void ResetHorTurnConstraint() override
	{
		wHorTurnConstraint = wOldHorConstraint;
	}

	bool IsOwnerOperable() const override
	{
		return true;
	}
};

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
