#pragma once

#include "engine_signatures.h"
#include "game_profile.h"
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

	inline Module input_system( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->input_system_module : nullptr };
	}

	inline Module tier0( ) {
		const game::profile_t* game = game::active( );
		return Module{ game ? game->engine->tier0_module : nullptr };
	}

}
