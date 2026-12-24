#pragma once

#include "engine_signatures.h"
#include "game_profile.h"
#include "linux_build.h"
#include "module.h"

// the game's modules, for the declarations of what is in them. each is empty until the game is known and has loaded it.
namespace p2sr::sdk {

	inline Module engine( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->engine_module : nullptr };
	}

	inline Module client( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->client_module : nullptr };
	}

	inline Module server( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->server_module : nullptr };
	}

	inline Module material_system( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->material_system_module : nullptr };
	}

	// the renderer that -vulkan picks, over DXVK.
	inline Module shader_api( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->shader_api_module : nullptr };
	}

	inline Module input_system( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->input_system_module : nullptr };
	}

	inline Module tier0( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->tier0_module : nullptr };
	}

	inline Module vstdlib( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->vstdlib_module : nullptr };
	}

	inline Module vgui2( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->vgui_module : nullptr };
	}

	inline Module file_system( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->file_system_module : nullptr };
	}

	// the game's match framework: sessions, players and the Steam leaderboards.
	inline Module matchmaking( ) {
		const char* const name = os::linux_build ? "matchmaking.so" : "matchmaking.dll";
		return Module{ game::active( ) ? name : nullptr };
	}

	inline Module steam_api( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->steam_api_module : nullptr };
	}

}
