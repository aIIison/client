#pragma once

#include "exported.h"
#include "game_modules.h"

#include <cstdint>

// how the engine waits for another thread and keeps a value per thread (docs/re/fixes.md, "The OS functions").
namespace p2sr::sdk {

	// what CThreadEvent is. MSVC's build waits for the event's handle instead.
	class CThreadSyncObject {
	public:
		static constexpr Exported< bool( void* event, std::uint32_t timeout_ms ) > Wait{
		    tier0, nullptr, on_linux( "_ZN17CThreadSyncObject4WaitEj" ) };
	};

	// the systems' own modules: each is empty on the other one.
	inline Module kernel32( ) {
		return Module{ "kernel32.dll" };
	}

	inline Module dynamic_linker( ) {
		return Module{ "ld-linux.so.2" };
	}

	// Windows: a thread's value by its index, and the wait for a handle.
	inline constexpr Exported< WinApi< void*( std::uint32_t index ) > > TlsGetValue{ kernel32, "TlsGetValue" };
	inline constexpr Exported< WinApi< int( std::uint32_t index, void* value ) > > TlsSetValue{ kernel32,
	                                                                                            "TlsSetValue" };
	inline constexpr Exported< WinApi< std::uint32_t( void* handle, std::uint32_t timeout_ms ) > > WaitForSingleObject{
	    kernel32, "WaitForSingleObject" };

	// Linux: where this thread keeps the value of an index entry, which is a module and an offset.
	inline constexpr Exported< Free< void**( void* index_entry ) > > tls_get_addr{ dynamic_linker, "__tls_get_addr" };

}
