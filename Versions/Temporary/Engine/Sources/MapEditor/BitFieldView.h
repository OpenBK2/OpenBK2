#pragma once

#include "MapEditorLib/BitFields.h"
#include "MapEditorLib/Interface_Widget.h"

#include <cstdint>
#include <vector>

namespace NBitField
{
// Run the checklist over the property's bytes. Cancel leaves the original mask intact.
bool Run( IWidget *pParent, const std::vector<SField> &fields, uint8_t *pData, int nSize );
} // namespace NBitField
