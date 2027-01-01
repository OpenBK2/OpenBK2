// WindowEditLine.cpp: implementation of the CWindowEditLine class.
//

#include "stdafx.h"

#include "port/unicode.h"
#include "port/virtualkey.h"
#include "System/WinFrame.h"

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <list>

#include <boost/predef.h>

#if !BOOST_OS_WINDOWS
#include <SDL3/SDL.h>
#endif
#include "3Dmotor/RectLayout.h"
#include "InterfaceConsts.h"
#include "UIML.h"
#include "UIScreen.h"
#include "UIVisitor.h"
#include "WindowEditLine.h"

REGISTER_SAVELOAD_CLASS( UI, 0x11075B83, CWindowEditLine )

namespace
{
constexpr float CURSOR_WIDTH = 2.0f;
}

CWindowEditLine::CWindowEditLine()
	: timeSegment( 0 )
	, nCursorPos( 0 )
	, bShowCursor( 1 )
	, nBeginSel( -1 )
	, nEndSel( -1 )
	, m_nBeginDragSel( -1 )
	, bRegistered( false )
	, bMouseButton1Down( false )
{
	impotantMsgs.AddObserver( "editline_wordleft", &CWindowEditLine::OnCtrlLeft );
	impotantMsgs.AddObserver( "editline_wordright", &CWindowEditLine::OnCtrlRight );

	impotantMsgs.AddObserver( "editline_paste", &CWindowEditLine::OnPaste );
	impotantMsgs.AddObserver( "editline_copy", &CWindowEditLine::OnCopy );
	impotantMsgs.AddObserver( "editline_cut", &CWindowEditLine::OnCut );
	impotantMsgs.AddObserver( "editline_select_all", &CWindowEditLine::OnSelectAll );

	AddObserver( "win_char", &CWindowEditLine::OnChar );
	AddObserver( "win_key", &CWindowEditLine::OnKey );
}

void CWindowEditLine::RegisterObservers()
{
	CWindow::RegisterObservers();
	UpdateFocus();
}

void CWindowEditLine::UpdateFocus()
{
	SetFocus( IsFocused() );
}

bool CWindowEditLine::OnMouseMove( const CVec2 &_vPos, const int nButton )
{
	if ( CWindow::OnMouseMove( _vPos, nButton ) )
	{
		return true;
	}

	if ( bMouseButton1Down ) // selection is in progress
	{
		nCursorPos = GetSelection( _vPos.x );
		nBeginSel = (std::min)( nCursorPos, m_nBeginDragSel );
		nEndSel = (std::max)( nCursorPos, m_nBeginDragSel );
		EnsureCursorVisible();
		return true;
	}
	return false;
}

bool CWindowEditLine::OnButtonUp( const CVec2 &_vPos, const int nButton )
{
	if ( nButton & MSTATE_BUTTON1 )
	{
		bMouseButton1Down = false;
	}
	return CWindow::OnButtonUp( _vPos, nButton );
}

bool CWindowEditLine::OnButtonDown( const CVec2 &_vPos, const int nButton )
{
	if ( CWindow::OnButtonDown( _vPos, nButton ) )
	{
		return true;
	}

	if ( nButton & MSTATE_BUTTON1 )
	{
		if ( IsInside( _vPos ) )
		{
			if ( IsFocused() )
			{
				bMouseButton1Down = true;
				nCursorPos = GetSelection( _vPos.x );
				m_nBeginDragSel = nBeginSel = nEndSel = nCursorPos;
				EnsureCursorVisible();
			}
			SetFocus( true );
			return true;
		}
		else
		{
			SetFocus( false );
		}
	}
	return false;
}

void CWindowEditLine::SetFocus( const bool bFocus )
{
	bool bNotify = false;
	if ( bFocus != IsFocused() )
	{
		bNotify = true;
	}

	if ( bFocus && !IsFocused() && !bMouseButton1Down )
	{
		nBeginSel = 0;
		nEndSel = wszFullText.size();
	}

	CWindow::SetFocus( bFocus );

	if ( bNotify )
	{
		if ( pFocusNotify )
		{
			pFocusNotify->OnFocus( bFocus );
		}
		if ( !bFocus )
		{
			RunAnimationAndCommands( pInstance->sequienceOnFocusLost, "", false, false );
		}
	}

	if ( bFocus )
	{
		GetScreen()->RegisterToSegment( this, true );
	}
	else
	{
		bMouseButton1Down = false;
		m_nBeginDragSel = nBeginSel = nEndSel = -1;

		GetScreen()->RegisterToSegment( this, false );
	}
}

