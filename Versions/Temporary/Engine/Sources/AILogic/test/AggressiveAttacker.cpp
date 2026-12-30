#include "../stdafx.h"

#include "../AIClassesID.h"
#include "../AnimUnit.h"
#include "../AntiArtillery.h"
#include "../AntiArtilleryManager.h"
#include "../Artillery.h"
#include "../Aviation.h"
#include "../B2AI.h"
#include "../Building.h"
#include "../Commands.h"
#include "../DBAIConsts.h"
#include "../Diplomacy.h"
#include "../ExecutorContainer.h"
#include "../Formation.h"
#include "../GlobalObjects.h"
#include "../GlobalWarFog.h"
#include "../GroupLogic.h"
#include "../Guns.h"
#include "../Shell.h"
#include "../ShootEstimator.h"
#include "../ShootEstimatorInternal.h"
#include "../Soldier.h"
#include "../StatesFactory.h"
#include "../StaticMembers.h"
#include "../Technics.h"
#include "../Turret.h"
#include "../UnitCreation.h"
#include "../UnitGuns.h"
#include "../Units.h"
#include "../UnitStates.h"
#include "Common_RTS_AI/AIMap.h"
#include "Common_RTS_AI/CommonPathFinder.h"
#include "Common_RTS_AI/PathFinder.h"
#include "Common_RTS_AI/StandartSmoothPath.h"
#include "Common_RTS_AI/Terrain.h"
#include "libdb/Db.h"
#include "libdb/EditorDb.h"
#include "libdb/ObjMan.h"
#include "System/VFSOperations.h"
#include "System/WinVFS.h"

#include <chrono>
#include <filesystem>
#include <fstream>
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

class AggressiveAttacker : public testing::Test
{
	static std::filesystem::path directory;
	std::vector<CObj<NDb::IObjMan>> records;
	std::vector<CObj<CObjectBase>> objects;
	std::vector<SBinSaverExternalObject> external;
	CObj<CAIMap> map;
	CObj<NDb::SUnitStatsModifier> modifier;
	CPtr<CUnitGuns> guns;
	CPtr<CUnitGuns> emptyGuns;
	CDBPtr<NDb::SMechUnitRPGStats> stats;
	CDBPtr<NDb::SMechUnitRPGStats> aircraftStats;
	CDBPtr<NDb::SInfantryRPGStats> infantryStats;

protected:
	CPtr<IUnitState> rest;
	std::vector<CObj<CTurret>> ownerTurrets;
	NDb::SExtendedStats *extended = nullptr;
	NDb::SWeaponRPGStats *weapon = nullptr;
	CPtr<CAIUnit> owner;
	CPtr<CAIUnit> enemy;
	CPtr<CBasicGun> gun;
	CPtr<SCommonGunInfo> ammo;
	CPtr<IShootEstimator> estimator;
	CPtr<IAnimUnit> ownerAnimation;
	std::list<CPtr<CAIUnit>> cachedTargets;
	NTimer::STime cacheDuration = 10000;

	virtual int GetOwnerType() const
	{
		return AI_TANK;
	}

	virtual int GetGunCeiling() const
	{
		return 0;
	}

	virtual bool UsesArtilleryGun() const
	{
		return false;
	}

	static void SetUpTestSuite()
	{
		ASSERT_EQ( CastToObjectBaseImpl<CTank>( nullptr, static_cast<void *>( nullptr ) ), nullptr );
		const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		directory = std::filesystem::temp_directory_path() / ( "obk2-aggressive-attacker-" + std::to_string( stamp ) );
		ASSERT_TRUE( std::filesystem::create_directory( directory ) );
		std::filesystem::copy_file( AGGRESSIVE_ATTACKER_TYPES_FILE, directory / "types.xml" );
		std::ofstream( directory / "legacy-constants.xdb" ) << "<AIGameConsts/>";
		std::ofstream( directory / "entrenchment-constants.xdb" )
				<< "<AIGameConsts><DisableEntrenchmentReloadSlowdown>true</DisableEntrenchmentReloadSlowdown>"
					 "</AIGameConsts>";
		const std::string path = directory.generic_string() + "/";
		NVFS::SetMainVFS( NVFS::CreateWinVFS( path ) );
		NVFS::SetMainFileCreator( NVFS::CreateWinFileCreator( path ) );
		ASSERT_TRUE( NDb::OpenDatabase( NVFS::GetMainVFS(), NVFS::GetMainFileCreator(), NDb::DATABASE_MODE_EDITOR ) );
		ASSERT_TRUE( NDb::RegisterResourceFile( "legacy-constants.xdb" ) );
		ASSERT_TRUE( NDb::RegisterResourceFile( "entrenchment-constants.xdb" ) );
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
	T *MakeRecord( const char *type )
	{
		CObj<NDb::IObjMan> record = NDb::CreateNewObject( type );
		if ( !record )
		{
			ADD_FAILURE() << type;
			return nullptr;
		}
		static unsigned nextRecord = 0;
		const std::string name = std::string( type ) + std::to_string( nextRecord++ ) + ".xdb";
		EXPECT_TRUE( NDb::AddNewObject( name, CDBID( name ), record ) );
		records.push_back( record );
		return dynamic_cast<T *>( record->GetObject() );
	}

	void KeepObject( CObjectBase *object )
	{
		objects.push_back( object );
		external.emplace_back( int( external.size() + 1 ), object );
	}

	const std::vector<SBinSaverExternalObject> &GetExternalObjects() const
	{
		return external;
	}

	template <class T>
	T *MakeObject( int type )
	{
		T *object = dynamic_cast<T *>( NObjectFactory::MakeObject( type ) );
		EXPECT_NE( object, nullptr );
		if ( object )
		{
			KeepObject( object );
		}
		return object;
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

	void RoundTrip( CObjectBase *object )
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

	void InspectFields( CObjectBase *object, const std::function<void( IBinSaver & )> &visit )
	{
		CMemoryStream stream;
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &stream, SAVER_MODE_WRITE, external );
			saver->AddPolymorphicBase( 1, object );
		}
		stream.Seek( 0 );
		CPtr<IBinSaver> loader = CreateBinSaver( &stream, SAVER_MODE_READ, external );
		SFields fields{ visit };
		loader->Add( 1, &fields );
	}

	void PlaceUnit( CAIUnit *unit,
	                float distance = 0,
	                bool visible = true,
	                uint8_t player = 1,
	                CAICommand *command = nullptr,
	                bool entrenched = false,
	                const NDb::SMechUnitRPGStats *customStats = nullptr )
	{
		// Load real units without starting movement, graphics or mission scripts.
		const bool aircraft = dynamic_cast<CAviation *>( unit ) != nullptr;
		CDBPtr<NDb::SMechUnitRPGStats> unitStats = aircraft ? aircraftStats : stats;
		if ( customStats )
		{
			unitStats = customStats;
		}
		CVec3 position( 80, 80 + distance, aircraft ? 40 : 0 );
		SVector tile( int( position.x / SConsts::TILE_SIZE ), int( position.y / SConsts::TILE_SIZE ) );
		SAIAngle direction( 0 );
		bool idle = true;
		float hp = dynamic_cast<CSoldier *>( unit ) ? 10 : 100;
		CPtr<CAICommand> current = command;
		CUnitStatsModifiers modifiers;
		modifiers.Set( "test.fixture", modifier );
		std::vector<int> visibility{ visible ? 1 : 0, 1, 0 };
		uint8_t visibilityIndex = visible ? 1 : 0;
		CPtr<CUnitGuns> unitGuns = unit == owner ? guns : emptyGuns;
		CPtr<IAnimUnit> animation = unit == owner ? ownerAnimation : nullptr;
		SFields path{ [&]( IBinSaver &saver )
		              {
										saver.Add( 3, &direction );
										saver.Add( 4, &direction );
										saver.Add( 9, &position );
										saver.Add( 10, &tile );
										saver.Add( 16, &idle );
									} };
		SFields queue{ [&]( IBinSaver &saver )
		               {
										 saver.Add( 2, &rest );
										 saver.Add( 4, &current );
									 } };
		SFields common{ [&]( IBinSaver &saver )
		                {
											saver.Add( 3, &queue );
											saver.Add( 16, &estimator );
											saver.Add( 20, &path );
										} };
		SFields ai{ [&]( IBinSaver &saver )
		            {
									saver.Add( 1, &common );
									saver.Add( 6, &player );
									saver.Add( 15, &hp );
									saver.Add( 41, &animation );
									saver.Add( 51, &visibility );
									saver.Add( 52, &visibilityIndex );
									saver.Add( 58, &modifiers );
									saver.Add( 71, &cachedTargets );
									saver.Add( 73, &cacheDuration );
									saver.Add( 74, &entrenched );
								} };
		SFields mechanical{ [&]( IBinSaver &saver )
		                    {
													saver.Add( 1, &ai );
													saver.Add( 2, &unitStats );
													saver.Add( 3, &unitGuns );
													if ( unit == owner )
													{
														saver.Add( 4, &ownerTurrets );
													}
												} };
		if ( dynamic_cast<CSoldier *>( unit ) )
		{
			SAIAngle maxAngle( 65535 );
			SFields soldier{ [&]( IBinSaver &saver )
			                 {
												 saver.Add( 1, &ai );
												 saver.Add( 4, &infantryStats );
												 saver.Add( 6, &unitGuns );
												 saver.Add( 9, &maxAngle );
											 } };
			LoadFields( unit, [&]( IBinSaver &saver ) { saver.Add( 1, &soldier ); } );
		}
		else if ( dynamic_cast<CArtillery *>( unit ) )
		{
			bool installed = true;
			float operable = 1;
			EActionNotify installAction = ACTION_NOTIFY_NONE;
			LoadFields( unit,
			            [&]( IBinSaver &saver )
			            {
										saver.Add( 1, &ai );
										saver.Add( 2, &unitStats );
										saver.Add( 4, &unitGuns );
										saver.Add( 6, &installAction );
										saver.Add( 7, &installAction );
										saver.Add( 8, &installAction );
										saver.Add( 9, &installed );
										saver.Add( 17, &operable );
									} );
		}
		else
		{
			LoadFields( unit,
			            [&]( IBinSaver &saver )
			            {
										saver.Add( 1, &mechanical );
										if ( aircraft )
										{
											saver.Add( 2, &unitStats );
											saver.Add( 7, &position );
										}
									} );
		}
		unit->SetBehaviourFire( SBehaviour::EFAtWill );
	}

	NDb::SInfantryRPGStats *MakeInfantryStats()
	{
		auto *soldierStats = MakeRecord<NDb::SInfantryRPGStats>( "InfantryRPGStats" );
		soldierStats->etype = NDb::RPG_TYPE_SOLDIER;
		soldierStats->fMaxHP = 10;
		soldierStats->fPrice = 10;
		soldierStats->fSmallAABBCoeff = 1;
		soldierStats->vAABBHalfSize = CVec2( 2, 2 );
		infantryStats = soldierStats;
		return soldierStats;
	}

	CAIUnit *MakeInfantry( float distance )
	{
		MakeInfantryStats();
		CAIUnit *soldier = MakeObject<CAIUnit>( AI_INFANTRY );
		PlaceUnit( soldier, distance );
		return soldier;
	}

	CAIUnit *MakeAircraft( float distance )
	{
		if ( !aircraftStats )
		{
			auto *planeStats = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
			planeStats->etype = NDb::RPG_TYPE_AVIA_FIGHTER;
			planeStats->fMaxHP = 100;
			planeStats->fPrice = 100;
			planeStats->vAABBHalfSize = CVec2( 4, 8 );
			aircraftStats = planeStats;
		}
		CAIUnit *plane = MakeObject<CAIUnit>( AI_AVIATION );
		PlaceUnit( plane, distance );
		return plane;
	}

