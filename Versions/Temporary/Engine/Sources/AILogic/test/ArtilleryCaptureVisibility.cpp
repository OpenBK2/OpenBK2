#include "../stdafx.h"

#include "../AIClassesID.h"
#include "../aiconsts.h"
#include "../AIUnitInfoForGeneral.h"
#include "../AnimUnit.h"
#include "../Artillery.h"
#include "../B2AI.h"
#include "../Commands.h"
#include "../DBAIConsts.h"
#include "../Diplomacy.h"
#include "../Formation.h"
#include "../GlobalWarFog.h"
#include "../GroupLogic.h"
#include "../NewUpdater.h"
#include "../SegmentedObjects.h"
#include "../Soldier.h"
#include "../Technics.h"
#include "../UnitGuns.h"
#include "../Units.h"
#include "../UnitStates.h"
#include "Common_RTS_AI/AIMap.h"
#include "Common_RTS_AI/CommonPathFinder.h"
#include "Common_RTS_AI/GroupSmoothPath.h"
#include "Common_RTS_AI/StaticPath.h"
#include "Common_RTS_AI/Terrain.h"
#include "libdb/Db.h"
#include "libdb/EditorDb.h"
#include "libdb/ObjMan.h"
#include "Stats_B2_M1/Actions.h"
#include "Stats_B2_M1/ArtillerySetup.h"
#include "System/BinSaver.h"
#include "System/RandomGen.h"
#include "System/Streams.h"
#include "System/VFSOperations.h"
#include "System/WinVFS.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace
{
struct SFields
{
	std::function<void( IBinSaver & )> visit;

	int operator&( IBinSaver &saver )
	{
		visit( saver );
		return 0;
	}
};

class ArtilleryCaptureVisibility : public testing::TestWithParam<int>
{
	static std::filesystem::path directory;
	std::vector<CObj<NDb::IObjMan>> records;
	std::vector<CObj<CObjectBase>> objects;
	std::vector<SBinSaverExternalObject> external;
	CMemoryStream updaterState;

protected:
	CObj<CAIMap> map;
	CPtr<IAILogic> logic;
	CPtr<CUnitGuns> guns;
	CDBPtr<NDb::SMechUnitRPGStats> stats;
	NDb::SMechUnitRPGStats *artilleryStats = nullptr;
	CPtr<NDb::SUnitStatsModifier> modifier;

	CPtr<CFormation> crew;
	CPtr<CArtillery> artillery;
	CPtr<CSoldier> soldier;

	static void SetUpTestSuite()
	{
		// Load the real unit factories on Windows as well as ELF.
		ASSERT_EQ( CastToObjectBaseImpl<CTank>( nullptr, static_cast<void *>( nullptr ) ), nullptr );
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		directory = std::filesystem::temp_directory_path() / ( "obk2-artillery-visibility-" + std::to_string( stamp ) );
		ASSERT_TRUE( std::filesystem::create_directory( directory ) );
		std::filesystem::copy_file( ARTILLERY_CAPTURE_TYPES_FILE, directory / "types.xml" );
		const std::string path = directory.generic_string() + "/";
		NVFS::SetMainVFS( NVFS::CreateWinVFS( path ) );
		NVFS::SetMainFileCreator( NVFS::CreateWinFileCreator( path ) );
		ASSERT_TRUE( NDb::OpenDatabase( NVFS::GetMainVFS(), NVFS::GetMainFileCreator(), NDb::DATABASE_MODE_EDITOR ) );
	}

	static void TearDownTestSuite()
	{
		NDb::CloseDatabase();
		NVFS::SetMainVFS( nullptr );
		NVFS::SetMainFileCreator( nullptr );
		std::error_code error;
		std::filesystem::remove_all( directory, error );
	}

	template <class T>
	T *MakeObject( int nType )
	{
		T *object = dynamic_cast<T *>( NObjectFactory::MakeObject( nType ) );
		EXPECT_NE( object, nullptr );
		if ( object )
		{
			objects.push_back( object );
			external.emplace_back( int( external.size() + 1 ), object );
		}
		return object;
	}

	template <class T>
	T *MakeRecord( const char *type )
	{
		CObj<NDb::IObjMan> record = NDb::CreateNewObject( type );
		EXPECT_NE( record, nullptr );
		static unsigned nextRecord = 0;
		const std::string name = std::string( type ) + std::to_string( nextRecord++ ) + ".xdb";
		EXPECT_TRUE( NDb::AddNewObject( name, CDBID( name ), record ) );
		records.push_back( record );
		return dynamic_cast<T *>( record->GetObject() );
	}

	void LoadFields( CObjectBase *object, const std::function<void( IBinSaver & )> &visit )
	{
		CMemoryStream stream;
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &stream, SAVER_MODE_WRITE, external );
			SFields fields{ visit };
			saver->Add( 1, &fields );
		}
		stream.Seek( 0 );
		CPtr<IBinSaver> loader = CreateBinSaver( &stream, SAVER_MODE_READ, external );
		loader->AddPolymorphicBase( 1, object );
	}

	void SetUp() override
	{
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &updaterState, SAVER_MODE_WRITE );
			saver->Add( 1, &updater );
		}
		// Neither party has a rendering grid when the headless fixture applies its fog updates.
		CMemoryStream observerStream;
		int neutralParty = 2;
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &observerStream, SAVER_MODE_WRITE );
			saver->Add( 10, &neutralParty );
		}
		observerStream.Seek( 0 );
		{
			CPtr<IBinSaver> loader = CreateBinSaver( &observerStream, SAVER_MODE_READ );
			updater.operator&( *loader );
		}
		NSingleton::RegisterSingleton( new CCommonPathFinder(), CCommonPathFinder::tidTypeID );
		logic = MakeObject<IAILogic>( 0x1108D441 );
		NSingleton::RegisterSingleton( logic, IAILogic::tidTypeID );
		logic->SetNPlayers( 2 );
		logic->SetNetGame( true );
		theDipl.SetParty( 1, 1 );
		logic->SetMyDiplomacyInfo( GetParam(), GetParam() );
		map = new CAIMap( 64, 64, 32, 2, 16 );
		SetAIMap( map );
		units.Init();
		theWarFog.Init( 64, 64, 16, 2.0f );
		artillery = MakeObject<CArtillery>( AI_ARTILLERY );
		crew = MakeObject<CFormation>( 0x1108D498 );
		soldier = MakeObject<CSoldier>( AI_INFANTRY );
		guns = MakeObject<CUnitGuns>( 0x1108D4C7 );
		artillery->nUniqueID = 101;
		soldier->nUniqueID = 102;
		modifier = MakeRecord<NDb::SUnitStatsModifier>( "UnitStatsModifier" );
		objects.push_back( modifier.GetPtr() );
		external.emplace_back( 1000, modifier );
		artilleryStats = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
		artilleryStats->etype = NDb::RPG_TYPE_ART_GUN;
		artilleryStats->pActions = MakeRecord<NDb::SUnitActions>( "UnitActions" );
		artilleryStats->fSight = 4;
		stats = artilleryStats;
		uint8_t owner = 1 - GetParam();
		std::vector<CPtr<CSoldier>> soldiers{ soldier };
		LoadFields( crew,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 5, &owner );
									saver.Add( 24, &soldiers );
								} );
		SetVisibilitySnapshot( true, false );
	}

	void TearDown() override
	{
		theWarFog.Clear();
		updaterState.Seek( 0 );
		CPtr<IBinSaver> loader = CreateBinSaver( &updaterState, SAVER_MODE_READ );
		loader->Add( 1, &updater );
		units.Clear();
		NSingleton::UnRegisterSingleton( IAILogic::tidTypeID );
		objects.clear();
		SetAIMap( nullptr );
		NSingleton::UnRegisterSingleton( CCommonPathFinder::tidTypeID );
	}

	void SetVisibilitySnapshot( bool bGunVisible, bool bCrewVisible, bool bAlreadyOwned = false )
	{
		CUnitStatsModifiers modifiers;
		modifiers.Set( "test.fixture", modifier );
		// The gun has already been processed by visibility. Its new crew has a different cached value.
		uint8_t owner = crew->GetPlayer();
		uint8_t gunOwner = bAlreadyOwned ? owner : theDipl.GetNeutralPlayer();
		std::vector<int> gunVisibility{ bGunVisible, bGunVisible, false };
		std::vector<int> crewVisibility{ bCrewVisible, bCrewVisible, false };
		crewVisibility[owner] = true;
		std::vector<NTimer::STime> lastSeen( 3, 1 );
		std::vector<int> disappearing( 3, false );
		SFields ai{ [&]( IBinSaver &saver )
		            {
									saver.Add( 6, &gunOwner );
									saver.Add( 44, &disappearing );
									saver.Add( 46, &lastSeen );
									saver.Add( 51, &gunVisibility );
									saver.Add( 58, &modifiers );
								} };
		LoadFields( artillery,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 1, &ai );
									saver.Add( 2, &stats );
									saver.Add( 4, &guns );
								} );
		SFields soldierAI{ [&]( IBinSaver &saver )
		                   {
												 saver.Add( 6, &owner );
												 saver.Add( 51, &crewVisibility );
											 } };
		SFields soldierFields{ [&]( IBinSaver &saver ) { saver.Add( 1, &soldierAI ); } };
		LoadFields( soldier, [&]( IBinSaver &saver ) { saver.Add( 1, &soldierFields ); } );
		artillery->SetCurState( MakeObject<IUnitState>( 0x1508D494 ) );
	}

	// Use a hidden enemy so the real kill callback runs without voice or rendering services.
	CArtillery *MakeTarget( uint8_t player, float reward, NDb::SPersonalExpLevels *levels = nullptr )
	{
		auto *target = MakeObject<CArtillery>( AI_ARTILLERY );
		auto *targetStats = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
		targetStats->etype = NDb::RPG_TYPE_ART_GUN;
		targetStats->fExpPrice = reward;
		targetStats->pPersonalExpLevels = levels;
		CDBPtr<NDb::SMechUnitRPGStats> pointer = targetStats;
		std::vector<int> visibility( 3, false );
		SFields ai{ [&]( IBinSaver &saver )
		            {
									saver.Add( 6, &player );
									saver.Add( 51, &visibility );
								} };
		LoadFields( target,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 1, &ai );
									saver.Add( 2, &pointer );
								} );
		return target;
	}

	NDb::SPersonalExpLevels *MakeLevels()
	{
		auto *levels = MakeRecord<NDb::SPersonalExpLevels>( "PersonalExpLevels" );
		levels->levels.resize( 2 );
		for ( int i = 0; i < 2; ++i )
		{
			auto *bonus = MakeRecord<NDb::SUnitStatsModifier>( "UnitStatsModifier" );
			bonus->weaponDamage.fMultBonus = 2.0f + i;
			levels->levels[i].fExperience = 2.0f + i;
			levels->levels[i].pStatsBonus = bonus;
		}
		return levels;
	}

	void Reload( CObjectBase *object )
	{
		CMemoryStream stream;
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &stream, SAVER_MODE_WRITE, external );
			saver->AddPolymorphicBase( 1, object );
		}
		stream.Seek( 0 );
		CPtr<IBinSaver> loader = CreateBinSaver( &stream, SAVER_MODE_READ, external );
		loader->AddPolymorphicBase( 1, object );
	}

	void PrepareSoldierObserver()
	{
		auto *infantryStats = MakeRecord<NDb::SInfantryRPGStats>( "InfantryRPGStats" );
		infantryStats->fSight = 12;
		infantryStats->fSpyDiscoveryRange = 12;
		CDBPtr<NDb::SInfantryRPGStats> statsPointer = infantryStats;
		CUnitStatsModifiers modifiers;
		modifiers.Set( "test.fixture", modifier );
		SFields ai{ [&]( IBinSaver &saver ) { saver.Add( 58, &modifiers ); } };
		float ownSight = -1;
		SAIAngle maxAngle( 65535 );
		SFields infantry{ [&]( IBinSaver &saver )
		                  {
												saver.Add( 1, &ai );
												saver.Add( 4, &statsPointer );
												saver.Add( 9, &maxAngle );
												saver.Add( 10, &ownSight );
												saver.Add( 18, &crew );
											} };
		LoadFields( soldier, [&]( IBinSaver &saver ) { saver.Add( 1, &infantry ); } );
		soldier->SetVisionAngle( 32768 );
		ASSERT_TRUE( soldier->IsAlive() );
		ASSERT_EQ( soldier->GetFormation(), crew.GetPtr() );
	}

	void PlaceObserver( CAIUnit *unit, SVector tile )
	{
		// Load the completed movement without running pathfinding or the rendering world.
		CMemoryStream stream;
		CVec3 position( tile.x * AI_TILE_SIZE, tile.y * AI_TILE_SIZE, 0 );
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &stream, SAVER_MODE_WRITE );
			saver->Add( 9, &position );
			saver->Add( 10, &tile );
		}
		stream.Seek( 0 );
		CPtr<IBinSaver> loader = CreateBinSaver( &stream, SAVER_MODE_READ );
		unit->CBasePathUnit::operator&( *loader );
	}

	void CaptureAndCheckClient( bool bExpectedVisible )
	{
		// Exercise the real ownership transfer and crew attachment, before the queued serving command runs.
		artillery->SetCrew( crew, false );
		EXPECT_EQ( artillery->GetPlayer(), crew->GetPlayer() );
		for ( int party = 0; party < 3; ++party )
		{
			EXPECT_EQ( soldier->IsVisible( party ), artillery->IsVisible( party ) ) << party;
		}
		EXPECT_TRUE( soldier->IsVisible( crew->GetPlayer() ) );
		EXPECT_EQ( soldier->IsVisible( GetParam() ), bExpectedVisible );

		// Inspect the actual queued notifications without requiring the rendering world's terrain and models.
		CMemoryStream stream;
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &stream, SAVER_MODE_WRITE, external );
			saver->Add( 1, &updater );
		}
		stream.Seek( 0 );
		std::list<CPtr<CEventUpdater::CUpdateData>> pending;
		SFields fields{ [&]( IBinSaver &saver ) { saver.Add( 2, &pending ); } };
		CPtr<IBinSaver> loader = CreateBinSaver( &stream, SAVER_MODE_READ, external );
		loader->Add( 1, &fields );
		bool bCrewUpdate = false;
		bool bOwnershipUpdate = false;
		for ( const auto &update : pending )
		{
			if ( update->eUpdateType == ACTION_NOTIFY_CHANGE_VISIBILITY && update->pObj == soldier )
			{
				bCrewUpdate = true;
				EXPECT_EQ( update->nParam, int( bExpectedVisible ) );
			}
			if ( update->eUpdateType == ACTION_NOTIFY_UPDATE_DIPLOMACY && update->pObj == artillery )
			{
				bOwnershipUpdate = true;
				CObj<CEventUpdater::CUpdateData::IUpdateTransformer> transformer =
						MakeObject<CEventUpdater::CUpdateData::IUpdateTransformer>( 0x120B3347 );
				CPtr<SAIBasicUpdate> client = transformer->Transform( update, 0 );
				auto *diplomacy = dynamic_cast<SAIDiplomacyUpdate *>( client.GetPtr() );
				ASSERT_NE( diplomacy, nullptr );
				EXPECT_EQ( diplomacy->info.nPlayer, crew->GetPlayer() );
				EXPECT_EQ( diplomacy->info.eDiplomacy, EDI_ENEMY );
			}
		}
		EXPECT_TRUE( bCrewUpdate );
		EXPECT_TRUE( bOwnershipUpdate );
	}
};

