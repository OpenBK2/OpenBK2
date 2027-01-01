#pragma once

#include <memory>
#include <string>

class CCommands;

class CTerminal : public CObjectBase
{
	OBJECT_NOCOPY_METHODS( CTerminal )

	struct SConsole;
	std::shared_ptr<SConsole> console;
	CPtr<CCommands> pCommands;

public:
	CTerminal() {}

	CTerminal( CCommands *commands, int port );
	~CTerminal() override;

	void Segment();
	void OutString( const std::string &text );
};
