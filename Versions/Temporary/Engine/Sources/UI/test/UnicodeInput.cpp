#include "UI/stdafx.h"

#include "3Dmotor/DBScene.h"
#include "3Dmotor/GLocale.h"
#include "3Dmotor/Locale.h"
#include "3Dmotor/RectLayout.h"
#include "port/virtualkey.h"
#include "System/VFSOperations.h"
#include "System/WinVFS.h"
#include "UI/test/MakeDescription.h"
#include "UI/UIML.h"
#include "UI/UIVisitor.h"
#include "UI/Window.h"

#include <clocale>
#include <fstream>
#include <vector>

#include <gtest/gtest.h>

namespace
{
// Mixed scripts must survive together, regardless of the active CRT code page.
const std::wstring sample = L"ASCII \u010d\u0107\u017e\u0161\u0111\u00df\u00a4\u00d7\u00f7 "
														L"\u041f\u0440\u0438\u0432\u0435\u0442 \u0402\u0452\u0408\u0458";

void SetPlacement( NDb::SWindowPlacement *placement )
{
	placement->position = VNULL2;
	placement->size = CVec2( 1024, 80 );
	placement->lowerMargin = VNULL2;
	placement->upperMargin = VNULL2;
	placement->horAllign = NDb::EPA_LOW_END;
	placement->verAllign = NDb::EPA_LOW_END;
}

TEST( UnicodeInput, ConverterPreservesCharactersAndRepeatCount )
{
	for ( wchar_t character : sample )
	{
		SCOPED_TRACE( static_cast<int>( character ) );
		NWinFrame::SWindowsMsg source;
		source.msg = NWinFrame::SWindowsMsg::CHAR;
		source.nKey = character;
		source.nRep = 3;
		std::string name;
		int first = -1, second = -1, count = -1;
		NInput::EControlType type = NInput::CT_UNKNOWN;
		ASSERT_TRUE( NInput::ConvertMessage( source, &name, &first, &second, &count, &type ) );
		EXPECT_EQ( name, "win_char" );
		EXPECT_EQ( first, character );
		EXPECT_EQ( second, 0 );
		EXPECT_EQ( count, 3 );
	}
}

// Observe the real draw calls without needing a graphics device.
struct EditVisitor : IUIVisitor
{
	CTPoint<float> origin;
	CTRect<float> clip;
	std::vector<CRectLayout::SRect> rects;
	IML *text = nullptr;

	void ClipSet( const CTRect<float> & ) override {}

	void ClipRestore() override {}

	void VisitZClearRect( const CRectLayout &, const CTPoint<float> &, const CTRect<float> &, float ) override {}

	void VisitUIRect( const NDb::STexture *, int, const CRectLayout &layout ) override
	{
		rects.insert( rects.end(), layout.rects.begin(), layout.rects.end() );
	}

	void
	VisitUIRect( const NDb::STexture *, int, const CVec2 *, const NGfx::SPixel8888 *, const CTRect<float> & ) override
	{
	}

	void VisitUITextureRect( CPtrFuncBase<NGfx::CTexture> *, int, const CRectLayout & ) override {}

	void VisitUIText( IML *value, const CTPoint<float> &position, const CTRect<float> &window ) override
	{
		text = value;
		origin = position;
		clip = window;
	}
};

class UnicodeEditLine : public testing::Test
{
	std::string oldLocale;
	CObj<NVFS::IVFS> oldVFS;
	CObj<NDb::SFont> font;
	CObj<NDb::STexture> texture;

protected:
	CObj<CWindow> screen;
	CObj<CWindow> window;
	IEditLine *edit = nullptr;

	void SetUp() override
	{
		oldLocale = std::setlocale( LC_CTYPE, nullptr );
		std::setlocale( LC_CTYPE, "C" );
		oldVFS = NVFS::GetMainVFS();
		NSingleton::RegisterSingleton( CreateUIInitialization(), IUIInitialization::tidTypeID );
		NVFS::SetMainVFS( NVFS::CreateWinVFS( std::string( GAME_DATA_DIR ) + "/" ) );
		if ( !std::ifstream( std::string( GAME_DATA_DIR ) + "/Fonts/Files/LiberationSans-Regular.ttf" ) )
		{
			GTEST_SKIP() << "Shipped font is unavailable";
		}

		// Exercise the real edit control and layout, without a graphics device.
		font = NUITest::MakeDescription<NDb::SFont>();
		font->szName = "System";
		font->szFontFile = "Fonts/Files/LiberationSans-Regular.ttf";
		texture = NUITest::MakeDescription<NDb::STexture>();
		texture->szDestName = "Fonts/Numeric/Texture.dds";
		font->pTexture = texture;
		NGScene::GetTextLocaleInfo()->AddFont( font );

		CPtr<NDb::SWindowScreenShared> shared = NUITest::MakeDescription<NDb::SWindowScreenShared>();
		CPtr<NDb::SWindowScreen> desc = NUITest::MakeDescription<NDb::SWindowScreen>();
		desc->nClassTypeID = 0x11075B80;
		desc->pShared = shared;
		desc->bVisible = true;
		SetPlacement( &desc->placement );
		screen = CUIFactory::MakeWindow( desc );
	}

