#include "../stdafx.h"

#include "3Dmotor/DBScene.h"
#include "3Dmotor/GLocale.h"
#include "3Dmotor/Locale.h"
#include "GameX/UnitFullInfoHelper.h"
#include "libdb/Db.h"
#include "System/VFSOperations.h"
#include "System/WinVFS.h"
#include "UI/test/MakeDescription.h"
#include "UI/WindowTextView.h"

#include <algorithm>

#include <gtest/gtest.h>

TEST( UnitArmorDisplay, ShowsBothRangesForEachFacingAndClearsThemWhenSwitchingUnits )
{
	CObj<NDb::SMechUnitRPGStats> stats;
	stats = NUITest::MakeDescription<NDb::SMechUnitRPGStats>();
	stats->armors.resize( NDb::RPG_BOTTOM + 1 );
	for ( auto &armor : stats->armors )
	{
		armor.fMin = armor.fMax = 0;
	}
	std::vector<int> armors;
	stats->antiChemicalArmors.resize( NDb::RPG_LEFT + 1 );
	stats->antiChemicalArmors[NDb::RPG_FRONT].fMin = 20;
	stats->antiChemicalArmors[NDb::RPG_FRONT].fMax = 40;
	stats->antiChemicalArmors[NDb::RPG_LEFT].fMin = stats->antiChemicalArmors[NDb::RPG_LEFT].fMax = 4;
	NUnitFullInfo::MakeArmors( armors, stats );
	ASSERT_GE( armors.size(), NUnitFullInfo::ES_ARMOR_COUNT );
	const auto labels = NUnitFullInfo::FormatArmors( armors, stats );
	EXPECT_EQ( labels[NDb::RPG_FRONT], L"0 <color=orange>(30)</color>" );
	EXPECT_EQ( labels[NDb::RPG_LEFT], L"0 <color=orange>(4)</color>" );
	EXPECT_EQ( labels[NDb::RPG_RIGHT], L"0 <color=orange>(0)</color>" );

	stats->antiChemicalArmors.clear();
	NUnitFullInfo::MakeArmors( armors, stats );
	EXPECT_TRUE( armors.empty() );
	stats->armors[NDb::RPG_LEFT].fMin = stats->armors[NDb::RPG_LEFT].fMax = 8;
	NUnitFullInfo::MakeArmors( armors, stats );
	ASSERT_GE( armors.size(), NUnitFullInfo::ES_ARMOR_COUNT );
	const auto regular = NUnitFullInfo::FormatArmors( armors, stats );
	EXPECT_EQ( regular[NDb::RPG_LEFT], L"4" );
	EXPECT_EQ( regular[NDb::RPG_RIGHT], L"4" );
}

TEST( UnitArmorDisplay, ColorsThePiercingOfTheShellShownBesideTheIcon )
{
	CObj<NDb::SWeaponRPGStats> stats;
	stats = NUITest::MakeDescription<NDb::SWeaponRPGStats>();
	stats->shells.resize( 2 );
	stats->shells[1].epiercingType = NDb::Chemical;
	NUnitFullInfo::SWeapon weapon;
	weapon.pWeapon = stats.GetPtr();
	weapon.nPenetration = 75;
	EXPECT_EQ( weapon.GetPenetrationText(), L"75" );
	stats->shells[0].epiercingType = NDb::Chemical;
	EXPECT_EQ( weapon.GetPenetrationText(), L"<color=orange>75</color>" );
}

namespace
{
struct ArmorPanelCase
{
	CTPoint<int> resolution;
	CVec2 positions[NDb::RPG_TOP + 1];
};

class ArmorPanelLayout : public testing::TestWithParam<ArmorPanelCase>
{
protected:
	void SetUp() override
	{
		NSingleton::RegisterSingleton( CreateUIInitialization(), IUIInitialization::tidTypeID );
		const auto resolution = GetParam().resolution;
		Singleton<IUIInitialization>()->GetVirtualScreenController()->SetResolution( resolution.x, resolution.y );
		NVFS::SetMainVFS( NVFS::CreateWinVFS( std::string( GAME_DATA_DIR ) + "/" ) );
		ASSERT_TRUE( NDb::OpenDatabase( NVFS::GetMainVFS(), nullptr, NDb::DATABASE_MODE_GAME ) );
		const auto *font = NDb::Get<NDb::SFont>( CDBID( "Fonts/Numeric/Font.xdb" ) );
		ASSERT_NE( font, nullptr );
		NGScene::GetTextLocaleInfo()->AddFont( font );
	}

	void TearDown() override
	{
		NGScene::GetTextLocaleInfo()->ClearAllFonts();
		NDb::CloseDatabase();
		NVFS::SetMainVFS( nullptr );
		NSingleton::UnRegisterSingleton( IUIInitialization::tidTypeID );
	}
};
} // namespace

