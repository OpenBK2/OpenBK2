#pragma once

// automatically generated file, don't change manually!

#include "UI_export.h"

#include "DBUserInterface.h"

#include <cstdint>

struct IXmlSaver;

namespace NDb
{
	struct SWindowTooltip;
	struct SUIStateBase;
	struct STooltipContext;
	struct SWindowConsole;
	struct SWindowStatsSystem;
	struct SWindowSimple;

	struct STooltipContext : public CResource
	{
		OBJECT_BASIC_METHODS( STooltipContext )
	public:
		enum { typeID = 0x15087B80 };
		CDBPtr< SWindowTooltip > pWindow;
		std::vector< CDBPtr< SUIStateBase > > appearCommands;
		int nMouseMaxOffsetToAppear;
		int nAppearDelay;
		int nSingleLineWidth;
		float fHorisontalToVerticalRatio;

		STooltipContext() :
			nMouseMaxOffsetToAppear( 0 ),
			nAppearDelay( 0 ),
			nSingleLineWidth( 0 ),
			fHorisontalToVerticalRatio( 0.0f )
		{ }
		//
		int GetTypeID() const override { return typeID; }
		//
		void ReportMetaInfo() const;
		//
		int operator&( IBinSaver &saver ) override;
		int operator&( IXmlSaver &saver ) override;
		uint32_t CalcCheckSum() const override { return 0; }
	};

	struct UI_EXPORT SUIGameConsts : public CResource
	{
	public:
	private:
		mutable uint32_t __dwCheckSum;
	public:
		std::vector< CDBPtr< STooltipContext > > contexts;
		CDBPtr< SWindowConsole > pConsole;
		CDBPtr< SWindowSimple > pDebugInfo;
		CDBPtr< SWindowStatsSystem > pStatsWindow;
		SUIStateSequence buttonClickSound;
		int nReplayCursorColor;

		SUIGameConsts() :
			__dwCheckSum( 0 ),
			nReplayCursorColor( 1614848255 )
		{ }
		//
		void ReportMetaInfo() const;
		//
		int operator&( IBinSaver &saver ) override;
		int operator&( IXmlSaver &saver ) override;
		uint32_t CalcCheckSum() const override;
	};
}
