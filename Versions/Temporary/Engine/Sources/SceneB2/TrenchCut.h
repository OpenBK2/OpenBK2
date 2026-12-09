#pragma once

#include "SceneB2_export.h"

#include <vector>

class CVec3dEx;
struct STriangle;

// Append the part of a terrain triangle outside one four-corner trench segment.
SCENEB2_EXPORT void CutTrenchTriangle( const CVec3dEx ( &points )[3],
                                       const std::vector<CVec3dEx> &border,
                                       std::vector<CVec3dEx> *pVertices,
                                       std::vector<STriangle> *pTriangles );