int CWindowEditLine::GetSelection( float fX ) const
{
	CTPoint<float> point( fX, 0 );
	VirtualToScreen( &point );
	const float fTextX = point.x - GetEditRect().left + fScrollX;
	for ( int i = 1; i < cursorEdges.size(); ++i )
	{
		if ( fTextX < ( cursorEdges[i - 1] + cursorEdges[i] ) * 0.5f )
		{
			return i - 1;
		}
	}
	return wszFullText.size();
}

void CWindowEditLine::SetCursor( const int nPos )
{
	const int nLength = wszFullText.size();
	nCursorPos = nPos < 0 ? nLength : (std::min)( nPos, nLength );
	EnsureCursorVisible();
}

bool CWindowEditLine::DeleteSelection()
{
	if ( nBeginSel < 0 || nBeginSel == nEndSel )
	{
		return false;
	}
	wszFullText.erase( nBeginSel, nEndSel - nBeginSel );
	nCursorPos = nBeginSel;
	nBeginSel = nEndSel = -1;
	return true;
}

bool CWindowEditLine::IsValidSymbol( const wchar_t chr ) const
{
	// Apply the same single-line and markup rules to typing and paste.
	if ( chr < 32 || ( chr >= 0x7f && chr <= 0x9f ) || chr == 0x2028 || chr == 0x2029 || chr == L'<' || chr == L'>' )
	{
		return false;
	}

	switch ( pInstance->eTextEntryType )
	{
		case NDb::ETET_GAME_SPY:
		{
			//проверим, что символ удовлетворяет требованиям GameSpy NickName
			static const std::wstring szValidSymbols =
					L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789[]\\`_^{|}-";
			static const int nValidLen = szValidSymbols.size();
			for ( int i = 0; i < nValidLen; i++ )
			{
				if ( chr == szValidSymbols[i] )
				{
					return true;
				}
			}
			return false;
		}
		break;
		case NDb::ETET_FILENAME:
		{
			//проверим, что символ удовлетворяет требованиям FileName symbols
			static const std::wstring szValidSymbols =
					L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789[]`_^{}-!@#$%^&()+=~";
			static const int nValidLen = szValidSymbols.size();
			for ( int i = 0; i < nValidLen; i++ )
			{
				if ( chr == szValidSymbols[i] )
				{
					return true;
				}
			}
			return false;
		}
		break;
		case NDb::ETET_NUMERIC:
		{
			static const std::wstring szValidSymbols = L"0123456789";
			static const int nValidLen = szValidSymbols.size();
			for ( int i = 0; i < nValidLen; i++ )
			{
				if ( chr == szValidSymbols[i] )
				{
					return true;
				}
			}
			return false;
		}
		break;
		case NDb::ETET_LOCAL_PLAYERNAME:
		{
			static const std::wstring szInValidSymbolsFull = L"&'\"<>";
			static const int nInValidLen = szInValidSymbolsFull.size();
			for ( int i = 0; i < nInValidLen; i++ )
			{
				if ( chr == szInValidSymbolsFull[i] )
				{
					return false;
				}
			}
		}
		break;
		case NDb::ETET_ALL:
			break;
		default:
			NI_ASSERT( false, fmt::format( "wrong edit line type {}", int( pInstance->eTextEntryType ) ) );
			return false;
	}
	return true;
}

bool CWindowEditLine::OnReturn()
{
	if ( !IsFocused() )
	{
		return false;
	}

	return RunAnimationAndCommands( pInstance->sequienceOnReturn, pInstance->szOnReturn, false, false );
}

