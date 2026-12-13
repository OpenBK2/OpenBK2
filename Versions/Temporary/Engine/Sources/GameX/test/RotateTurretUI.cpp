#include "UISpecificB2/stdafx.h"

#include "3Dmotor/DBScene.h"
#include "libdb/Db.h"
#include "Stats_B2_M1/ActionsRemap.h"
#include "Stats_B2_M1/DBClientConsts.h"
#include "System/Text.h"
#include "System/VFSOperations.h"
#include "System/WinVFS.h"
#include "UI/UI.h"
#include "UISpecificB2/DBUISpecificB2.h"

#include <gtest/gtest.h>

namespace
{
class RotateTurretUI : public testing::Test
{
protected:
	CObj<NVFS::ICombinerVFS> vfs;

	void SetUp() override
	{
		// Keep the module that registers action descriptions linked even with --as-needed.
		ASSERT_EQ( CastToObjectBaseImpl<NDb::SActionButtonInfo>( nullptr, static_cast<void *>( nullptr ) ), nullptr );
		NSingleton::RegisterSingleton( CreateUIInitialization(), IUIInitialization::tidTypeID );
		vfs = NVFS::CreateCombinerVFS( nullptr );
		vfs->SetVFSList(
				{ NVFS::CreateWinVFS( std::string( GAME_DATA_DIR ) + "/" ), NVFS::CreateWinVFS( ROTATE_TURRET_PAK ) } );
		NVFS::SetMainVFS( vfs );
		ASSERT_TRUE( NDb::OpenDatabase( vfs, nullptr, NDb::DATABASE_MODE_GAME ) );
	}

	void TearDown() override
	{
		NDb::CloseDatabase();
		NVFS::SetMainVFS( nullptr );
		NSingleton::UnRegisterSingleton( IUIInitialization::tidTypeID );
	}
};

TEST_F( RotateTurretUI, ArchiveAddsPointCommandWithRotateCursor )
{
	// Exercise the command mask as stored in the sample and remapped by SUnitActions::PostLoad.
	for ( const char *path : { "Other/UnitActions/Game/Units/Tanks/medium_tanks.xdb",
	                           "Other/UnitActions/Game/Units/Artillery/field_artillery.xdb" } )
	{
		SCOPED_TRACE( path );
		const auto *actions = NDb::Get<NDb::SUnitActions>( CDBID( path ) );
		ASSERT_NE( actions, nullptr );
		EXPECT_TRUE( actions->availCommands.GetData( ACTION_COMMAND_ROTATE_TURRET_TO ) );
		EXPECT_TRUE( actions->availUserActions.HasAction( NDb::USER_ACTION_ROTATE_TURRET ) );
	}

	const auto *ui = NDb::Get<NDb::SUIConstsB2>( CDBID( "Consts/Game/Game_UIConstsB2.xdb" ) );
	ASSERT_NE( ui, nullptr );
	const NDb::SActionButtonInfo *button = nullptr;
	for ( const auto &info : ui->actionButtonInfos )
	{
		if ( info.GetPtr() && info->eAction == NDb::USER_ACTION_ROTATE_TURRET )
		{
			ASSERT_EQ( button, nullptr );
			button = info.GetPtr();
		}
	}
	ASSERT_NE( button, nullptr );
	EXPECT_EQ( GetCommandByAction( button->eAction ), ACTION_COMMAND_ROTATE_TURRET_TO );
	EXPECT_EQ( GetActionByCommand( ACTION_COMMAND_ROTATE_TURRET_TO ), button->eAction );
	EXPECT_EQ( button->nSlot, 7 );
	EXPECT_FALSE( button->bIsAbility );
	EXPECT_EQ( button->ePanel, NDb::ACTION_BTN_PANEL_DEFAULT );
	EXPECT_EQ( button->eTargetPanel, NDb::ACTION_BTN_PANEL_ESC );
	EXPECT_EQ( button->szHotkeyCmd, "user_action_rotate_turret" );
	EXPECT_FALSE( NText::GetText( button->szTooltipFileRef ).empty() );
	ASSERT_NE( button->pIcon.GetPtr(), nullptr );
	EXPECT_EQ( button->pIcon->nWidth, 42 );
	EXPECT_EQ( button->pIcon->nHeight, 42 );
	EXPECT_TRUE( vfs->DoesFileExist( button->pIcon->szDestName ) );

	const auto *client = NDb::Get<NDb::SClientGameConsts>( CDBID( "Consts/Game/GameConsts_ClientGameConsts.xdb" ) );
	ASSERT_NE( client, nullptr );
	std::string rotate, turret;
	for ( const auto &cursor : client->cursors )
	{
		if ( cursor.eAction == NDb::USER_ACTION_ROTATE )
		{
			rotate = cursor.szFileName;
		}
		else if ( cursor.eAction == button->eAction )
		{
			turret = cursor.szFileName;
		}
	}
	EXPECT_FALSE( rotate.empty() );
	EXPECT_EQ( turret, rotate );
}
} // namespace
