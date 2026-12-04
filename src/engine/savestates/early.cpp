// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "savestates.h"

#include "address_space.h"
#include "allocator_hook.h"
#include "engine_signatures.h"
#include "guards.h"
#include "os.h"
#include "snapshot_memory.h"

#include <cstdio>
#include <cstring>

namespace p2sr::savestates {

	namespace {

		std::uintptr_t g_vstdlib{ };

		// right after a module is mapped, before it runs, under the loader
		// lock. tier0's allocator is taken over before tier0's own
		// initialisation, so not one engine allocation lands on its heap;
		// KeyValues once vstdlib has initialised its pool (a later load);
		// the guards' modules before they make anything.
		void library_loaded( const char* name, std::uintptr_t base, std::size_t size, void* ) {
			const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
			if( signatures.tier0_module && std::strcmp( name, signatures.tier0_module ) == 0 ) {
				char error[ 128 ];
				allocator_hook::install_early( base, arena_reserve, error, sizeof( error ) );
			} else if( signatures.vstdlib_module && std::strcmp( name, signatures.vstdlib_module ) == 0 ) {
				g_vstdlib = base;
			} else if( g_vstdlib && !allocator_hook::key_values_installed( ) ) {
				allocator_hook::install_key_values( g_vstdlib );
			}
			guards::library_loaded( name, base, size );
		}

		void hook_loaded( const char* name ) {
			const std::uintptr_t base = name ? os::find_module( name ) : 0;
			if( base )
				guards::library_loaded( name, base, 0 );
		}

	}

	bool supported( ) noexcept {
		return game::portal2_engine_signatures( ).mem_alloc_type != nullptr;
	}

	bool install_early( char* error, std::size_t size ) {
		const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
		if( !supported( ) ) {
			std::snprintf( error, size, "not supported on this OS yet" );
			return false;
		}
		if( os::find_module( signatures.tier0_module ) ) {
			std::snprintf( error, size, "the engine was loaded before the client" );
			return false;
		}

		// ntdll first: the engine's reservations and files from its start.
		if( !address_space::install( game_modules ) || !guards::install_files( ) ) {
			std::snprintf( error, size, "ntdll's memory and file calls couldn't be hooked" );
			return false;
		}
		if( !os::watch_library_loads( &library_loaded, nullptr ) ) {
			std::snprintf( error, size, "module loads can't be watched" );
			return false;
		}

		// modules mapped before the watch: the bundled DXVK, an overlay's
		// Direct3D, Steam.
		hook_loaded( "d3d9.dll" );
		hook_loaded( signatures.dxvk_d3d9_module );
		hook_loaded( signatures.steam_api_module );
		hook_loaded( signatures.bink_module );
		hook_loaded( signatures.audio_module );
		return true;
	}

}