	void SetUp() override
	{
		NSingleton::RegisterSingleton( MakeObject<IAILogic>( 0x1108D441 ), IAILogic::tidTypeID );
		NSingleton::RegisterSingleton( new CCommonPathFinder(), CCommonPathFinder::tidTypeID );
		map = new CAIMap( 256, 256, 32, 2, 16 );
		SetAIMap( map );
		units.Init();
		theDipl.SetNPlayers( 2 );
		theDipl.SetParty( 1, 1 );
		modifier = MakeRecord<NDb::SUnitStatsModifier>( "UnitStatsModifier" );
		external.emplace_back( 1000, modifier );
		owner = MakeObject<CAIUnit>( GetOwnerType() );
		// Real firing paths update the owner animation in both fixture families.
		ownerAnimation = MakeObject<IAnimUnit>( AI_ANIM_UNIT_MECH );
		ownerAnimation->Init( owner );
		enemy = MakeObject<CAIUnit>( AI_TANK );
		rest = MakeObject<IUnitState>( 0x1508D494 );
		guns = MakeObject<CUnitGuns>( 0x1108D4C7 );
		emptyGuns = MakeObject<CUnitGuns>( 0x1108D4C7 );
		gun = MakeObject<CBasicGun>( 0x1108D4B5 );
		ammo = MakeObject<SCommonGunInfo>( 0x1108D4C9 );
		estimator = MakeObject<IShootEstimator>( 0x1108D4DF );
		auto *unitStats = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
		extended = MakeRecord<NDb::SExtendedStats>( "ExtendedStats" );
		weapon = MakeRecord<NDb::SWeaponRPGStats>( "WeaponRPGStats" );
		ASSERT_NE( unitStats, nullptr );
		ASSERT_NE( extended, nullptr );
		ASSERT_NE( weapon, nullptr );
		unitStats->etype = NDb::RPG_TYPE_ARM_MEDIUM;
		unitStats->fSight = 1;
		unitStats->fSpeed = 10;
		unitStats->fRotateSpeed = 1;
		unitStats->fMaxHP = 100;
		unitStats->fPrice = 100;
		unitStats->vAABBHalfSize = CVec2( 4, 8 );
		auto *actions = MakeRecord<NDb::SUnitActions>( "UnitActions" );
		actions->availCommands.SetData( ACTION_COMMAND_ATTACK_UNIT );
		actions->availCommands.SetData( ACTION_COMMAND_GUARD );
		unitStats->pActions = actions;
		unitStats->pExtendedStats = extended;
		unitStats->platforms.resize( 1 );
		unitStats->platforms[0].guns.resize( 1 );
		unitStats->platforms[0].guns[0].pWeapon = weapon;
		stats = unitStats;
		weapon->fRangeMin = 10;
		weapon->fRangeMax = 160;
		weapon->nAmmoPerBurst = 1;
		weapon->nCeiling = GetGunCeiling();
		weapon->shells.resize( 1 );
		weapon->shells[0].etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_HOWITZER;
		weapon->shells[0].fDamagePower = 30;
		weapon->shells[0].nPiercing = 100;
		weapon->shells[0].nPiercingRandom = 10;
		ammo->nAmmo = 10;
		CDBPtr<NDb::SWeaponRPGStats> weaponPointer = weapon;
		int gunType = IGunsFactory::VIS_CML_BALLIST_GUN;
		SFields gunStats{ [&]( IBinSaver &saver ) { saver.Add( 2, &weaponPointer ); } };
		SFields basicGun{ [&]( IBinSaver &saver )
		                  {
												saver.Add( 1, &gunStats );
												saver.Add( 7, &gunType );
												saver.Add( 13, &owner );
												saver.Add( 15, &ammo );
											} };
		LoadFields( gun, [&]( IBinSaver &saver ) { saver.Add( 1, &basicGun ); } );
		std::vector<CObj<CBasicGun>> gunArray{ gun.GetPtr() };
		std::vector<CPtr<SCommonGunInfo>> commonGuns{ ammo };
		std::vector<int> beginnings{ 0, 1 };
		int count = 1;
		bool antiAircraft = weapon->nCeiling > 0;
		SFields gunCollection{ [&]( IBinSaver &saver )
		                       {
														 saver.Add( 2, &weapon->fRangeMax );
														 saver.Add( 3, &antiAircraft );
														 saver.Add( 4, &commonGuns );
														 saver.Add( 5, &gunArray );
														 saver.Add( 6, &beginnings );
														 saver.Add( 7, &count );
													 } };
		// This is a regular vehicle gun; artillery-only selection has separate range restrictions.
		int artilleryGun = UsesArtilleryGun() ? 0 : -1;
		LoadFields( guns,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 1, &gunCollection );
									saver.Add( 2, &artilleryGun );
								} );
		CDBPtr<NDb::SUnitBaseRPGStats> ratingStats = unitStats;
		LoadFields( estimator,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 2, &owner );
									saver.Add( 11, &ratingStats );
								} );
		PlaceUnit( owner, 0, true, 0 );
		PlaceUnit( enemy, 100 );
		extended->bAggressiveAttacker = true;
	}

	void TearDown() override
	{
		units.Clear();
		CLinkObject::Clear();
		NSingleton::UnRegisterSingleton( IAILogic::tidTypeID );
		objects.clear();
		SetAIMap( nullptr );
		NSingleton::UnRegisterSingleton( CCommonPathFinder::tidTypeID );
	}

	void ExpectTarget( CAIUnit *target )
	{
		SCOPED_TRACE( testing::Message() << "distance=" << fabs( enemy->GetCenterPlain() - owner->GetCenterPlain() )
		                                 << " height=" << enemy->GetZ() << " ceiling=" << weapon->nCeiling
		                                 << " ammo=" << ammo->nAmmo << " player=" << int( enemy->GetPlayer() )
		                                 << " visible=" << enemy->IsVisible( 0 ) );
		estimator->Reset( nullptr, false, 0 );
		estimator->AddUnit( enemy );
		EXPECT_EQ( estimator->GetBestUnit(), target );
		EXPECT_EQ( estimator->GetBestGun(), target ? gun.GetPtr() : nullptr );
	}

	void InitializeAuthoredGuns()
	{
		guns = MakeObject<CUnitGuns>( owner->IsInfantry() ? 0x1108D4C8 : 0x1108D4C7 );
		PlaceUnit( owner, 0, true, 0 );
		guns->Init( owner );
		for ( int i = 0; i < guns->GetNGuns(); ++i )
		{
			KeepObject( guns->GetGun( i ) );
		}
	}

	// Entrenchment and command origin are independent fixture inputs.
	IUnitState *StartAutomaticAttack( bool stationary = true, bool entrenched = false, bool fromAI = true )
	{
		CPtr<CAICommand> command = MakeObject<CAICommand>( 0x1108D44D );
		command->ToUnitCmd().nCmdType = ACTION_COMMAND_ATTACK_UNIT;
		command->ToUnitCmd().nObjectID = 123;
		command->SetFromAI( fromAI );
		if ( stationary )
		{
			command->SetStationaryAutoAttack();
		}
		enemy->nUniqueID = 123;
		enemy->Mem2UniqueIdObjs();
		PlaceUnit( owner, 0, true, owner->GetPlayer(), command, entrenched );
		IUnitState *attack = owner->GetStatesFactory()->ProduceState( owner, command );
		EXPECT_NE( attack, nullptr );
		if ( attack )
		{
			objects.push_back( attack );
			external.emplace_back( int( external.size() + 1 ), attack );
			owner->SetCurState( attack );
		}
		return attack;
	}

	void ExpectStationaryFiring( IUnitState *attack )
	{
		CMemoryStream stream;
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &stream, SAVER_MODE_WRITE, external );
			saver->AddPolymorphicBase( 1, attack );
		}
		int phase = -1;
		bool allowMove = true;
		bool stationary = false;
		CPtr<CBasicGun> selectedGun;
		SFields fields{ [&]( IBinSaver &saver )
		                {
											saver.Add( 3, &phase );
											saver.Add( 20, &selectedGun );
											saver.Add( 23, &allowMove );
											saver.Add( 24, &stationary );
										} };
		stream.Seek( 0 );
		CPtr<IBinSaver> loader = CreateBinSaver( &stream, SAVER_MODE_READ, external );
		loader->Add( 1, &fields );
		EXPECT_EQ( phase, 4 ); // ESAS_SIMPLE_FIRING, never a movement state.
		EXPECT_EQ( selectedGun.GetPtr(), gun.GetPtr() );
		EXPECT_FALSE( allowMove );
		EXPECT_TRUE( stationary );
	}

	void SetExplicitWait()
	{
		bool wait = true;
		NTimer::STime until = 10000;
		SFields base{ [&]( IBinSaver &saver )
		              {
										saver.Add( 8, &wait );
										saver.Add( 9, &until );
									} };
		LoadFields( rest, [&]( IBinSaver &saver ) { saver.Add( 1, &base ); } );
	}

	void PrepareGuard( bool entrenched = false )
	{
		theGroupLogic.Init( nullptr );
		CPtr<CAICommand> command = MakeObject<CAICommand>( 0x1108D44D );
		command->ToUnitCmd().nCmdType = ACTION_COMMAND_GUARD;
		PlaceUnit( owner, 0, true, 0, command, entrenched );
		owner->nUniqueID = 1;
		enemy->nUniqueID = 123;
		LoadFields( rest, [&]( IBinSaver &saver ) { saver.Add( 2, &owner ); } );
		CDecksSet<CObj<CAICommand>> queues( 128 );
		SFields fields{ [&]( IBinSaver &saver ) { saver.Add( 1, &queues ); } };
		CMemoryStream stream;
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &stream, SAVER_MODE_WRITE, external );
			saver->Add( 1, &fields );
		}
		stream.Seek( 0 );
		CPtr<IBinSaver> loader = CreateBinSaver( &stream, SAVER_MODE_READ, external );
		CStaticMembers members;
		loader->Add( 1, &members );
		enemy->Mem2UniqueIdObjs();
	}
};

std::filesystem::path AggressiveAttacker::directory;

class TankBuildingAttack : public AggressiveAttacker
{
protected:
	static constexpr int nTankParty = 1;
	const SVector bunkerTile{ 32, 40 };
	CPtr<IUnitState> attack;

	void SetUp() override
	{
		AggressiveAttacker::SetUp();
		theWarFog.Init( 256, 256, 32, 2.0f );
		auto *stats =
				const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
		stats->nAIPassabilityClass = EAC_TRACK;
		stats->platforms[0].guns[0].nAmmo = 10;
		weapon->shells[0].etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_LINE;
		weapon->shells[0].eDamageType = NDb::SWeaponRPGStats::SShell::DAMAGE_HEALTH;
		weapon->shells[0].fArea2 = 32;
		InitializeAuthoredGuns();
		gun = owner->GetGun( 0 );

		auto *buildingStats = MakeRecord<NDb::SBuildingRPGStats>( "BuildingRPGStats" );
		buildingStats->defences.resize( NDb::RPG_BOTTOM + 1 );
		CDBPtr<NDb::SBuildingRPGStats> buildingRecord = buildingStats;
		CBuilding *bunker = MakeObject<CBuilding>( 0x1108D450 );
		CVec3 center( GetAIMap()->GetPointByTile( bunkerTile ), 0.0f );
		SRect bounds;
		bounds.InitRect( CVec2( center.x, center.y ), V2_AXIS_X, 16, 16, 16 );
		SFields footprint{ [&]( IBinSaver &saver )
		                   {
												 saver.Add( 2, &center );
												 saver.Add( 3, &bounds );
											 } };
		SFields building{ [&]( IBinSaver &saver )
		                  {
												saver.Add( 1, &footprint );
												saver.Add( 29, &buildingRecord );
											} };
		LoadFields( bunker, [&]( IBinSaver &saver ) { saver.Add( 1, &building ); } );
		ASSERT_EQ( bunker->GetStats(), buildingStats );
		bunker->CExistingObject::SetHitPoints( 100 );
		bunker->nUniqueID = 123;
		bunker->Mem2UniqueIdObjs();
		auto *command = MakeObject<CAICommand>( 0x1108D44D );
		command->ToUnitCmd().nCmdType = ACTION_COMMAND_ATTACK_OBJECT;
		command->ToUnitCmd().nObjectID = bunker->GetUniqueId();
		PlaceUnit( owner, 0, true, nTankParty, command );
		GetAIMap()->GetTerrain()->FinishInitMode();
		owner->CBasePathUnit::Init( CVec3( GetAIMap()->GetPointByTile( SVector( 32, 30 ) ), 0.0f ),
		                            0,
		                            GetAIMap(),
		                            nullptr,
		                            Singleton<CCommonPathFinder>() );
		attack = owner->GetStatesFactory()->ProduceState( owner, command );
		ASSERT_TRUE( attack );
		owner->SetCurState( attack );
		ASSERT_TRUE( owner->CanMove() );
		ASSERT_NE( GetAIMap()->GetTerrain()->CanUnitGo( owner->GetBoundTileRadius(), owner->GetCenterTile(), EAC_TRACK ),
		           FREE_NONE );
		ASSERT_TRUE( gun->CanShootToObject( bunker ) );
	}

	void SpotBunker()
	{
		SWarFogUnitInfo scout;
		scout.vPos = SVector( bunkerTile.x / AI_TILES_IN_VIS_TILE, bunkerTile.y / AI_TILES_IN_VIS_TILE );
		scout.nRadius = 2;
		scout.bPlane = true;
		theWarFog.AddUnit( 321, scout, nTankParty );
		theWarFog.Segment();
		ASSERT_TRUE( theWarFog.IsTileVisible( bunkerTile, nTankParty ) );
	}

	void TearDown() override
	{
		theWarFog.Clear();
		AggressiveAttacker::TearDown();
	}
};

TEST_F( TankBuildingAttack, ApproachesSpottedBuildingToGunRange )
{
	ASSERT_NO_FATAL_FAILURE( SpotBunker() );
	attack->Segment();
	ASSERT_FALSE( owner->IsIdle() );
	// The cannon reaches five tiles and the tank sees only one.
	const auto *movement = dynamic_cast<const CStandartSmoothPathBasis *>( owner->GetSmoothPath() );
	ASSERT_NE( movement, nullptr );
	ASSERT_NE( movement->GetPath(), nullptr );
	const int nDestinationY = GetAIMap()->GetTile( movement->GetPath()->GetFinishPoint() ).y;
	EXPECT_GE( nDestinationY, 35 );
	EXPECT_LE( nDestinationY, 36 );
	EXPECT_FALSE( gun->IsFiring() );
	owner->SetCenter( CVec3( GetAIMap()->GetPointByTile( SVector( 32, 35 ) ), 0.0f ) );
	attack->Segment();
	EXPECT_TRUE( owner->IsIdle() );
	EXPECT_TRUE( gun->IsFiring() );
}

TEST_F( TankBuildingAttack, ClosesForSightUntilAnAllySpotsTheBuilding )
{
	// Place the tank at maximum gun range before issuing the first movement order.
	owner->SetCenter( CVec3( GetAIMap()->GetPointByTile( SVector( 32, 35 ) ), 0.0f ) );
	ASSERT_FALSE( theWarFog.IsTileVisible( bunkerTile, nTankParty ) );
	attack->Segment();
	ASSERT_FALSE( owner->IsIdle() );
	EXPECT_FALSE( gun->IsFiring() );

	ASSERT_NO_FATAL_FAILURE( SpotBunker() );
	attack->Segment();
	EXPECT_TRUE( owner->IsIdle() );
	EXPECT_TRUE( gun->IsFiring() );
	EXPECT_EQ( owner->GetCenterTile(), SVector( 32, 35 ) );
}

class CounterFire : public AggressiveAttacker, public testing::WithParamInterface<NDb::EDBUnitRPGType>
{
	NTimer::STime previousTime = 0;