// The mission and chapter diagrams place their armor labels on different sides of the model.
const ArmorPanelCase mission{ { 2560, 1440 }, { { 19, 82 }, { 7, 31 }, { 90, 2 }, { 90, 77 }, { 49, 2 } } };
const ArmorPanelCase chapter{ { 1024, 768 }, { { 18, 83 }, { 87, 78 }, { 87, 3 }, { 6, 32 }, { 47, 5 } } };
INSTANTIATE_TEST_SUITE_P( StockDiagrams, ArmorPanelLayout, testing::Values( mission, chapter ) );

TEST_P( ArmorPanelLayout, ChemicalArmorFitsOnOneLineAtEachFacing )
{
	auto desc = NUITest::MakeDescription<NDb::SWindowTextView>();
	desc->nClassTypeID = 0x11075B8C;
	desc->pShared = NUITest::MakeDescription<NDb::SWindowTextViewShared>();
	desc->bVisible = true;
	desc->bResizeOnTextSet = false;
	desc->placement.position = VNULL2;
	desc->placement.size = CVec2( 108, 108 );
	desc->placement.horAllign = NDb::EPA_LOW_END;
	desc->placement.verAllign = NDb::EPA_LOW_END;
	CObj<CWindow> panel = CUIFactory::MakeWindow( desc );
	panel->Reposition( CTRect<float>( 0, 0, 1024, 768 ) );
	ASSERT_EQ( panel->GetWindowRect().Height(), 108 );
	auto format = NUITest::MakeDescription<NDb::STextFormat>();
	format->szFormatStringFileRef = "Consts/Game/Tags/numeric_Text.txt";
	desc->pTextFormat = format;
	desc->placement.size = CVec2( 30, 15 );
	const auto &positions = GetParam().positions;
	std::array<ITextView *, NDb::RPG_TOP + 1> views;
	for ( size_t i = 0; i < views.size(); ++i )
	{
		desc->placement.position = positions[i];
		CWindow *view = CUIFactory::MakeWindow( desc );
		panel->AddChild( view, true );
		views[i] = dynamic_cast<ITextView *>( view );
		ASSERT_NE( views[i], nullptr );
	}
	CObj<NDb::SMechUnitRPGStats> stats;
	stats = NUITest::MakeDescription<NDb::SMechUnitRPGStats>();
	stats->armors.resize( NDb::RPG_BOTTOM + 1 );
	stats->antiChemicalArmors.resize( stats->armors.size() );
	// Displayed averages from ModernDayWar's Leopard 2A6.
	const int regular[] = { 625, 147, 50, 147, 37, 25 };
	const int chemical[] = { 875, 210, 65, 210, 37, 25 };
	for ( size_t i = 0; i < stats->armors.size(); ++i )
	{
		stats->armors[i].fMin = stats->armors[i].fMax = regular[i];
		stats->antiChemicalArmors[i].fMin = stats->antiChemicalArmors[i].fMax = chemical[i];
	}
	std::vector<int> armors;
	NUnitFullInfo::MakeArmors( armors, stats );
	std::vector<CTRect<int>> original;
	auto *front = views[NDb::RPG_FRONT];
	front->SetText( front->GetDBText() + L"625" );
	const int regularHeight = front->GetSize().y;
	front->SetText( front->GetDBText() + L"<font size=7>625" );
	const int singleLineHeight = front->GetSize().y;
	ASSERT_GT( singleLineHeight, 0 );
	EXPECT_NEAR( singleLineHeight, regularHeight * 0.5f, 1 );
	NUnitFullInfo::ShowArmorLabels( views, armors, stats, original );
	EXPECT_NE( front->GetText().find( L"625 <color=orange>(875)</color>" ), std::wstring::npos );
	for ( size_t i = 0; i < views.size(); ++i )
	{
		const auto box = views[i]->GetWindowRect();
		const auto size = views[i]->GetSize();
		EXPECT_EQ( box.top, positions[i].y );
		EXPECT_EQ( box.Height(), 15 );
		EXPECT_EQ( size.y, singleLineHeight );
		EXPECT_GE( box.left, 0 );
		EXPECT_NEAR( box.left, (std::min)( positions[i].x, 108.0f - size.x ), 1 );
		EXPECT_LE( box.left + size.x, 108 );
		EXPECT_GE( box.Width(), size.x );
	}
	// The roof and rear labels share the top of the diagram.
	EXPECT_LE( views[NDb::RPG_TOP]->GetTextBounds().right, views[NDb::RPG_BACK]->GetTextBounds().left );
	stats->antiChemicalArmors.clear();
	NUnitFullInfo::ShowArmorLabels( views, armors, stats, original );
	EXPECT_TRUE( original.empty() );
	EXPECT_EQ( front->GetSize().y, regularHeight );
	for ( size_t i = 0; i < views.size(); ++i )
	{
		const auto box = views[i]->GetWindowRect();
		EXPECT_EQ( box.left, positions[i].x );
		EXPECT_EQ( box.top, positions[i].y );
		EXPECT_EQ( box.Width(), 30 );
	}
}
