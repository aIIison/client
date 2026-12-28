#pragma once

#include <string>

namespace p2sr::splash {
	// where Steam keeps its own 32-bit libraries, below its folder.
	inline constexpr const char* steam_libraries{ "/ubuntu12_32" };

	// the system's library first, then Steam's 32-bit runtime. null if neither has it.
	void* runtime_library( const std::string& steam, const char* name );
}
