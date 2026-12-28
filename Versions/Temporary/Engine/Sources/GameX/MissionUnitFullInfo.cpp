#include "stdafx.h"

#include "B2_M1_World/MOBuilding.h"
#include "B2_M1_World/MOUnitMechanical.h"
#include "InterfaceMissionInternal.h"
#include "InterfaceState.h"
#include "Misc/StrProc.h"
#include "MissionUnitFullInfo.h"
#include "ScenarioTracker.h"
#include "System/Text.h"
#include "UI/Window.h"
#include "UISpecificB2/DBUISpecificB2.h"
#include "WeaponReloadBackground.h"

#include "GameX_export.h"

#include <fmt/xchar.h>

const int SUPPLIES_COUNT = 1000; // CRAP - magic number
const int SUPPLIES_COUNT_INFINITE = 1000000;

const int BASE_ID_3D_OBJECT = 10000;
const int BASE_ID_3D_REINF = 20000;
const int BASE_ID_3D_SUPER_WEAPON = 30000;

namespace
{

constexpr int PERSONAL_VETERANCY_STAR_SLOTS = 4;

const NDb::SPersonalExpLevels *GetPersonalVeterancyLevels( const NDb::SHPObjectRPGStats *pStats )
{
	if ( const auto *pMech = dynamic_cast<const NDb::SMechUnitRPGStats *>( pStats ) )
	{
		return pMech->pPersonalExpLevels.GetPtr();
	}
	if ( const auto *pSquad = dynamic_cast<const NDb::SSquadRPGStats *>( pStats ) )
	{
		return pSquad->pPersonalExpLevels.GetPtr();
	}
	return nullptr;
}

template <typename... TArgs>
std::wstring FormatVeterancyText( const char *pszResource, const TArgs &...args )
{
	const std::wstring &wszFormat =
			NText::GetText( fmt::format( "Other/Text/Game/PersonalVeterancy/{}.txt", pszResource ) );
	if ( wszFormat.empty() )
	{
		return NStr::ToUnicode( fmt::format( "Missing text: PersonalVeterancy/{}", pszResource ) );
	}
	try
	{
		return fmt::vformat( fmt::wstring_view( wszFormat ), fmt::make_wformat_args( args... ) );
	}
	catch ( const fmt::format_error & )
	{
		// Show the affected resource without interrupting the mission UI.
		return NStr::ToUnicode( fmt::format( "Invalid text: PersonalVeterancy/{}", pszResource ) );
	}
}

std::wstring FormatPersonalVeterancyBonus( const NDb::SUnitStatsModifier *pBonus )
{
	if ( !pBonus )
	{
		return {};
	}

	using SModifier = NDb::SUnitStatsModifier;

	struct SModifierLabel
	{
		const char *pszResource;
		SModifier::SParameterModifier SModifier::*pMember;
		int nBeneficialDirection;
	};

	// Lower values are beneficial for incoming damage, exposure, dispersion and delays.
	static constexpr SModifierLabel modifierLabels[] = {
		{ "Durability", &SModifier::durability, -1 },
		{ "SmallAABBCoeff", &SModifier::smallAABBCoeff, -1 },
		{ "Camouflage", &SModifier::camouflage, 1 },
		{ "SightPower", &SModifier::sightPower, 1 },
		{ "SightRange", &SModifier::sightRange, 1 },
		{ "Speed", &SModifier::speed, 1 },
		{ "RotateSpeed", &SModifier::rotateSpeed, 1 },
		{ "WeaponDispersion", &SModifier::weaponDispersion, -1 },
		{ "WeaponDamage", &SModifier::weaponDamage, 1 },
		{ "WeaponPiercing", &SModifier::weaponPiercing, 1 },
		{ "WeaponTrackDamageProb", &SModifier::weaponTrackDamageProb, 1 },
		{ "WeaponRelaxTime", &SModifier::weaponRelaxTime, -1 },
		{ "WeaponAimTime", &SModifier::weaponAimTime, -1 },
		{ "WeaponShellSpeed", &SModifier::weaponShellSpeed, 1 },
		{ "WeaponArea", &SModifier::weaponArea, 1 },
		{ "WeaponArea2", &SModifier::weaponArea2, 1 },
		{ "Cover", &SModifier::cover, -1 },
	};

	std::wstring wszBonus;
	for ( const SModifierLabel &entry : modifierLabels )
	{
		const SModifier::SParameterModifier &parameter = pBonus->*entry.pMember;
		const bool bHasAdd = parameter.fAddBonus != 0.0f;
		const bool bHasMultiplier = parameter.fMultBonus != 1.0f;
		if ( !bHasAdd && !bHasMultiplier && parameter.nZeroCount == 0 )
		{
			continue;
		}

		const double fMultiplierChange = static_cast<double>( parameter.fMultBonus ) - 1.0;
		double fDirection = 0.0;
		std::wstring wszChange;
		if ( parameter.nZeroCount != 0 )
		{
			wszChange = FormatVeterancyText( "SetToZero" );
			fDirection = -1.0;
		}
		else
		{
			std::wstring wszAdd;
			if ( bHasAdd )
			{
				const bool bTime = entry.pMember == &SModifier::weaponRelaxTime || entry.pMember == &SModifier::weaponAimTime;
				wszAdd = bTime ? FormatVeterancyText( "Seconds", parameter.fAddBonus / 1000.0 )
				               : fmt::format( L"{:+}", parameter.fAddBonus );
			}
			const std::wstring wszPercent =
					bHasMultiplier ? FormatVeterancyText( "Percent", fMultiplierChange * 100.0 ) : std::wstring();
			if ( bHasAdd && bHasMultiplier )
			{
				// Addition comes first. The net change depends on the base stat.
				wszChange = FormatVeterancyText( "Combined", wszAdd, wszPercent );
			}
			else
			{
				wszChange = bHasAdd ? wszAdd : wszPercent;
				fDirection = bHasAdd ? parameter.fAddBonus : fMultiplierChange;
			}
		}

		wszBonus += L"<br>";
		const double fBenefit = fDirection * entry.nBeneficialDirection;
		if ( fBenefit != 0.0 )
		{
			wszBonus += fBenefit > 0.0 ? L"<color=green>" : L"<color=red>";
		}
		wszBonus += FormatVeterancyText( entry.pszResource, wszChange );
		if ( fBenefit != 0.0 )
		{
			// The text renderer keeps the color across line breaks.
			wszBonus += L"<color=white>";
		}
	}
	return wszBonus;
}

} // namespace

