#pragma once
#include "Window.h"

class CWindowTooltip : public CWindow, public ITooltip
{
	OBJECT_BASIC_METHODS( CWindowTooltip )

	ZDATA_( CWindow )
	CDBPtr<NDb::SWindowTooltipShared> pShared;
	ZSKIP     //bool bEffectRunning;
			ZSKIP //bool bAppeared;
					CPtr<NDb::SWindowTooltip>
							pInstance;
	bool bInitializedByText;
	int nMaxXPos;
	int nDesiredYPos;
	std::wstring wszText;
	bool bDrawAbove3D = false;

	ZEND int operator&( IBinSaver &f ) override
	{
		f.Add( 1, (CWindow *)this );
		f.Add( 2, &pShared );
		f.Add( 5, &pInstance );
		f.Add( 6, &bInitializedByText );
		f.Add( 7, &nMaxXPos );
		f.Add( 8, &nDesiredYPos );
		f.Add( 9, &wszText );
		f.Add( 10, &bDrawAbove3D );
		return 0;
	}

protected:
	NDb::SWindow *GetInstance() override
	{
		return pInstance;
	}

public:
	CWindowTooltip()
		: bInitializedByText( false )
	{
	}

	// {CRAP: for compatibility with H5 ugly tooltips
	CWindowTooltip( const std::wstring &_wszText )
		: wszText( _wszText )
		, bInitializedByText( true )
	{
	}

	// CRAP}

	// return position on screen
	void InitTooltip( const CVec2 &vPos,
	                  const CTRect<float> &wndRect,
	                  const std::wstring &szText,
	                  IScreen *pScreen,
	                  const int nTooltipWidth,
	                  const float fHorisontalToVerticalRatio,
	                  int nIDForMLHandler ) override;
	void AdjustPosByMousePos( const CVec2 &vMousePos );

	void SetDrawAbove3D()
	{
		bDrawAbove3D = true;
	}

	void InitByDesc( const struct NDb::SUIDesc *pDesc ) override;
	void Visit( struct IUIVisitor *pVisitor ) override;

	const std::wstring &GetText() const
	{
		return wszText;
	}
};