std::filesystem::path ArtilleryCaptureVisibility::directory;

TEST_P( ArtilleryCaptureVisibility, SquadSharesEachKillOnceAndIgnoresFriendlyFire )
{
	auto *squad = MakeRecord<NDb::SSquadRPGStats>( "SquadRPGStats" );
	squad->pPersonalExpLevels = MakeLevels();
	CDBPtr<NDb::SSquadRPGStats> pointer = squad;
	CPtr<CSoldier> other = MakeObject<CSoldier>( AI_INFANTRY );
	std::vector<CPtr<CSoldier>> members{ soldier, other };
	uint8_t owner = crew->GetPlayer();
	LoadFields( crew,
	            [&]( IBinSaver &saver )
	            {
								saver.Add( 5, &owner );
								saver.Add( 8, &pointer );
								saver.Add( 24, &members );
							} );
	SFields ai{ [&]( IBinSaver &saver ) { saver.Add( 6, &owner ); } };
	SFields member{ [&]( IBinSaver &saver )
	                {
										saver.Add( 1, &ai );
										saver.Add( 18, &crew );
									} };
	for ( const CPtr<CSoldier> &unit : members )
	{
		LoadFields( unit, [&]( IBinSaver &saver ) { saver.Add( 1, &member ); } );
	}

	soldier->EnemyKilled( MakeTarget( owner, 5.0f ) );
	soldier->EnemyKilled( MakeTarget( GetParam(), 1.0f ) );
	EXPECT_EQ( soldier->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );
	// The squad owns the progress shown in the mission card, even before its first promotion.
	SAINotifyRPGStats progress;
	crew->GetRPGStats( &progress );
	EXPECT_EQ( progress.nPersonalExpLevel, 0 );
	EXPECT_FLOAT_EQ( progress.fPersonalExperience, 1.0f );
	Reload( crew );
	other->EnemyKilled( MakeTarget( GetParam(), 1.0f ) );
	EXPECT_EQ( soldier->GetStatsModifier()->weaponDamage.Get( 10 ), 20 );
	EXPECT_EQ( other->GetStatsModifier()->weaponDamage.Get( 10 ), 20 );
	EXPECT_EQ( artillery->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );

	// Splitting the squad temporarily replaces the active formation but keeps the original roster.
	CPtr<CFormation> temporary = MakeObject<CFormation>( 0x1108D498 );
	SFields detached{ [&]( IBinSaver &saver )
	                  {
											saver.Add( 1, &ai );
											saver.Add( 18, &temporary );
											saver.Add( 19, &crew );
										} };
	LoadFields( other, [&]( IBinSaver &saver ) { saver.Add( 1, &detached ); } );
	other->EnemyKilled( MakeTarget( GetParam(), 1.0f ) );
	EXPECT_EQ( soldier->GetStatsModifier()->weaponDamage.Get( 10 ), 30 );
	EXPECT_EQ( other->GetStatsModifier()->weaponDamage.Get( 10 ), 30 );
}