	int GetOwnerType() const override
	{
		return NDb::IsArtillery( NDb::ReMapRPGType( GetParam() ) ) ? AI_ARTILLERY : AI_TANK;
	}

protected:
	void SetUp() override
	{
		AggressiveAttacker::SetUp();
		previousTime = curTime;
		curTime = 1000;
		theExecutorContainer.Init();
		theAAManager.Init();
		theWarFog.Init( 256, 256, 32, 2.0f );
		auto *stats =
				const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
		stats->eDBtype = GetParam();
		stats->etype = NDb::ReMapRPGType( GetParam() );
		stats->platforms[0].guns[0].nAmmo = 10;
		weapon->shells[0].fSpeed = 1;
		weapon->shells[0].nFireRate = 100;
		weapon->shells[0].nRelaxTime = 2000;
		weapon->nAimingTime = 100;
		weapon->wDeltaAngle = 1820;
		if ( GetParam() == NDb::DB_RPG_TYPE_ART_ROCKET )
		{
			weapon->shells[0].etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_ROCKET;
		}

		// Grant counter-fire alone, without the separate suppressive fire action.
		auto *bonus = MakeRecord<NDb::SUnitStatsModifier>( "UnitStatsModifier" );
		bonus->weaponDamage.fMultBonus = 2;
		auto *ability = MakeRecord<NDb::SUnitSpecialAblityDesc>( "UnitSpecialAblityDesc" );
		ability->eName = NDb::ABILITY_ANTIATRILLERY_FIRE;
		ability->pStatsBonus = bonus;
		ability->fParameter = 20;
		ability->nWorkTime = 10000;
		ability->bStopCurrentAction = true;
		auto *actions = const_cast<NDb::SUnitActions *>( stats->GetActions() );
		actions->specialAbilities = { ability };
		actions->availCommands.SetData( ACTION_COMMAND_COUNTER_FIRE );
	}

	void IssueOrder( bool autocast )
	{
		InitializeAuthoredGuns();
		PrepareGuard();
		owner->SetMultiShot( 1 );
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		owner->InitSpecialAbilities();

		// Seed a single audible enemy position just inside the selected search area.
		auto *report = MakeObject<CAntiArtillery>( 0x1108D4A1 );
		int party = 1;
		std::vector<NTimer::STime> heard{ curTime, 0, 0 };
		std::vector<uint8_t> shots{ 1, 0, 0 };
		std::vector<CVec2> centers{ enemy->GetCenterPlain(), VNULL2, VNULL2 };
		LoadFields( report,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 3, &party );
									saver.Add( 5, &heard );
									saver.Add( 10, &shots );
									saver.Add( 11, &centers );
								} );
		report->nUniqueID = 124;
		report->Mem2UniqueIdObjs();
		theAAManager.AddAA( report );

		auto *command = MakeObject<CAICommand>( 0x1108D44D );
		const CVec2 point = autocast ? VNULL2 : enemy->GetCenterPlain() + CVec2( 10, 0 );
		command->ToUnitCmd() = SAIUnitCmd( ACTION_COMMAND_COUNTER_FIRE, point );
		command->ToUnitCmd().fNumber = autocast ? float( NDb::PARAM_ABILITY_AUTOCAST_ON ) : -1.0f;
		command->SetFromAI( false );
		EXPECT_EQ( owner->CanCommandBeExecutedByStats( command ), owner->GetFirstArtilleryGun() != nullptr );
		owner->UnitCommand( command, false, true );
		if ( !autocast )
		{
			owner->CQueueUnit::Segment();
		}
		theExecutorContainer.Segment();
		if ( autocast )
		{
			// Autocast first enters the search state, then scans on the following tick.
			AdvanceExecutor();
		}
	}

	void AdvanceExecutor()
	{
		for ( int i = 0; i < 1000 / SConsts::AI_SEGMENT_DURATION; ++i )
		{
			curTime += SConsts::AI_SEGMENT_DURATION;
			theExecutorContainer.Segment();
		}
	}

	void TearDown() override
	{
		NGlobalObjects::Clear();
		curTime = previousTime;
		AggressiveAttacker::TearDown();
	}
};

TEST_P( CounterFire, ManualOrderFiresAtReportedPosition )
{
	ASSERT_NO_FATAL_FAILURE( IssueOrder( false ) );
	ASSERT_NE( owner->GetNextCommand(), nullptr );
	EXPECT_EQ( owner->GetNextCommand()->ToUnitCmd().nCmdType, ACTION_MOVE_COUNTER_FIRE );
	owner->CQueueUnit::Segment();
	owner->CQueueUnit::Segment();
	ASSERT_NE( owner->GetCurCmd(), nullptr );
	EXPECT_EQ( owner->GetState()->GetPurposePoint(), enemy->GetCenterPlain() );
	owner->GetState()->Segment();
	owner->GetState()->Segment();
	EXPECT_TRUE( owner->GetFirstArtilleryGun()->IsFiring() );
	EXPECT_EQ( owner->GetStatsModifier()->weaponDamage.Get( 10 ), 20 );
	// A launcher can finish its entire salvo before the executor checks again.
	for ( int i = 0; i < 16 && !owner->IsCurCmdFinished(); ++i )
	{
		curTime += 50;
		owner->GetFirstArtilleryGun()->Segment();
		owner->GetState()->Segment();
	}
	EXPECT_EQ( owner->GetNAmmo( 0 ), 9 );
	if ( GetParam() == NDb::DB_RPG_TYPE_ART_ROCKET )
	{
		EXPECT_TRUE( owner->IsCurCmdFinished() );
	}
	else
	{
		AdvanceExecutor();
		EXPECT_EQ( owner->GetNextCommand(), nullptr );
		EXPECT_EQ( owner->GetStatsModifier()->weaponDamage.Get( 10 ), 20 );
		ASSERT_EQ( owner->GetState()->TryInterruptState( nullptr ), TSIR_YES_IMMIDIATELY );
	}
	AdvanceExecutor();
	EXPECT_EQ( owner->GetNextCommand(), nullptr );
	EXPECT_EQ( owner->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );
}

TEST_P( CounterFire, AutocastSearchesOutToGunRange )
{
	ASSERT_NO_FATAL_FAILURE( IssueOrder( true ) );
	ASSERT_NE( owner->GetNextCommand(), nullptr );
	EXPECT_EQ( owner->GetNextCommand()->ToUnitCmd().vPos, enemy->GetCenterPlain() );
}

TEST_P( CounterFire, DirectFireOnlyGunCannotStartCounterFire )
{
	weapon->shells[0].etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_LINE;
	ASSERT_NO_FATAL_FAILURE( IssueOrder( true ) );
	EXPECT_EQ( owner->GetFirstArtilleryGun(), nullptr );
	EXPECT_EQ( owner->GetNextCommand(), nullptr );
	EXPECT_EQ( owner->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );
}

INSTANTIATE_TEST_SUITE_P( GroundUnits,
                          CounterFire,
                          testing::Values( NDb::DB_RPG_TYPE_ART_ROCKET,
                                           NDb::DB_RPG_TYPE_SPG_ASSAULT,
                                           NDb::DB_RPG_TYPE_ARM_MEDIUM,
                                           NDb::DB_RPG_TYPE_ART_HOWITZER ) );

class VehicleRocketSalvo : public AggressiveAttacker
{
protected:
	CPtr<CAICommand> command;
	NTimer::STime previousTime = 0;
	CVec2 target;

	void SetUp() override
	{
		AggressiveAttacker::SetUp();
		previousTime = curTime;
		curTime = 1000;
		theWarFog.Init( 256, 256, 32, 2.0f );
		extended->bAggressiveAttacker = false;
		auto *stats =
				const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
		stats->platforms[0].guns.resize( 6 );
		// MOD18 H-39: four distinct grenade-trajectory rocket records, one round each,
		// with authored aim times 2, 3, 3.5 and 2.5 seconds. The cannon/MG must stay idle.
		const int aimTimes[] = { 2000, 3000, 3500, 2500 };
		for ( int i = 0; i < 6; ++i )
		{
			auto *launcher = MakeRecord<NDb::SWeaponRPGStats>( "WeaponRPGStats" );
			launcher->eWeaponType = NDb::SWeaponRPGStats::WEAPON_HEAVY_CANNON;
			launcher->nAimingTime = i < 4 ? aimTimes[i] : 1000;
			launcher->nAmmoPerBurst = 1;
			launcher->fRangeMin = ( i == 0 ? 40 : 20 ) * 32;
			launcher->fRangeMax = ( i == 0 ? 110 : 124 ) * 32;
			launcher->wDeltaAngle = 1820; // Ten degrees, as in the mod.
			launcher->shells.resize( i == 0 ? 2 : 1 );
			auto &shell = launcher->shells[0];
			shell.etrajectory =
					i < 4 ? NDb::SWeaponRPGStats::SShell::TRAJECTORY_GRENADE : NDb::SWeaponRPGStats::SShell::TRAJECTORY_LINE;
			shell.eDamageType = NDb::SWeaponRPGStats::SShell::DAMAGE_HEALTH;
			shell.fSpeed = 40 * 32 / 1000.0f;
			shell.fDamagePower = 420;
			shell.fArea = 3 * 32;
			shell.fArea2 = 5 * 32;
			shell.nFireRate = 500;
			shell.nRelaxTime = i == 0 ? 18000 : 16000;
			if ( i == 0 )
			{
				// Also guard against the previous bug: an alternate smoke shell must not join.
				launcher->shells[1] = shell;
				launcher->shells[1].eDamageType = NDb::SWeaponRPGStats::SShell::DAMAGE_FOG;
			}
			auto &mount = stats->platforms[0].guns[i];
			mount.pWeapon = launcher;
			mount.nAmmo = i < 4 ? 1 : 20;
			mount.nPriority = 0;
			mount.wDirection = 0;
		}
		InitializeAuthoredGuns();
		command = MakeObject<CAICommand>( 0x1108D44D );
		command->ToUnitCmd().nCmdType = ACTION_COMMAND_FIRE_ROCKETS;
		PlaceUnit( owner, 0, true, 0, command );
		// The lightweight unit loader omits this field; real units default to one shell per shot.
		owner->SetMultiShot( 1 );
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		target = owner->GetCenterPlain() + CVec2( 0, 70 * 32 );
	}

	IUnitState *StartSalvo()
	{
		EXPECT_TRUE( owner->IsOperable() );
		EXPECT_TRUE( owner->CanShoot() );
		EXPECT_EQ( owner->GetFrontDirection(), 0 );
		command->ToUnitCmd().vPos = target;
		IUnitState *state = owner->GetStatesFactory()->ProduceState( owner, command );
		EXPECT_NE( state, nullptr );
		if ( state )
		{
			KeepObject( state );
			owner->SetCurState( state );
			state->Segment();
			state->Segment();
			EXPECT_TRUE( owner->GetGun( 2 )->IsFiring() || owner->GetGun( 0 )->IsFiring() )
					<< "reject=" << owner->GetGun( 2 )->GetRejectReason();
		}
		return state;
	}

	void Advance( IUnitState *state, NTimer::STime until )
	{
		for ( ; curTime < until; curTime += 50 )
		{
			for ( int i = 0; i < owner->GetNGuns(); ++i )
			{
				owner->GetGun( i )->Segment();
			}
			state->Segment();
		}
	}

	void ExpectProjectiles( int count )
	{
		// Inspect the shells produced by real gun Segment calls, including their real trajectories.
		CMemoryStream stream;
		{
			CPtr<IBinSaver> saver = CreateBinSaver( &stream, SAVER_MODE_WRITE, GetExternalObjects() );
			NGlobalObjects::Serialize( 1, *saver );
		}
		stream.Seek( 0 );
		CVisShellList shells;
		SFields store{ [&]( IBinSaver &saver ) { saver.Add( 3, &shells ); } };
		SFields globals{ [&]( IBinSaver &saver ) { saver.Add( 12, &store ); } };
		CPtr<IBinSaver> loader = CreateBinSaver( &stream, SAVER_MODE_READ, GetExternalObjects() );
		loader->Add( 1, &globals );
		ASSERT_EQ( shells.size(), count );
		for ( const auto &shell : shells )
		{
			CPtr<CBallisticTraj> trajectory;
			InspectFields( shell, [&]( IBinSaver &saver ) { saver.Add( 2, &trajectory ); } );
			ASSERT_NE( trajectory, nullptr );
			const CVec3 start = trajectory->GetCoordinatesAtTime( trajectory->GetStartTime() );
			const CVec3 later = trajectory->GetCoordinatesAtTime( trajectory->GetStartTime() + 100 );
			EXPECT_GT( later.y, start.y );
			EXPECT_GT( later.z, start.z );
			EXPECT_NEAR( trajectory->GetCoordinatesAtTime( trajectory->GetExplTime() ).y, target.y, 2 );
		}
	}

	void TearDown() override
	{
		NGlobalObjects::Clear();
		curTime = previousTime;
		AggressiveAttacker::TearDown();
	}
};

TEST_F( VehicleRocketSalvo, FiresAllFourAuthoredLaunchersAndWaitsForLastAim )
{
	IUnitState *state = StartSalvo();
	ASSERT_NE( state, nullptr );
	Advance( state, 2500 );
	EXPECT_EQ( owner->GetNAmmo( 0 ), 1 );
	EXPECT_FALSE( owner->GetGun( 1 )->IsCommonGunFiring() && owner->GetGun( 1 )->IsFiring() );
	Advance( state, 3500 );
	EXPECT_EQ( owner->GetNAmmo( 0 ), 0 );
	EXPECT_EQ( owner->GetNAmmo( 2 ), 1 );
	EXPECT_TRUE( owner->GetGun( 3 )->IsFiring() ); // The longest aim survives the first launcher's completion.
	Advance( state, 6000 );
	for ( int i = 0; i < 4; ++i )
	{
		EXPECT_EQ( owner->GetNAmmo( i ), 0 ) << i;
	}
	EXPECT_EQ( owner->GetNAmmo( 4 ), 20 );
	EXPECT_EQ( owner->GetNAmmo( 5 ), 20 );
	ExpectProjectiles( 4 );
}

