#include "stdafx.h"

#include "B2_M1_Terrain/fmtVSO.h"
#include "BitFields.h"
#include "Common_RTS_AI/AIClasses.h"
#include "Misc/StrProc.h"
#include "Stats_B2_M1/ActionCommand.h"
#include "Stats_B2_M1/RPGStats.h"
#include "Stats_B2_M1/Season.h"
#include "System/FilePath.h"
#include "System/XmlSaver.h"
#include "Tools_Resources.h"

#include <algorithm>

namespace NBitField
{
const std::vector<SField> &UnitCommands()
{
	// Keep the checklist order independent of the sparse command IDs. Only the start command dialog sorts by name.
	static const std::vector<SField> commands = {
		{ "Move to point", ACTION_COMMAND_MOVE_TO },
		{ "Attack unit", ACTION_COMMAND_ATTACK_UNIT, true },
		{ "Attack object", ACTION_COMMAND_ATTACK_OBJECT, true },
		{ "Swarm to point", ACTION_COMMAND_SWARM_TO },
		{ "Load to truck", ACTION_COMMAND_LOAD, true },
		{ "Unload from truck", ACTION_COMMAND_UNLOAD },
		{ "Enter to building", ACTION_COMMAND_ENTER, true },
		{ "Leave from building", ACTION_COMMAND_LEAVE },
		{ "Rotate to point", ACTION_COMMAND_ROTATE_TO },
		{ "Rotate turret", ACTION_COMMAND_ROTATE_TURRET_TO },
		{ "Stop all actions", ACTION_COMMAND_STOP },
		{ "Infantry can change formation", ACTION_COMMAND_PARADE },
		{ "Place mine on point", ACTION_COMMAND_PLACEMINE },
		{ "Clear mines in area", ACTION_COMMAND_CLEARMINE },
		{ "Guard area", ACTION_COMMAND_GUARD },
		{ "Ambush mode", ACTION_COMMAND_AMBUSH },
		{ "Range area (artillery)", ACTION_COMMAND_RANGE_AREA },
		{ "Suppressive fire (artillery)", ACTION_COMMAND_ART_BOMBARDMENT },
		{ "Paradrop", 22 }, // Legacy maps use this ID, which has no current EActionCommand enumerator.
		{ "Resupply with ammo", ACTION_COMMAND_RESUPPLY },
		{ "Repair damaged units", ACTION_COMMAND_REPAIR },
		{ "Build fences", ACTION_COMMAND_BUILD_FENCE_BEGIN },
		{ "Build entrenchments", ACTION_COMMAND_ENTRENCH_BEGIN },
		{ "Use spyglasses", ACTION_COMMAND_USE_SPYGLASS },
		{ "Hook artillery", ACTION_COMMAND_TAKE_ARTILLERY, true },
		{ "Deplay artillery", ACTION_COMMAND_DEPLOY_ARTILLERY },
		{ "Place anti-tank defence", ACTION_COMMAND_PLACE_ANTITANK },
		{ "Follow target", ACTION_COMMAND_FOLLOW, true },
		{ "Change shell type (artillery)", ACTION_COMMAND_CHANGE_SHELLTYPE },
		{ "Repair object", ACTION_COMMAND_REPEAR_OBJECT, true },
		{ "Build bridge", ACTION_COMMAND_BUILD_BRIDGE },
		{ "Stand ground", ACTION_COMMAND_STAND_GROUND },
		{ "Heal infantry", ACTION_COMMAND_HEAL_INFANTRY },
		{ "Change movement mode", ACTION_COMMAND_CHANGE_MOVEMENT },
		{ "Fill resource units", ACTION_COMMAND_FILL_RU },
		{ "Move to regular grid", ACTION_COMMAND_MOVE_TO_GRID },
		{ "Capture artillery", ACTION_COMMAND_CATCH_ARTILLERY },
		{ "Enter mech unit", ACTION_COMMAND_MECH_ENTER },
		{ "Wait", ACTION_COMMAND_WAIT },
		{ "Entrench Self", ACTION_COMMAND_ENTRENCH_SELF },
		{ "Patrol", ACTION_COMMAND_PATROL } };
	return commands;
}

const SField *FindUnitCommand( int nCommand )
{
	for ( const auto &command : UnitCommands() )
	{
		if ( command.nValue == nCommand )
		{
			return &command;
		}
	}
	return nullptr;
}

int SField::operator&( IXmlSaver &saver )
{
	saver.Add( "Name", &szName );
	saver.Add( "Value", &nValue );
	return 0;
}

namespace
{
	// AI classes and soil flags are masks. The editor stores their bit positions.
	constexpr int BitIndex( unsigned nMask )
	{
		int nIndex = 0;
		while ( nMask > 1 )
		{
			nMask >>= 1;
			++nIndex;
		}
		return nIndex;
	}
} // namespace

std::vector<SField> LoadFields( const std::string &szDefinition, const std::string &szStartFolder )
{
	// Older types.xml files name the former XML files. Resolve these aliases before any per-user file lookup.
	std::string key = szDefinition;
	NStr::TrimRight( key ); // The old SoilParams path had a trailing space.
	NStr::ToLowerASCII( &key );
	std::replace( key.begin(), key.end(), '\\', '/' );
	if ( key == "aiactions" || key == "editor/bitfields/aiactions.xml" || key == "editor/bitfields/aiactions.ini" )
	{
		return UnitCommands();
	}
	if ( key == "aiclasses" || key == "editor/bitfields/aiclasses.xml" )
	{
		return { { "Wheel", BitIndex( EAC_WHELL ) },
		         { "Track", BitIndex( EAC_TRACK ) },
		         { "Human", BitIndex( EAC_HUMAN ) },
		         { "River", BitIndex( EAC_RIVER ) },
		         { "Sea", BitIndex( EAC_SEA ) } };
	}
	if ( key == "daytime" || key == "editor/bitfields/daytime.xml" )
	{
		return { { "Morning", NDb::DAY_MORNING },
		         { "Day", NDb::DAY_DAY },
		         { "Evening", NDb::DAY_EVENING },
		         { "Night", NDb::DAY_NIGHT } };
	}
	if ( key == "optionmodes" || key == "editor/bitfields/optionmodes.xml" )
	{
		// Bit positions in the options menu's private EOptionModes mask.
		return { { "Intermission", 0 }, { "Mission", 1 }, { "Multiplayer", 2 }, { "MPFilter", 3 } };
	}
	if ( key == "soilparams" || key == "editor/bitfields/soilparams.xml" )
	{
		return { { "Leave traces", BitIndex( SVectorStripeObjectDesc::ESP_TRACE ) },
		         { "Dust from wheels", BitIndex( SVectorStripeObjectDesc::ESP_DUST ) },
		         { "RailRoad", BitIndex( SVectorStripeObjectDesc::ESP_RAIL ) },
		         { "WaterSplash", BitIndex( SVectorStripeObjectDesc::ESP_SPLASH ) } };
	}
	if ( key == "weapons" || key == "editor/bitfields/weapons.xml" )
	{
		using Weapon = NDb::SWeaponRPGStats;
		return { { "Pistol", Weapon::WEAPON_PISTOL },
		         { "Machinegun", Weapon::WEAPON_MACHINEGUN },
		         { "Submachinegun", Weapon::WEAPON_SUBMACHINEGUN },
		         { "Rifle", Weapon::WEAPON_RIFLE },
		         { "Sniper rifle", Weapon::WEAPON_SNIPER_RIFLE },
		         { "Anti-tank rifle", Weapon::WEAPON_ANTITANK_RIFLE },
		         { "Bazooka", Weapon::WEAPON_BAZOOKA },
		         { "Piat", Weapon::WEAPON_PIAT },
		         { "Rifle american", Weapon::WEAPON_RIFLE_AMERICAN },
		         { "Flame thrower", Weapon::WEAPON_FLAME_THROWER },
		         { "Sten", Weapon::WEAPON_STEN },
		         { "Panzerfaust", Weapon::WEAPON_PANZERFAUST },
		         { "Luftfaust", Weapon::WEAPON_LUFTFAUST },
		         { "Heavy cannon", Weapon::WEAPON_HEAVY_CANNON } };
	}

	// Mod-defined checklists still use their original path and the existing XML format.
	std::vector<SField> fields;
	LoadXMLResource( NFile::JoinPath( szStartFolder, szDefinition ), "Fields", fields );
	return fields;
}

bool IsSet( const uint8_t *pData, int nSize, int nValue )
{
	if ( !pData || nValue < 0 || nValue / 8 >= nSize )
	{
		return false;
	}
	return ( pData[nValue / 8] & ( 1 << ( nValue % 8 ) ) ) != 0;
}

void Store( const std::vector<SField> &fields, const std::vector<bool> &checked, uint8_t *pData, int nSize )
{
	if ( !pData || nSize <= 0 )
	{
		return;
	}
	// Only change bits represented by checkboxes. Other bits may belong to a newer game or a mod.
	for ( size_t i = 0; i < fields.size() && i < checked.size(); ++i )
	{
		const int nValue = fields[i].nValue;
		if ( nValue < 0 || nValue / 8 >= nSize )
		{
			continue;
		}
		const uint8_t mask = static_cast<uint8_t>( 1 << ( nValue % 8 ) );
		uint8_t &byte = pData[nValue / 8];
		if ( checked[i] )
		{
			byte |= mask;
		}
		else
		{
			byte &= ~mask;
		}
	}
}
} // namespace NBitField