TEST_P( ArtilleryCaptureVisibility, TanksOfTheSameModelEarnRanksIndependently )
{
	auto *model = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
	model->pPersonalExpLevels = MakeLevels();
	CDBPtr<NDb::SMechUnitRPGStats> pointer = model;
	uint8_t owner = 1 - GetParam();
	SFields ai{ [&]( IBinSaver &saver ) { saver.Add( 6, &owner ); } };
	SFields vehicle{ [&]( IBinSaver &saver )
	                 {
										 saver.Add( 1, &ai );
										 saver.Add( 2, &pointer );
									 } };
	auto *first = MakeObject<CAIUnit>( AI_TANK );
	auto *second = MakeObject<CAIUnit>( AI_TANK );
	for ( auto *tank : { first, second } )
	{
		LoadFields( tank, [&]( IBinSaver &saver ) { saver.Add( 1, &vehicle ); } );
	}

	// Both tanks share the database record. Only the shooter should receive the promotion.
	first->EnemyKilled( MakeTarget( GetParam(), 2.0f ) );
	SAINotifyRPGStats veteran;
	SAINotifyRPGStats rookie;
	first->GetRPGStats( &veteran );
	second->GetRPGStats( &rookie );
	EXPECT_EQ( veteran.nPersonalExpLevel, 1 );
	EXPECT_EQ( rookie.nPersonalExpLevel, 0 );
	EXPECT_FLOAT_EQ( rookie.fPersonalExperience, 0.0f );
	EXPECT_EQ( first->GetStatsModifier()->weaponDamage.Get( 10 ), 20 );
	EXPECT_EQ( second->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );
}

