#include "place_keys.h"

#include "custom_actions.h"

#include <algorithm>

// which job of a key wins where the player is, and what a press and a release of an action's own key do.
namespace p2sr::custom_actions {
	namespace {
		bool owns_key( const action_t& action, std::int32_t code ) noexcept {
			return std::find( action.m_keys.begin( ), action.m_keys.end( ), code ) != action.m_keys.end( );
		}
	}

	// -- which job wins --

	std::int32_t place_rank( const settings::place_t& place ) noexcept {
		constexpr settings::condition_t groups[]{ settings::only_in::players, settings::only_in::colours,
		                                          settings::only_in::modes };

		// maps say more than every group together.
		std::int32_t rank = place.m_maps.empty( ) ? 0 : 4;

		for( const settings::condition_t group : groups ) {
			if( place.m_where & group )
				++rank;
		}

		return rank;
	}

	bool works_here( const settings::place_t& place, const settings::here_t& here ) noexcept {
		if( place.m_maps.empty( ) )
			return settings::condition_holds( place.m_where, here.m_possible );

		return settings::place_holds( place, here );
	}

	key_ruling_t rule_claims( const std::vector< key_claim_t >& claims ) {
		key_ruling_t       ruling;
		const key_claim_t* winner{ };

		for( const key_claim_t& claim : claims ) {
			// one that runs too takes the key from nothing.
			if( claim.m_runs_too )
				ruling.m_actions.push_back( claim.m_id );
			else if( !winner || place_rank( *claim.m_place ) >= place_rank( *winner->m_place ) )
				winner = &claim;
		}

		if( winner ) {
			ruling.m_actions.insert( ruling.m_actions.begin( ), winner->m_id );
			ruling.m_stays_off = true;
		}

		return ruling;
	}

	key_ruling_t rule_key( const std::vector< action_t >& actions, std::int32_t code, const settings::here_t& here ) {
		std::vector< key_claim_t > claims;

		for( const action_t& action : actions ) {
			if( owns_key( action, code ) && works_here( action.m_place, here ) )
				claims.push_back( { action.m_id, &action.m_place, action.m_runs_too } );
		}

		return rule_claims( claims );
	}

	// -- the keys --

	bool ownable( std::int32_t code ) noexcept {
		return code != sdk::KEY_ESCAPE && settings::engine_key_name( code );
	}

	bool game_takes_keys( const game_state_t& state, const key_way_t& way ) noexcept {
		// is a level running, not a demo?
		const bool loading = state.m_loading && !way.m_start_held;
		if( !state.m_map[ 0 ] || loading || state.m_demo_playback )
			return false;

		// coop doesn't pause for a menu, so one is asked for too.
		return !state.m_paused && !way.m_screen_up && !way.m_chat_open;
	}

	bool CustomActions::key_event( std::int32_t code, bool pressed, std::vector< std::uint32_t >& ran ) {
		// a release belongs to whoever has the press.
		if( !pressed )
			return release_key( code, ran ) || m_remaps.event( code, false );

		// a remap is on because the player turned it on just now, so it comes first.
		return m_remaps.event( code, true ) || press_key( code, ran );
	}

	bool CustomActions::press_key( std::int32_t code, std::vector< std::uint32_t >& ran ) {
		if( m_targets.m_playing && !m_targets.m_playing( m_targets.m_context ) )
			return false;

		// a press whose release never came ends first.
		release_key( code, ran );

		// does an action have this key here?
		const settings::here_t anywhere{ };
		const settings::here_t here   = m_targets.m_here ? m_targets.m_here( m_targets.m_context ) : anywhere;
		const key_ruling_t     ruling = rule_key( m_actions, code, here );

		if( ruling.m_actions.empty( ) )
			return false;

		held_key_t held{ };
		held.m_code    = code;
		held.m_actions = ruling.m_actions;
		held.m_taken   = ruling.m_stays_off;
		m_held_keys.push_back( held );

		// run them.
		for( const std::uint32_t id : ruling.m_actions ) {
			if( press( id, true, code ) != pressed_t::applied )
				continue;

			if( active_t* const active = find_active( id ) )
				active->m_own_key = true;
		}

		ran = ruling.m_actions;

		return ruling.m_stays_off;
	}

	bool CustomActions::release_key( std::int32_t code, std::vector< std::uint32_t >& ran ) {
		const auto by_code = [ code ]( const held_key_t& held ) { return held.m_code == code; };
		const auto found   = std::find_if( m_held_keys.begin( ), m_held_keys.end( ), by_code );

		if( found == m_held_keys.end( ) )
			return false;

		const held_key_t held = *found;
		m_held_keys.erase( found );

		for( const std::uint32_t id : held.m_actions )
			press( id, false, code );

		ran = held.m_actions;

		// the last key of an action that lost its keys while it was down.
		follow_filter( m_remaps.active( ) );

		return held.m_taken;
	}

	void CustomActions::place_changed( ) {
		if( !m_targets.m_here )
			return;

		find_ready( );

		const settings::here_t here = m_targets.m_here( m_targets.m_context );

		// restoring one takes it out of the list.
		const std::vector< active_t > active = m_active;

		for( const active_t& each : active ) {
			const action_t* const action = find( each.m_id );
			const bool            toggle = action && action->m_mode == mode_t::toggle;

			if( toggle && each.m_own_key && !works_here( action->m_place, here ) )
				restore( each.m_id );
		}
	}

	// -- the key hook --

	void CustomActions::follow_filter( bool remapping ) {
		const auto own_keys = []( const action_t& action ) { return !action.m_keys.empty( ); };
		const bool keys     = std::any_of( m_actions.begin( ), m_actions.end( ), own_keys );

		set_filter( remapping || keys || !m_held_keys.empty( ) );
	}

	void CustomActions::set_filter( bool active ) {
		if( active == m_filtering )
			return;

		m_filtering = active;

		if( m_targets.m_filter )
			m_targets.m_filter( m_targets.m_context, active );
	}
}