namespace
{
//! The clipboard's text, or false when there is none to take.
bool GetClipboardText( std::wstring *pRes )
{
#if BOOST_OS_WINDOWS
	if ( !OpenClipboard( NWinFrame::GetWnd() ) )
	{
		return false;
	}

	// Windows supplies UTF-16, including when it converts legacy text formats.
	const HANDLE hText = GetClipboardData( CF_UNICODETEXT );
	const auto *pText = hText ? static_cast<const wchar_t *>( GlobalLock( hText ) ) : nullptr;
	bool bRead = false;
	if ( pText )
	{
		const wchar_t *pEnd = std::wmemchr( pText, 0, GlobalSize( hText ) / sizeof( wchar_t ) );
		if ( pEnd )
		{
			pRes->assign( pText, pEnd );
			bRead = true;
		}
		GlobalUnlock( hText );
	}
	CloseClipboard();
	return bRead;
#else
	// SDL supplies UTF-8. Use the same locale-independent conversion as the
	// rest of the engine, including for non-BMP characters.
	char *pszText = SDL_GetClipboardText();
	if ( !pszText )
	{
		return false;
	}
	*pRes = UTF8ToWide( pszText );
	SDL_free( pszText );
	return !pRes->empty();
#endif
}

bool SetClipboardText( const std::wstring &wszText )
{
#if BOOST_OS_WINDOWS
	const size_t nBytes = ( wszText.size() + 1 ) * sizeof( wchar_t );
	const HGLOBAL hText = GlobalAlloc( GMEM_MOVEABLE, nBytes );
	void *pText = hText ? GlobalLock( hText ) : nullptr;
	if ( !pText )
	{
		GlobalFree( hText );
		return false;
	}
	std::memcpy( pText, wszText.c_str(), nBytes );
	GlobalUnlock( hText );

	// EmptyClipboard needs an owner. Windows takes the handle only on success.
	bool bCopied = false;
	const HWND hOwner = NWinFrame::GetWnd();
	if ( hOwner && OpenClipboard( hOwner ) )
	{
		bCopied = EmptyClipboard() && SetClipboardData( CF_UNICODETEXT, hText );
		CloseClipboard();
	}
	if ( !bCopied )
	{
		GlobalFree( hText );
	}
	return bCopied;
#else
	const std::string szUtf8 = WideToUTF8( wszText );
	return !szUtf8.empty() && SDL_SetClipboardText( szUtf8.c_str() );
#endif
}
} // namespace

void CWindowEditLine::OnPaste( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	std::wstring szInserted;
	if ( GetClipboardText( &szInserted ) )
	{
		InsertText( szInserted );
	}
}

void CWindowEditLine::OnCopy( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	CopySelectionToClipboard();
}

void CWindowEditLine::OnCut( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	if ( CopySelectionToClipboard() && DeleteSelection() )
	{
		FinishEdit();
	}
}

void CWindowEditLine::OnSelectAll( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	nBeginSel = 0;
	nEndSel = wszFullText.size();
}

bool CWindowEditLine::CopySelectionToClipboard()
{
	if ( pInstance->bPassword || nBeginSel < 0 || nBeginSel == nEndSel )
	{
		return false;
	}
	return SetClipboardText( wszFullText.substr( nBeginSel, nEndSel - nBeginSel ) );
}

void CWindowEditLine::OnTab( const struct SGameMessage &msg )
{
	if ( IsFocused() )
	{
		InsertText( L"    " );
	}
}

void CWindowEditLine::OnBack( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}
	if ( !DeleteSelection() )
	{
		if ( nCursorPos == 0 )
		{
			return;
		}
		--nCursorPos;
		wszFullText.erase( nCursorPos, 1 );
	}
	FinishEdit();
}

void CWindowEditLine::OnDelete( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}
	if ( !DeleteSelection() )
	{
		if ( nCursorPos >= wszFullText.size() )
		{
			return;
		}
		wszFullText.erase( nCursorPos, 1 );
	}
	FinishEdit();
}

void CWindowEditLine::OnLeft( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	nBeginSel = nEndSel = -1;
	if ( nCursorPos == 0 )
	{
		return;
	}
	//на одну позицию влево
	nCursorPos--;
	EnsureCursorVisible();
}

void CWindowEditLine::OnCtrlLeft( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	nBeginSel = nEndSel = -1;
	if ( nCursorPos == 0 )
	{
		return;
	}

	//Если нажата crtl и стрелка влево, то сдвигаемся влево на одно слово
	while ( nCursorPos > 0 && std::iswspace( wszFullText[nCursorPos - 1] ) )
	{
		nCursorPos--;
	}
	if ( nCursorPos > 0 )
	{
		if ( std::iswalpha( wszFullText[nCursorPos - 1] ) )
		{
			while ( nCursorPos > 0 && std::iswalpha( wszFullText[nCursorPos - 1] ) )
			{
				nCursorPos--;
			}
		}
		else
		{
			while ( nCursorPos > 0 && !std::iswalpha( wszFullText[nCursorPos - 1] ) )
			{
				nCursorPos--;
			}
		}
	}
	EnsureCursorVisible();
}