TEST_F( VehicleRocketSalvo, UsesRemainingLaunchersOutsideFirstLaunchersRangeAfterSaveLoad )
{
	target = owner->GetCenterPlain() + CVec2( 0, 120 * 32 );
	IUnitState *state = StartSalvo();
	ASSERT_NE( state, nullptr );
	RoundTrip( state );
	Advance( state, 6500 );
	EXPECT_EQ( owner->GetNAmmo( 0 ), 1 );
	for ( int i = 1; i < 4; ++i )
	{
		EXPECT_EQ( owner->GetNAmmo( i ), 0 ) << i;
	}
	ExpectProjectiles( 3 );
}

TEST_F( VehicleRocketSalvo, OrdinaryBombardmentRetainsOriginalSingleLauncherBehavior )
{
	command->ToUnitCmd().nCmdType = ACTION_COMMAND_ART_BOMBARDMENT;
	command->ToUnitCmd().fNumber = 1;
	IUnitState *state = StartSalvo();
	ASSERT_NE( state, nullptr );
	Advance( state, 6000 );
	EXPECT_EQ( owner->GetNAmmo( 0 ), 0 );
	for ( int i = 1; i < 4; ++i )
	{
		EXPECT_EQ( owner->GetNAmmo( i ), 1 ) << i;
	}
	ExpectProjectiles( 1 );
}

TEST_F( AggressiveAttacker, InterruptedBurstRestoresTheLastShotsRemainingReload )
{
	weapon->nAmmoPerBurst = 4;
	weapon->shells[0].nRelaxTime = 2500;
	ammo->lastShoot = 10000;
	ammo->bFiring = true;
	int phase = 3; // CBasicGun::EST_SHOOTING, with two shots still pending.
	int shotsLeft = 2;
	float randomFactor = 1;
	CDBPtr<NDb::SWeaponRPGStats> weaponPointer = weapon;
	SFields stats{ [&]( IBinSaver &saver ) { saver.Add( 2, &weaponPointer ); } };
	SFields basic{ [&]( IBinSaver &saver )
	               {
									 saver.Add( 1, &stats );
									 saver.Add( 3, &phase );
									 saver.Add( 6, &shotsLeft );
									 saver.Add( 11, &randomFactor );
									 saver.Add( 13, &owner );
									 saver.Add( 15, &ammo );
								 } };
	LoadFields( gun, [&]( IBinSaver &saver ) { saver.Add( 1, &basic ); } );
	ASSERT_FLOAT_EQ( owner->GetGuns()->GetReloadInfo( 0 ).fDuration, 0 );
	RoundTrip( gun );
	ASSERT_FLOAT_EQ( owner->GetGuns()->GetReloadInfo( 0 ).fDuration, 0 );
	// Use the fixture with a real map: cancelling fire now also queues a client update.
	gun->StopFire();
	const SWeaponReloadInfo reload = owner->GetGuns()->GetReloadInfo( 0 );
	EXPECT_EQ( reload.nStartTime, 10000 );
	EXPECT_FLOAT_EQ( reload.fDuration, 2500 );
	EXPECT_FLOAT_EQ( reload.GetRemainingFraction( 11250 ), 0.5f );
	EXPECT_EQ( ammo->nAmmo, 10 );
}

class EntrenchmentReload : public AggressiveAttacker
{
	NTimer::STime originalTime = 0;

protected:
	NDb::SAIGameConsts *constants = nullptr;

	void SetTime( NTimer::STime time )
	{
		// Restore the real simulation clock and settings without advancing the whole world.
		CDBPtr<NDb::SAIGameConsts> pointer = constants;
		CAIMap *aiMap = GetAIMap();
		LoadFields( Singleton<IAILogic>(),
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 20, &pointer );
									saver.Add( 25, &time );
								} );
		SetAIMap( aiMap );
	}

	void SetUp() override
	{
		AggressiveAttacker::SetUp();
		// Serializing the bare AI also installs its map pointer; retain this fixture's map.
		CAIMap *aiMap = GetAIMap();
		InspectFields( Singleton<IAILogic>(), [&]( IBinSaver &saver ) { saver.Add( 25, &originalTime ); } );
		SetAIMap( aiMap );
		constants = MakeRecord<NDb::SAIGameConsts>( "AIGameConsts" );
		ASSERT_NE( constants, nullptr );
		EXPECT_FALSE( constants->bDisableEntrenchmentReloadSlowdown );
		SetTime( 10000 );
	}

	void TearDown() override
	{
		SetTime( originalTime );
		AggressiveAttacker::TearDown();
	}

	IUnitState *StartAttack( bool entrenched = true )
	{
		ownerAnimation = MakeObject<IAnimUnit>( AI_ANIM_UNIT_MECH );
		ownerAnimation->Init( owner );
		IUnitState *attack = StartAutomaticAttack( true, entrenched );
		// FireNow stops the real path. Aim along the fixture's gun direction and
		// leave time before the animation action point so no projectile world is needed.
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		auto *unitStats =
				const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
		unitStats->platforms[0].guns[0].wDirection =
				GetDirectionByVector( enemy->GetCenterPlain() - owner->GetCenterPlain() );
		unitStats->animdescs.resize( NDb::__ANIMATION_TYPE_COUNTER );
		for ( auto &animation : unitStats->animdescs )
		{
			animation.anims.resize( 1 );
			animation.anims[0].nAction = 1000;
			animation.anims[0].nLength = 2000;
		}
		weapon->nAimingTime = 2000;
		weapon->shells[0].nRelaxTime = 5000;
		// Initialize the gun's actual saved random factors to isolate the timing policy.
		float factor = 1;
		int rest = 4;
		int type = IGunsFactory::VIS_CML_BALLIST_GUN;
		CDBPtr<NDb::SWeaponRPGStats> weaponPointer = weapon;
		SFields stats{ [&]( IBinSaver &saver ) { saver.Add( 2, &weaponPointer ); } };
		SFields basic{ [&]( IBinSaver &saver )
		               {
										 saver.Add( 1, &stats );
										 saver.Add( 3, &rest );
										 saver.Add( 7, &type );
										 saver.Add( 10, &factor );
										 saver.Add( 11, &factor );
										 saver.Add( 13, &owner );
										 saver.Add( 15, &ammo );
									 } };
		LoadFields( gun, [&]( IBinSaver &saver ) { saver.Add( 1, &basic ); } );
		gun->CanShoot();
		attack->Segment();
		ExpectStationaryFiring( attack );
		attack->Segment();
		return attack;
	}

	void ExpectGun( int expectedPhase, bool expectedAim )
	{
		int phase = -1;
		bool aim = !expectedAim;
		SFields basic{ [&]( IBinSaver &saver )
		               {
										 saver.Add( 3, &phase );
										 saver.Add( 21, &aim );
									 } };
		InspectFields( gun, [&]( IBinSaver &saver ) { saver.Add( 1, &basic ); } );
		EXPECT_EQ( phase, expectedPhase );
		EXPECT_EQ( aim, expectedAim );
	}

	void ExpectRepeatTiming( bool fixed, bool entrenched = true, bool save = false )
	{
		IUnitState *attack = StartAttack( entrenched );
		ASSERT_NE( attack, nullptr );
		ExpectGun( 1, true ); // Every new attack still aims its first shot.
		SetTime( 11999 );
		gun->Segment();
		ExpectGun( 1, true );
		SetTime( 12000 );
		gun->Segment();
		ExpectGun( 2, true ); // The shot is ready, waiting for its animation action point.
		gun->StopFire();
		ammo->lastShoot = 12000;
		if ( save )
		{
			RoundTrip( attack );
			RoundTrip( gun );
		}
		attack->Segment();
		ExpectGun( 1, !fixed );
		SetTime( 16999 );
		gun->Segment();
		ExpectGun( 1, !fixed ); // The five-second reload is never skipped.
		SetTime( 17000 );
		gun->Segment();
		ExpectGun( fixed ? 2 : 1, !fixed );
		if ( !fixed )
		{
			SetTime( 19000 );
			gun->Segment();
			ExpectGun( 2, true ); // Legacy repeats pay the extra two-second aiming delay.
		}
	}
};

TEST_F( EntrenchmentReload, DefaultRetainsLegacyTiming )
{
	ExpectRepeatTiming( false );
}

TEST_F( EntrenchmentReload, DatabaseDefaultEnabledValueAndChecksumSurviveSaveLoad )
{
	const auto *legacy = NDb::Get<NDb::SAIGameConsts>( CDBID( "legacy-constants.xdb" ) );
	const auto *enabled = NDb::Get<NDb::SAIGameConsts>( CDBID( "entrenchment-constants.xdb" ) );
	ASSERT_NE( legacy, nullptr );
	ASSERT_NE( enabled, nullptr );
	EXPECT_FALSE( legacy->bDisableEntrenchmentReloadSlowdown );
	EXPECT_TRUE( enabled->bDisableEntrenchmentReloadSlowdown );
	// Old binary records omit chunk 20. Loading also invalidates the cached resource checksum.
	LoadFields( constants, []( IBinSaver & ) {} );
	EXPECT_FALSE( constants->bDisableEntrenchmentReloadSlowdown );
	const uint32_t legacyChecksum = constants->CalcCheckSum();
	bool disableSlowdown = true;
	LoadFields( constants, [&]( IBinSaver &saver ) { saver.Add( 20, &disableSlowdown ); } );
	EXPECT_NE( constants->CalcCheckSum(), legacyChecksum );
	RoundTrip( constants );
	EXPECT_TRUE( constants->bDisableEntrenchmentReloadSlowdown );
	LoadFields( constants, []( IBinSaver & ) {} );
	EXPECT_FALSE( constants->bDisableEntrenchmentReloadSlowdown );
	EXPECT_EQ( constants->CalcCheckSum(), legacyChecksum );
}

TEST_F( EntrenchmentReload, EnabledRemovesOnlyRepeatAimDelayAfterSaveLoad )
{
	constants->bDisableEntrenchmentReloadSlowdown = true;
	ExpectRepeatTiming( true, true, true );
}

TEST_F( EntrenchmentReload, EnabledDoesNotChangeUnentrenchedStationaryFire )
{
	constants->bDisableEntrenchmentReloadSlowdown = true;
	ExpectRepeatTiming( false, false );
}

TEST_F( EntrenchmentReload, MissingConstantsRetainLegacyTiming )
{
	constants = nullptr;
	SetTime( 10000 );
	ExpectRepeatTiming( false );
}

// Reuse the real mech/weapon fixture for infantry engagements with independent flame and MG mounts.
class MechFlamethrower : public AggressiveAttacker
{
protected:
	CPtr<CBasicGun> machineGun;
	CPtr<SCommonGunInfo> machineGunAmmo;
	NDb::SWeaponRPGStats *machineGunWeapon = nullptr;

	void LoadGun( CBasicGun *target, NDb::SWeaponRPGStats *stats, SCommonGunInfo *info, IGunsFactory::EGunTypes type )
	{
		CDBPtr<NDb::SWeaponRPGStats> weaponPointer = stats;
		CPtr<SCommonGunInfo> ammoPointer = info;
		int resting = 4; // CBasicGun::EST_REST.
		bool canShoot = true;
		float randomFactor = 1;
		SFields gunStats{ [&]( IBinSaver &saver ) { saver.Add( 2, &weaponPointer ); } };
		SFields basic{ [&]( IBinSaver &saver )
		               {
										 saver.Add( 1, &gunStats );
										 saver.Add( 3, &resting );
										 saver.Add( 5, &canShoot );
										 saver.Add( 7, &type );
										 saver.Add( 10, &randomFactor );
										 saver.Add( 11, &randomFactor );
										 saver.Add( 13, &owner );
										 saver.Add( 15, &ammoPointer );
										 // Isolate weapon choice from fog obstacles; range, armor and mount checks remain real.
										 saver.Add( 27, &canShoot );
									 } };
		LoadFields( target, [&]( IBinSaver &saver ) { saver.Add( 1, &basic ); } );
	}

