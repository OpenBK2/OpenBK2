#pragma once

#include "MapEditorLib_export.h"

#include <cstdint>
#include <string>
#include <vector>

struct IXmlSaver;

namespace NBitField
{
struct SField
{
	std::string szName;
	int nValue = -1; // Bit index, also the command ID for AIActions.
	bool bNeedTargetUnit = false;

	int operator&( IXmlSaver &saver );
};

// The property checklist and the start command editor share IDs, names and targeting rules.
MAPEDITORLIB_EXPORT const std::vector<SField> &UnitCommands();
MAPEDITORLIB_EXPORT const SField *FindUnitCommand( int nCommand );

// The schema supplies a built-in name, a legacy alias or a custom XML path relative to the editor's start folder.
MAPEDITORLIB_EXPORT std::vector<SField> LoadFields( const std::string &szDefinition, const std::string &szStartFolder );
MAPEDITORLIB_EXPORT bool IsSet( const uint8_t *pData, int nSize, int nValue );
MAPEDITORLIB_EXPORT void
Store( const std::vector<SField> &fields, const std::vector<bool> &checked, uint8_t *pData, int nSize );
} // namespace NBitField
