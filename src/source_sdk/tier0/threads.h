#pragma once

#include "exported.h"
#include "game_modules.h"

#include <cstdint>

// how the engine waits for another thread and keeps a value per thread (docs/re/fixes.md, "The OS functions").
namespace p2sr::sdk {

	// a wait without an end (threadtools.h).
	inline constexpr std::uint32_t TT_INFINITE{ 0xffffffffu };

	// what CThreadEvent is. MSVC's build waits for the event's handle instead.
	class CThreadSyncObject {
	public:
		static inline ExportedMethod< bool( void* event, std::uint32_t timeout_ms ) > Wait{ tier0, nullptr, "_ZN17CThreadSyncObject4WaitEj" };
	};

	// what a thread sets for the ones that wait for it. GCC's build wakes one of them with each Set.
	class CThreadEvent {
	public:
		// its constructor.
		static inline ExportedMethod< void( void* memory, bool manual_reset ) > construct{ tier0, nullptr, "_ZN12CThreadEventC1Eb" };

		static inline ExportedMethod< bool( CThreadEvent* event ) > Set{ tier0, nullptr, "_ZN12CThreadEvent3SetEv" };
		static inline ExportedMethod< bool( CThreadEvent* event ) > Reset{ tier0, nullptr, "_ZN12CThreadEvent5ResetEv" };
	};

	// what has the functions of a CThreadMutex. on Linux it starts with a pthread_mutex_t, which the engine locks
	// itself.
	inline Module mutex_functions( ) {
		return os::linux_build ? Module{ "libc.so.6" } : tier0( );
	}

	class CThreadMutex {
	public:
		static inline ExportedMethod< void( CThreadMutex* mutex ) > Lock{ mutex_functions, "?Lock@CThreadMutex@@QAEXXZ", "pthread_mutex_lock" };
		static inline ExportedMethod< void( CThreadMutex* mutex ) > Unlock{ mutex_functions, "?Unlock@CThreadMutex@@QAEXXZ", "pthread_mutex_unlock" };
	};

	inline Export< bool( ) > ThreadInMainThread{ tier0, "ThreadInMainThread" };

	// the systems' own modules: each is empty on the other one.
	inline Module kernel32( ) {
		return Module{ "kernel32.dll" };
	}

	inline Module dynamic_linker( ) {
		return Module{ "ld-linux.so.2" };
	}

	// Windows: a thread's value by its index, and the wait for a handle.
	inline WinApi< void*( std::uint32_t index ) >                            TlsGetValue{ kernel32, "TlsGetValue" };
	inline WinApi< int( std::uint32_t index, void* value ) >                 TlsSetValue{ kernel32, "TlsSetValue" };
	inline WinApi< std::uint32_t( void* handle, std::uint32_t timeout_ms ) > WaitForSingleObject{ kernel32, "WaitForSingleObject" };

	// Linux: where this thread keeps the value of an index entry, which is a module and an offset.
	inline Export< void**( void* index_entry ) > tls_get_addr{ dynamic_linker, "__tls_get_addr" };

}