	void SetUp() override
	{
		AggressiveAttacker::SetUp();
		theWarFog.Init( 256, 256, 32, 2.0f );
		extended->bAggressiveAttacker = false;
		enemy = MakeInfantry( 100 );
		machineGun = MakeObject<CBasicGun>( 0x1108D4B5 );
		machineGunAmmo = MakeObject<SCommonGunInfo>( 0x1108D4C9 );
		machineGunAmmo->nGun = 1;
		machineGunAmmo->nAmmo = 100;
		machineGunWeapon = MakeRecord<NDb::SWeaponRPGStats>( "WeaponRPGStats" );
		machineGunWeapon->eWeaponType = NDb::SWeaponRPGStats::WEAPON_MACHINEGUN;
		machineGunWeapon->fRangeMin = 1;
		machineGunWeapon->fRangeMax = 200;
		machineGunWeapon->nAimingTime = 500;
		machineGunWeapon->nAmmoPerBurst = 8;
		machineGunWeapon->wDeltaAngle = 32768;
		machineGunWeapon->shells.resize( 1 );
		auto &bullet = machineGunWeapon->shells[0];
		bullet.etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_LINE;
		bullet.fDamagePower = 5;
		bullet.nPiercing = 3;
		bullet.nPiercingRandom = 3;
		bullet.nFireRate = 100;
		bullet.nRelaxTime = 882;
		weapon->eWeaponType = NDb::SWeaponRPGStats::WEAPON_HEAVY_CANNON;
		weapon->nAimingTime = 1000;
		weapon->nAmmoPerBurst = 2;
		weapon->wDeltaAngle = 32768;
		auto &flame = weapon->shells[0];
		flame.etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_FLAME_THROWER;
		flame.fDamagePower = 80;
		flame.fArea = 3;
		flame.fArea2 = 3;
		flame.nFireRate = 3000;
		flame.nRelaxTime = 5000;
		auto *stats =
				const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
		stats->fSight = 200;
		stats->platforms[0].guns.resize( 2 );
		stats->platforms[0].guns[1].pWeapon = machineGunWeapon;
		stats->platforms[0].guns[1].nPriority = 1;
		// FireNow stops the hull, so initialize its real path and collision state too.
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		LoadGun( gun, weapon, ammo, IGunsFactory::FLAME_GUN );
		LoadGun( machineGun, machineGunWeapon, machineGunAmmo, IGunsFactory::MOMENT_CML_GUN );
		std::vector<CObj<CBasicGun>> gunArray{ gun.GetPtr(), machineGun.GetPtr() };
		std::vector<CPtr<SCommonGunInfo>> commonGuns{ ammo, machineGunAmmo };
		std::vector<int> beginnings{ 0, 1, 2 };
		int count = 2;
		int artilleryGun = 0;
		SFields collection{ [&]( IBinSaver &saver )
		                    {
													saver.Add( 2, &machineGunWeapon->fRangeMax );
													saver.Add( 4, &commonGuns );
													saver.Add( 5, &gunArray );
													saver.Add( 6, &beginnings );
													saver.Add( 7, &count );
												} };
		LoadFields( owner->GetGuns(),
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 1, &collection );
									saver.Add( 2, &artilleryGun );
								} );
	}

	void ExpectGun( CBasicGun *expected, uint32_t forbidden = 0 )
	{
		estimator->Reset( enemy, false, forbidden );
		EXPECT_EQ( estimator->GetBestGun(), expected );
	}

	void ExpectComputerScan( float distance, CBasicGun *expected )
	{
		// A known target would bypass the scan radius. Start with an empty cache and no reserve position.
		cacheDuration = 0;
		PlaceUnit( owner, 0, true, 1 );
		owner->SetBattlePos( CVec2( -1, -1 ) );
		PlaceUnit( enemy, distance, true, 0 );
		ASSERT_TRUE( theDipl.IsAIPlayer( owner->GetPlayer() ) );
		ASSERT_NE( owner->GetFirstArtilleryGun(), nullptr );
		ASSERT_FALSE( owner->GetFirstArtilleryGun()->CanShootToUnitWOMove( enemy ) );
		ASSERT_TRUE( expected->CanShootToUnitWOMove( enemy ) );
		enemy->nUniqueID = 123;
		units.AddUnitToUnits( enemy, enemy->GetPlayer(), enemy->GetStats()->etype );
		units.AddUnitToMap( enemy );

		EXPECT_FLOAT_EQ( owner->GetTargetScanRadius(), expected->GetFireRange( 0 ) );
		CAIUnit *target = nullptr;
		CBasicGun *selectedGun = nullptr;
		owner->LookForTarget( nullptr, false, &target, &selectedGun );
		EXPECT_EQ( target, enemy.GetPtr() );
		EXPECT_EQ( selectedGun, expected );
	}

	void TearDown() override
	{
		theWarFog.Clear();
		AggressiveAttacker::TearDown();
	}

	IUnitState *LoadSwarmAttack( CBasicGun *selected, bool secondaryScan = false, bool approaching = false )
	{
		CPtr<CAICommand> command = MakeObject<CAICommand>( 0x1108D44D );
		command->ToUnitCmd().nCmdType = ACTION_COMMAND_SWARM_ATTACK_UNIT;
		command->SetFromAI( true );
		PlaceUnit( owner, 0, true, 0, command );
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		CPtr<IUnitState> attack = MakeObject<IUnitState>( 0x1108D4DE );
		CPtr<CBasicGun> selectedGun = selected;
		// ESAS_BRUTE_MOVING exercises an approach; other tests use ESAS_SIMPLE_FIRING.
		int phase = approaching ? 1 : 4;
		int party = 1; // PlaceUnit assigns the infantry to the opposing party.
		bool swarm = true;
		NTimer::STime lastSecondaryScan = secondaryScan ? NTimer::STime( -2000 ) : 0;
		std::vector<SFields> secondaryShots( 4, SFields{ []( IBinSaver & ) {} } );
		SFields freeFire{ [&]( IBinSaver &saver )
		                  {
												saver.Add( 2, &secondaryShots );
												saver.Add( 3, &lastSecondaryScan );
											} };
		LoadFields( attack,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 1, &freeFire );
									saver.Add( 3, &phase );
									saver.Add( 13, &swarm );
									saver.Add( 14, &owner );
									saver.Add( 15, &party );
									saver.Add( 19, &enemy );
									saver.Add( 20, &selectedGun );
									saver.Add( 23, &approaching );
								} );
		owner->SetCurState( attack );
		owner->Lock( selected );
		owner->GetLastBehTime() = NTimer::STime( -5000 );
		return attack;
	}

	CBasicGun *ReadSelectedGun( IUnitState *attack )
	{
		CPtr<CBasicGun> selected;
		InspectFields( attack, [&]( IBinSaver &saver ) { saver.Add( 20, &selected ); } );
		return selected;
	}
};

TEST_F( MechFlamethrower, PrefersFlameOverBothMachineGunClassifications )
{
	ASSERT_TRUE( gun->CanShootToUnitWOMove( enemy ) )
			<< "reject=" << gun->GetRejectReason() << " hp=" << enemy->GetHitPoints()
			<< " position=" << enemy->GetCenterPlain().y << " range=" << gun->GetFireRangeMax();
	for ( auto type : { NDb::SWeaponRPGStats::WEAPON_MACHINEGUN, NDb::SWeaponRPGStats::WEAPON_HEAVY_CANNON } )
	{
		machineGunWeapon->eWeaponType = type;
		ExpectGun( gun );
		// Secondary fire excludes the active flame gun and must still find the independent MG.
		ExpectGun( machineGun, 1 );
	}
}

TEST_F( MechFlamethrower, KeepsMachineGunOutsideFlameRangeAndWithNoFuel )
{
	for ( float distance : { 4.0f, 180.0f } )
	{
		PlaceUnit( enemy, distance );
		ASSERT_FALSE( gun->CanShootToUnitWOMove( enemy ) );
		ExpectGun( machineGun );
	}
	PlaceUnit( enemy, 100 );
	ammo->nAmmo = 0;
	ExpectGun( machineGun );
}

TEST_F( MechFlamethrower, ComputerScansBeyondFlameRangeForDirectFire )
{
	ExpectComputerScan( 180, machineGun );
}

TEST_F( MechFlamethrower, RespectsMountLimitsAndNonInfantryTargets )
{
	owner->Lock( machineGun );
	weapon->wDeltaAngle = 1;
	auto *stats =
			const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
	stats->platforms[0].guns[0].wDirection = 32768;
	ASSERT_FALSE( gun->CanShootToUnitWOMove( enemy ) );
	ExpectGun( machineGun );
	owner->Unlock( machineGun );
	weapon->wDeltaAngle = 32768;
	stats->platforms[0].guns[0].wDirection = 0;
	// Restore the original armored-target fixture; an ordinary fast gun still wins against it.
	enemy = MakeObject<CAIUnit>( AI_TANK );
	PlaceUnit( enemy, 100 );
	machineGunWeapon->shells[0].fDamagePower = 100;
	machineGunWeapon->shells[0].nPiercing = 1000;
	ExpectGun( machineGun );
}

TEST_F( MechFlamethrower, SwarmSwitchesToFlameOnTheSameLiveTargetAfterLoad )
{
	IUnitState *attack = LoadSwarmAttack( machineGun );
	RoundTrip( attack );
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
	EXPECT_TRUE( gun->IsCommonGunFiring() );
}

TEST_F( MechFlamethrower, SwarmDoesNotInterruptAnActiveMachineGunBurst )
{
	IUnitState *attack = LoadSwarmAttack( machineGun );
	machineGun->StartEnemyBurst( enemy, true );
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), machineGun.GetPtr() );
	EXPECT_TRUE( machineGun->IsCommonGunFiring() );
}

TEST_F( MechFlamethrower, SwarmFallsBackWhenFlameLosesRangeOrFuel )
{
	IUnitState *attack = LoadSwarmAttack( gun );
	PlaceUnit( enemy, 180 );
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), machineGun.GetPtr() );
	PlaceUnit( enemy, 100 );
	attack = LoadSwarmAttack( gun );
	ammo->nAmmo = 0;
	attack->Segment();
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), machineGun.GetPtr() );
}

TEST_F( MechFlamethrower, SecondaryMachineGunStartsAlongsideFlame )
{
	enemy->nUniqueID = 123;
	units.AddUnitToUnits( enemy, enemy->GetPlayer(), enemy->GetStats()->etype );
	units.AddUnitToMap( enemy );
	IUnitState *attack = LoadSwarmAttack( gun, true );
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
	EXPECT_TRUE( gun->IsCommonGunFiring() );
	EXPECT_TRUE( machineGun->IsCommonGunFiring() );
}

// Reuse the independent mounts with Churchill/Besa timing and real serving-crew relationships.
class MechArtilleryEngagement : public MechFlamethrower
{
protected:
	CPtr<CArtillery> artillery;
	CPtr<CFormation> crew;

	void SetCrew( bool serving )
	{
		CPtr<CFormation> formation = serving ? crew.GetPtr() : nullptr;
		SFields soldier{ [&]( IBinSaver &saver ) { saver.Add( 18, &formation ); } };
		LoadFields( enemy, [&]( IBinSaver &saver ) { saver.Add( 1, &soldier ); } );
	}

	void SetUp() override
	{
		MechFlamethrower::SetUp();
		weapon->fRangeMin = 4 * 32;
		weapon->fRangeMax = 35 * 32;
		weapon->nAimingTime = 2000;
		weapon->nAmmoPerBurst = 1;
		weapon->shells[0].etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_LINE;
		weapon->shells[0].nRelaxTime = 1800;
		machineGunWeapon->eWeaponType = NDb::SWeaponRPGStats::WEAPON_HEAVY_CANNON;
		machineGunWeapon->fRangeMax = 20 * 32;
		machineGunWeapon->nAmmoPerBurst = 5;
		machineGunWeapon->shells[0].nFireRate = 70;
		machineGunWeapon->shells[0].nRelaxTime = 749;
		LoadGun( gun, weapon, ammo, IGunsFactory::MOMENT_CML_GUN );
		int artilleryGun = -1;
		LoadFields( owner->GetGuns(), [&]( IBinSaver &saver ) { saver.Add( 2, &artilleryGun ); } );
		auto *stats = const_cast<NDb::SUnitBaseRPGStats *>( owner->GetStats() );
		stats->fSpeed = 10 * 32 / 3600.0f;
		stats->fSight = 35 * 32;
		PlaceUnit( enemy, 22 * 32 );

		artillery = MakeObject<CArtillery>( AI_ARTILLERY );
		PlaceUnit( artillery, 22 * 32 );
		auto *artilleryStats = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
		artilleryStats->etype = NDb::RPG_TYPE_ART_GUN;
		artilleryStats->fMaxHP = 50;
		artilleryStats->vAABBHalfSize = CVec2( 4, 8 );
		CDBPtr<NDb::SMechUnitRPGStats> artilleryStatsPointer = artilleryStats;
		LoadFields( artillery, [&]( IBinSaver &saver ) { saver.Add( 2, &artilleryStatsPointer ); } );
		crew = MakeObject<CFormation>( 0x1108D498 );
		CPtr<IUnitState> serving = MakeObject<IUnitState>( 0x1108D4BF );
		LoadFields( serving, [&]( IBinSaver &saver ) { saver.Add( 8, &artillery ); } );
		crew->SetCurState( serving );
		SetCrew( true );
	}
};

TEST_F( MechArtilleryEngagement, PrefersUsableCannonOnlyForArtilleryAndServingCrew )
{
	ASSERT_EQ( enemy->GetArtilleryIfCrew(), artillery.GetPtr() );
	ASSERT_TRUE( gun->CanShootToUnitWOMove( enemy ) );
	ASSERT_FALSE( machineGun->CanShootToUnitWOMove( enemy ) );
	SetCrew( false );
	// Without the artillery relationship, the original score favors the shorter MG approach.
	ExpectGun( machineGun );
	SetCrew( true );
	for ( auto type : { NDb::SWeaponRPGStats::WEAPON_HEAVY_CANNON, NDb::SWeaponRPGStats::WEAPON_MACHINEGUN } )
	{
		machineGunWeapon->eWeaponType = type;
		ExpectGun( gun );
	}
	// A soft artillery piece also uses range preference, without relying on MG armor rejection.
	enemy = artillery.GetPtr();
	machineGunWeapon->shells[0].fDamagePower = 100;
	ExpectGun( gun );
}

TEST_F( MechArtilleryEngagement, KeepsExistingChoiceWhenBothWeaponsOrNeitherAreInRange )
{
	PlaceUnit( enemy, 18 * 32 );
	ExpectGun( machineGun );
	PlaceUnit( enemy, 40 * 32 );
	SetCrew( false );
	estimator->Reset( enemy, false, 0 );
	CBasicGun *originalChoice = estimator->GetBestGun();
	ASSERT_NE( originalChoice, nullptr );
	SetCrew( true );
	ExpectGun( originalChoice );
}

TEST_F( MechArtilleryEngagement, FallsBackForEmptyForbiddenAndUnusableCannon )
{
	ammo->nAmmo = 0;
	ExpectGun( machineGun );
	ammo->nAmmo = 10;
	ExpectGun( machineGun, 1 );
	weapon->fRangeMin = 23 * 32;
	ExpectGun( machineGun );
	weapon->fRangeMin = 4 * 32;
	owner->Lock( machineGun );
	weapon->wDeltaAngle = 1;
	auto *stats =
			const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
	stats->platforms[0].guns[0].wDirection = 32768;
	ASSERT_FALSE( gun->CanShootToUnitWOMove( enemy ) );
	ExpectGun( machineGun );
}

