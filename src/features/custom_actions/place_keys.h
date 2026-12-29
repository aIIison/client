#pragma once

#include "game_state.h"
#include "settings/row_places.h"

#include <cstdint>
#include <vector>

// a key's job for a place: a custom action with an "Only in" and a key of its own. there it takes the place of the
// key's normal job (the game's bind), unless it runs too; anywhere else the key does what it always does. nothing of
// it is in the game's config: the key hook keeps the press from the game. portable; game thread only.
namespace p2sr::custom_actions {
	struct action_t;

	// a key an action may have: any but Escape, whose binds the game ignores.
	bool ownable( std::int32_t code ) noexcept;

	// an action that has a key where the player is.
	struct key_claim_t {
		std::uint32_t            m_id{ };
		const settings::place_t* m_place{ };
		bool                     m_runs_too{ };
	};

	// what a press of a key does where the player is.
	struct key_ruling_t {
		std::vector< std::uint32_t > m_actions;       // the claims that run, by id: the one that takes the key first
		bool                         m_stays_off{ };  // the key's normal job doesn't run
	};

	// one of the actions' own keys that is down. its release goes the way its press went, wherever the player is then.
	struct held_key_t {
		std::int32_t                 m_code{ };
		std::vector< std::uint32_t > m_actions;
		bool                         m_taken{ };  // the game didn't see the press
	};

	// how closely a place says where: one with maps beats one without, "Coop · Orange" beats "Coop".
	std::int32_t place_rank( const settings::place_t& place ) noexcept;

	// whether an action's place holds here. an empty one holds anywhere.
	bool works_here( const settings::place_t& place, const settings::here_t& here ) noexcept;

	// of the claims, oldest first, the one with the closest place (the newest of equals) takes the key; those that run
	// too run with it.
	key_ruling_t rule_claims( const std::vector< key_claim_t >& claims );

	// the same for the actions that have this key and work here.
	key_ruling_t rule_key( const std::vector< action_t >& actions, std::int32_t code, const settings::here_t& here );

	// what may stand between a key and the game.
	struct key_way_t {
		bool m_start_held{ };  // the level runs, its start held back: the state says it still loads
		bool m_screen_up{ };   // the client's or the game's own menu
		bool m_chat_open{ };   // the game's own chat box
	};

	// whether a press is the game's now: not a menu's, the chat's or a demo's.
	bool game_takes_keys( const game_state_t& state, const key_way_t& way ) noexcept;
}
