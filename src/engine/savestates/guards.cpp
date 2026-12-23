// Adapted from ChocolateLoading (https://github.com/Blenderiste09/ChocolateLoading).
// Copyright (c) 2026 Blenderiste09. MIT License: see arena.h and
// THIRD_PARTY_NOTICES.md for the full notice.
#include "guards.h"

#include "engine_signatures.h"
#include "os.h"

#include <cstring>

namespace p2sr::savestates::guards {

	namespace {

		bool named( const char* name, const char* wanted ) noexcept {
			return name && wanted && std::strcmp( name, wanted ) == 0;
		}

		bool loaded( const char* name ) noexcept {
			return name && os::find_module( name );
		}

		// the Direct3D 9 runtimes: Windows' own and the DXVK the game renders with.
		constexpr const char* system_d3d9{ "d3d9.dll" };

	}

	void library_loaded( const char* name, std::uintptr_t base, std::size_t size ) {
		const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );
		if( named( name, signatures.audio_module ) )
			sound::hook( base, size );
		else if( named( name, system_d3d9 ) || named( name, signatures.dxvk_d3d9_module ) )
			graphics::hook_runtime( base );
		else if( named( name, signatures.steam_api_module ) )
			steam::hook( base );
		else if( named( name, signatures.bink_module ) )
			video::hook( base );
	}

	void modules_ready( ) {
		const char* const audio = game::portal2_engine_signatures( ).audio_module;
		if( const std::uintptr_t base = audio ? os::find_module( audio ) : 0 )
			sound::hook( base, 0 );
	}

	bool install_files( ) {
		return files::install( );
	}

	void on_save( std::size_t slot ) {
		sound::on_save( slot );
		graphics::on_save( slot );
		files::on_save( slot );
		steam::on_save( slot );
		video::on_save( slot );
	}

	// the discarded timeline's objects are still intact here, so they are
	// released through their owners.
	void before_restore( std::size_t slot ) {
		sound::before_restore( slot );
		steam::before_restore( slot );
		video::before_restore( slot );
	}

	void after_restore( std::size_t slot ) {
		sound::after_restore( slot );
		graphics::after_restore( slot );
		files::after_restore( slot );
		steam::after_restore( slot );
		video::after_restore( slot );
	}

	void on_drop( std::size_t slot ) {
		sound::on_drop( slot );
		graphics::on_drop( slot );
		files::on_drop( slot );
		steam::on_drop( slot );
		video::on_drop( slot );
	}

	const char* level_change_blocker( ) {
		const game::engine_signatures_t& signatures = game::portal2_engine_signatures( );

		if( !graphics::healthy( ) )
			return graphics::active( ) ? "not every Direct3D object could be tracked"
			                           : "Direct3D objects aren't tracked";

		if( !files::intact( ) )
			return "the game's open files aren't tracked";

		// the audio, Steam and video guards matter only once their module is in.
		if( loaded( signatures.audio_module ) && !sound::hooked( ) )
			return "MP3 decoders aren't guarded";

		if( loaded( signatures.steam_api_module ) && !steam::hooked( ) )
			return "Steam callbacks aren't guarded";

		if( loaded( signatures.bink_module ) && !video::hooked( ) )
			return "Bink videos aren't guarded";

		return nullptr;
	}

	bool graphics_intact( std::size_t slot ) {
		return !graphics::active( ) || graphics::intact( slot );
	}

	bool graphics_tracked( ) noexcept {
		return graphics::active( );
	}

}