TEST_P( ArtilleryCaptureVisibility, TransportCreditsOnlyEnemyPassengersStillAboard )
{
	SetVisibilitySnapshot( true, false, true );
	artilleryStats->pPersonalExpLevels = MakeLevels();
	auto *transport = MakeObject<CAITransportUnit>( AI_TRANSPORT_UNIT );
	auto *model = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
	model->fExpPrice = 1.0f;
	CDBPtr<NDb::SMechUnitRPGStats> pointer = model;
	uint8_t enemy = GetParam();
	std::vector<int> hidden( 3, false );
	SFields ai{ [&]( IBinSaver &saver )
	            {
								saver.Add( 6, &enemy );
								saver.Add( 51, &hidden );
							} };
	std::list<CPtr<CSoldier>> passengers;
	auto addPassenger = [&]( uint8_t player, CAIUnit *aboard )
	{
		auto *member = MakeObject<CSoldier>( AI_INFANTRY );
		auto *infantry = MakeRecord<NDb::SInfantryRPGStats>( "InfantryRPGStats" );
		infantry->fExpPrice = 0.5f;
		CDBPtr<NDb::SInfantryRPGStats> record = infantry;
		int inside = 2; // CSoldier::EOIO_TRANSPORT in the saved roster.
		SFields owner{ [&]( IBinSaver &saver ) { saver.Add( 6, &player ); } };
		SFields fields{ [&]( IBinSaver &saver )
		                {
											saver.Add( 1, &owner );
											saver.Add( 3, &inside );
											saver.Add( 4, &record );
										} };
		LoadFields( member, [&]( IBinSaver &saver ) { saver.Add( 1, &fields ); } );
		member->SetRestInside( true, aboard );
		passengers.push_back( member );
	};
	addPassenger( enemy, transport );
	addPassenger( enemy, transport );
	addPassenger( artillery->GetPlayer(), transport );
	addPassenger( enemy, MakeObject<CAITransportUnit>( AI_TRANSPORT_UNIT ) );
	SFields vehicle{ [&]( IBinSaver &saver )
	                 {
										 saver.Add( 1, &ai );
										 saver.Add( 2, &pointer );
										 saver.Add( 5, &passengers );
									 } };
	LoadFields( transport, [&]( IBinSaver &saver ) { saver.Add( 1, &vehicle ); } );

	// Follow the lethal hit sequence. The hull and two passengers together reach the first rank.
	artillery->EnemyKilled( transport );
	transport->SendNTotalKilledUnits( artillery->GetPlayer(), artillery );
	SAINotifyRPGStats progress;
	artillery->GetRPGStats( &progress );
	EXPECT_FLOAT_EQ( progress.fPersonalExperience, 2.0f );
	EXPECT_EQ( progress.nPersonalExpLevel, 1 );
}

TEST_P( ArtilleryCaptureVisibility, GunReportsPersonalProgressBetweenPromotions )
{
	SetVisibilitySnapshot( true, false, true );
	// Read a fresh snapshot like the RPG update transformer does for each notification.
	auto expectProgress = [&]( int rank, float experience )
	{
		SAINotifyRPGStats progress;
		artillery->GetRPGStats( &progress );
		EXPECT_EQ( progress.nObjUniqueID, artillery->GetUniqueId() );
		EXPECT_EQ( progress.nPersonalExpLevel, rank );
		EXPECT_FLOAT_EQ( progress.fPersonalExperience, experience );
	};

	expectProgress( -1, 0.0f );
	artilleryStats->pPersonalExpLevels = MakeLevels();
	expectProgress( 0, 0.0f );
	artillery->EnemyKilled( MakeTarget( GetParam(), 2.0f ) );
	expectProgress( 1, 2.0f );
	artillery->EnemyKilled( MakeTarget( GetParam(), 0.5f ) );
	expectProgress( 1, 2.5f );
}

TEST_P( ArtilleryCaptureVisibility, GunKeepsRankAcrossCrewReplacementAndReload )
{
	artilleryStats->pPersonalExpLevels = MakeLevels();
	artillery->SetCrew( crew, false );
	artillery->EnemyKilled( MakeTarget( GetParam(), 2.0f ) );
	EXPECT_EQ( artillery->GetStatsModifier()->weaponDamage.Get( 10 ), 20 );
	EXPECT_EQ( soldier->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );
	artillery->DelCrew();
	Reload( artillery );

	// A crew from the other party captures this gun. Another gun of the same model starts at zero.
	CPtr<CFormation> replacement = MakeObject<CFormation>( 0x1108D498 );
	uint8_t owner = GetParam();
	LoadFields( replacement, [&]( IBinSaver &saver ) { saver.Add( 5, &owner ); } );
	artillery->SetCrew( replacement, false );
	EXPECT_EQ( artillery->GetPlayer(), owner );
	EXPECT_EQ( artillery->GetStatsModifier()->weaponDamage.Get( 10 ), 20 );
	artillery->EnemyKilled( MakeTarget( 1 - owner, 1.0f ) );
	EXPECT_EQ( artillery->GetStatsModifier()->weaponDamage.Get( 10 ), 30 );

	auto *fresh = MakeObject<CArtillery>( AI_ARTILLERY );
	LoadFields( fresh, [&]( IBinSaver &saver ) { saver.Add( 2, &stats ); } );
	EXPECT_EQ( fresh->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );
}