// CMissionUnitFullInfo

CMissionUnitFullInfo::CMissionUnitFullInfo() {}

CMissionUnitFullInfo::~CMissionUnitFullInfo()
{
	Clear3DView();
}

void CMissionUnitFullInfo::InitByReinf( IWindow *pInfo, IWindow *pAppearanceWnd, NDb::ESeason _eSeason )
{
	eSeason = _eSeason;

	InitPrivate( pInfo, pAppearanceWnd, ET_REINF );
}

void CMissionUnitFullInfo::InitByMission( IWindow *pInfo, IWindow *pAppearanceWnd, NDb::ESeason _eSeason )
{
	eSeason = _eSeason;

	InitPrivate( pInfo, pAppearanceWnd, ET_OBJECT );
}

void CMissionUnitFullInfo::InitBySuperWeapon( IWindow *pInfo, IWindow *pAppearanceWnd, NDb::ESeason _eSeason )
{
	eSeason = _eSeason;

	InitPrivate( pInfo, pAppearanceWnd, ET_SUPER_WEAPON );
}

void CMissionUnitFullInfo::InitPrivate( IWindow *_pInfo, IWindow *pAppearanceWnd, EType _eType )
{
	eType = _eType;

	IWindow *pInfo = GetChildChecked<IWindow>( _pInfo, "UnitFullInfo3", true );

	pName = GetChildChecked<ITextView>( pInfo, "Name", true );
	pWeaponsWnd = GetChildChecked<IWindow>( pInfo, "Weapons", true );
	pSuppliesWnd = GetChildChecked<IWindow>( pInfo, "Supplies", true );
	pMembersWnd = GetChildChecked<IWindow>( pInfo, "Members", true );

	pFlagWnd = GetChildChecked<IWindow>( pAppearanceWnd, "Flag", true );
	p3DCtrl = GetChildChecked<IWindow3DControl>( pAppearanceWnd, "3DControl", true );
	pFuelPanel = GetChildChecked<IWindow>( pAppearanceWnd, "Fuel", true );
	pFuelBar = GetChildChecked<IProgressBar>( pFuelPanel, "ProgressBar", true );
	if ( pFuelPanel )
	{
		pFuelPanel->ShowWindow( false );
	}

	pArmorsWnd = GetChildChecked<IWindow>( pAppearanceWnd, "Armors", true );
	pArmorFrontView = GetChildChecked<ITextView>( pArmorsWnd, "ArmorFront", true );
	pArmorSide1View = GetChildChecked<ITextView>( pArmorsWnd, "ArmorSide1", true );
	pArmorSide2View = GetChildChecked<ITextView>( pArmorsWnd, "ArmorSide2", true );
	pArmorBackView = GetChildChecked<ITextView>( pArmorsWnd, "ArmorBack", true );
	pArmorTopView = GetChildChecked<ITextView>( pArmorsWnd, "ArmorTop", true );

	pHPView = GetChildChecked<ITextView>( pAppearanceWnd, "HPView", true );
	if ( eType == ET_OBJECT && pAppearanceWnd )
	{
		pPersonalVeterancyView = pAppearanceWnd->GetChild( "PersonalVeterancy" );
		if ( pPersonalVeterancyView )
		{
			// Older layouts and custom skins can omit the experience bar.
			pPersonalVeterancyXPBar =
					dynamic_cast<IProgressBar *>( pPersonalVeterancyView->GetChild( "PersonalVeterancyXPBar" ) );
		}
	}

	pHPBarUnit = GetChildChecked<IProgressBar>( pAppearanceWnd, "HPBarUnit", true );
	pHitbarPanel = GetChildChecked<IWindow>( pAppearanceWnd, "HitbarPanel", true );

	if ( pWeaponsWnd )
	{
		for ( int i = 0;; ++i )
		{
			IWindow *pItem = pWeaponsWnd->GetChild( fmt::format( "WeaponBrief{:02d}", i + 1 ), true );
			if ( !pItem )
			{
				break;
			}

			weaponItems.push_back( SWeaponItem() );

			SWeaponItem &weaponItem = weaponItems.back();
			weaponItem.pItem = pItem;

			weaponItem.pDamage = GetChildChecked<ITextView>( pItem, "WeaponBriefDamage", true );
			weaponItem.pPenetration = GetChildChecked<ITextView>( pItem, "WeaponBriefPenetration", true );
			weaponItem.pAmmo = GetChildChecked<ITextView>( pItem, "WeaponBriefAmmo", true );
			weaponItem.pCount = GetChildChecked<ITextView>( pItem, "WeaponBriefCount", true );
			weaponItem.pIconBtn = dynamic_cast<IButton *>( pItem->GetChild( fmt::format( "WeaponBtn{}", i ), true ) );
			if ( !weaponItem.pIconBtn )
			{
				weaponItem.pIconBtn = GetChildChecked<IButton>( pItem, "WeaponBtn", true );
				weaponItem.pIconBtn->SetName( fmt::format( "{}{}", weaponItem.pIconBtn->GetName(), i ) );
			}
			weaponItem.pIcon = GetChildChecked<IWindow>( pItem, "WeaponIcon", true );
		}
		pWeaponFullName = GetChildChecked<ITextView>( pWeaponsWnd, "WeaponFullName", true );
		pWeaponFullDamage = GetChildChecked<ITextView>( pWeaponsWnd, "WeaponFullDamage", true );
		pWeaponFullPenetration = GetChildChecked<ITextView>( pWeaponsWnd, "WeaponFullPenetration", true );
		pWeaponFullAmmo = GetChildChecked<ITextView>( pWeaponsWnd, "WeaponFullAmmo", true );
	}

	if ( pMembersWnd )
	{
		for ( int i = 1;; ++i )
		{
			IWindow *pWnd = pMembersWnd->GetChild( fmt::format( "Member{:02d}", i ), true );
			IButton *pBtn = dynamic_cast<IButton *>( pWnd );
			if ( !pBtn )
			{
				break;
			}

			SViewMember viewMember;
			viewMember.pBtn = pBtn;
			viewMember.pIconWnd = GetChildChecked<IWindow>( pBtn, "MemberIcon", true );

			viewMembers.push_back( viewMember );
		}
		IWindow *pTransportTooltipHolderWnd = GetChildChecked<IWindow>( pMembersWnd, "TransportTooltipHolder", true );
		IWindow *pBuildingTooltipHolderWnd = GetChildChecked<IWindow>( pMembersWnd, "BuildingTooltipHolder", true );
		if ( pTransportTooltipHolderWnd )
		{
			wszTooltipMemberInTransport = pTransportTooltipHolderWnd->GetDBTooltipStr();
		}
		if ( pBuildingTooltipHolderWnd )
		{
			wszTooltipMemberInBuilding = pBuildingTooltipHolderWnd->GetDBTooltipStr();
		}
	}

	if ( pSuppliesWnd )
	{
		pSuppliesCountView = GetChildChecked<ITextView>( pSuppliesWnd, "SuppliesCount", true );
		pSuppliesCountInfinite = GetChildChecked<ITextView>( pSuppliesWnd, "SuppliesInfinite", true );
	}

	if ( pInfo )
	{
		pInfo->ShowWindow( true );
	}

	ClearInfo();

	int nBaseID;
	if ( eType == ET_OBJECT )
	{
		nBaseID = BASE_ID_3D_OBJECT;
	}
	else if ( eType == ET_REINF )
	{
		nBaseID = BASE_ID_3D_REINF;
	}
	else
	{
		nBaseID = BASE_ID_3D_SUPER_WEAPON;
	}
	SetBaseID3D( nBaseID );
}

