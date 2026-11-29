#pragma once

#include "Misc/Geom.h"

#include "SceneB2_export.h"

#include <cstdint>
#include <string>
#include <vector>

template <class T>
class CPtrFuncBase;

namespace NDb
{
struct SProceduralTreeRecipe;
}

namespace NGScene
{
class CObjectInfo;
}

// One root-weighted mesh for the stock Common/Tree seasonal atlas. The base is at local Z = 0.
SCENEB2_EXPORT CPtrFuncBase<NGScene::CObjectInfo> *
CreateProceduralTree( const NDb::SProceduralTreeRecipe &recipe, uint32_t nSeed, SBound *pBound );

struct SProceduralTreeRig
{
	// Skin bone 0 is the wood. Each following bone rotates one spray about its generated attachment.
	std::vector<std::string> boneNames;
	std::vector<CVec3> bindPositions;
	SBound animatedBounds = {};
	float fHeight = 0.0f;
};

SCENEB2_EXPORT CPtrFuncBase<NGScene::CObjectInfo> *CreateProceduralTree( const NDb::SProceduralTreeRecipe &recipe,
                                                                         uint32_t nSeed,
                                                                         SBound *pBound,
                                                                         SProceduralTreeRig *pRig );