TEST_P( ArtilleryCaptureVisibility, CarriedWeaponsDoNotAccumulateExperience )
{
	SetVisibilitySnapshot( true, false, true );
	artilleryStats->pPersonalExpLevels = MakeLevels();
	for ( const auto type : { NDb::RPG_TYPE_ART_MORTAR, NDb::RPG_TYPE_ART_HEAVY_MG } )
	{
		artilleryStats->etype = type;
		artillery->EnemyKilled( MakeTarget( GetParam(), 3.0f ) );
		EXPECT_EQ( artillery->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );
		SAINotifyRPGStats progress;
		artillery->GetRPGStats( &progress );
		EXPECT_EQ( progress.nPersonalExpLevel, -1 );
		EXPECT_FLOAT_EQ( progress.fPersonalExperience, 0.0f );
	}
}

TEST_P( ArtilleryCaptureVisibility, VisibleNeutralGunRevealsPreviouslyHiddenCrew )
{
	CaptureAndCheckClient( true );
}

TEST_P( ArtilleryCaptureVisibility, HiddenGunDoesNotRevealCrewToOpponent )
{
	SetVisibilitySnapshot( false, true );
	CaptureAndCheckClient( false );
}

TEST_P( ArtilleryCaptureVisibility, ReattachingCrewAlsoRefreshesVisibilityWithoutOwnershipChange )
{
	SetVisibilitySnapshot( true, false, true );
	CaptureAndCheckClient( true );
}

TEST_P( ArtilleryCaptureVisibility, ServingCrewWithdrawsPersonalSightAndRestoresItAtTheDetachPosition )
{
	const SVector captureTile( 16, 16 );
	const SVector destination( 44, 44 );
	const SVector beyondGunSight( 8, 0 );
	const int party = theDipl.GetNParty( crew->GetPlayer() );
	PrepareSoldierObserver();
	PlaceObserver( soldier, captureTile );
	PlaceObserver( artillery, captureTile );
	SWarFogUnitInfo info;
	soldier->GetFogInfo( &info );
	ASSERT_EQ( info.nRadius, 6 );
	ASSERT_EQ( info.vPos, SVector( 8, 8 ) );
	ASSERT_TRUE( info.sector.IsWholeCircle() );
	theWarFog.AddUnit( soldier->GetUniqueId(), info, party );
	artillery->SetCrew( crew, false );
	theWarFog.Segment();
	ASSERT_TRUE( theWarFog.IsTileVisible( captureTile + beyondGunSight, party ) );
	ASSERT_TRUE( theWarFog.IsUnitVisible( captureTile + beyondGunSight, party, true ) );

	// The stationary gun sees less far than its new gunner.
	CPtr<IUnitState> serving = MakeObject<IUnitState>( 0x1108D4BF );
	LoadFields( serving, [&]( IBinSaver &saver ) { saver.Add( 8, &artillery ); } );
	crew->SetCurState( serving );
	theWarFog.Segment();
	EXPECT_TRUE( theWarFog.IsTileVisible( captureTile, party ) );
	EXPECT_FALSE( theWarFog.IsTileVisible( captureTile + beyondGunSight, party ) );
	EXPECT_FALSE( theWarFog.IsUnitVisible( captureTile + beyondGunSight, party, true ) );

	PlaceObserver( soldier, destination );
	PlaceObserver( artillery, destination );
	soldier->WarFogChanged();
	artillery->WarFogChanged();
	theWarFog.Segment();
	EXPECT_FALSE( theWarFog.IsTileVisible( captureTile, party ) );
	EXPECT_TRUE( theWarFog.IsTileVisible( destination, party ) );
	EXPECT_FALSE( theWarFog.IsTileVisible( destination + beyondGunSight, party ) );

	crew->SetCurState( nullptr );
	theWarFog.Segment();
	EXPECT_TRUE( theWarFog.IsTileVisible( destination + beyondGunSight, party ) );
	EXPECT_TRUE( theWarFog.IsUnitVisible( destination + beyondGunSight, party, true ) );
	EXPECT_FALSE( theWarFog.IsTileVisible( captureTile, party ) );
}

TEST_P( ArtilleryCaptureVisibility, LoadedStationaryCrewWithdrawsLegacySightAtItsOldPosition )
{
	const SVector oldTile( 16, 16 );
	const int party = theDipl.GetNParty( crew->GetPlayer() );
	PrepareSoldierObserver();
	PlaceObserver( soldier, oldTile );
	SWarFogUnitInfo info;
	soldier->GetFogInfo( &info );
	theWarFog.AddUnit( soldier->GetUniqueId(), info, party );
	theWarFog.Segment();
	ASSERT_TRUE( theWarFog.IsTileVisible( oldTile, party ) );

	// Old saves can contain a fully applied observer at the capture point while the gunner is already elsewhere.
	PlaceObserver( soldier, SVector( 44, 44 ) );
	CPtr<IUnitState> serving = MakeObject<IUnitState>( 0x1108D4BF );
	SFields queue{ [&]( IBinSaver &saver ) { saver.Add( 2, &serving ); } };
	SFields common{ [&]( IBinSaver &saver ) { saver.Add( 3, &queue ); } };
	bool disabled = true;
	LoadFields( crew,
	            [&]( IBinSaver &saver )
	            {
								saver.Add( 1, &common );
								saver.Add( 9, &disabled );
							} );
	ASSERT_EQ( crew->GetState(), serving.GetPtr() );
	crew->Segment();
	theWarFog.Segment();
	EXPECT_FALSE( theWarFog.IsTileVisible( oldTile, party ) );
	EXPECT_FALSE( theWarFog.IsUnitVisible( oldTile, party, true ) );
}

INSTANTIATE_TEST_SUITE_P( BothHumanViewpoints, ArtilleryCaptureVisibility, testing::Values( 0, 1 ) );

// Use the same headless world to tick the artillery itself, including its action queue and updater.
class ArtillerySetup : public ArtilleryCaptureVisibility
{
	NTimer::STime savedTime = curTime;

protected:
	NDb::SAIGameConsts *constants = nullptr;
	NDb::SMechUnitRPGStats *timed = nullptr;