void CWindowEditLine::OnRight( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	nBeginSel = nEndSel = -1;
	if ( nCursorPos == wszFullText.size() )
	{
		return;
	}
	//на одну позицию вправо
	nCursorPos++;
	EnsureCursorVisible();
}

void CWindowEditLine::OnCtrlRight( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	//Если нажата crtl и стрелка вправо, то сдвигаемся вправо на одно слово
	nBeginSel = nEndSel = -1;
	if ( nCursorPos < wszFullText.size() )
	{
		if ( std::iswalpha( wszFullText[nCursorPos] ) )
		{
			while ( nCursorPos < wszFullText.size() && std::iswalpha( wszFullText[nCursorPos] ) )
			{
				nCursorPos++;
			}
		}
		else
		{
			while ( nCursorPos < wszFullText.size() && !std::iswalpha( wszFullText[nCursorPos] ) )
			{
				nCursorPos++;
			}
		}
	}

	while ( nCursorPos < wszFullText.size() && std::iswspace( wszFullText[nCursorPos] ) )
	{
		nCursorPos++;
	}
	EnsureCursorVisible();
}

void CWindowEditLine::OnHome( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}
	nBeginSel = nEndSel = -1;
	//на начало строки
	nCursorPos = 0;
	EnsureCursorVisible();
}

void CWindowEditLine::OnEnd( const struct SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return;
	}

	nBeginSel = nEndSel = -1;
	//на конец строки
	nCursorPos = wszFullText.size();
	EnsureCursorVisible();
}

bool CWindowEditLine::OnEscape()
{
	if ( !IsFocused() )
	{
		return false;
	}

	nBeginSel = nEndSel = -1;
	return RunAnimationAndCommands( pInstance->sequienceOnEscape, pInstance->szOnEscape, false, true );
}

bool CWindowEditLine::OnChar( const SGameMessage &msg )
{
	if ( !IsFocused() || bMouseButton1Down )
	{
		return false;
	}

	const wchar_t chr = msg.nParam1;
	InsertText( std::wstring_view( &chr, 1 ) );
	return false;
}

bool CWindowEditLine::OnKey( const SGameMessage &msg )
{
	if ( !IsFocused() )
	{
		return false;
	}

	switch ( msg.nParam1 )
	{
		case VK_END:
			OnEnd( msg );
			return true;
		case VK_HOME:
			OnHome( msg );
			return true;
		case VK_LEFT:
			OnLeft( msg );
			return true;
		case VK_RIGHT:
			OnRight( msg );
			return true;
		case VK_BACK:
			OnBack( msg );
			return true;
		case VK_DELETE:
			OnDelete( msg );
			return true;
			//	case VK_RETURN: OnReturn( msg ); return true;
			//	case VK_ESCAPE: OnEscape( msg ); return false;
			//case VK_TAB: OnTab( msg ); return true;
	}
	return false;
}

void CWindowEditLine::InsertText( std::wstring_view text )
{
	// Validate the full replacement before changing the selection. A failed
	// paste leaves the edit intact, even when its beginning is off screen.
	const size_t nSelected = nEndSel - nBeginSel;
	const size_t nLength = wszFullText.size() - nSelected + text.size();
	if ( text.empty() || ( pInstance->nMaxLength >= 0 && nLength > pInstance->nMaxLength ) )
	{
		return;
	}
	for ( wchar_t chr : text )
	{
		if ( !IsValidSymbol( chr ) )
		{
			return;
		}
	}

	DeleteSelection();
	wszFullText.insert( nCursorPos, text );
	nCursorPos += text.size();
	FinishEdit();
}

void CWindowEditLine::Init()
{
	CWindow::Init();
	UpdateLayout();

	UpdateFocus();
	static int nTabOrder = 0;
	if ( pInstance->nTabOrder == -1 )
	{
		checked_cast<CWindowScreen *>( GetScreen() )->RegisterTabOrder( this, nTabOrder );
		++nTabOrder;
	}
	else
	{
		checked_cast<CWindowScreen *>( GetScreen() )->RegisterTabOrder( this, pInstance->nTabOrder );
	}
}