void CMissionUnitFullInfo::ClearInfo()
{
	pBaseStats = 0;
	pBaseMO = 0;
	pSelStats = 0;
	pSelMO = 0;
	nSelWeapon = 0;
	nSelMember = -1;
	nCurSupplies = -1;
	nMaxSupplies = -1;
	wszLocalizedName = L"";
	fFuel = -1.0f;
	nPlayer = 0;

	weapons.clear();
	members.clear();
	armors.clear();
	objects.clear();

	HideSpecific();

	Clear3DView();
}

void CMissionUnitFullInfo::HideSpecific()
{
	for ( std::vector<SWeaponItem>::iterator it = weaponItems.begin(); it != weaponItems.end(); ++it )
	{
		SWeaponItem &item = *it;
		if ( item.pItem )
		{
			item.pItem->ShowWindow( false );
		}
	}

	for ( std::vector<SViewMember>::iterator it = viewMembers.begin(); it != viewMembers.end(); ++it )
	{
		SViewMember &viewMember = *it;
		if ( viewMember.pBtn )
		{
			viewMember.pBtn->ShowWindow( false );
		}
	}

	if ( pWeaponsWnd )
	{
		pWeaponsWnd->ShowWindow( false );
	}
	if ( pSuppliesWnd )
	{
		pSuppliesWnd->ShowWindow( false );
	}
	if ( pMembersWnd )
	{
		pMembersWnd->ShowWindow( false );
	}
	if ( pFlagWnd )
	{
		pFlagWnd->ShowWindow( false );
	}
	if ( pArmorsWnd )
	{
		pArmorsWnd->ShowWindow( false );
	}
	if ( pHitbarPanel )
	{
		pHitbarPanel->ShowWindow( false );
	}
	if ( pPersonalVeterancyView )
	{
		pPersonalVeterancyView->ShowWindow( false );
	}
	if ( pFuelPanel )
	{
		pFuelPanel->ShowWindow( false );
	}
}

void CMissionUnitFullInfo::Clear3DView()
{
	if ( p3DCtrl )
	{
		p3DCtrl->SetObjects( std::vector<IWindow3DControl::SObject>() );
	}
}

void CMissionUnitFullInfo::SetReinfUnit( const NDb::SHPObjectRPGStats *pStats )
{
	ClearInfo();

	if ( !pStats )
	{
		return;
	}

	pBaseStats = pStats;
	pSelStats = pStats;

	//	MakeName();
	MakeMembers( &members );

	MakeCurrent();

	MakeCurrentHP();

	//	ShowName();
	ShowMembers();

	ShowCurrent();
}

void CMissionUnitFullInfo::SetObject( CMapObj *pMO )
{
	if ( pMO && pMO == pBaseMO )
	{
		UpdateObject( pMO );
		return;
	}

	ClearInfo();

	if ( !pMO )
	{
		return;
	}

	pBaseMO = pMO;
	pSelMO = pMO;

	const NDb::SHPObjectRPGStats *pStats = pMO->GetStats();
	NI_VERIFY( pStats, "Incorrect unit's stats", return );

	pBaseStats = pStats;
	pSelStats = pStats;

	UpdatePersonalVeterancyTooltips();

	//	MakeName();
	MakeMembers( &members );

	MakeCurrent();

	//	ShowName();
	ShowMembers();

	ShowCurrent();
}

