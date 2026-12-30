#pragma once

#include "game_profile.h"
#include "linux_build.h"
#include "module.h"

// the game's modules, for the declarations of what is in them.
namespace p2sr::sdk {

	// their files.
	namespace module_files {
		inline constexpr const char* launcher{ os::linux_build ? "launcher.so" : "launcher.dll" };
		inline constexpr const char* engine{ os::linux_build ? "engine.so" : "engine.dll" };
		inline constexpr const char* client{ os::linux_build ? "client.so" : "client.dll" };
		inline constexpr const char* server{ os::linux_build ? "server.so" : "server.dll" };
		inline constexpr const char* material_system{ os::linux_build ? "materialsystem.so" : "materialsystem.dll" };
		inline constexpr const char* physics{ os::linux_build ? "vphysics.so" : "vphysics.dll" };
		inline constexpr const char* data_cache{ os::linux_build ? "datacache.so" : "datacache.dll" };
		inline constexpr const char* shader_api{ os::linux_build ? "shaderapivk.so" : "shaderapivk.dll" };

		// the renderer without -vulkan. on Linux it is the OpenGL one.
		inline constexpr const char* other_shader_api{ os::linux_build ? "shaderapidx9.so" : "shaderapidx9.dll" };

		inline constexpr const char* input_system{ os::linux_build ? "inputsystem.so" : "inputsystem.dll" };
		inline constexpr const char* tier0{ os::linux_build ? "libtier0.so" : "tier0.dll" };
		inline constexpr const char* vstdlib{ os::linux_build ? "libvstdlib.so" : "vstdlib.dll" };
		inline constexpr const char* vgui2{ os::linux_build ? "vgui2.so" : "vgui2.dll" };
		inline constexpr const char* vgui_surface{ os::linux_build ? "vguimatsurface.so" : "vguimatsurface.dll" };
		inline constexpr const char* file_system{ os::linux_build ? "filesystem_stdio.so" : "filesystem_stdio.dll" };
		inline constexpr const char* vscript{ os::linux_build ? "vscript.so" : "vscript.dll" };
		inline constexpr const char* matchmaking{ os::linux_build ? "matchmaking.so" : "matchmaking.dll" };
		inline constexpr const char* steam_api{ os::linux_build ? "libsteam_api.so" : "steam_api.dll" };
		inline constexpr const char* dxvk{ os::linux_build ? "libdxvk_d3d9.so" : "dxvk_d3d9.dll" };
		inline constexpr const char* d3d9{ "d3d9.dll" };  // Windows' own
		inline constexpr const char* vulkan{ os::linux_build ? "libvulkan.so.1" : "vulkan-1.dll" };
		inline constexpr const char* audio{ os::linux_build ? "vaudio_miles.so" : "vaudio_miles.dll" };
		inline constexpr const char* bink{ os::linux_build ? "valve_avi.so" : "binkw32.dll" };
	}

	// each is empty until the game is known and has loaded it.
	inline Module known( const char* file ) {
		return Module{ game::active( ) ? file : nullptr };
	}

	// nothing is looked up in it: scripts/check_signatures.py watches it for the fields of CSDLMgr.
	inline Module launcher( ) {
		return known( module_files::launcher );
	}

	inline Module engine( ) {
		return known( module_files::engine );
	}

	inline Module client( ) {
		return known( module_files::client );
	}

	inline Module server( ) {
		return known( module_files::server );
	}

	inline Module material_system( ) {
		return known( module_files::material_system );
	}

	// the renderer that -vulkan picks, over DXVK.
	inline Module shader_api( ) {
		return known( module_files::shader_api );
	}

	inline Module input_system( ) {
		return known( module_files::input_system );
	}

	inline Module tier0( ) {
		return known( module_files::tier0 );
	}

	inline Module vstdlib( ) {
		return known( module_files::vstdlib );
	}

	inline Module vgui2( ) {
		return known( module_files::vgui2 );
	}

	inline Module vgui_surface( ) {
		return known( module_files::vgui_surface );
	}

	inline Module file_system( ) {
		return known( module_files::file_system );
	}

	// the machines the game's scripts run on.
	inline Module vscript( ) {
		return known( module_files::vscript );
	}

	// the match framework: sessions, players and the Steam leaderboards.
	inline Module matchmaking( ) {
		return known( module_files::matchmaking );
	}

	inline Module steam_api( ) {
		return known( module_files::steam_api );
	}

	// the videos' decoder: Bink itself on Windows, and the engine's module with it in on Linux.
	inline Module bink( ) {
		return known( module_files::bink );
	}

	// the MP3 decoders.
	inline Module audio( ) {
		return known( module_files::audio );
	}

}
