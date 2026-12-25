#include "MapEditorLib/stdafx.h"

#include "MapEditorLib/BitFields.h"
#include "MapEditorLib/Tools_Resources.h"
#include "Stats_B2_M1/ActionCommand.h"
#include "System/GeneralSettings.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <gtest/gtest.h>

namespace
{
namespace fs = std::filesystem;

struct SValue
{
	int nValue = 0;

	int operator&( IXmlSaver &saver )
	{
		saver.Add( "Value", &nValue );
		return 0;
	}
};

void Write( const fs::path &path, const std::string &text )
{
	fs::create_directories( path.parent_path() );
	std::ofstream stream( path, std::ios::binary );
	stream << text;
	ASSERT_TRUE( stream.good() );
}

std::string Read( const fs::path &path )
{
	std::ifstream stream( path, std::ios::binary );
	return { std::istreambuf_iterator<char>( stream ), std::istreambuf_iterator<char>() };
}

class CEditorLocalDataTest : public testing::Test
{
protected:
	fs::path root =
			fs::temp_directory_path() / ( "OpenBK2-editor-" + boost::uuids::to_string( boost::uuids::random_generator()() ) );
	fs::path install = root / "installation";
	fs::path user = root / fs::u8path( u8"user space \u0107\u03bb" );
	std::string error;

	void SetUp() override
	{
		Write( install / "Profiles/startup.cfg", "// defaults\n" );
		Write( install / "Profiles/default_profile/user.cfg", "// defaults\n" );
		Write( install / "Profiles/default_profile/input.cfg", "// defaults\n" );
		Write( install / "Editor/UserData.xml", "<Base><Settings><Value>12</Value></Settings></Base>" );
		const NSettings::CGeneralSettings settings( install.u8string(), ( user / "Profiles" ).u8string() );
		ASSERT_TRUE( NSettings::InitializeGeneralSettings( settings, &error ) ) << error;
		ASSERT_TRUE( settings.PrepareEditor( &error ) ) << error;
	}

	void TearDown() override
	{
		// The fixture owns this uniquely named temporary tree.
		std::error_code ignored;
		fs::remove_all( root, ignored );
	}
};
} // namespace

TEST_F( CEditorLocalDataTest, LegacyXmlPathsReadAndWriteOnlyTheUserCopy )
{
	const auto original = Read( install / "Editor/UserData.xml" );
	const auto legacy = ( install / "Editor/UserData.xml" ).u8string();
	SValue value;
	ASSERT_TRUE( LoadXMLResource( legacy, "Settings", value ) );
	EXPECT_EQ( 12, value.nValue );
	value.nValue = 37;
	ASSERT_TRUE( SaveXMLResource( legacy, "Settings", value ) );
	value.nValue = 0;
	ASSERT_TRUE( LoadXMLResource( legacy, "Settings", value ) );
	EXPECT_EQ( 37, value.nValue );
	EXPECT_EQ( original, Read( install / "Editor/UserData.xml" ) );
	EXPECT_NE( original, Read( user / "Editor/UserData.xml" ) );

	// Clearing/deleting local settings must not resurrect installation defaults.
	fs::remove( user / "Editor/UserData.xml" );
	EXPECT_FALSE( LoadXMLResource( legacy, "Settings", value ) );
}

TEST_F( CEditorLocalDataTest, CacheCanBeWrittenAgainAfterClearing )
{
	const auto legacy = ( install / "Editor/IconCache/Units/tank.xdb" ).u8string();
	SValue value;
	value.nValue = 41;
	ASSERT_TRUE( SaveXMLResource( legacy, "Icon", value ) );
	ASSERT_TRUE( NSettings::GetGeneralSettings()->ClearEditorIconCache( &error ) ) << error;
	EXPECT_FALSE( fs::exists( user / "Editor/IconCache" ) );
	value.nValue = 42;
	ASSERT_TRUE( SaveXMLResource( legacy, "Icon", value ) );
	value.nValue = 0;
	ASSERT_TRUE( LoadXMLResource( legacy, "Icon", value ) );
	EXPECT_EQ( 42, value.nValue );
	EXPECT_FALSE( fs::exists( install / "Editor/IconCache" ) );
}