	void SetUp() override
	{
		ArtilleryCaptureVisibility::SetUp();
		constants = MakeRecord<NDb::SAIGameConsts>( "AIGameConsts" );
		ASSERT_NE( constants, nullptr );
		CDBPtr<NDb::SAIGameConsts> pointer = constants;
		// Finishing an order consults the unit's command queue and registers its rest state.
		CDecksSet<CObj<CAICommand>> queues( 128 );
		SFields members{ [&]( IBinSaver &saver ) { saver.Add( 1, &queues ); } };
		LoadFields( logic,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 2, &members );
									saver.Add( 20, &pointer );
								} );
		SetAIMap( map );
		curTime = 1000;
		theGroupLogic.Init( nullptr );

		timed = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
		ASSERT_NE( timed, nullptr );
		timed->etype = NDb::RPG_TYPE_ART_GUN;
		timed->pActions = stats->pActions;
		timed->nUninstallRotate = 510;
		timed->nUninstallTransport = 2840;
		stats = timed;
		CPtr<IAnimUnit> animation = MakeObject<IAnimUnit>( AI_ANIM_UNIT_MECH );
		animation->Init( artillery );
		CUnitStatsModifiers modifiers;
		modifiers.Set( "test.fixture", modifier );
		float hp = 100;
		float operable = 1;
		bool installed = true;
		EActionNotify none = ACTION_NOTIFY_NONE;
		std::vector<int> visible{ true, false, false };
		std::vector<int> disappearing( 3, false );
		std::vector<NTimer::STime> lastSeen( 3, curTime );
		SFields ai{ [&]( IBinSaver &saver )
		            {
									saver.Add( 15, &hp );
									saver.Add( 41, &animation );
									saver.Add( 44, &disappearing );
									saver.Add( 46, &lastSeen );
									saver.Add( 51, &visible );
									saver.Add( 58, &modifiers );
								} };
		LoadFields( artillery,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 1, &ai );
									saver.Add( 2, &stats );
									saver.Add( 4, &guns );
									saver.Add( 6, &none );
									saver.Add( 7, &none );
									saver.Add( 9, &installed );
									saver.Add( 16, &crew );
									saver.Add( 17, &operable );
								} );
		artillery->nUniqueID = 101;
		artillery->CBasePathUnit::Init( CVec3( 512, 512, 0 ), 0, map, nullptr, nullptr );
		artillery->SetCurState( MakeObject<IUnitState>( 0x1108D469 ) );
		ASSERT_TRUE( artillery->IsIdle() );
		ASSERT_TRUE( artillery->HasServeCrew() );
	}

	void TearDown() override
	{
		ArtilleryCaptureVisibility::TearDown();
		curTime = savedTime;
	}

	void Tick( int count = 1 )
	{
		for ( int i = 0; i < count; ++i )
		{
			curTime += SAIConsts::AI_SEGMENT_DURATION;
			artillery->Segment();
		}
	}

	void Pack( EActionNotify action )
	{
		artillery->InstallAction( action );
		// In fast mode activation and timer start share the same tick.
		Tick( constants->bCutSetupTimes ? 1 : 2 );
		Tick( 2 );
		EXPECT_TRUE( artillery->IsInInstallAction() );
		Tick(); // 510 ms completes at 600 ms.
		EXPECT_TRUE( artillery->IsUninstalled() );
	}
};

TEST_P( ArtillerySetup, FastSetupWaitsForMovementThenUsesTheConfiguredDuration )
{
	constants->bCutSetupTimes = true;
	// Resume the move state waiting for packing to finish. Its path is still idle.
	auto *move = MakeObject<IUnitState>( 0x1108D4A7 );
	LoadFields( move, [&]( IBinSaver &saver ) { saver.Add( 4, &artillery ); } );
	artillery->SetCurState( move );
	const auto calls = NRandom::GetRandomCallsCounter();
	Pack( ACTION_NOTIFY_UNINSTALL_MOVE );
	Tick();
	ASSERT_TRUE( artillery->IsUninstalled() );

	// Resume the same command at the end of its path so the real state reports arrival.
	int moving = 2; // EAMTS_MOVING
	LoadFields( move,
	            [&]( IBinSaver &saver )
	            {
								saver.Add( 2, &moving );
								saver.Add( 4, &artillery );
							} );
	Tick();
	ASSERT_TRUE( artillery->IsCurCmdFinished() );
	ASSERT_TRUE( artillery->IsInInstallAction() );
	EXPECT_EQ( NRandom::GetRandomCallsCounter(), calls );
	Tick( 2 ); // 400 ms since arrival.
	EXPECT_FALSE( artillery->IsInstalled() );
	Tick();
	EXPECT_TRUE( artillery->IsInstalled() );
	EXPECT_EQ( artillery->GetCurUninstallAction(), ACTION_NOTIFY_INSTALL_MOVE );
}

TEST_P( ArtillerySetup, FastSetupWaitsForTheTurnToFinish )
{
	constants->bCutSetupTimes = true;
	// A zero towing duration must not cancel the rotate timer during the transition to rest.
	timed->nUninstallTransport = 0;
	auto *turn = MakeObject<IUnitState>( 0x1108D4A8 );
	int packing = 1; // EATPS_UNINSTALLING
	CVec2 target( 612, 512 );
	LoadFields( turn,
	            [&]( IBinSaver &saver )
	            {
								saver.Add( 2, &packing );
								saver.Add( 3, &artillery );
								saver.Add( 5, &target );
							} );
	artillery->SetCurState( turn );
	Pack( ACTION_NOTIFY_UNINSTALL_ROTATE );
	Tick();
	ASSERT_TRUE( artillery->IsUninstalled() );
	Tick();
	EXPECT_TRUE( artillery->IsCurCmdFinished() );
	EXPECT_TRUE( artillery->IsInInstallAction() );
	Tick( 2 );
	EXPECT_FALSE( artillery->IsInstalled() );
	Tick();
	EXPECT_TRUE( artillery->IsInstalled() );
	EXPECT_EQ( artillery->GetCurUninstallAction(), ACTION_NOTIFY_INSTALL_ROTATE );
}

TEST_P( ArtillerySetup, FastSetupKeepsZeroDurationInstant )
{
	constants->bCutSetupTimes = true;
	timed->nUninstallRotate = 0;
	artillery->InstallAction( ACTION_NOTIFY_UNINSTALL_MOVE );
	Tick();
	ASSERT_TRUE( artillery->IsUninstalled() );
	Tick();
	EXPECT_TRUE( artillery->IsInstalled() );
	EXPECT_EQ( artillery->GetCurUninstallAction(), ACTION_NOTIFY_INSTALL_MOVE );
}

TEST_P( ArtillerySetup, FastSetupRepacksForAPathReceivedDuringDeployment )
{
	constants->bCutSetupTimes = true;
	Pack( ACTION_NOTIFY_UNINSTALL_MOVE );
	Tick();
	ASSERT_TRUE( artillery->IsInInstallAction() );
	auto *path = MakeObject<IStaticPath>( 0x3008CB00 );
	ASSERT_TRUE( artillery->SendAlongPath( path, VNULL2, true ) );
	Tick( 3 ); // Deployment finished, so the pending path now requires packing.
	EXPECT_EQ( artillery->GetCurUninstallAction(), ACTION_NOTIFY_INSTALL_MOVE );
	EXPECT_FALSE( artillery->IsIdle() );
	EXPECT_TRUE( artillery->IsInInstallAction() );
}

