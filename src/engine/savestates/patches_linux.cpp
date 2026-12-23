#include "patches.h"

#include "elf_imports.h"
#include "engine_signatures.h"

#include <cstdio>
#include <cstring>

namespace p2sr::savestates {

	namespace {

		constexpr std::size_t max_imports{ 48 };
		os::import_t          g_imports[ max_imports ]{ };
		std::size_t           g_import_count{ };

		// tier0 too: its allocator calls the C library's.
		bool game_module( const char* name ) noexcept {
			const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
			char                             padded[ 80 ];
			std::snprintf( padded, sizeof( padded ), " %s ", name );

			return std::strcmp( name, signatures.tier0_module ) == 0 ||
			       std::strstr( signatures.game_modules, padded ) != nullptr;
		}

	}

	bool replace_import( const char* name, void* replacement ) {
		if( g_import_count == max_imports )
			return false;

		g_imports[ g_import_count++ ] = os::import_t{ name, replacement };
		return true;
	}

	void* exported( std::uintptr_t library, const char* name ) noexcept {
		return os::elf_export( library, name );
	}

	bool function_hook_t::install( std::uintptr_t library, const char* name, void* replacement ) {
		m_original = os::elf_export( library, name );
		return m_original && replace_import( name, replacement );
	}

	void* function_hook_t::original( ) noexcept {
		return m_original;
	}

	void module_mapped( const char* name, std::uintptr_t base ) {
		if( game_module( name ) )
			os::redirect_imports( base, g_imports, g_import_count );
	}

}