TEST_F( CEditorLocalDataTest, BuiltInBitFieldsWorkWithoutFilesAndIgnoreStaleCopies )
{
	const std::string start = install.u8string();
	for ( const std::string name : { "AIActions", "AIClasses", "DayTime", "OptionModes", "SoilParams", "Weapons" } )
	{
		SCOPED_TRACE( name );
		const auto fields = NBitField::LoadFields( name, start );
		ASSERT_FALSE( fields.empty() );
		// An older installation can have an incomplete copy in the per-user Editor folder.
		Write( user / "Editor/BitFields" / ( name + ".xml" ),
		       "<Base><Fields><Item><Name>Old</Name><Value>1</Value></Item></Fields></Base>" );
		const auto legacy =
				NBitField::LoadFields( "editor\\BitFields\\" + name + ( name == "SoilParams" ? ".xml " : ".xml" ), start );
		ASSERT_EQ( fields.size(), legacy.size() );
		std::array<bool, 128> seen{};
		for ( size_t i = 0; i < fields.size(); ++i )
		{
			EXPECT_EQ( fields[i].szName, legacy[i].szName );
			EXPECT_EQ( fields[i].nValue, legacy[i].nValue );
			ASSERT_GE( fields[i].nValue, 0 );
			ASSERT_LT( fields[i].nValue, name == "AIActions" ? 128 : 32 );
			EXPECT_FALSE( seen[fields[i].nValue] );
			seen[fields[i].nValue] = true;
		}
	}
	const auto soil = NBitField::LoadFields( "SoilParams", start );
	ASSERT_EQ( soil.size(), 4u );
	EXPECT_EQ( soil[1].nValue, 4 );
	EXPECT_EQ( soil[3].nValue, 6 );
}

TEST_F( CEditorLocalDataTest, StartCommandsAndPropertyChecksShareIdsAndTargeting )
{
	const auto fields = NBitField::LoadFields( "Editor/BitFields/AIActions.xml", install.u8string() );
	ASSERT_EQ( fields.size(), NBitField::UnitCommands().size() );
	for ( const auto &field : fields )
	{
		const auto *pCommand = NBitField::FindUnitCommand( field.nValue );
		ASSERT_NE( pCommand, nullptr );
		EXPECT_EQ( pCommand->szName, field.szName );
		EXPECT_EQ( pCommand->bNeedTargetUnit, field.bNeedTargetUnit );
	}
	const auto *pRotate = NBitField::FindUnitCommand( ACTION_COMMAND_ROTATE_TURRET_TO );
	ASSERT_NE( pRotate, nullptr );
	EXPECT_EQ( pRotate->szName, "Rotate turret" );
	EXPECT_FALSE( pRotate->bNeedTargetUnit );
	const auto *pAttack = NBitField::FindUnitCommand( ACTION_COMMAND_ATTACK_UNIT );
	ASSERT_NE( pAttack, nullptr );
	EXPECT_TRUE( pAttack->bNeedTargetUnit );
	EXPECT_NE( NBitField::FindUnitCommand( 22 ), nullptr );
	EXPECT_EQ( NBitField::FindUnitCommand( -1 ), nullptr );
}

TEST_F( CEditorLocalDataTest, EditingCommandsPreservesUnlistedBits )
{
	const auto &fields = NBitField::UnitCommands();
	std::vector<bool> checked;
	for ( const auto &field : fields )
	{
		checked.push_back( field.nValue == ACTION_COMMAND_ROTATE_TURRET_TO );
	}
	std::array<uint8_t, 16> mask{};
	mask[0] = 1;     // Move is visible and unchecked.
	mask[14] = 0x40; // An unlisted flag in the same byte as Rotate turret.
	mask[15] = 0x80;
	NBitField::Store( fields, checked, mask.data(), int( mask.size() ) );
	EXPECT_FALSE( NBitField::IsSet( mask.data(), int( mask.size() ), ACTION_COMMAND_MOVE_TO ) );
	EXPECT_TRUE( NBitField::IsSet( mask.data(), int( mask.size() ), ACTION_COMMAND_ROTATE_TURRET_TO ) );
	EXPECT_EQ( mask[14], 0xc0 );
	EXPECT_EQ( mask[15], 0x80 );
}

TEST_F( CEditorLocalDataTest, CustomBitFieldsStillReadUserXml )
{
	// A custom path may even use the same filename as a built-in list.
	Write( user / "Editor/Custom/Weapons.xml",
	       "<Base><Fields><Item><Name>Mod weapon</Name><Value>19</Value></Item></Fields></Base>" );
	const auto fields = NBitField::LoadFields( "Editor/Custom/Weapons.xml", install.u8string() );
	ASSERT_EQ( fields.size(), 1u );
	EXPECT_EQ( fields[0].szName, "Mod weapon" );
	EXPECT_EQ( fields[0].nValue, 19 );
	EXPECT_TRUE( NBitField::LoadFields( "Editor/Custom/Missing.xml", install.u8string() ).empty() );
}