TEST_P( ArtillerySetup, DefaultChecksTheRandomDelayEveryIdleSegment )
{
	ASSERT_FALSE( constants->bCutSetupTimes );
	const auto calls = NRandom::GetRandomCallsCounter();
	Pack( ACTION_NOTIFY_UNINSTALL_ROTATE );
	Tick( 7 );
	EXPECT_TRUE( artillery->IsUninstalled() );
	EXPECT_EQ( NRandom::GetRandomCallsCounter() - calls, 8u );
	Tick( 3 );
	EXPECT_TRUE( artillery->IsInInstallAction() );
}

TEST_P( ArtillerySetup, FastSetupLeavesTransportPackedUntilExplicitlyDeployed )
{
	constants->bCutSetupTimes = true;
	artillery->InstallAction( ACTION_NOTIFY_UNINSTALL_TRANSPORT );
	Tick( 2 );
	Tick( 14 ); // 2800 ms is still short of the transport timer.
	ASSERT_TRUE( artillery->IsInInstallAction() );
	Tick( 2 );
	EXPECT_TRUE( artillery->IsUninstalled() );
}

INSTANTIATE_TEST_SUITE_P( BothHumanViewpoints, ArtillerySetup, testing::Values( 0, 1 ) );

class InfantryCrewTransfer : public ArtillerySetup
{
protected:
	CPtr<CFormation> source;
	CPtr<CSoldier> transferred;
	CPtr<CSoldier> remaining;
	CPtr<CAICommand> move;

	void PrepareTransfer( bool gunPresent = true, bool splitCrew = true, const CVec3 &center = CVec3( 400, 400, 0 ) )
	{
		// Resume the tick after the replacement crew was created, before the original men disappear.
		source = MakeObject<CFormation>( 0x1108D498 );
		transferred = MakeObject<CSoldier>( AI_INFANTRY );
		remaining = MakeObject<CSoldier>( AI_INFANTRY );
		std::vector<CPtr<CSoldier>> members{ transferred, remaining };
		auto *squad = MakeRecord<NDb::SSquadRPGStats>( "SquadRPGStats" );
		squad->formations.resize( 1 );
		CDBPtr<NDb::SSquadRPGStats> squadStats = squad;
		CArray1Bit available( 128 );
		available.FillZero();
		available.SetData( ACTION_COMMAND_MOVE_TO );
		uint8_t owner = crew->GetPlayer();
		LoadFields( source,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 4, &available );
									saver.Add( 5, &owner );
									saver.Add( 8, &squadStats );
									saver.Add( 24, &members );
								} );
		source->nUniqueID = 103;
		source->CBasePathUnit::Init( center, 0, map, nullptr, Singleton<CCommonPathFinder>() );
		auto *path = dynamic_cast<CGroupSmoothPath *>( source->GetSmoothPath() );
		ASSERT_NE( path, nullptr );
		path->AddGeometry( { SGeometryCellInfo( CVec2( 0, 16 ), -1 ), SGeometryCellInfo( CVec2( 0, -16 ), -1 ) } );
		auto *infantry = MakeRecord<NDb::SInfantryRPGStats>( "InfantryRPGStats" );
		auto *actions = MakeRecord<NDb::SUnitActions>( "UnitActions" );
		actions->availCommands.SetData( ACTION_COMMAND_MOVE_TO );
		actions->availCommands.SetData( ACTION_COMMAND_STOP );
		infantry->pActions = actions;
		infantry->fExpPrice = 0.5f;
		CDBPtr<NDb::SInfantryRPGStats> infantryStats = infantry;
		int id = 104;
		for ( CSoldier *member : members )
		{
			CPtr<CAIUnitInfoForGeneral> info = MakeObject<CAIUnitInfoForGeneral>( 0x1508D4AC );
			std::vector<int> visibility( 3, false );
			SFields ai{ [&]( IBinSaver &saver )
			            {
										saver.Add( 6, &owner );
										saver.Add( 32, &info );
										saver.Add( 51, &visibility );
									} };
			SFields fields{ [&]( IBinSaver &saver )
			                {
												saver.Add( 1, &ai );
												saver.Add( 4, &infantryStats );
												saver.Add( 6, &guns );
												saver.Add( 18, &source );
											} };
			LoadFields( member, [&]( IBinSaver &saver ) { saver.Add( 1, &fields ); } );
			member->nUniqueID = id++;
			member->CBasePathUnit::Init( center, 0, map, nullptr, Singleton<CCommonPathFinder>() );
			member->SetCurState( MakeObject<IUnitState>( 0x1915DB80 ) );
			ASSERT_TRUE( path->AddUnit( member, -1 ) );
		}

		auto *capture = MakeObject<IUnitState>( 0x1108D4C0 );
		std::vector<CPtr<CAIUnit>> used;
		if ( splitCrew )
		{
			used.push_back( transferred.GetPtr() );
		}
		CPtr<CArtillery> gun = gunPresent ? artillery.GetPtr() : nullptr;
		LoadFields( capture,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 3, &source );
									saver.Add( 4, &gun );
									saver.Add( 5, &used );
								} );
		source->SetCurState( capture );
		move = MakeObject<CAICommand>( 0x1108D44D );
		move->ToUnitCmd() = SAIUnitCmd( ACTION_COMMAND_MOVE_TO, CVec2( 900, 400 ) );
		ASSERT_TRUE( transferred->IsAlive() );
		ASSERT_FALSE( source->IsCurCmdFinished() );
	}

	void StartReplacement()
	{
		// This formation only accepts move orders. The original squad already requested capture.
		timed->gunners.resize( 1 );
		timed->gunners[0].gunners.push_back( VNULL2 );
		artillery->DelCrew();
		artillery->StartCrewApproach( source );
		ASSERT_EQ( artillery->GetCapturedUnit(), source.GetPtr() );
		ASSERT_FALSE( artillery->HasServeCrew() );
		ASSERT_NE( source->GetState(), nullptr );
		ASSERT_EQ( source->GetState()->GetName(), EUSN_GUN_CAPTURE );
		ASSERT_FALSE( source->IsCurCmdFinished() );
		ASSERT_EQ( source->GetNextCommand(), nullptr );
	}
};

