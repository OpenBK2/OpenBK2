#pragma once

#include "SceneB2_export.h"

#include <cstdint>

struct SBound;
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