void CMissionUnitFullInfo::UpdateObject( CMapObj *pMO )
{
	if ( !pMO )
	{
		return;
	}
	if ( pMO != pBaseMO && pMO != pSelMO )
	{
		return;
	}

	const NDb::SHPObjectRPGStats *pStats = pMO->GetStats();
	NI_VERIFY( pStats, "Incorrect unit's stats", return );

	bool bSimilarMembers = false;
	bool bMembersDetailsUpdated = false;
	if ( pMO == pBaseMO )
	{
		std::vector<SMember> oldMembers;
		members.swap( oldMembers );
		MakeMembers( &members );
		bSimilarMembers = ( members == oldMembers );

		if ( !bSimilarMembers )
		{
			pSelStats = pBaseStats;
			pSelMO = pBaseMO;
			nSelWeapon = 0;
			nSelMember = -1;

			MakeCurrent();
		}
		else
		{
			for ( int i = 0; i < members.size(); ++i )
			{
				if ( members[i].nPassengerCount != oldMembers[i].nPassengerCount )
				{
					bMembersDetailsUpdated = true;
					break;
				}
			}
		}
	}

	if ( bSimilarMembers || bMembersDetailsUpdated )
	{
		SObjectStatus status;
		pSelMO->GetStatus( &status );

		if ( !status.bIsTransport )
		{
			if ( !IsSameWeapons( status ) )
			{
				nSelWeapon = 0;
				MakeWeapons( status, dynamic_cast<IMOSquad *>( pSelMO.GetPtr() ) != 0 );
			}
			else
			{
				UpdateWeaponsAmmo( status );
			}
		}
		else
		{
			MakeCurrentSupplies();
		}

		MakeCurrentHP();
		MakeCurrentFuel();

		MakeCurrent3DObjects(); // TODO: можно оптимизировать и вызывать только на смерть пехотинца из отряда
	}

	//	if ( bMembersUpdated )
	ShowMembers();
	ShowCurrent();
}

void CMissionUnitFullInfo::MakeName()
{
	if ( pSelStats )
	{
		if ( CHECK_TEXT_NOT_EMPTY_PRE( pSelStats->, LocalizedName ) )
		{
			wszLocalizedName = GET_TEXT_PRE( pSelStats->, LocalizedName );
		}
		else
		{
			wszLocalizedName = L"";
		}
	}
}

void CMissionUnitFullInfo::MakeMembers( std::vector<SMember> *pMembers )
{
	IMOContainer *pMOCont = dynamic_cast_ptr<IMOContainer *>( pBaseMO );
	if ( !pMOCont )
	{
		bool bResult = !pMembers->empty();
		pMembers->clear();
		return;
	}

	std::vector<CMOSelectable *> passengers;
	if ( pMOCont->GetTypeID() != NDb::SSquadRPGStats::typeID )
	{
		pMOCont->GetPassangers( &passengers );
		for ( std::vector<CMOSelectable *>::iterator it = passengers.begin(); it != passengers.end(); ++it )
		{
			CMOSelectable *pPassenger = *it;
			if ( !pPassenger )
			{
				continue;
			}

			NI_ASSERT( pPassenger->IsAlive(), "Programmers: dead unit inside container" );

			SMember member;
			member.pStats = pPassenger->GetStats();
			member.pMO = pPassenger;
			member.nPassengerCount = 0;

			if ( CDynamicCast<IMOSquad> pSquad = pPassenger )
			{
				member.nPassengerCount = pSquad->GetPassangersCount();
			}

			pMembers->push_back( member );
		}
	}
}

void CMissionUnitFullInfo::MakeCurrentWeapons()
{
	weapons.clear();

	if ( pSelMO )
	{
		SObjectStatus status;
		pSelMO->GetStatus( &status );
		MakeWeapons( status, dynamic_cast_ptr<IMOSquad *>( pSelMO ) != 0 );
	}
	else
	{
		NUnitFullInfo::MakeWeapons( weapons, pSelStats );
	}
}

void CMissionUnitFullInfo::MakeCurrentArmor()
{
	NUnitFullInfo::MakeArmors( armors, pSelStats );
}

void CMissionUnitFullInfo::MakeCurrentSupplies()
{
	nCurSupplies = -1;
	nMaxSupplies = -1;

	if ( pSelMO )
	{
		if ( CDynamicCast<CMOUnitMechanical> pMech = pSelMO )
		{
			if ( const NDb::SMechUnitRPGStats *pMechStats = dynamic_cast_ptr<const NDb::SMechUnitRPGStats *>( pSelStats ) )
			{
				if ( pMechStats->IsTransport() )
				{
					if ( pMechStats->pActions && NUnitFullInfo::IsResourcesCarrier( pMechStats->pActions->availUserActions ) )
					{
						SObjectStatus status;
						pSelMO->GetStatus( &status );
						if ( status.bIsTransport )
						{
							nCurSupplies = status.nSupply;
							nMaxSupplies = SUPPLIES_COUNT;
						}
					}
				}
			}
		}
		else if ( CDynamicCast<CMOBuilding> pBuilding = pSelMO )
		{
			if ( pBuilding->IsStorage() )
			{
				nMaxSupplies = SUPPLIES_COUNT_INFINITE;
			}
		}
	}
	else if ( const NDb::SMechUnitRPGStats *pMechStats = dynamic_cast_ptr<const NDb::SMechUnitRPGStats *>( pSelStats ) )
	{
		if ( pMechStats->IsTransport() )
		{
			if ( pMechStats->pActions && NUnitFullInfo::IsResourcesCarrier( pMechStats->pActions->availUserActions ) )
			{
				nMaxSupplies = SUPPLIES_COUNT;
			}
		}
	}
}

void CMissionUnitFullInfo::MakeCurrentFlag()
{
	pKeyObjectTexture = 0;

	if ( pSelMO && pSelMO->IsKeyObject() )
	{
		if ( const NDb::SMapInfo *pMapInfo = Singleton<IScenarioTracker>()->GetCurrentMission() )
		{
			if ( pSelMO->GetKeyObjectPlayer() < pMapInfo->players.size() )
			{
				const NDb::SMapPlayerInfo &info = pMapInfo->players[pSelMO->GetKeyObjectPlayer()];
				const NDb::SPartyDependentInfo *pPartyInfo =
						Singleton<IScenarioTracker>()->GetPlayerParty( pSelMO->GetKeyObjectPlayer() );
				if ( pPartyInfo )
				{
					pKeyObjectTexture = pPartyInfo->pMinimapKeyObjectIcon;
				}
			}
		}
	}
}

