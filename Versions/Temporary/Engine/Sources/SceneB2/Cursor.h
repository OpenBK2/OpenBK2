#pragma once

#include "SceneB2_export.h"

#include <cstdint>

struct ICursor : public CObjectBase
{
	enum
	{
		tidTypeID = 0x3014EC00
	};

	virtual bool Init() = 0;
	// cursor mode
	virtual void RegisterMode( const int nMode, const std::string &szFileName ) = 0;
	virtual bool SetMode( const int nMode ) = 0;
	virtual void OnSetCursor() = 0;
	// advance an animated cursor to whatever frame the clock says. Call once a
	// frame; does nothing on Windows, which animates its own cursors
	virtual void Step() = 0;
	// show/hide cursor
	virtual void Show( const bool bShow ) = 0;
	// set movement bounds
	virtual void SetBounds( const int x1, const int y1, const int x2, const int y2 ) = 0;
	// acquire control over cursor
	virtual void Acquire( const bool bAcquire ) = 0;
	// direct set cursor position
	virtual void SetPos( const int nX, const int nY ) = 0;
	// get current (!) cursor position
	virtual const CVec2 GetPos() const = 0;

	virtual void CanShow( const bool bCanShow ) = 0;

	// A replay pointer is drawn by the scene and never generates input.
	virtual void SetReplayCursorColor( uint32_t nColor ) {}

	virtual void SetReplayCursor( int nMode, const CVec2 &vPos ) {}

	virtual void HideReplayCursor() {}

	virtual void VisitReplayCursor( struct IUIVisitor *pVisitor ) {}

	// The mode last given to SetMode, so a replay can record the cursor's shape.
	// Not pure, so a stand-in cursor in a test need not know about it.
	virtual int GetMode() const
	{
		return 0;
	}
};

SCENEB2_EXPORT ICursor *CreateCursor();

inline ICursor *Cursor()
{
	return Singleton<ICursor>();
}
