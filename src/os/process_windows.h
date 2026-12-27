#pragma once

#include <Windows.h>

#include <string>

namespace p2sr::os {
	// starts a program that outlives this one, with this one's window state. its id in process; a Windows error, or
	// ERROR_SUCCESS.
	DWORD start_process( const std::wstring& program, std::wstring command_line, DWORD& process );
}