void CMissionUnitFullInfo::MakeCurrent3DObjects()
{
	if ( !p3DCtrl )
	{
		return;
	}
	objects.clear();

	if ( const NDb::SSquadRPGStats *pSquadStats = dynamic_cast_ptr<const NDb::SSquadRPGStats *>( pSelStats ) )
	{
		if ( const IMOSquad *pSquad = dynamic_cast_ptr<const IMOSquad *>( pSelMO ) )
		{
			std::vector<CMOSelectable *> passengers;
			pSquad->GetPassangers( &passengers );
			for ( int i = 0; i < (std::min<int>)( 3, passengers.size() ); ++i )
			{
				CMOSelectable *pSO = passengers[i];
				if ( !pSO )
				{
					continue;
				}
				IWindow3DControl::SParam param = p3DCtrl->GetDBObjectParam( i + 1 );
				IWindow3DControl::SObject object;
				object.nID = i;
				object.pModel = pSO->GetModelDesc();
				object.vPos = param.vPos;
				object.vSize = param.vSize;
				object.pAnim =
						!pSO->GetStats()
								? 0
								: NUnitFullInfo::FindAnimation( dynamic_cast<const NDb::SInfantryRPGStats *>( pSO->GetStats() ) );
				objects.push_back( object );
			}
		}
		else
		{
			for ( int i = 0; i < (std::min<int>)( 3, pSquadStats->members.size() ); ++i )
			{
				const NDb::SInfantryRPGStats *pMember = pSquadStats->members[i];
				if ( !pMember )
				{
					continue;
				}
				IWindow3DControl::SParam param = p3DCtrl->GetDBObjectParam( i + 1 );
				IWindow3DControl::SObject object;
				object.nID = i;
				const NDb::SVisObj *pVisObj = pMember->pinfoVisualObject;
				if ( !pVisObj )
				{
					pVisObj = pMember->pvisualObject;
				}
				object.pModel = GetModel( pVisObj, eSeason );
				object.vPos = param.vPos;
				object.vSize = param.vSize;
				object.pAnim = NUnitFullInfo::FindAnimation( pMember );
				objects.push_back( object );
			}
		}
	}
	else
	{
		IWindow3DControl::SParam param = p3DCtrl->GetDBObjectParam( 0 );
		IWindow3DControl::SObject object;
		object.nID = 0;
		const NDb::SVisObj *pVisObj = 0;
		if ( pSelStats )
		{
			pVisObj = pSelStats->pinfoVisualObject;
			if ( !pVisObj )
			{
				pVisObj = pSelStats->pvisualObject;
			}
		}
		object.pModel = pSelMO ? pSelMO->GetModelDesc() : ( pSelStats ? GetModel( pVisObj, eSeason ) : 0 );
		object.vPos = param.vPos;
		object.vSize = param.vSize;
		objects.push_back( object );
	}
}

void CMissionUnitFullInfo::MakeCurrentHP()
{
	hps.clear();
	nPlayer = 0;

	if ( pSelMO )
	{
		nPlayer = pSelMO->GetPlayer();
		NI_ASSERT( nPlayer >= 0, "Object's player < 0" );
		if ( CDynamicCast<IMOSquad> pSquad = pSelMO )
		{
			if ( const NDb::SSquadRPGStats *pSquadStats = dynamic_cast_ptr<const NDb::SSquadRPGStats *>( pSelStats ) )
			{
				if ( !pSquadStats->members.empty() )
				{
					SHP hp;
					hp.fFraction = (float)( pSquad->GetPassangersCount() ) / (float)( pSquadStats->members.size() );
					hp.nHP = pSquad->GetPassangersCount();
					hps.push_back( hp );
				}
			}
		}
		else
		{
			SObjectStatus status;
			pSelMO->GetStatus( &status );

			SHP hp;
			hp.fFraction = pSelMO->GetHP();
			float fHP = hp.fFraction * status.nMaxHP;
			hp.nHP = fHP > 1.0f ? fHP : ( fHP > 0.0f ? 1.0f : 0.0f );
			hps.push_back( hp );
		}
	}
	else if ( pSelStats )
	{
		SHP hp;
		hp.fFraction = 1.0f;
		hp.nHP = pSelStats->fMaxHP;
		hps.push_back( hp );
	}
}

void CMissionUnitFullInfo::MakeCurrentFuel()
{
	fFuel = -1.0f;
	if ( pSelMO )
	{
		if ( CDynamicCast<const NDb::SMechUnitRPGStats> pStats = pSelMO->GetStats() )
		{
			if ( pStats->IsAviation() )
			{
				SObjectStatus status;
				pSelMO->GetStatus( &status );
				fFuel = Clamp( status.fFuel / pStats->fFuel, 0.0f, 1.0f );
			}
		}
	}
}

void CMissionUnitFullInfo::MakeCurrent()
{
	MakeName();
	MakeCurrentWeapons();
	MakeCurrentArmor();
	MakeCurrentSupplies();
	MakeCurrentFlag();
	MakeCurrent3DObjects();
	MakeCurrentHP();
	MakeCurrentFuel();
}

void CMissionUnitFullInfo::UpdateMembers( bool bCanLeave )
{
	for ( std::vector<SViewMember>::iterator it = viewMembers.begin(); it != viewMembers.end(); ++it )
	{
		SViewMember &viewMember = *it;
		if ( viewMember.pBtn )
		{
			viewMember.pBtn->Enable( bCanLeave );
		}
	}
}