TEST_F( MechArtilleryEngagement, SwarmStopsMachineGunApproachForCannonShotAfterLoad )
{
	IUnitState *attack = LoadSwarmAttack( machineGun, false, true );
	// The cannon is loaded; this check should not wait for the fixture's initial reload timer.
	ammo->lastShoot = NTimer::STime( -5000 );
	ASSERT_FALSE( gun->IsRelaxing() );
	RoundTrip( attack );
	// Give the real path controller an unfinished approach, then require the attack to stop it.
	IPath *path = CreatePathByDirection(
			owner->GetCenterPlain(), CVec2( 0, 1 ), owner->GetCenterPlain() + CVec2( 0, 160 ), GetAIMap() );
	ASSERT_NE( path, nullptr );
	ASSERT_TRUE( owner->SendAlongPath( path ) );
	ASSERT_FALSE( owner->IsIdle() );
	ASSERT_EQ( ReadSelectedGun( attack ), machineGun.GetPtr() );
	ASSERT_TRUE( machineGun->CanShootToUnit( enemy ) ) << "reject=" << machineGun->GetRejectReason();
	ASSERT_FALSE( machineGun->IsFiring() );
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
	EXPECT_TRUE( gun->IsCommonGunFiring() );
	EXPECT_TRUE( owner->IsIdle() );
}

TEST_F( MechArtilleryEngagement, SwarmKeepsActiveBurstAndFallsBackAfterCannonAmmoRunsOut )
{
	PlaceUnit( enemy, 18 * 32 );
	IUnitState *attack = LoadSwarmAttack( gun );
	gun->StartEnemyBurst( enemy, true );
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
	gun->StopFire();
	ammo->nAmmo = 0;
	attack->Segment();
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), machineGun.GetPtr() );
}

TEST_F( MechArtilleryEngagement, SecondaryMachineGunContinuesAlongsideCannon )
{
	PlaceUnit( enemy, 18 * 32 );
	enemy->nUniqueID = 123;
	units.AddUnitToUnits( enemy, enemy->GetPlayer(), enemy->GetStats()->etype );
	units.AddUnitToMap( enemy );
	IUnitState *attack = LoadSwarmAttack( gun, true );
	// Keep the main weapon between scans, while the real secondary-fire scan selects the MG.
	owner->GetLastBehTime() = 0;
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
	EXPECT_TRUE( gun->IsCommonGunFiring() );
	EXPECT_TRUE( machineGun->IsCommonGunFiring() );
}

// Exercise real gun grouping and estimator construction, which serialized selection fixtures bypass.
class MechMixedPriorityZeroWeapons : public MechFlamethrower
{
	CObj<IShootEstimator> initializedEstimator;

protected:
	void InitializeWeapons( bool machineGunFirst = true, bool matchingWeapons = false )
	{
		auto *stats =
				const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
		// Marder's hull MG and turret cannon both have stats-local gun number zero and priority zero.
		stats->platforms.resize( 2 );
		for ( auto &platform : stats->platforms )
		{
			platform.guns.resize( 1 );
			auto &mount = platform.guns[0];
			mount.nPriority = 0;
			mount.nAmmo = 100;
		}
		stats->platforms[0].guns[0].pWeapon = machineGunFirst ? machineGunWeapon : weapon;
		stats->platforms[1].guns[0].pWeapon =
				matchingWeapons ? stats->platforms[0].guns[0].pWeapon : ( machineGunFirst ? weapon : machineGunWeapon );
		owner->GetGuns()->Init( owner );
		for ( int i = 0; i < owner->GetNGuns(); ++i )
		{
			KeepObject( owner->GetGun( i ) );
		}
		machineGun = owner->GetGun( machineGunFirst ? 0 : 1 );
		gun = owner->GetGun( machineGunFirst ? 1 : 0 );
		initializedEstimator = new CTankShootEstimator( owner );
		estimator = initializedEstimator.GetPtr();
		KeepObject( estimator );
	}

	void SetUp() override
	{
		MechFlamethrower::SetUp();
		auto *constants = MakeRecord<NDb::SAIGameConsts>( "AIGameConsts" );
		constants->common.pMosinStats = dynamic_cast<const NDb::SInfantryRPGStats *>( enemy->GetStats() );
		theUnitCreation.SetConsts( constants );
		weapon->nAmmoPerBurst = 1;
		weapon->shells[0].etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_LINE;
		weapon->shells[0].fDamagePower = 105;
		weapon->shells[0].nPiercing = 128;
		weapon->shells[0].nPiercingRandom = 12;
		weapon->shells[0].fArea = 0;
		weapon->shells[0].fArea2 = 0;
		enemy = MakeObject<CAIUnit>( AI_TANK );
		PlaceUnit( enemy, 100 );
		auto *stats =
				const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( enemy->GetStats() ) );
		stats->etype = NDb::RPG_TYPE_SPG_ANTITANK;
		stats->nMinArmor = 40;
		stats->nMaxArmor = 50;
		stats->armors.resize( 6 );
		for ( auto &armor : stats->armors )
		{
			armor.fMin = 40;
			armor.fMax = 50;
		}
		CPtr<CTurret> turret = MakeObject<CTurret>( 0x1108D4B3 );
		int platform = 1;
		SAIAngle constraint( 32768 );
		bool canRotate = true;
		LoadFields( turret,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 2, &owner );
									saver.Add( 3, &platform );
									saver.Add( 4, &constraint );
									saver.Add( 5, &constraint );
									saver.Add( 7, &canRotate );
								} );
		ownerTurrets.push_back( turret.GetPtr() );
		PlaceUnit( owner, 0, true, 0 );
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		InitializeWeapons();
	}

	void TearDown() override
	{
		initializedEstimator = nullptr;
		theUnitCreation.SetConsts( nullptr );
		MechFlamethrower::TearDown();
	}
};

TEST_F( MechMixedPriorityZeroWeapons, ComputerFindsArmorAndFiresTurretCannonBeyondHullFlameRange )
{
	// Recreate the OT-34's short hull flame weapon and longer direct-fire turret cannon.
	machineGunWeapon->shells[0].etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_FLAME_THROWER;
	machineGunWeapon->fRangeMax = 18 * SConsts::TILE_SIZE;
	weapon->fRangeMax = 60 * SConsts::TILE_SIZE;
	weapon->shells[0].nRelaxTime = 0;
	InitializeWeapons();
	ASSERT_EQ( owner->GetFirstArtilleryGun(), machineGun.GetPtr() );
	ASSERT_NO_FATAL_FAILURE( ExpectComputerScan( 30 * SConsts::TILE_SIZE, gun ) );

	IUnitState *attack = StartAutomaticAttack( false );
	ASSERT_NE( attack, nullptr );
	attack->Segment();
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
	EXPECT_TRUE( gun->IsCommonGunFiring() );
	EXPECT_FALSE( machineGun->IsCommonGunFiring() );
}

TEST_F( MechMixedPriorityZeroWeapons, SelectsCannonWhenMachineGunCannotPierceInEitherOrder )
{
	for ( bool machineGunFirst : { true, false } )
	{
		InitializeWeapons( machineGunFirst );
		ASSERT_FALSE( machineGun->CanShootToUnit( enemy ) );
		ASSERT_TRUE( gun->CanShootToUnit( enemy ) );
		ExpectGun( gun );
		estimator->Reset( nullptr, false, 0 );
		estimator->AddUnit( enemy );
		EXPECT_EQ( estimator->GetBestGun(), gun.GetPtr() );
		EXPECT_EQ( estimator->GetBestUnit(), enemy.GetPtr() );
	}
}

TEST_F( MechMixedPriorityZeroWeapons, GunUsesItsShellProfileWhenDecidingWhetherItCanPierce )
{
	auto *target =
			const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( enemy->GetStats() ) );
	ASSERT_NE( target, nullptr );
	target->antiChemicalArmors = target->armors;
	for ( auto &armor : target->antiChemicalArmors )
	{
		armor.fMin = armor.fMax = 200;
	}
	target->PostLoad( true );
	EXPECT_TRUE( gun->CanBreach( enemy ) );
	EXPECT_TRUE( gun->CanBreach( enemy, NDb::RPG_FRONT ) );
	weapon->shells.front().epiercingType = NDb::Chemical;
	EXPECT_FALSE( gun->CanBreach( enemy ) );
	EXPECT_FALSE( gun->CanBreach( enemy, NDb::RPG_FRONT ) );
	EXPECT_FALSE( gun->CanBreach( target, NDb::RPG_FRONT ) );
	target->antiChemicalArmors.clear();
	EXPECT_TRUE( gun->CanBreach( enemy ) );
	EXPECT_TRUE( gun->CanBreach( target, NDb::RPG_FRONT ) );
}

TEST_F( MechMixedPriorityZeroWeapons, KeepsDifferentWeaponsIndependentButMatchingBarrelsTogether )
{
	CAIUnit *infantry = MakeInfantry( 100 );
	machineGun->StartEnemyBurst( infantry, true );
	EXPECT_TRUE( machineGun->IsCommonGunFiring() );
	EXPECT_FALSE( gun->IsCommonGunFiring() );
	InitializeWeapons( true, true );
	machineGun->StartEnemyBurst( infantry, true );
	EXPECT_TRUE( machineGun->IsCommonGunFiring() );
	EXPECT_TRUE( gun->IsCommonGunFiring() );
}

TEST_F( MechMixedPriorityZeroWeapons, RespectsEmptyAndForbiddenCannon )
{
	ExpectGun( nullptr, 2 );
	owner->ChangeAmmo( 1, -100 );
	ExpectGun( nullptr );
	enemy = MakeInfantry( 100 );
	ExpectGun( machineGun );
}

TEST_F( MechMixedPriorityZeroWeapons, StartsCannonAttackAfterSaveLoad )
{
	RoundTrip( owner->GetGuns() );
	RoundTrip( estimator );
	machineGun = owner->GetGun( 0 );
	gun = owner->GetGun( 1 );
	weapon->shells[0].nRelaxTime = 0;
	IUnitState *attack = StartAutomaticAttack( false );
	ASSERT_NE( attack, nullptr );
	// The first segment selects the weapon; the next enters the firing phase.
	attack->Segment();
	attack->Segment();
	EXPECT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
	EXPECT_TRUE( gun->IsCommonGunFiring() );
	EXPECT_FALSE( machineGun->IsCommonGunFiring() );
}

TEST_F( MechMixedPriorityZeroWeapons, MatchingBarrelsKeepShellAlternativesSeparate )
{
	// Each physical barrel has weak and strong ammunition sharing one ammo pool.
	machineGunWeapon->shells.push_back( weapon->shells[0] );
	InitializeWeapons( true, true );
	ASSERT_EQ( owner->GetNGuns(), 4 );
	CBasicGun *strongShell = owner->GetGun( 1 );
	ExpectGun( strongShell );
	strongShell->StartEnemyBurst( enemy, true );
	EXPECT_TRUE( owner->GetGun( 3 )->IsFiring() );
	EXPECT_FALSE( owner->GetGun( 2 )->IsFiring() );
}

// Testerino's IS-2 has a fixed-elevation turret and a faster hull MG. Keep both ranges
// inside the default direct-fire limit so these tests run without the mod's configuration.
class FixedElevationTank : public MechMixedPriorityZeroWeapons
{
protected:
	void SetUp() override
	{
		MechMixedPriorityZeroWeapons::SetUp();
		auto *stats = const_cast<NDb::SUnitBaseRPGStats *>( owner->GetStats() );
		stats->etype = NDb::RPG_TYPE_ARM_HEAVY;
		stats->fSpeed = 12.97f * 32 / 3600;
		weapon->fRangeMax = 45 * 32;
		weapon->nAimingTime = 2000;
		weapon->shells[0].nRelaxTime = 0;
		machineGunWeapon->eWeaponType = NDb::SWeaponRPGStats::WEAPON_HEAVY_CANNON;
		machineGunWeapon->fRangeMax = 20 * 32;
		ASSERT_NE( gun->GetTurret(), nullptr );
		ASSERT_FALSE( gun->GetTurret()->DoesRotateVert() );
		ASSERT_FALSE( gun->IsBallisticTrajectory() );
	}

	void ExpectCannonAttack()
	{
		// Use a player order so the idle guard radius cannot rule out the longer approach.
		IUnitState *attack = StartAutomaticAttack( false, false, false );
		ASSERT_NE( attack, nullptr );
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		ASSERT_FALSE( machineGun->CanShootToUnitWOMove( enemy ) );
		ASSERT_TRUE( gun->CanShootToUnitWOMove( enemy ) );
		ExpectGun( machineGun, 2 ); // The approach is viable with the cannon excluded.
		attack->Segment();
		ASSERT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
		attack->Segment();
		EXPECT_TRUE( gun->IsCommonGunFiring() );
		EXPECT_TRUE( owner->IsIdle() );
	}
};

TEST_F( FixedElevationTank, ChoosesFasterAttackAgainstInfantry )
{
	// One tile of travel plus a burst is faster than aiming the cannon. Fourteen tiles are slower.
	enemy = MakeInfantry( 21 * 32 );
	ASSERT_FALSE( machineGun->CanShootToUnitWOMove( enemy ) );
	ASSERT_TRUE( gun->CanShootToUnitWOMove( enemy ) );
	ExpectGun( machineGun );
	PlaceUnit( enemy, 34 * 32 );
	ExpectCannonAttack();
}

