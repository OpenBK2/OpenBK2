#pragma once
#include "Stats_B2_M1/IconsSet.h" // NDb::SVisObjIconsSet, which DBSceneConsts.h only forward-declares

// unit's icons and hitbars
struct SSceneObjIconInfo
{
	struct SHitbar
	{
		// Defaults cover construction before Init/load; explicit constructor values still take precedence.
		float fValue = {};
		int nColorIndex = {};
	};

	int nID = {};
	int nHPBarBaseLength = {};
	int nHPBarPassengerLength = {};
	float fAddHeight = {};
	float fAlpha = {};

	bool bIsMainHitbar = {};
	float fHPBarValue = {};
	int nHPBarColorIndex = {};
	float fHPBarAdditionalValue = {}; // 2-color main hitbar
	int nHPBarAdditionalColorIndex = {};
	int nPersonalExpLevel = {};

	std::vector<NDb::SVisObjIconsSet::SVisObjIcon::EVisObjIconType> icons;
	std::vector<SHitbar> smallHitbars;
	NDb::SVisObjIconsSet::SVisObjIcon::EVisObjIconType eIconGroup = {};
	NDb::SVisObjIconsSet::SVisObjIcon::EVisObjIconType eIconLevelup = {};
	NDb::SVisObjIconsSet::SVisObjIcon::EVisObjIconType eIconDamagedBuilding = {};

	bool IsEmpty() const
	{
		return ( nHPBarBaseLength == 0 ) || !bIsMainHitbar;
	}

	SSceneObjIconInfo( int _nID )
		: nID( _nID )
		, nHPBarBaseLength( 0 )
		, eIconGroup( NDb::SVisObjIconsSet::SVisObjIcon::VOIT_NONE )
		, eIconLevelup( NDb::SVisObjIconsSet::SVisObjIcon::VOIT_NONE )
		, eIconDamagedBuilding( NDb::SVisObjIconsSet::SVisObjIcon::VOIT_NONE )
	{
	}
};