void CMissionUnitFullInfo::MakeWeapons( const SObjectStatus &status, bool bSquad )
{
	weapons.clear();

	for ( int i = 0; i < status.weapons.size(); ++i )
	{
		const SObjectStatus::SWeapon &statusWeapon = status.weapons[i];

		NUnitFullInfo::SWeapon weapon;
		weapon.pWeapon = statusWeapon.pWeaponID;
		weapon.nCount = statusWeapon.nCount;
		weapon.bPrimary = statusWeapon.bPrimary;
		weapon.wszLocalizedName = statusWeapon.szLocalizedName;
		weapon.nDamage = statusWeapon.nDamage;
		weapon.nPenetration = statusWeapon.nPenetration;
		weapon.nAmmo = statusWeapon.nAmmo;
		weapon.nMaxAmmo = statusWeapon.nMaxAmmo;
		weapon.reloads = statusWeapon.reloads;

		weapons.push_back( weapon );
	}
	//	if ( bSquad )
	sort( weapons.begin(), weapons.end(), NUnitFullInfo::SWeaponsSort() );
}

void CMissionUnitFullInfo::UpdateWeaponsAmmo( const struct SObjectStatus &status )
{
	for ( NUnitFullInfo::SWeapon &weapon : weapons )
	{
		// The HUD sorts its icons independently of the world's weapon list.
		for ( const SObjectStatus::SWeapon &statusWeapon : status.weapons )
		{
			if ( weapon.pWeapon == statusWeapon.pWeaponID )
			{
				weapon.nAmmo = statusWeapon.nAmmo;
				weapon.reloads = statusWeapon.reloads;
				break;
			}
		}
	}
}

bool CMissionUnitFullInfo::IsSameWeapons( const struct SObjectStatus &status ) const
{
	if ( weapons.size() != status.weapons.size() )
	{
		return false;
	}
	for ( const NUnitFullInfo::SWeapon &weapon : weapons )
	{
		// Compare groups by identity, retaining the selected icon when display sorting differs.
		bool bFound = false;
		for ( const SObjectStatus::SWeapon &statusWeapon : status.weapons )
		{
			if ( weapon.pWeapon == statusWeapon.pWeaponID && weapon.nCount == statusWeapon.nCount )
			{
				bFound = true;
				break;
			}
		}
		if ( !bFound )
		{
			return false;
		}
	}
	return true;
}

void CMissionUnitFullInfo::ShowArmor()
{
	if ( armors.size() < NUnitFullInfo::ES_ARMOR_COUNT )
	{
		if ( pArmorsWnd )
		{
			pArmorsWnd->ShowWindow( false );
		}
		return;
	}

	if ( pArmorsWnd )
	{
		pArmorsWnd->ShowWindow( true );
	}

	const auto *mech = dynamic_cast_ptr<const NDb::SMechUnitRPGStats *>( pSelStats );
	NUnitFullInfo::ShowArmorLabels( { pArmorFrontView, pArmorSide1View, pArmorBackView, pArmorSide2View, pArmorTopView },
	                                armors,
	                                mech,
	                                originalArmorPlacements );
}

void CMissionUnitFullInfo::ShowWeapons()
{
	if ( weapons.empty() )
	{
		if ( pWeaponsWnd )
		{
			pWeaponsWnd->ShowWindow( false );
		}
		return;
	}

	if ( pWeaponsWnd )
	{
		pWeaponsWnd->ShowWindow( true );
	}

	for ( int i = 0; i < weaponItems.size(); ++i )
	{
		if ( i >= weapons.size() )
		{
			if ( weaponItems[i].pItem )
			{
				weaponItems[i].pItem->ShowWindow( false );
			}
			continue;
		}

		if ( weaponItems[i].pItem )
		{
			weaponItems[i].pItem->ShowWindow( true );
		}

		std::wstring wszDamage = NStr::ToUnicode( std::to_string( weapons[i].nDamage ) );
		std::wstring wszPenetration = weapons[i].GetPenetrationText();
		std::wstring wszAmmo = NStr::ToUnicode( fmt::format( "{}/{}", weapons[i].nAmmo, weapons[i].nMaxAmmo ) );
		std::wstring wszCount = NStr::ToUnicode( std::to_string( weapons[i].nCount ) );

		if ( weaponItems[i].pDamage )
		{
			weaponItems[i].pDamage->SetText( weaponItems[i].pDamage->GetDBText() + wszDamage );
		}
		if ( weaponItems[i].pPenetration )
		{
			weaponItems[i].pPenetration->SetText( weaponItems[i].pPenetration->GetDBText() + wszPenetration );
		}
		if ( weaponItems[i].pAmmo )
		{
			weaponItems[i].pAmmo->SetText( weaponItems[i].pAmmo->GetDBText() + wszAmmo );
		}
		if ( weaponItems[i].pCount )
		{
			weaponItems[i].pCount->SetText( weaponItems[i].pCount->GetDBText() + wszCount );
		}

		if ( weaponItems[i].pIconBtn )
		{
			weaponItems[i].pIconBtn->SetState( i == nSelWeapon ? 1 : 0 );
			weaponItems[i].pIconBtn->SetTooltip( weaponItems[i].pIconBtn->GetDBTooltipStr() + weapons[i].wszLocalizedName );
		}
		if ( weaponItems[i].pIcon )
		{
			if ( eType == ET_OBJECT )
			{
				// Attach at runtime, so retail and mod HUD layouts need no new child controls or assets.
				if ( CWindow *pIcon = dynamic_cast<CWindow *>( weaponItems[i].pIcon.GetPtr() ) )
				{
					CWeaponReloadBackground *pReload = dynamic_cast<CWeaponReloadBackground *>( pIcon->GetBackground() );
					if ( !pReload )
					{
						pReload = new CWeaponReloadBackground( pIcon->GetBackground() );
						pIcon->SetBackground( pReload );
					}
					const NDb::SUIConstsB2 *pConsts = InterfaceState()->GetUIConsts();
					pReload->SetReloads( weapons[i].reloads, pConsts ? pConsts->nWeaponReloadColor : 0 );
				}
			}
			if ( weapons[i].pWeapon )
			{
				weaponItems[i].pIcon->SetTexture( weapons[i].pWeapon->pWeaponTypeTexture );
			}
		}

		if ( i == nSelWeapon )
		{
			if ( pWeaponFullName )
			{
				if ( weapons[i].nCount <= 1 )
				{
					pWeaponFullName->SetText( pWeaponFullName->GetDBText() + weapons[i].wszLocalizedName );
				}
				else
				{
					pWeaponFullName->SetText( pWeaponFullName->GetDBText() + wszCount + L"x " + weapons[i].wszLocalizedName );
				}
			}
			if ( pWeaponFullDamage )
			{
				pWeaponFullDamage->SetText( pWeaponFullDamage->GetDBText() + wszDamage );
			}
			if ( pWeaponFullPenetration )
			{
				pWeaponFullPenetration->SetText( pWeaponFullPenetration->GetDBText() + wszPenetration );
			}
			if ( pWeaponFullAmmo )
			{
				pWeaponFullAmmo->SetText( pWeaponFullAmmo->GetDBText() + wszAmmo );
			}
		}
	}
}