	void TearDown() override
	{
		if ( window )
		{
			window->SetFocus( false );
		}
		window = nullptr;
		screen = nullptr;
		NInput::PurgeEvents();
		NGScene::GetTextLocaleInfo()->ClearAllFonts();
		auto *controller = Singleton<IUIInitialization>()->GetVirtualScreenController();
		controller->SetResolution( 1024, 768 );
		controller->SetOrigin( 0, 0 );
		NSingleton::UnRegisterSingleton( IUIInitialization::tidTypeID );
		NVFS::SetMainVFS( oldVFS );
		std::setlocale( LC_CTYPE, oldLocale.c_str() );
	}

	void MakeEdit( NDb::ETextEntryType entryType = NDb::ETET_ALL,
	               int nMaxLength = -1,
	               bool bScroll = false,
	               bool bPassword = false )
	{
		CPtr<NDb::SWindowEditLineShared> shared = NUITest::MakeDescription<NDb::SWindowEditLineShared>();
		CPtr<NDb::SWindowEditLine> desc = NUITest::MakeDescription<NDb::SWindowEditLine>();
		desc->nClassTypeID = 0x11075B83;
		desc->pShared = shared;
		desc->bVisible = true;
		desc->bTextScroll = bScroll;
		desc->nMaxLength = nMaxLength;
		desc->bPassword = bPassword;
		shared->nLeftSpace = 8;
		shared->nRightSpace = 12;
		desc->eTextEntryType = entryType;
		SetPlacement( &desc->placement );
		window = CUIFactory::MakeWindow( desc );
		screen->AddChild( window, false );
		window->Reposition( CTRect<float>( 0, 0, 1024, 768 ) );
		window->SetFocus( true );
		edit = dynamic_cast<IEditLine *>( window.GetPtr() );
		ASSERT_NE( edit, nullptr );
	}

	void Resize( int width, int height, int fieldWidth )
	{
		Singleton<IUIInitialization>()->GetVirtualScreenController()->SetResolution( width, height );
		window->SetPlacement( 0, 0, fieldWidth, 0, EWPF_SIZE_X );
		window->Reposition( CTRect<float>( 0, 0, 1024, 768 ) );
	}

	void Send( const std::string &name, int character )
	{
		NInput::PostEvent( name, character, 0 );
		SGameMessage event;
		while ( NInput::GetEvent( &event ) )
		{
			window->ProcessEvent( event );
		}
	}