TEST_F( FixedElevationTank, FiresFromCurrentPositionAtUnarmoredTruck )
{
	enemy = MakeObject<CAIUnit>( AI_TRANSPORT_UNIT );
	auto *truck = MakeRecord<NDb::SMechUnitRPGStats>( "MechUnitRPGStats" );
	truck->eDBtype = NDb::DB_RPG_TYPE_TRN_SUPPORT;
	truck->armors.resize( 6 );
	for ( auto &armor : truck->armors )
	{
		armor.fMin = 0;
		armor.fMax = 0;
	}
	truck->fSmallAABBCoeff = 1;
	truck->vAABBHalfSize = CVec2( 4, 8 );
	truck->fMaxHP = 100;
	truck->PostLoad( true );
	PlaceUnit( enemy, 39 * 32, true, 1, nullptr, false, truck );
	ASSERT_EQ( enemy->GetMaxArmor(), 0 );
	ExpectCannonAttack();
}

class EntrenchedInfantryAttack : public AggressiveAttacker
{
protected:
	void SetUp() override
	{
		AggressiveAttacker::SetUp();
		enemy = MakeInfantry( 100 );
		owner = MakeObject<CAIUnit>( AI_INFANTRY );
		ownerAnimation = MakeObject<IAnimUnit>( AI_ANIM_UNIT_SOLDIER );
		rest = MakeObject<IUnitState>( 0x1108D482 );
		auto *actions = MakeRecord<NDb::SUnitActions>( "UnitActions" );
		actions->availCommands.SetData( ACTION_COMMAND_ATTACK_UNIT );
		auto *stats = MakeInfantryStats();
		stats->fSpeed = 1;
		stats->fRotateSpeed = 1;
		stats->pActions = actions;
		stats->guns.resize( 1 );
		stats->guns[0].pWeapon = weapon;
		stats->guns[0].nAmmo = 10;
		weapon->eWeaponType = NDb::SWeaponRPGStats::WEAPON_RIFLE;
		weapon->wDeltaAngle = 0;
		weapon->nAimingTime = 500;
		weapon->shells[0].etrajectory = NDb::SWeaponRPGStats::SShell::TRAJECTORY_LINE;
		// Use the soldier's own target selection and rifle, without a formation or a projectile world.
		estimator = MakeObject<IShootEstimator>( 0x1108D4E0 );
		CDBPtr<NDb::SUnitBaseRPGStats> ratingStats = stats;
		LoadFields( estimator,
		            [&]( IBinSaver &saver )
		            {
									saver.Add( 2, &owner );
									saver.Add( 14, &ratingStats );
								} );
		PlaceUnit( owner, 0, true, 0 );
		ownerAnimation->Init( owner );
		InitializeAuthoredGuns();
		gun = owner->GetGun( 0 );
		PrepareGuard( true );
	}
};

TEST_F( EntrenchedInfantryAttack, GuardAcquiresVisibleFlankingTarget )
{
	const uint16_t bearing = GetDirectionByVector( enemy->GetCenterPlain() - owner->GetCenterPlain() );
	owner->CBasePathUnit::Init( owner->GetCenter(), bearing + 16384, GetAIMap(), nullptr, nullptr );
	ASSERT_FALSE( gun->CanShootWOGunTurn( enemy, 1 ) );
	ExpectTarget( enemy );
	ASSERT_EQ( owner->AnalyzeTargetScan( nullptr, false, false ), 3 );
	CAICommand *command = owner->GetNextCommand();
	ASSERT_NE( command, nullptr );
	EXPECT_EQ( command->ToUnitCmd().nCmdType, ACTION_COMMAND_ATTACK_UNIT );
	EXPECT_EQ( command->ToUnitCmd().nObjectID, enemy->GetUniqueId() );
}

TEST_F( EntrenchedInfantryAttack, TurnsInPlaceToFireAtTargetBehind )
{
	IUnitState *attack = StartAutomaticAttack( false, true );
	ASSERT_NE( attack, nullptr );
	const CVec2 position = owner->GetCenterPlain();
	const uint16_t bearing = GetDirectionByVector( enemy->GetCenterPlain() - position );
	owner->CBasePathUnit::Init( owner->GetCenter(), bearing + 32768, GetAIMap(), nullptr, nullptr );
	ASSERT_FALSE( owner->CanMove() );
	ASSERT_FALSE( gun->CanShootWOGunTurn( enemy, 1 ) );
	// Select the rifle and start its burst, then let the gun turn the soldier to aim.
	attack->Segment();
	attack->Segment();
	ASSERT_TRUE( gun->IsFiring() );
	gun->Segment();
	EXPECT_TRUE( gun->IsFiring() );
	EXPECT_EQ( owner->GetFrontDirection(), bearing );
	EXPECT_TRUE( gun->CanShootWOGunTurn( enemy, 1 ) );
	EXPECT_TRUE( owner->IsInTankPit() );
	EXPECT_EQ( owner->GetCenterPlain(), position );
}

TEST_F( EntrenchedInfantryAttack, RespectsRangeAndExplicitFiringArc )
{
	PlaceUnit( enemy, 400 );
	ExpectTarget( nullptr );
	EXPECT_EQ( gun->GetRejectReason(), ACK_NOT_IN_FIRE_RANGE );
	PlaceUnit( enemy, 100 );
	const uint16_t bearing = GetDirectionByVector( enemy->GetCenterPlain() - owner->GetCenterPlain() );
	static_cast<CSoldier *>( owner.GetPtr() )->SetAngles( bearing + 16384, bearing + 32768 );
	ExpectTarget( nullptr );
	EXPECT_EQ( gun->GetRejectReason(), ACK_NOT_IN_ATTACK_ANGLE );
}

class EntrenchedTankAttack : public MechMixedPriorityZeroWeapons
{
protected:
	IUnitState *StartEntrenchedAttack()
	{
		PrepareGuard();
		// Exercise a player-issued attack while the tank remains entrenched.
		IUnitState *attack = StartAutomaticAttack( false, true, false );
		owner->nUniqueID = 1;
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		return attack;
	}
};

TEST_F( EntrenchedTankAttack, RejectsOutOfRangeWithoutQueuingAnExit )
{
	PlaceUnit( enemy, 400 );
	IUnitState *attack = StartEntrenchedAttack();
	ASSERT_NE( attack, nullptr );
	attack->Segment();
	EXPECT_TRUE( owner->IsCurCmdFinished() );
	EXPECT_EQ( owner->GetNextCommand(), nullptr );
	EXPECT_EQ( gun->GetRejectReason(), ACK_NOT_IN_FIRE_RANGE );
	EXPECT_TRUE( owner->IsInTankPit() );
	EXPECT_TRUE( owner->IsIdle() );
}

TEST_F( EntrenchedTankAttack, AimsTurretWithoutTurningHullAndStopsWhenTargetLeavesRange )
{
	weapon->wDeltaAngle = 0;
	weapon->shells[0].nRelaxTime = 0;
	IUnitState *attack = StartEntrenchedAttack();
	ASSERT_NE( attack, nullptr );
	ownerTurrets[0]->CTurret::TurnHor( 30000, true );
	const CVec2 position = owner->GetCenterPlain();
	const uint16_t direction = owner->GetFrontDirection();
	attack->Segment();
	RoundTrip( attack );
	attack->Segment();
	ASSERT_EQ( ReadSelectedGun( attack ), gun.GetPtr() );
	ASSERT_TRUE( gun->IsFiring() );
	gun->Segment();
	EXPECT_EQ( owner->GetCenterPlain(), position );
	EXPECT_EQ( owner->GetFrontDirection(), direction );
	EXPECT_TRUE( owner->IsIdle() );
	EXPECT_NE( ownerTurrets[0]->GetHorFinalAngle(), 30000 );
	EXPECT_TRUE( owner->IsInTankPit() );
	PlaceUnit( enemy, 400 );
	// Refresh the gun's per-segment target cache before reevaluating the active order.
	gun->Segment();
	attack->Segment();
	EXPECT_TRUE( owner->IsCurCmdFinished() );
	EXPECT_EQ( owner->GetNextCommand(), nullptr );
	EXPECT_FALSE( gun->IsFiring() );
}

TEST_F( EntrenchedTankAttack, RejectsHullGunOutsideItsArc )
{
	InitializeWeapons( false );
	weapon->wDeltaAngle = 0;
	// Put the cannon on the hull facing away from the target; the turret MG cannot pierce it.
	auto *stats =
			const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
	stats->platforms[0].guns[0].wDirection = 32768;
	IUnitState *attack = StartEntrenchedAttack();
	ASSERT_NE( attack, nullptr );
	attack->Segment();
	EXPECT_TRUE( owner->IsCurCmdFinished() );
	EXPECT_EQ( gun->GetRejectReason(), ACK_NOT_IN_ATTACK_ANGLE );
	EXPECT_TRUE( owner->IsIdle() );
	EXPECT_EQ( owner->GetNextCommand(), nullptr );
}

TEST_F( AggressiveAttacker, DefaultsAndSupportedClasses )
{
	CObj<NDb::SExtendedStats> defaults = new NDb::SExtendedStats;
	EXPECT_FALSE( defaults->bAggressiveAttacker );
	auto *mutableStats = const_cast<NDb::SUnitBaseRPGStats *>( owner->GetStats() );
	for ( const auto type : { NDb::RPG_TYPE_ARM_LIGHT,
	                          NDb::RPG_TYPE_ARM_MEDIUM,
	                          NDb::RPG_TYPE_ARM_HEAVY,
	                          NDb::RPG_TYPE_ARM_SUPER,
	                          NDb::RPG_TYPE_SPG_ASSAULT,
	                          NDb::RPG_TYPE_SPG_ANTITANK,
	                          NDb::RPG_TYPE_SPG_SUPER } )
	{
		mutableStats->etype = type;
		EXPECT_TRUE( owner->IsAggressiveAttacker() ) << type;
	}
	for ( const auto type :
	      { NDb::RPG_TYPE_SPG_AAGUN, NDb::RPG_TYPE_ART_HEAVY_GUN, NDb::RPG_TYPE_ART_GUN, NDb::RPG_TYPE_TRN_SUPPORT } )
	{
		mutableStats->etype = type;
		EXPECT_FALSE( owner->IsAggressiveAttacker() ) << type;
	}
	mutableStats->etype = NDb::RPG_TYPE_ARM_MEDIUM;
	extended->bAggressiveAttacker = false;
	EXPECT_FALSE( owner->IsAggressiveAttacker() );
}

TEST_F( AggressiveAttacker, UsesSharedVisibilityBeyondPersonalSight )
{
	ASSERT_GT( fabs( enemy->GetCenterPlain() - owner->GetCenterPlain() ), owner->GetSightRadius() );
	EXPECT_FLOAT_EQ( owner->GetTargetScanRadius(), 160 );
	ExpectTarget( enemy );
	PlaceUnit( enemy, 100, false );
	ExpectTarget( nullptr );
	PlaceUnit( enemy, 100, true, 0 );
	ExpectTarget( nullptr );
	PlaceUnit( enemy, 100, true, 2 );
	ExpectTarget( nullptr );
}

TEST_F( AggressiveAttacker, RejectsMinimumMaximumRangeAndEmptyAmmo )
{
	for ( const float distance : { 4.0f, 200.0f } )
	{
		PlaceUnit( enemy, distance );
		ExpectTarget( nullptr );
	}
	PlaceUnit( enemy, 100 );
	ExpectTarget( enemy );
	ammo->nAmmo = 0;
	ExpectTarget( nullptr );
}

TEST_F( AggressiveAttacker, ExplicitOrdersKeepTheirTargetingRules )
{
	EXPECT_TRUE( owner->UsesAggressiveTargeting() );
	CPtr<IUnitState> attack = MakeObject<IUnitState>( 0x1108D4DE );
	owner->SetCurState( attack );
	EXPECT_FALSE( owner->UsesAggressiveTargeting() );
	CPtr<CAICommand> command = MakeObject<CAICommand>( 0x1108D44D );
	command->SetStationaryAutoAttack();
	PlaceUnit( owner, 0, true, 0, command );
	owner->SetCurState( attack );
	EXPECT_TRUE( owner->UsesAggressiveTargeting() );
	RoundTrip( command );
	EXPECT_TRUE( command->IsStationaryAutoAttack() );
}

TEST_F( AggressiveAttacker, HoldFireSuppressesCachedTargets )
{
	ExpectTarget( enemy );
	owner->SetBehaviourFire( SBehaviour::EFNoFire );
	EXPECT_EQ( owner->AnalyzeTargetScan( nullptr, false, false ), 0 );
}

TEST_F( AggressiveAttacker, ExplicitWaitSuppressesCachedTargets )
{
	ExpectTarget( enemy );
	SetExplicitWait();
	EXPECT_FALSE( owner->UsesAggressiveTargeting() );
	EXPECT_EQ( owner->AnalyzeTargetScan( nullptr, false, false ), 0 );
}

TEST_F( AggressiveAttacker, UnreachableCachedTargetDoesNotMaskValidTarget )
{
	CPtr<CAIUnit> unreachable = MakeObject<CAIUnit>( AI_TANK );
	PlaceUnit( unreachable, 200 );
	cachedTargets = { unreachable, enemy };
	PlaceUnit( owner, 0, true, 0 );
	CAIUnit *target = nullptr;
	CBasicGun *selectedGun = nullptr;
	owner->LookForTarget( nullptr, false, &target, &selectedGun );
	EXPECT_EQ( target, enemy.GetPtr() );
	EXPECT_EQ( selectedGun, gun.GetPtr() );
}

TEST_F( AggressiveAttacker, FactoryCreatesStationaryAttackAndRangeLossEndsItAfterLoad )
{
	IUnitState *attack = StartAutomaticAttack();
	ASSERT_NE( attack, nullptr );
	attack->Segment();
	ASSERT_FALSE( owner->IsCurCmdFinished() );
	ExpectStationaryFiring( attack );
	RoundTrip( attack );
	ExpectStationaryFiring( attack );
	const CVec2 originalPosition = owner->GetCenterPlain();
	PlaceUnit( enemy, 200 );
	attack->Segment();
	EXPECT_TRUE( owner->IsCurCmdFinished() );
	EXPECT_EQ( owner->GetCenterPlain(), originalPosition );
}

