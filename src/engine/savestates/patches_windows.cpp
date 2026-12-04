#include "patches.h"

#include "os.h"

namespace p2sr::savestates {

	void* exported( std::uintptr_t library, const char* name ) noexcept {
		return os::module_export( library, name );
	}

	bool function_hook_t::install( std::uintptr_t library, const char* name, void* replacement ) {
		void* const function = os::module_export( library, name );
		return function && detour( m_detour, function, replacement );
	}

	void* function_hook_t::original( ) noexcept {
		return m_detour.trampoline( );
	}

	void module_mapped( const char*, std::uintptr_t ) {
	}

}