int CWindowEditLine::operator&( IBinSaver &saver )
{
	saver.Add( 1, static_cast<CWindow *>( this ) );
	saver.Add( 2, &pGfxText );
	saver.Add( 3, &timeSegment );      // for counting segment times
	saver.Add( 4, &nCursorPos );       //позиция курсора в текущей редактируемой строке
	saver.Add( 5, &bShowCursor );      //для мигания курсора
	saver.Add( 7, &nBeginSel );        //начало выделения
	saver.Add( 8, &nEndSel );          //конец выделения
	saver.Add( 10, &m_nBeginDragSel ); //начало выделения мышкой
	// Old saves stored a cursor relative to the first visible character.
	int nBeginText = 0;
	saver.Add( 16, &nBeginText );
	saver.Add( 18, &wszFullText );
	saver.Add( 27, &bRegistered ); // message sink registered
	saver.Add( 28, &pShared );
	saver.Add( 29, &pInstance );
	saver.Add( 30, &bRegistered );
	if ( saver.IsReading() )
	{
		nCursorPos = std::clamp( nCursorPos + nBeginText, 0, int( wszFullText.size() ) );
		SetSelection( nBeginSel, nEndSel );
		bMouseButton1Down = false;
	}
	return 0;
}

void CWindowEditLine::AfterLoad()
{
	if ( pGfxText )
	{
		pGfxText->SetFontScaleWindow( this );
	}
	UpdateLayout();
	CWindow::AfterLoad();
}

void CWindowEditLine::InitByDesc( const struct NDb::SUIDesc *_pDesc )
{
	const NDb::SWindowEditLine *pDesc( checked_cast<const NDb::SWindowEditLine *>( _pDesc ) );
	pInstance = pDesc->Duplicate();

	CWindow::InitByDesc( _pDesc );
	pShared = checked_cast_ptr<const NDb::SWindowEditLineShared *>( pDesc->pShared );
}

void CWindowEditLine::Reposition( const CTRect<float> &rcParent )
{
	CWindow::Reposition( rcParent );
	UpdateLayout();
}

void CWindowEditLine::SetPlacement( float x, float y, float sizeX, float sizeY, uint32_t flags )
{
	CWindow::SetPlacement( x, y, sizeX, sizeY, flags );
	// Direct resizes only reposition children. The line itself never wraps.
	if ( flags & EWPF_SIZE_X )
	{
		EnsureCursorVisible();
	}
}

CTRect<float> CWindowEditLine::GetEditRect() const
{
	CTRect<float> rect;
	FillWindowRect( &rect );
	rect.left += pShared->nLeftSpace;
	rect.right -= pShared->nRightSpace;
	rect.top += pShared->nYOffset;
	// Convert both edges together so a virtual screen offset cancels out.
	VirtualToScreen( &rect );
	return rect;
}

void CWindowEditLine::UpdateLayout()
{
	if ( !pGfxText )
	{
		pGfxText = CreateML( this );
	}
	if ( pInstance->bPassword )
	{
		pGfxText->SetText( std::wstring( wszFullText.size(), L'*' ), IML::LITERAL_LINE );
	}
	else
	{
		pGfxText->SetText( wszFullText, IML::LITERAL_LINE );
	}

	// All edit lines scroll, including legacy descriptions with TextScroll
	// disabled. The viewport only clips the line and never shortens it.
	pGfxText->Generate( (std::max)( 0, int( GetEditRect().Width() ) ) );
	std::list<CTRect<float>> rects;
	pGfxText->Render( &rects, CTPoint<float>( 0, 0 ), CTRect<float>( 0, 0, 0, 0 ) );
	cursorEdges.clear();
	cursorEdges.push_back( 0 );
	for ( const auto &rect : rects )
	{
		cursorEdges.push_back( rect.right );
	}
	// A font may be unavailable while a screen is loading.
	cursorEdges.resize( wszFullText.size() + 1, cursorEdges.back() );
	EnsureCursorVisible();
}

