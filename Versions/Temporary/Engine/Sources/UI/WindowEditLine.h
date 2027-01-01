// WindowEditLine.h: interface for the CWindowEditLine class.
//

#pragma once

#include "UIComponents.h"
#include "Window.h"

#include <string>
#include <string_view>
#include <vector>

// for edit text. keep focus if being clicked upon
class CWindowEditLine : public CWindow, public IEditLine
{
	OBJECT_BASIC_METHODS( CWindowEditLine )

	CUIMORegConttainer impotantMsgs;

	CObj<IML> pGfxText; // text to display
	// Cursor and selection indices refer to the full string. Only the draw
	// origin scrolls, in the same screen pixels as the glyph advances.
	std::vector<float> cursorEdges;
	float fScrollX = 0;
	int timeSegment;
	int nCursorPos;
	bool bShowCursor;
	int nBeginSel;
	int nEndSel;
	int m_nBeginDragSel;
	std::wstring wszFullText;
	bool bRegistered; // message sink registered
	bool bMouseButton1Down;

	CDBPtr<NDb::SWindowEditLineShared> pShared;
	CPtr<NDb::SWindowEditLine> pInstance;

	CPtr<IFocusNotify> pFocusNotify;

	int GetSelection( float fX ) const;
	bool DeleteSelection();
	bool IsValidSymbol( wchar_t chr ) const;
	void InsertText( std::wstring_view text );
	void FinishEdit();
	void EnsureCursorVisible();
	CTRect<float> GetEditRect() const;
	void UpdateLayout();
	bool CopySelectionToClipboard();
	void UpdateFocus();

protected:
	NDb::SWindow *GetInstance() override
	{
		return pInstance;
	}

public:
	CWindowEditLine();

	int operator&( IBinSaver &saver ) override;

	//{ CWindow
	void SetFocus( const bool bFocus ) override;

	//}
	void SetFocusNotify( IFocusNotify *_pNotify )
	{
		pFocusNotify = _pNotify;
	}

	void Init() override;
	void InitByDesc( const struct NDb::SUIDesc *pDesc ) override;
	void AfterLoad() override;

	// IWindow
	void Visit( struct IUIVisitor *pVisitor ) override;
	void Segment( const int timeDiff ) override;

	bool OnMouseMove( const CVec2 &_vPos, const int nButton ) override;
	bool OnButtonDown( const CVec2 &_vPos, const int nButton ) override;
	bool OnButtonUp( const CVec2 &_vPos, const int nButton ) override;

	void Reposition( const CTRect<float> &rcParent ) override;
	using CWindow::SetPlacement;
	void SetPlacement( float x, float y, float sizeX, float sizeY, uint32_t flags ) override;

	// IEditLine
	void SetCursor( const int nPos ) override;
	void SetSelection( const int nBegin, const int nEnd ) override;
	void SetText( const wchar_t *pszText ) override;

	const wchar_t *GetText() const override
	{
		return wszFullText.c_str();
	}

	void RegisterObservers() override;

	bool ProcessEvent( const struct SGameMessage &msg ) override;

	//begin message sinks
	bool OnReturn();
	void OnTab( const struct SGameMessage &msg );
	void OnBack( const struct SGameMessage &msg );
	void OnDelete( const struct SGameMessage &msg );
	void OnLeft( const struct SGameMessage &msg );
	void OnCtrlLeft( const struct SGameMessage &msg );
	void OnRight( const struct SGameMessage &msg );
	void OnCtrlRight( const struct SGameMessage &msg );
	void OnHome( const struct SGameMessage &msg );
	void OnEnd( const struct SGameMessage &msg );
	bool OnEscape();
	bool OnChar( const SGameMessage &msg );
	bool OnKey( const SGameMessage &msg );

	void OnPaste( const struct SGameMessage &msg );
	void OnCopy( const struct SGameMessage &msg );
	void OnCut( const struct SGameMessage &msg );
	void OnSelectAll( const struct SGameMessage &msg );
	//end message sinks
};
