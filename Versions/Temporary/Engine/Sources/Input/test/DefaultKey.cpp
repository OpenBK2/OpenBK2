#include "../stdafx.h"

#include "Input/Bind.h"
#include "System/GlobalVars.h"

#include <gtest/gtest.h>

namespace NInput
{
// Give each key a stable ID without opening DirectInput or SDL.
int GetControlID( const std::string &szKey )
{
	static std::unordered_map<std::string, int> keys;
	return keys.emplace( szKey, int( keys.size() ) ).first->second;
}

void GetControlInfo( int, EControlType *pType, float *pGranularity )
{
	*pType = CT_KEY;
	*pGranularity = 1.0f;
}

void PumpMessages( bool ) {}

bool GetMessage( SMessage * )
{
	return false;
}

namespace
{
	class DefaultKey : public testing::Test
	{
	protected:
		void SetUp() override
		{
			SetSection( "mission" );
		}

		void TearDown() override
		{
			SetSection( std::vector<std::string>{ "mission", "buttons" } );
			Unbind( "replay_camera_toggle" );
			Unbind( "other" );
		}

		std::list<SBind> CameraBinds()
		{
			BindDefaultKey( "replay_camera_toggle", "mission", "F9", true );
			std::list<SBind> binds;
			GetBind( "replay_camera_toggle", &binds, true );
			return binds;
		}
	};

	TEST_F( DefaultKey, OldProfileGetsOneShortcutAcrossRestores )
	{
		EXPECT_EQ( CameraBinds().size(), 1u );
		const auto binds = CameraBinds();
		ASSERT_EQ( binds.size(), 1u );
		EXPECT_EQ( binds.front().controlsSet, std::vector<std::string>{ "F9" } );
	}

	TEST_F( DefaultKey, PreservesProfileShortcut )
	{
		NGlobal::ProcessCommand( L"bind replay_camera_toggle 'F8'" );
		UpdateBinds();
		const auto binds = CameraBinds();
		ASSERT_EQ( binds.size(), 1u );
		EXPECT_EQ( binds.front().controlsSet, std::vector<std::string>{ "F8" } );
	}

	TEST_F( DefaultKey, GlobalShortcutTakesPriority )
	{
		BindDefaultKey( "other", "", "F9" );
		EXPECT_TRUE( CameraBinds().empty() );
		std::list<SBind> binds;
		GetBind( "other", &binds, true );
		EXPECT_EQ( binds.size(), 1u );
	}

	TEST_F( DefaultKey, ModifiedShortcutLeavesPlainKeyAvailable )
	{
		NGlobal::ProcessCommand( L"bind other 'LCTRL' + 'F9'" );
		EXPECT_EQ( CameraBinds().size(), 1u );
		std::list<SBind> binds;
		GetBind( "other", &binds, true );
		ASSERT_EQ( binds.size(), 1u );
		EXPECT_EQ( binds.front().controlsSet.size(), 2u );
	}

	TEST_F( DefaultKey, RechecksConflictsOnLayoutChange )
	{
		BindDefaultKey( "other", "buttons", "F9" );
		EXPECT_EQ( CameraBinds().size(), 1u );
		SetSection( std::vector<std::string>{ "mission", "buttons" } );
		EXPECT_TRUE( CameraBinds().empty() );
		SetSection( "mission" );
		EXPECT_EQ( CameraBinds().size(), 1u );
	}
} // namespace
} // namespace NInput
