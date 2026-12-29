#pragma once

#include "Misc/2Darray.h"
#include "Misc/Geom.h"

#include <vector>

struct STerrainInfo;

namespace NCliffFill
{
// The brush raises the ground. Subtract the corresponding base rises from the
// relative cliff heights, in generated sample order and visual units.
bool BuildBrush( const STerrainInfo &terrain,
                 int nID,
                 CArray2D<float> *pBrush,
                 CTPoint<int> *pCenter,
                 std::vector<float> *pBaseRises );
} // namespace NCliffFill