void CWindowEditLine::EnsureCursorVisible()
{
	bShowCursor = true;
	if ( cursorEdges.empty() )
	{
		return;
	}

	const float fWidth = (std::max)( 0.0f, GetEditRect().Width() - CURSOR_WIDTH );
	const float fCursor = cursorEdges[nCursorPos];
	fScrollX = std::clamp( fScrollX, fCursor - fWidth, fCursor );
	// Reveal the hidden prefix again when deleting or widening the field.
	fScrollX = std::clamp( fScrollX, 0.0f, (std::max)( 0.0f, cursorEdges.back() - fWidth ) );
}

void CWindowEditLine::Visit( struct IUIVisitor *pVisitor )
{
	CWindow::Visit( pVisitor );

	if ( !IsVisible() || cursorEdges.empty() )
	{
		return;
	}

	CTRect<float> textRect = GetEditRect();
	if ( textRect.Width() <= 0 )
	{
		return;
	}
	const int nHeight = pGfxText->GetSize().y;
	textRect.top += ( textRect.Height() - nHeight ) / 2;
	textRect.bottom = textRect.top + nHeight;
	const CTPoint<float> origin( textRect.left - fScrollX, textRect.top );

	// Selection and caret are separate draw calls, so clip them to the
	// same viewport as the text, even for a selection spanning both ends.
	auto DrawRect = [&]( float fLeft, float fRight, uint32_t color )
	{
		fLeft = (std::max)( textRect.left, origin.x + fLeft );
		fRight = (std::min)( textRect.right, origin.x + fRight );
		if ( fRight > fLeft )
		{
			CRectLayout layout;
			layout.AddRect( fLeft,
			                textRect.top,
			                fRight - fLeft,
			                textRect.Height(),
			                CTRect<float>( 0, 0, 0, 0 ),
			                NGfx::SPixel8888( color ) );
			pVisitor->VisitUIRect( 0, 0, layout );
		}
	};

	if ( nBeginSel >= 0 && nBeginSel != nEndSel )
	{
		DrawRect( cursorEdges[nBeginSel], cursorEdges[nEndSel], pShared->nSelColor );
	}
	pVisitor->VisitUIText( pGfxText, origin, textRect );
	if ( IsFocused() && bShowCursor )
	{
		const float fCursor = cursorEdges[nCursorPos];
		DrawRect( fCursor, fCursor + CURSOR_WIDTH, pShared->nCursorColor );
	}
}

void CWindowEditLine::Segment( const int timeDiff )
{
	timeSegment += timeDiff;
	if ( timeSegment > CInterfaceConsts::CURSOR_ANIMATION_TIME() )
	{
		timeSegment = 0;
		bShowCursor = !bShowCursor;
	}
}

void CWindowEditLine::FinishEdit()
{
	// Edits during a mouse drag invalidate the old selection anchor.
	bMouseButton1Down = false;
	m_nBeginDragSel = nBeginSel = nEndSel = -1;
	UpdateLayout();
	if ( !IsFocused() )
	{
		return;
	}

	RunAnimationAndCommands( pInstance->sequienceOnTextChanged, pInstance->szOnTextChanged, false, false );
}

void CWindowEditLine::SetText( const wchar_t *pszText )
{
	// Preserve existing values supplied by the game, including old saves.
	wszFullText = pszText;
	bMouseButton1Down = false;
	nCursorPos = wszFullText.size();
	m_nBeginDragSel = nBeginSel = nEndSel = -1;
	UpdateLayout();
}

void CWindowEditLine::SetSelection( const int nBegin, const int nEnd )
{
	const int nLength = wszFullText.size();
	nBeginSel = std::clamp( nBegin, -1, nLength );
	nEndSel = nBeginSel < 0 ? -1 : std::clamp( nEnd < 0 ? nLength : nEnd, nBeginSel, nLength );
}

bool CWindowEditLine::ProcessEvent( const struct SGameMessage &msg )
{
	NInput::CBind bindEnter( "enter_pressed" );
	if ( bindEnter.ProcessEvent( msg ) )
	{
		if ( OnReturn() )
		{
			return true;
		}
	}
	NInput::CBind bindEsc( "esc_pressed" );
	if ( bindEsc.ProcessEvent( msg ) )
	{
		if ( OnEscape() )
		{
			return true;
		}
	}

	impotantMsgs.ProcessEvent( msg, this );

	if ( NInput::IsDInputDiscardableKey( msg.mMessage ) )
	{
		return IsFocused();
	}
	else
	{
		return CWindow::ProcessEvent( msg );
	}
}