TEST_F( AggressiveAttacker, HoldFireEndsActiveAutomaticAttack )
{
	IUnitState *attack = StartAutomaticAttack();
	ASSERT_NE( attack, nullptr );
	attack->Segment();
	owner->SetBehaviourFire( SBehaviour::EFNoFire );
	attack->Segment();
	EXPECT_TRUE( owner->IsCurCmdFinished() );
}

TEST_F( AggressiveAttacker, AcquisitionQueuesStationaryAttackWithoutExternalOrders )
{
	PrepareGuard();
	ExpectTarget( enemy );
	ASSERT_EQ( owner->AnalyzeTargetScan( nullptr, false, false ), 3 );
	CAICommand *command = owner->GetNextCommand();
	ASSERT_NE( command, nullptr );
	EXPECT_EQ( command->ToUnitCmd().nCmdType, ACTION_COMMAND_ATTACK_UNIT );
	EXPECT_EQ( command->ToUnitCmd().nObjectID, enemy->GetUniqueId() );
	EXPECT_TRUE( command->IsStationaryAutoAttack() );
	EXPECT_TRUE( command->IsFromAI() );
}

TEST_F( AggressiveAttacker, ExplicitAttackCanReplaceAutomaticAttackOnTheSameEnemy )
{
	IUnitState *attack = StartAutomaticAttack();
	ASSERT_NE( attack, nullptr );
	CPtr<CAICommand> command = MakeObject<CAICommand>( 0x1108D44D );
	command->ToUnitCmd().nCmdType = ACTION_COMMAND_ATTACK_UNIT;
	command->ToUnitCmd().nObjectID = enemy->GetUniqueId();
	EXPECT_EQ( attack->TryInterruptState( command ), TSIR_YES_IMMIDIATELY );
}

TEST_F( AggressiveAttacker, SavedAutomaticAttackFinishesWhenTargetBecomesHidden )
{
	CPtr<IUnitState> attack = MakeObject<IUnitState>( 0x1108D4DE );
	bool stationary = true;
	LoadFields( attack,
	            [&]( IBinSaver &saver )
	            {
								saver.Add( 14, &owner );
								saver.Add( 19, &enemy );
								saver.Add( 24, &stationary );
							} );
	RoundTrip( attack );
	PlaceUnit( enemy, 100, false );
	attack->Segment();
	EXPECT_TRUE( owner->IsCurCmdFinished() );
}

// Reuse the real weapon/state fixture to compare automatic aircraft fire with explicit orders.
class BlockLooseAirAttacks : public AggressiveAttacker
{
protected:
	int GetGunCeiling() const override
	{
		return 80;
	}

	void SetUp() override
	{
		AggressiveAttacker::SetUp();
		extended->bAggressiveAttacker = false;
		extended->bBlockLooseAirAttacks = true;
		weapon->nCeiling = 80;
		enemy = MakeAircraft( 100 );
	}

	void ExpectRangeLossEndsAttack()
	{
		IUnitState *attack = StartAutomaticAttack();
		ASSERT_NE( attack, nullptr );
		attack->Segment();
		ASSERT_FALSE( owner->IsCurCmdFinished() );
		ExpectStationaryFiring( attack );
		RoundTrip( owner->GetCurCmd() );
		RoundTrip( attack );
		ExpectStationaryFiring( attack );
		const CVec2 originalPosition = owner->GetCenterPlain();
		PlaceUnit( enemy, 200 );
		attack->Segment();
		EXPECT_TRUE( owner->IsCurCmdFinished() );
		EXPECT_EQ( owner->GetCenterPlain(), originalPosition );
	}
};

TEST_F( BlockLooseAirAttacks, DefaultsToFalseAndMissingExtendedStatsPreserveLegacyTargeting )
{
	CObj<NDb::SExtendedStats> defaults = new NDb::SExtendedStats;
	EXPECT_FALSE( defaults->bBlockLooseAirAttacks );
	PlaceUnit( enemy, 200 );
	owner->SetCurState( MakeObject<IUnitState>( 0x1108D4DE ) );
	ExpectTarget( nullptr );
	extended->bBlockLooseAirAttacks = false;
	EXPECT_FALSE( owner->BlocksLooseAirAttacks() );
	ExpectTarget( enemy );
	auto *stats =
			const_cast<NDb::SMechUnitRPGStats *>( dynamic_cast<const NDb::SMechUnitRPGStats *>( owner->GetStats() ) );
	stats->pExtendedStats = nullptr;
	EXPECT_FALSE( owner->BlocksLooseAirAttacks() );
	ExpectTarget( enemy );
}

TEST_F( BlockLooseAirAttacks, RequiresEnemyWithinRangeCeilingAndAmmo )
{
	ExpectTarget( enemy );
	PlaceUnit( enemy, 200 );
	ExpectTarget( nullptr );
	PlaceUnit( enemy, 100, true, 0 );
	ExpectTarget( nullptr );
	PlaceUnit( enemy, 100 );
	weapon->nCeiling = 20;
	ExpectTarget( nullptr );
	weapon->nCeiling = 80;
	ammo->nAmmo = 0;
	ExpectTarget( nullptr );
}

TEST_F( BlockLooseAirAttacks, GroundTargetsRetainLegacyRangeRules )
{
	enemy = MakeObject<CAIUnit>( AI_TANK );
	PlaceUnit( enemy, 200 );
	owner->SetCurState( MakeObject<IUnitState>( 0x1108D4DE ) );
	ExpectTarget( enemy );
}

TEST_F( BlockLooseAirAttacks, UnreachableCachedAircraftDoesNotMaskInRangeTarget )
{
	CPtr<CAIUnit> unreachable = MakeAircraft( 200 );
	cachedTargets = { unreachable, enemy };
	PlaceUnit( owner, 0, true, 0 );
	CAIUnit *target = nullptr;
	CBasicGun *selectedGun = nullptr;
	owner->LookForTarget( nullptr, false, &target, &selectedGun );
	EXPECT_EQ( target, enemy.GetPtr() );
	EXPECT_EQ( selectedGun, gun.GetPtr() );
}

TEST_F( BlockLooseAirAttacks, GlobalAircraftScanRejectsDistantPlanesAndQueuesInRangeFire )
{
	PrepareGuard();
	cacheDuration = 0;
	CPtr<CAIUnit> unreachable = MakeAircraft( 200 );
	unreachable->nUniqueID = 124;
	for ( CAIUnit *plane : { unreachable.GetPtr(), enemy.GetPtr() } )
	{
		units.AddUnitToUnits( plane, plane->GetPlayer(), plane->GetStats()->etype );
		units.AddUnitToMap( plane );
	}
	PlaceUnit( owner, 0, true, 0, owner->GetCurCmd() );
	CAIUnit *target = nullptr;
	CBasicGun *selectedGun = nullptr;
	owner->LookForTarget( nullptr, false, &target, &selectedGun );
	ASSERT_EQ( target, enemy.GetPtr() );
	EXPECT_EQ( selectedGun, gun.GetPtr() );
	ASSERT_EQ( owner->AnalyzeTargetScan( nullptr, false, false ), 3 );
	CAICommand *command = owner->GetNextCommand();
	ASSERT_NE( command, nullptr );
	EXPECT_TRUE( command->IsStationaryAutoAttack() );
	EXPECT_EQ( command->ToUnitCmd().nObjectID, enemy->GetUniqueId() );
}

TEST_F( BlockLooseAirAttacks, TankDropsAircraftAfterItLeavesRangeIncludingAfterLoad )
{
	ExpectRangeLossEndsAttack();
}

TEST_F( BlockLooseAirAttacks, HoldFireSuppressesCachedAndActiveAircraftAttacks )
{
	ExpectTarget( enemy );
	owner->SetBehaviourFire( SBehaviour::EFNoFire );
	EXPECT_EQ( owner->AnalyzeTargetScan( nullptr, false, false ), 0 );
	IUnitState *attack = StartAutomaticAttack();
	ASSERT_NE( attack, nullptr );
	attack->Segment();
	owner->SetBehaviourFire( SBehaviour::EFNoFire );
	attack->Segment();
	EXPECT_TRUE( owner->IsCurCmdFinished() );
}

TEST_F( BlockLooseAirAttacks, ExplicitAttackOverridesStationaryFireAndMayPursue )
{
	IUnitState *attack = StartAutomaticAttack();
	ASSERT_NE( attack, nullptr );
	CPtr<CAICommand> command = MakeObject<CAICommand>( 0x1108D44D );
	command->ToUnitCmd().nCmdType = ACTION_COMMAND_ATTACK_UNIT;
	command->ToUnitCmd().nObjectID = enemy->GetUniqueId();
	EXPECT_EQ( attack->TryInterruptState( command ), TSIR_YES_IMMIDIATELY );
	ASSERT_NE( StartAutomaticAttack( false ), nullptr );
	PlaceUnit( enemy, 200 );
	ASSERT_FALSE( owner->GetCurCmd()->IsStationaryAutoAttack() );
	ASSERT_TRUE( owner->CanMove() );
	ASSERT_TRUE( gun->CanShootToUnit( enemy ) );
	estimator->Reset( enemy, false, 0 );
	EXPECT_EQ( estimator->GetBestUnit(), enemy.GetPtr() );
	EXPECT_EQ( estimator->GetBestGun(), gun.GetPtr() );
}

class BlockLooseAirAttacksTransport : public BlockLooseAirAttacks
{
	int GetOwnerType() const override
	{
		return AI_TRANSPORT_UNIT;
	}
};

TEST_F( BlockLooseAirAttacksTransport, TransportFactoryPreservesStationaryAttack )
{
	ExpectRangeLossEndsAttack();
}

class BlockLooseAirAttacksArtillery : public BlockLooseAirAttacks
{
	int GetOwnerType() const override
	{
		return AI_ARTILLERY;
	}
};

TEST_F( BlockLooseAirAttacksArtillery, ZeroSetupArtilleryFactoryPreservesStationaryAttack )
{
	ExpectRangeLossEndsAttack();
}

class ZeroingInModifiers : public AggressiveAttacker
{
	int GetOwnerType() const override
	{
		return AI_ARTILLERY;
	}

	bool UsesArtilleryGun() const override
	{
		return true;
	}

protected:
	CPtr<IUnitState> StartZeroingIn( const CVec2 &point )
	{
		// Give Stop() a real path, while reusing the gun/range fixture above.
		owner->CBasePathUnit::Init( owner->GetCenter(), 0, GetAIMap(), nullptr, nullptr );
		auto *bonus = MakeRecord<NDb::SUnitStatsModifier>( "UnitStatsModifier" );
		bonus->weaponDamage.fMultBonus = 2;
		bonus->weaponRelaxTime.fMultBonus = 0;
		bonus->cover.fAddBonus = 0.25f;
		auto *ability = MakeRecord<NDb::SUnitSpecialAblityDesc>( "UnitSpecialAblityDesc" );
		ability->eName = NDb::ABILITY_ZEROING_IN;
		ability->pStatsBonus = bonus;
		ability->fParameter = 50;
		auto *actions = const_cast<NDb::SUnitActions *>( owner->GetStats()->GetActions() );
		actions->specialAbilities = { ability };
		CPtr<CAICommand> command = MakeObject<CAICommand>( 0x1108D44D );
		command->ToUnitCmd().nCmdType = ACTION_COMMAND_RANGE_AREA;
		command->ToUnitCmd().vPos = point;
		CPtr<IUnitState> state = owner->GetStatesFactory()->ProduceState( owner, command );
		owner->SetCurState( state );
		return state;
	}
};

TEST_F( ZeroingInModifiers, AppliesConfiguredBonusAndRemovesItOnInterruptionAfterSaveLoad )
{
	auto *other = MakeRecord<NDb::SUnitStatsModifier>( "UnitStatsModifier" );
	other->weaponDamage.fMultBonus = 3;
	owner->SetStatsModifier( "test.other", other );
	CPtr<IUnitState> state = StartZeroingIn( CVec2( 80, 180 ) );
	ASSERT_TRUE( state );
	EXPECT_EQ( owner->GetStatsModifier()->weaponDamage.Get( 10 ), 60 );
	EXPECT_EQ( owner->GetStatsModifier()->weaponRelaxTime.Get( 10 ), 0 );
	EXPECT_EQ( owner->GetStatsModifier()->cover.Get( 1 ), 1.25f );
	RoundTrip( state );
	RoundTrip( owner );
	// Loading the unit reconstructs its owned state; cancel the newly loaded instance.
	state = owner->GetState();
	ASSERT_TRUE( IsValid( state ) );
	EXPECT_EQ( owner->GetStatsModifier()->weaponDamage.Get( 10 ), 60 );
	EXPECT_EQ( state->TryInterruptState( nullptr ), TSIR_YES_IMMIDIATELY );
	EXPECT_EQ( owner->FindStatsModifier( NStatsModifierSource::Ability( NDb::ABILITY_ZEROING_IN ) ), nullptr );
	EXPECT_EQ( owner->GetStatsModifier()->weaponDamage.Get( 10 ), 30 );
	EXPECT_EQ( owner->GetStatsModifier()->weaponRelaxTime.Get( 10 ), 10 );
	EXPECT_EQ( owner->GetStatsModifier()->cover.Get( 1 ), 1 );
}

TEST_F( ZeroingInModifiers, RejectedOutOfRangeCommandDoesNotApplyBonus )
{
	CPtr<IUnitState> state = StartZeroingIn( CVec2( 80, 2000 ) );
	ASSERT_TRUE( state );
	EXPECT_EQ( owner->FindStatsModifier( NStatsModifierSource::Ability( NDb::ABILITY_ZEROING_IN ) ), nullptr );
	EXPECT_EQ( owner->GetStatsModifier()->weaponDamage.Get( 10 ), 10 );
	EXPECT_EQ( state->TryInterruptState( nullptr ), TSIR_YES_IMMIDIATELY );
}
} // namespace
