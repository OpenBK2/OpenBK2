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
class ArmorPanelLayout : public testing::Test
{
protected:
	void SetUp() override
	{
		NSingleton::RegisterSingleton( CreateUIInitialization(), IUIInitialization::tidTypeID );
		Singleton<IUIInitialization>()->GetVirtualScreenController()->SetResolution( 1024, 768 );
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

TEST_F( ArmorPanelLayout, LongPairsFitTheStockPanelAndRegularArmorRestoresItsPlacement )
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
	const CVec2 positions[] = { { 18, 83 }, { 87, 78 }, { 87, 3 }, { 6, 32 }, { 47, 5 } };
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
	stats->antiChemicalArmors = stats->armors;
	std::vector<int> armors;
	NUnitFullInfo::MakeArmors( armors, stats );
	std::vector<CTRect<int>> original;
	NUnitFullInfo::ShowArmorLabels( views, armors, stats, original );
	ASSERT_EQ( original.size(), views.size() );
	for ( size_t i = 0; i < views.size(); ++i )
	{
		const auto box = views[i]->GetWindowRect();
		EXPECT_GE( box.left, 0 );
		EXPECT_LE( box.right, 108 );
		EXPECT_GE( box.Width(), views[i]->GetSize().x );
		for ( size_t j = 0; j < i; ++j )
		{
			const auto other = views[j]->GetWindowRect();
			EXPECT_TRUE( box.bottom <= other.top || box.top >= other.bottom );
		}
	}
	stats->antiChemicalArmors.clear();
	NUnitFullInfo::ShowArmorLabels( views, armors, stats, original );
	EXPECT_TRUE( original.empty() );
	for ( size_t i = 0; i < views.size(); ++i )
	{
		const auto box = views[i]->GetWindowRect();
		EXPECT_EQ( box.left, positions[i].x );
		EXPECT_EQ( box.top, positions[i].y );
		EXPECT_EQ( box.Width(), 30 );
	}
}