void CMissionUnitFullInfo::ShowResources()
{
	if ( !weapons.empty() || nMaxSupplies < 0 )
	{
		if ( pSuppliesWnd )
		{
			pSuppliesWnd->ShowWindow( false );
		}
		return;
	}

	if ( pSuppliesWnd )
	{
		pSuppliesWnd->ShowWindow( true );
	}

	if ( nMaxSupplies == SUPPLIES_COUNT_INFINITE )
	{
		if ( pSuppliesCountView )
		{
			pSuppliesCountView->SetText( pSuppliesCountView->GetDBText() + pSuppliesCountInfinite->GetDBText() );
		}
	}
	else
	{
		std::wstring wszValue = NStr::ToUnicode( std::to_string( nMaxSupplies ) );
		if ( nCurSupplies >= 0 )
		{
			wszValue = NStr::ToUnicode( std::to_string( nCurSupplies ) ) + L"/" + wszValue;
		}
		if ( pSuppliesCountView )
		{
			pSuppliesCountView->SetText( pSuppliesCountView->GetDBText() + wszValue );
		}
	}
}

void CMissionUnitFullInfo::ShowMembers()
{
	if ( members.empty() )
	{
		if ( pMembersWnd )
		{
			pMembersWnd->ShowWindow( false );
		}
		return;
	}

	if ( pMembersWnd )
	{
		pMembersWnd->ShowWindow( true );
	}

	for ( int i = 0; i < viewMembers.size(); ++i )
	{
		SViewMember &viewMember = viewMembers[i];
		if ( i >= members.size() )
		{
			if ( viewMember.pBtn )
			{
				viewMember.pBtn->ShowWindow( false );
			}
			continue;
		}

		SMember &member = members[i];

		if ( viewMember.pBtn )
		{
			viewMember.pBtn->ShowWindow( true );
			SetMemberTooltip( viewMember.pBtn );
		}
		if ( viewMember.pIconWnd && member.pStats )
		{
			viewMember.pIconWnd->SetTexture( member.pStats->pIconTexture );
		}
	}
}

void CMissionUnitFullInfo::ShowFlag()
{
	if ( !pKeyObjectTexture )
	{
		if ( pFlagWnd )
		{
			pFlagWnd->ShowWindow( false );
		}
		return;
	}

	if ( pFlagWnd )
	{
		pFlagWnd->ShowWindow( true );
	}

	if ( pFlagWnd )
	{
		pFlagWnd->SetTexture( pKeyObjectTexture );
	}
}

void CMissionUnitFullInfo::ShowName()
{
	if ( pName )
	{
		pName->SetText( pName->GetDBText() + wszLocalizedName );
	}
}

void CMissionUnitFullInfo::Show3DObjects()
{
	if ( p3DCtrl )
	{
		p3DCtrl->SetObjects( objects );
	}
}

void CMissionUnitFullInfo::ShowHP()
{
	if ( hps.size() != 1 )
	{
		if ( pHitbarPanel )
		{
			pHitbarPanel->ShowWindow( false );
		}
		if ( pHPView )
		{
			pHPView->ShowWindow( false );
		}
		if ( pHPBarUnit )
		{
			pHPBarUnit->ShowWindow( false );
		}
		return;
	}

	if ( hps[0].nHP >= 0 )
	{
		if ( pHitbarPanel )
		{
			pHitbarPanel->ShowWindow( true );
		}
		if ( pHPView )
		{
			pHPView->ShowWindow( true );
		}
		if ( pHPBarUnit )
		{
			pHPBarUnit->ShowWindow( true );
		}

		//		float fHP = hps[0].fFraction * hps[0].fMax;
		//		int nHP = fHP > 1.0f ? fHP : ( fHP != 0.0f ? 1.0f : 0.0f );
		std::wstring wszValue = L"<val outline>" + NStr::ToUnicode( std::to_string( hps[0].nHP ) );
		if ( pHPView )
		{
			pHPView->SetText( pHPView->GetDBText() + wszValue );
		}

		if ( pHPBarUnit )
		{
			const IScenarioTracker::SPlayerColor &color = Singleton<IScenarioTracker>()->GetPlayerColor( nPlayer );
			pHPBarUnit->SetForward( color.pUnitFullInfo );
			pHPBarUnit->SetPosition( hps[0].fFraction );
		}
	}
}

