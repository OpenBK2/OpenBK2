#pragma once

#include "ActionNotify.h"

// Pushing and turning share a timer. Keep the same mapping for AI milliseconds and animation seconds.
template <class T>
constexpr T GetArtillerySetupTime( EActionNotify eAction, T transportTime, T rotateTime )
{
	switch ( eAction )
	{
		case ACTION_NOTIFY_INSTALL_TRANSPORT:
		case ACTION_NOTIFY_UNINSTALL_TRANSPORT:
			return transportTime;
		case ACTION_NOTIFY_INSTALL_MOVE:
		case ACTION_NOTIFY_UNINSTALL_MOVE:
		case ACTION_NOTIFY_INSTALL_ROTATE:
		case ACTION_NOTIFY_UNINSTALL_ROTATE:
			return rotateTime;
		default:
			return T{};
	}
}