TEST_P( InfantryCrewTransfer, DestroyedGunCreditsEachServingSoldierOnce )
{
	ASSERT_NO_FATAL_FAILURE( PrepareTransfer( true, false ) );
	auto *shooter = MakeTarget( GetParam(), 0.0f, MakeLevels() );
	auto *gun = MakeTarget( source->GetPlayer(), 1.0f );
	LoadFields( gun, [&]( IBinSaver &saver ) { saver.Add( 16, &source ); } );
	// Resume after the hull reached zero HP. The first death changes the live crew roster.
	ASSERT_EQ( gun->GetHitPoints(), 0.0f );
	shooter->EnemyKilled( gun );
	gun->TakeDamage( 0.0f, nullptr, shooter->GetPlayer(), shooter );
	SAINotifyRPGStats progress;
	shooter->GetRPGStats( &progress );
	EXPECT_FLOAT_EQ( progress.fPersonalExperience, 2.0f );
	EXPECT_EQ( progress.nPersonalExpLevel, 1 );
}

TEST_P( InfantryCrewTransfer, ReplacementStartsPathToVacantGun )
{
	map->GetTerrain()->FinishInitMode();
	ASSERT_NO_FATAL_FAILURE( PrepareTransfer( true, false ) );
	ASSERT_NO_FATAL_FAILURE( StartReplacement() );
	ASSERT_NE( source->GetCenterTile(), artillery->GetCenterTile() );
	// Tick just the capture state so the group path has not advanced yet.
	source->GetState()->Segment();
	EXPECT_FALSE( source->IsCurCmdFinished() );
	EXPECT_FALSE( source->GetSmoothPath()->IsFinished() );
	EXPECT_EQ( artillery->GetCapturedUnit(), source.GetPtr() );
	EXPECT_FALSE( artillery->HasServeCrew() );
}

TEST_P( InfantryCrewTransfer, InterruptedReplacementReleasesGun )
{
	ASSERT_NO_FATAL_FAILURE( PrepareTransfer( true, false ) );
	ASSERT_NO_FATAL_FAILURE( StartReplacement() );
	source->UnitCommand( move, false, false );
	EXPECT_EQ( artillery->GetCapturedUnit(), nullptr );
	EXPECT_FALSE( artillery->HasServeCrew() );
	EXPECT_EQ( source->GetNextCommand(), move.GetPtr() );
}

TEST_P( InfantryCrewTransfer, ReplacementOnGunTileTakesOverWithoutAnotherCaptureOrder )
{
	ASSERT_NO_FATAL_FAILURE( PrepareTransfer( true, false, artillery->GetCenter() ) );
	ASSERT_NO_FATAL_FAILURE( StartReplacement() );
	ASSERT_EQ( source->GetCenterTile(), artillery->GetCenterTile() );
	source->Segment();
	source->Segment();
	EXPECT_EQ( artillery->GetCrew(), source.GetPtr() );
	EXPECT_EQ( artillery->GetCapturedUnit(), nullptr );
	EXPECT_EQ( artillery->GetPlayer(), source->GetPlayer() );
}

TEST_P( InfantryCrewTransfer, LegacyMoveCanInterruptBeforeRemoval )
{
	ASSERT_FALSE( constants->bDisableInfantryDuplication );
	ASSERT_NO_FATAL_FAILURE( PrepareTransfer() );
	source->UnitCommand( move, false, false );
	EXPECT_TRUE( source->IsCurCmdFinished() );
	EXPECT_EQ( source->GetNextCommand(), move.GetPtr() );
	EXPECT_EQ( source->Size(), 2 );
	EXPECT_TRUE( transferred->IsAlive() );
}

TEST_P( InfantryCrewTransfer, MoveWaitsForRemovalAndKeepsTheRemainingSoldier )
{
	constants->bDisableInfantryDuplication = true;
	ASSERT_NO_FATAL_FAILURE( PrepareTransfer() );
	source->UnitCommand( move, false, false );
	EXPECT_FALSE( source->IsCurCmdFinished() );
	source->Segment();
	EXPECT_TRUE( source->IsCurCmdFinished() );
	EXPECT_EQ( source->GetNextCommand(), move.GetPtr() );
	EXPECT_FALSE( transferred->IsAlive() );
	ASSERT_EQ( source->Size(), 1 );
	EXPECT_EQ( ( *source )[0], remaining.GetPtr() );
	EXPECT_TRUE( remaining->IsAlive() );
	EXPECT_TRUE( soldier->IsAlive() );
	source->Segment();
	EXPECT_EQ( source->GetCurCmd(), move.GetPtr() );
	EXPECT_EQ( source->GetState()->GetName(), EUSN_MOVE );
}

TEST_P( InfantryCrewTransfer, LosingTheGunDoesNotUndoAnExistingSplit )
{
	constants->bDisableInfantryDuplication = true;
	ASSERT_NO_FATAL_FAILURE( PrepareTransfer( false ) );
	source->Segment();
	EXPECT_FALSE( transferred->IsAlive() );
	EXPECT_EQ( source->Size(), 1 );
}

TEST_P( InfantryCrewTransfer, WholeSquadCaptureRemainsInterruptible )
{
	constants->bDisableInfantryDuplication = true;
	ASSERT_NO_FATAL_FAILURE( PrepareTransfer( true, false ) );
	source->UnitCommand( move, false, false );
	EXPECT_TRUE( source->IsCurCmdFinished() );
	EXPECT_EQ( source->GetNextCommand(), move.GetPtr() );
	EXPECT_EQ( source->Size(), 2 );
}

INSTANTIATE_TEST_SUITE_P( BothHumanViewpoints, InfantryCrewTransfer, testing::Values( 0, 1 ) );

TEST( ArtilleryAnimation, PushAndRotateUseTheSameDurationInBothDirections )
{
	for ( auto action : { ACTION_NOTIFY_INSTALL_MOVE,
	                      ACTION_NOTIFY_UNINSTALL_MOVE,
	                      ACTION_NOTIFY_INSTALL_ROTATE,
	                      ACTION_NOTIFY_UNINSTALL_ROTATE } )
	{
		EXPECT_FLOAT_EQ( GetArtillerySetupTime( action, 2.84f, 0.51f ), 0.51f );
	}
	for ( auto action : { ACTION_NOTIFY_INSTALL_TRANSPORT, ACTION_NOTIFY_UNINSTALL_TRANSPORT } )
	{
		EXPECT_FLOAT_EQ( GetArtillerySetupTime( action, 2.84f, 0.51f ), 2.84f );
	}
}
} // namespace