void CMissionUnitFullInfo::ShowPersonalVeterancy()
{
	if ( !pPersonalVeterancyView )
	{
		return;
	}

	SObjectStatus status;
	if ( IsValid( pBaseMO ) && pBaseMO->IsFriend() )
	{
		pBaseMO->GetStatus( &status );
	}

	const NDb::SPersonalExpLevels *pLevels = GetPersonalVeterancyLevels( pBaseStats.GetPtr() );
	if ( status.nPersonalExpLevel < 0 || !pLevels || pLevels->levels.empty() )
	{
		pPersonalVeterancyView->ShowWindow( false );
		return;
	}

	const int nLevelCount = static_cast<int>( pLevels->levels.size() );
	for ( int i = 1; i <= PERSONAL_VETERANCY_STAR_SLOTS; ++i )
	{
		IWindow *pStar = pPersonalVeterancyView->GetChild( fmt::format( "VeterancyStartStar{}", i ) );
		if ( !pStar )
		{
			continue;
		}

		// The card reuses these slots when switching between units with different level counts.
		const bool bHasLevel = i <= nLevelCount;
		pStar->ShowWindow( bHasLevel );
		if ( !bHasLevel )
		{
			continue;
		}

		IWindow *pActive = pStar->GetChild( "VeterancyStartActive" );
		IWindow *pInactive = pStar->GetChild( "VeterancyStartInactive" );
		if ( pActive && pInactive )
		{
			// Each star represents one promotion.
			const bool bEarned = i <= status.nPersonalExpLevel;
			pActive->ShowWindow( bEarned );
			pInactive->ShowWindow( !bEarned );
		}
	}

	if ( pPersonalVeterancyXPBar )
	{
		const int nRank = status.nPersonalExpLevel;
		float fProgress = 1.0f;
		if ( nRank < nLevelCount )
		{
			const float fPrevious = nRank == 0 ? 0.0f : pLevels->levels[nRank - 1].fExperience;
			const float fNext = pLevels->levels[nRank].fExperience;
			const float fInterval = fNext - fPrevious;
			fProgress = fInterval > 0.0f ? ( status.fPersonalExperience - fPrevious ) / fInterval : 0.0f;
		}
		pPersonalVeterancyXPBar->SetPosition( fProgress );
		pPersonalVeterancyXPBar->ShowWindow( true );
	}

	pPersonalVeterancyView->ShowWindow( true );
}

void CMissionUnitFullInfo::UpdatePersonalVeterancyTooltips()
{
	if ( !pPersonalVeterancyView )
	{
		return;
	}

	const NDb::SPersonalExpLevels *pLevels = GetPersonalVeterancyLevels( pBaseStats.GetPtr() );

	for ( int i = 1; i <= PERSONAL_VETERANCY_STAR_SLOTS; ++i )
	{
		CWindow *pStar =
				dynamic_cast<CWindow *>( pPersonalVeterancyView->GetChild( fmt::format( "VeterancyStartStar{}", i ) ) );
		if ( !pStar )
		{
			continue;
		}
		if ( !pLevels || i > static_cast<int>( pLevels->levels.size() ) )
		{
			pStar->SetTooltip( L"" );
			continue;
		}

		const std::wstring wszBonus = FormatPersonalVeterancyBonus( pLevels->levels[i - 1].pStatsBonus.GetPtr() );
		std::wstring wszTooltip = FormatVeterancyText( "Rank", i );
		wszTooltip += wszBonus.empty() ? L"<br>" + FormatVeterancyText( "NoChanges" ) : wszBonus;
		pStar->SetTooltipAbove3D( wszTooltip );
	}
}

void CMissionUnitFullInfo::ShowFuel()
{
	if ( fFuel == -1.0f )
	{
		if ( pFuelPanel )
		{
			pFuelPanel->ShowWindow( false );
		}
	}
	else
	{
		if ( pFuelPanel )
		{
			pFuelPanel->ShowWindow( true );
		}
		if ( pFuelBar )
		{
			pFuelBar->SetPosition( fFuel );
		}
	}
}

void CMissionUnitFullInfo::ShowCurrent()
{
	ShowName();
	ShowWeapons();
	ShowResources();
	ShowFlag();
	ShowArmor();
	Show3DObjects();
	ShowHP();
	ShowPersonalVeterancy();
	ShowFuel();
}

void CMissionUnitFullInfo::OnClickMember( const std::string &szSender )
{
	for ( int i = 0; i < viewMembers.size(); ++i )
	{
		if ( viewMembers[i].pBtn && szSender == viewMembers[i].pBtn->GetName() )
		{
			NInput::PostEvent( "unload_unit", i, 0 );
			break;
		}
	}
}

void CMissionUnitFullInfo::OnMemberOverOn( const std::string &szSender )
{
	for ( int i = 0; i < (std::min)( viewMembers.size(), members.size() ); ++i )
	{
		if ( viewMembers[i].pBtn && szSender == viewMembers[i].pBtn->GetName() )
		{
			pSelStats = members[i].pStats;
			pSelMO = members[i].pMO;
			nSelMember = i;
			MakeCurrent();
			ShowCurrent();
			break;
		}
	}
}

void CMissionUnitFullInfo::OnMemberOverOff( const std::string &szSender )
{
	pSelStats = pBaseStats;
	pSelMO = pBaseMO;
	nSelMember = -1;
	MakeCurrent();
	ShowCurrent();
}

void CMissionUnitFullInfo::OnWeaponOverOn( const std::string &szSender )
{
	for ( int i = 0; i < (std::min)( weaponItems.size(), weapons.size() ); ++i )
	{
		if ( weaponItems[i].pIconBtn && szSender == weaponItems[i].pIconBtn->GetName() )
		{
			nSelWeapon = i;
			MakeCurrent();
			ShowCurrent();
			break;
		}
	}
}

void CMissionUnitFullInfo::OnWeaponOverOff( const std::string &szSender )
{
	nSelWeapon = 0;
	MakeCurrent();
	ShowCurrent();
}

void CMissionUnitFullInfo::SetBaseID3D( int nID )
{
	if ( p3DCtrl )
	{
		p3DCtrl->SetBaseID3D( nID );
	}
}

void CMissionUnitFullInfo::SetMemberTooltip( IWindow *pWnd )
{
	if ( !pWnd )
	{
		return;
	}
	if ( !pWnd->IsVisible() )
	{
		return;
	}

	bool bInBuilding = false;
	if ( dynamic_cast_ptr<CMOBuilding *>( pBaseMO ) != 0 )
	{
		bInBuilding = true;
	}

	if ( !bInBuilding )
	{
		pWnd->SetTooltip( wszTooltipMemberInTransport );
	}
	else
	{
		pWnd->SetTooltip( wszTooltipMemberInBuilding );
	}
}

REGISTER_SAVELOAD_CLASS( GAMEX, 0x17169340, CMissionUnitFullInfo )