	void Type( const std::wstring &text )
	{
		for ( wchar_t character : text )
		{
			NWinFrame::SWindowsMsg source;
			source.msg = NWinFrame::SWindowsMsg::CHAR;
			source.nKey = character;
			source.nRep = 1;
			std::string name;
			int first = 0, second = 0, count = 0;
			NInput::EControlType type = NInput::CT_UNKNOWN;
			ASSERT_TRUE( NInput::ConvertMessage( source, &name, &first, &second, &count, &type ) );
			ASSERT_EQ( count, 1 );
			Send( name, first );
		}
	}
};

TEST_F( UnicodeEditLine, MixedScriptsCanBeTypedAndEditedInCLocale )
{
	MakeEdit();
	Type( sample );
	EXPECT_EQ( std::wstring( edit->GetText() ), sample );
	Send( "win_key", VK_BACK );
	EXPECT_EQ( std::wstring( edit->GetText() ), sample.substr( 0, sample.size() - 1 ) );
	Type( sample.substr( sample.size() - 1 ) );
	EXPECT_EQ( std::wstring( edit->GetText() ), sample );
}

TEST_F( UnicodeEditLine, UnicodeEventIsAcceptedWithoutByteConversion )
{
	MakeEdit();
	// Isolate the edit filter from the converter, including Linux's C locale.
	for ( wchar_t character : sample )
	{
		Send( "win_char", character );
	}
	EXPECT_EQ( std::wstring( edit->GetText() ), sample );
}

TEST_F( UnicodeEditLine, ControlsAndMarkupRemainRejected )
{
	MakeEdit();
	Type( L"OK" );
	for ( int control : { 0, 8, 9, 10, 13, 27, 31, 0x7f, 0x85, 0x9f, 0x2028, 0x2029 } )
	{
		Send( "win_char", control );
	}
	Type( L"<>" );
	EXPECT_EQ( std::wstring( edit->GetText() ), L"OK" );
}

TEST_F( UnicodeEditLine, NumericFieldsStillRestrictInput )
{
	MakeEdit( NDb::ETET_NUMERIC );
	Type( sample + L"0123456789" );
	EXPECT_EQ( std::wstring( edit->GetText() ), L"0123456789" );
}

TEST_F( UnicodeEditLine, FullLengthAndCaretSurviveResolutionChanges )
{
	// Legacy non-scrolling fields must accept wide letters and spaces up to
	// the configured limit, with selection and caret clipped in screen pixels.
	const std::wstring line = L"  WWW WWW WWW WWW WWW WWW WWW WWW WWW WWW";
	MakeEdit( NDb::ETET_ALL, line.size() );
	auto *controller = Singleton<IUIInitialization>()->GetVirtualScreenController();
	controller->SetOrigin( -24, 0 );
	const CTPoint<int> resolutions[] = { CTPoint<int>( 800, 600 ),
	                                     CTPoint<int>( 1024, 768 ),
	                                     CTPoint<int>( 1280, 720 ),
	                                     CTPoint<int>( 1920, 1080 ),
	                                     CTPoint<int>( 2560, 1440 ),
	                                     CTPoint<int>( 3440, 1440 ),
	                                     CTPoint<int>( 3840, 2160 ) };
	for ( const auto &resolution : resolutions )
	{
		SCOPED_TRACE( resolution.x );
		Resize( resolution.x, resolution.y, 100 );
		edit->SetText( L"" );
		Type( line + L"extra" );
		ASSERT_EQ( std::wstring( edit->GetText() ), line );
		edit->SetSelection( 0, -1 );
		EditVisitor end;
		window->Visit( &end );
		ASSERT_NE( end.text, nullptr );
		EXPECT_TRUE( end.text->IsSingleLine() );
		EXPECT_GT( end.clip.left, end.origin.x );
		EXPECT_FLOAT_EQ( end.clip.Width(), 80.0f * resolution.x / 1024 );
		ASSERT_EQ( end.rects.size(), 2u );
		EXPECT_FLOAT_EQ( end.rects.front().fX, end.clip.left );
		EXPECT_FLOAT_EQ( end.rects.back().fX + end.rects.back().fSizeX, end.clip.right );
		EXPECT_FLOAT_EQ( end.rects.back().fSizeX, 2.0f );

		Send( "win_key", VK_HOME );
		EditVisitor home;
		window->Visit( &home );
		ASSERT_EQ( home.rects.size(), 1u );
		EXPECT_FLOAT_EQ( home.origin.x, home.clip.left );
		EXPECT_FLOAT_EQ( home.rects.front().fX, home.clip.left );
		Send( "win_key", VK_DELETE );
		Type( L"X" );
		Send( "win_key", VK_END );
		Send( "win_key", VK_BACK );
		Type( L"Y" );
		EXPECT_EQ( std::wstring( edit->GetText() ), L"X" + line.substr( 1, line.size() - 2 ) + L"Y" );
	}
}

TEST_F( UnicodeEditLine, WidthOnlyChangesTheVisiblePortion )
{
	MakeEdit();
	const std::wstring line = L"Long name with spaces " + sample;
	Resize( 3840, 2160, 60 );
	edit->SetText( line.c_str() );
	ASSERT_EQ( std::wstring( edit->GetText() ), line );
	Resize( 800, 600, 20 );
	Type( L"!" );
	Resize( 1920, 1080, 1024 );
	EXPECT_EQ( std::wstring( edit->GetText() ), line + L"!" );
	EditVisitor wide;
	window->Visit( &wide );
	ASSERT_NE( wide.text, nullptr );
	EXPECT_FLOAT_EQ( wide.origin.x, wide.clip.left );
	ASSERT_EQ( wide.rects.size(), 1u );
	EXPECT_LT( wide.rects.front().fX, wide.clip.right );

	// SetPlacement is also used directly by the console and mission chat.
	window->SetPlacement( 0, 0, 64, 0, EWPF_SIZE_X );
	EditVisitor narrow;
	window->Visit( &narrow );
	ASSERT_EQ( narrow.rects.size(), 1u );
	EXPECT_FLOAT_EQ( narrow.rects.front().fX + 2, narrow.clip.right );
	EXPECT_EQ( std::wstring( edit->GetText() ), line + L"!" );
}

TEST_F( UnicodeEditLine, ScrolledSelectionUsesFullTextIndices )
{
	MakeEdit( NDb::ETET_ALL, 12, true );
	Resize( 2560, 1440, 55 );
	Type( L"ABCDEFGHIJKLMNO" );
	EXPECT_STREQ( edit->GetText(), L"ABCDEFGHIJKL" );
	edit->SetSelection( 1, 11 );
	Type( L"<" );
	Type( L"xy" );
	EXPECT_STREQ( edit->GetText(), L"AxyL" );
	edit->SetCursor( 1 );
	Type( L"123456789" );
	EXPECT_STREQ( edit->GetText(), L"A12345678xyL" );
	edit->SetSelection( 0, -1 );
	Send( "win_key", VK_BACK );
	EXPECT_STREQ( edit->GetText(), L"" );
	EditVisitor empty;
	window->Visit( &empty );
	ASSERT_EQ( empty.rects.size(), 1u );
	EXPECT_FLOAT_EQ( empty.rects.front().fX, empty.clip.left );
	EXPECT_GT( empty.rects.front().fSizeY, 0 );
}

TEST_F( UnicodeEditLine, HighResolutionUsesTheWholeFieldBeforeScrolling )
{
	MakeEdit( NDb::ETET_ALL, 50 );
	Resize( 3840, 2160, 420 );
	Type( L"WWWWWWWWWWWW" );
	EditVisitor view;
	window->Visit( &view );
	ASSERT_EQ( view.rects.size(), 1u );
	// Beyond 400 virtual units measured as pixels, but well inside 1500 pixels.
	EXPECT_GT( view.rects.front().fX - view.clip.left, 400 );
	EXPECT_LT( view.rects.front().fX + 2, view.clip.right );
	EXPECT_FLOAT_EQ( view.origin.x, view.clip.left );
}

TEST_F( UnicodeEditLine, ExistingNamesArePreservedUntilEdited )
{
	MakeEdit( NDb::ETET_ALL, 3 );
	Resize( 1920, 1080, 48 );
	edit->SetText( sample.c_str() );
	Resize( 3840, 2160, 32 );
	Type( L"x" );
	EXPECT_EQ( std::wstring( edit->GetText() ), sample );
	edit->SetSelection( 0, -1 );
	Type( L"1234" );
	EXPECT_STREQ( edit->GetText(), L"123" );
}

TEST_F( UnicodeEditLine, MouseEditsTheDisplayedPartOfTheLine )
{
	MakeEdit();
	Resize( 1920, 1080, 96 );
	Singleton<IUIInitialization>()->GetVirtualScreenController()->SetOrigin( -32, 0 );
	const std::wstring line = L"WWWWWWWWWWWWWWWWWWWW";
	Type( line );
	EditVisitor end;
	window->Visit( &end );
	ASSERT_NE( end.text, nullptr );
	ASSERT_LT( end.origin.x, end.clip.left );
	const CVec2 click( 83, 20 );
	window->OnButtonDown( click, MSTATE_BUTTON1 );
	window->OnButtonUp( click, MSTATE_BUTTON1 );
	Type( L"!" );
	EXPECT_EQ( std::wstring( edit->GetText() ), line + L"!" );
}

TEST_F( UnicodeEditLine, PasswordScrollsUsingOnlyMaskedGlyphs )
{
	MakeEdit( NDb::ETET_ALL, sample.size(), false, true );
	Resize( 3840, 2160, 60 );
	Type( sample + L"!" );
	EXPECT_EQ( std::wstring( edit->GetText() ), sample );
	EditVisitor view;
	window->Visit( &view );
	ASSERT_NE( view.text, nullptr );
	EXPECT_LT( view.origin.x, view.clip.left );
	std::wstring display;
	view.text->GetStream()->GetString( 0, sample.size(), &display );
	EXPECT_EQ( display, std::wstring( sample.size(), L'*' ) );
}
} // namespace
