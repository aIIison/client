#include "replay.h"

#include "live_read.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

// what the run did that is so in our game already, for a replay that went back in it (docs/recorded_partner.md,
// "Recoveries"): asked at the moment of each act, and not done a second time.
namespace p2sr::recorded_partner {
	namespace {
		bool of_button( outcome_kind_t kind ) noexcept {
			return kind == outcome_kind_t::press || kind == outcome_kind_t::release || kind == outcome_kind_t::use;
		}

		// what the run did with a button pressed at a tick: its portal, or what it used, took or let go of.
		bool comes_of( const partner_outcome_t& outcome, std::uint32_t button, std::int32_t tick ) noexcept {
			if( outcome.m_kind == outcome_kind_t::portal )
				return button == shot_button( outcome.m_portal ) && outcome.m_tick >= tick - outcome_early &&
				       outcome.m_tick <= tick + outcome_late;

			const bool used = outcome.m_kind == outcome_kind_t::use || outcome_in_hand( outcome.m_kind );

			return used && button == sdk::IN_USE && outcome.m_tick >= tick && outcome.m_tick <= tick + use_lead;
		}
	}

	// -- its commands --

	// the run's command without what isn't pressed again.
	demos::usercmd_t Replay::without_done( const demos::usercmd_t& recorded, std::int32_t tick,
	                                       std::int32_t server_tick ) {
		demos::usercmd_t    made = recorded;
		const std::uint32_t done = done_buttons( tick, server_tick );
		made.m_buttons &= ~done;

		if( ( done & sdk::IN_USE ) != 0 ) {
			made.m_used         = 0;
			made.m_used_through = 0;
		}

		return made;
	}

	// the buttons it leaves out at a tick. a batch's newest command is asked for first, so the ticks before it are
	// decided with it, in the run's order and each once.
	std::uint32_t Replay::done_buttons( std::int32_t tick, std::int32_t server_tick ) {
		const done_buttons_t& done = m_recovery.m_done;

		while( done.m_decided < tick && ( done.m_buttons != 0 || redoing( done.m_decided + 1 ) ) ) {
			const std::int32_t next = done.m_decided + 1;
			decide_buttons( next, server_tick - ( tick - next ) );
		}

		return tick <= done.m_decided ? done.m_kept[ static_cast< std::size_t >( tick ) % kept_ticks ] : 0u;
	}

	// each is left out until the run lets go of it, or presses it anew.
	void Replay::decide_buttons( std::int32_t tick, std::int32_t server_tick ) {
		const demos::demo_usercmd_t* now     = demos::usercmd_at( m_demo.m_commands, tick );
		const demos::demo_usercmd_t* before  = demos::usercmd_at( m_demo.m_commands, tick - 1 );
		const std::uint32_t          down    = now ? now->m_command.m_buttons : 0u;
		const std::uint32_t          pressed = down & ~( before ? before->m_command.m_buttons : 0u );
		done_buttons_t&              done    = m_recovery.m_done;

		done.m_decided = tick;
		done.m_buttons &= down & ~pressed;

		for( const std::uint32_t button : { sdk::IN_ATTACK, sdk::IN_ATTACK2, sdk::IN_USE } ) {
			if( redoing( tick ) && ( pressed & button ) != 0 && skips( button, tick, server_tick ) )
				done.m_buttons |= button;
		}

		done.m_kept[ static_cast< std::size_t >( tick ) % kept_ticks ] = done.m_buttons;
	}

	bool Replay::skips( std::uint32_t button, std::int32_t tick, std::int32_t server_tick ) {
		partner_outcome_t* outcome = act_of( button, tick );

		if( !outcome )
			return false;

		// a button that comes up by itself is timed: it has to run again.
		const bool timed = outcome->m_kind == outcome_kind_t::use &&
		                   came_up( m_demo.m_presses, outcome->m_entity, outcome->m_tick ) >= 0;

		if( timed || !already_so( *outcome ) )
			return false;

		// a second press for the same thing finds it landed.
		if( !settled( *outcome ) )
			land_done( *outcome, server_tick );

		return true;
	}

	// what came of a press in the run: one still to come, or one that was so already; null for none.
	partner_outcome_t* Replay::act_of( std::uint32_t button, std::int32_t tick ) {
		partner_outcome_t* landed = nullptr;

		for( partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( !comes_of( outcome, button, tick ) || ( settled( outcome ) && !outcome.m_so ) )
				continue;

			// a use is of the first thing after it, a shot rather of the portal still to come.
			if( button == sdk::IN_USE || !settled( outcome ) )
				return &outcome;

			landed = &outcome;
		}

		return landed;
	}

	// -- what is done for it --

	// one of the second time that isn't done for it: it is so, or it can't be forced.
	bool Replay::leaves( partner_outcome_t& outcome, std::int32_t server_tick ) {
		if( !redoing( outcome.m_tick ) )
			return false;

		if( already_so( outcome ) ) {
			land_done( outcome, server_tick );
			return true;
		}

		// the player or a cube may keep it down by now, but not one that was pressed in for it.
		const button_rest_t* button = rest_of( outcome.m_entity );

		if( outcome.m_kind != outcome_kind_t::release || ( button && button->m_forced ) )
			return false;

		miss( outcome, "it isn't forced up a second time" );

		return true;
	}

	void Replay::land_done( partner_outcome_t& outcome, std::int32_t server_tick ) {
		land( outcome, server_tick, ", so already" );
		outcome.m_so = true;

		if( outcome.m_kind != outcome_kind_t::pickup || in_its_hands( outcome ) )
			return;

		// not picked up, as it was carried to its place already.
		for( partner_held_t& held : m_demo.m_held ) {
			if( held.m_entity == outcome.m_entity && held.m_from == outcome.m_tick )
				finish_carry( held );
		}
	}

	// -- is it so? --

	bool Replay::already_so( const partner_outcome_t& outcome ) {
		bool down{ };

		switch( outcome.m_kind ) {
		case outcome_kind_t::portal: {
			// its shot put it elsewhere just now: it is still to go to the run's place. once it was put there, its place
			// says it.
			if( outcome.m_misplaced && !settled( outcome ) )
				return false;

			server_entity_t found{ };

			return live_own_portal( outcome.m_portal, found ) && found.m_placed &&
			       apart( found.m_position, outcome.m_position ) <= portal_reach;
		}

		// one that can't be read counts as down: a second press would undo it.
		case outcome_kind_t::press:
		case outcome_kind_t::use:
			return !button_down( outcome.m_entity, down ) || down;

		case outcome_kind_t::release:
			return button_down( outcome.m_entity, down ) && !down;

		case outcome_kind_t::pickup:
			return in_its_hands( outcome ) || pickup_done( outcome );

		// its hands are empty.
		case outcome_kind_t::drop:
			return handle_of( m_slot + 1, touch_field( thing_kind_t::object ) ) < 0;
		}

		return false;
	}

	// the entity of its own portal, 1 or 2 in the run; false for none.
	bool Replay::live_own_portal( std::int32_t portal, server_entity_t& found ) {
		// with its portal buttons exchanged, the run's portal 1 is its 2.
		const std::int32_t index = live_portal( m_slot, m_swap_portals ? 3 - portal : portal, m_last_tick );

		return index >= 0 && read_entity( m_sources, index, found );
	}

	// -- the objects --

	bool Replay::in_its_hands( const partner_outcome_t& outcome ) const {
		std::int32_t    index{ -1 };
		server_entity_t found{ };

		if( ours( outcome.m_entity, outcome.m_position, index, found ) && holds( m_slot, index ) )
			return true;

		return holds_ours( m_slot, outcome.m_entity );
	}

	bool Replay::holds_ours( std::int32_t slot, std::int32_t entity ) const {
		if( holds( slot, our_object( entity ) ) )
			return true;

		return std::any_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
			return held.m_entity == entity && holds( slot, held.m_had );
		} );
	}

	bool Replay::pickup_done( const partner_outcome_t& outcome ) const {
		return std::any_of( m_demo.m_held.begin( ), m_demo.m_held.end( ), [ & ]( const partner_held_t& held ) {
			return held.m_entity == outcome.m_entity && held.m_from == outcome.m_tick && carry_done( held );
		} );
	}

	// the drop that ends a carry; null for none.
	const partner_drop_t* drop_of( const replay_demo_t& demo, const partner_held_t& held ) noexcept {
		for( const partner_drop_t& drop : demo.m_drops ) {
			if( drop.m_entity == held.m_entity && drop.m_from > held.m_from && drop.m_from <= held.m_to )
				return &drop;
		}

		return nullptr;
	}

	// what the run carried is where that took it, or in the player's hands.
	bool Replay::carry_done( const partner_held_t& held ) const {
		if( rests_after( held, held ) )
			return true;

		// what the runner has, or had last, is theirs, unless they put it where the partner takes it, or the run took it
		// out of their hands.
		if( holds_ours( 1 - m_slot, held.m_entity ) )
			return !handed_over( m_demo, held.m_entity, held.m_from );

		if( theirs( held.m_entity ) && free_near( held.m_path.front( ).m_position, match_reach ) < 0 && brought( held ) < 0 )
			return true;

		// or where a later carry took it, which was done before it went back too?
		for( const partner_held_t& later : m_demo.m_held ) {
			if( later.m_entity != held.m_entity || later.m_from <= held.m_from )
				continue;

			const partner_drop_t* drop = drop_of( m_demo, later );

			if( drop && redoing( drop->m_from ) && rests_after( held, later ) )
				return true;
		}

		return false;
	}

	// ours lies where the last of these carries ended, in nobody's hands, and not still where one of them took it.
	bool Replay::rests_after( const partner_held_t& held, const partner_held_t& last ) const {
		const partner_drop_t* drop = drop_of( m_demo, last );
		path_t                rest{ };

		if( !drop || held.m_path.empty( ) || last.m_path.empty( ) || !path_at( drop->m_path, drop->m_to, rest ) )
			return false;

		// is one of ours there?
		const std::int32_t index = laid_near( held, rest.m_position );
		server_entity_t    found{ };

		if( index < 0 || !read_entity( m_sources, index, found ) )
			return false;

		// it may have been taken only a short way off.
		const float away  = apart( found.m_position, rest.m_position );
		const float taken = std::min( apart( found.m_position, held.m_path.front( ).m_position ),
		                              apart( found.m_position, last.m_path.front( ).m_position ) );

		return away < taken;
	}

	// it isn't carried again: neither put in its hands or on its flight, nor on the way it went once dropped.
	void Replay::finish_carry( partner_held_t& held ) {
		held.m_done = true;

		for( partner_drop_t& drop : m_demo.m_drops ) {
			if( &drop == drop_of( m_demo, held ) )
				drop.m_left = true;
		}
	}

	// -- the buttons --

	// the run's buttons in our game, each in its rest as the level starts.
	void Replay::look_up_buttons( ) {
		m_buttons.clear( );

		if( !m_recovers )
			return;

		for( const partner_outcome_t& outcome : m_demo.m_outcomes ) {
			if( !of_button( outcome.m_kind ) || rest_of( outcome.m_entity ) )
				continue;

			button_rest_t   button{ };
			server_entity_t found{ };
			button.m_entity = outcome.m_entity;

			// ours by its name, or an unnamed one by its index: a map's entity has the same in every game of it.
			if( outcome.m_name[ 0 ] ) {
				watched_t ours{ };
				find_ours( ours, outcome.m_entity, outcome.m_name, false );
				button.m_index = ours.m_index;
			}
			else if( read_entity( m_sources, outcome.m_entity, found ) && found.m_class )
				button.m_index = outcome.m_entity;

			button.m_known = button.m_index >= 0 && read_field( m_sources, button.m_index,
			                                                    field_name( demos::gate_prop_t::sequence ), button.m_rest );
			m_buttons.push_back( button );
		}
	}

	const button_rest_t* Replay::rest_of( std::int32_t entity ) const noexcept {
		const auto found = std::find_if( m_buttons.begin( ), m_buttons.end( ), [ & ]( const button_rest_t& button ) {
			return button.m_entity == entity;
		} );

		return found != m_buttons.end( ) ? &*found : nullptr;
	}

	// a button is down while its animation isn't the one it rests in, as the demo's reader has it. false when that
	// can't be read.
	bool Replay::button_down( std::int32_t entity, bool& down ) const {
		const button_rest_t* button = rest_of( entity );
		std::int64_t         now{ };

		if( !button || !button->m_known ||
		    !read_field( m_sources, button->m_index, field_name( demos::gate_prop_t::sequence ), now ) )
			return false;

		down = now != button->m_rest;

		return true;
	}

	void Replay::set_forced( std::int32_t entity, bool forced ) noexcept {
		for( button_rest_t& button : m_buttons ) {
			if( button.m_entity == entity )
				button.m_forced = forced;
		}
	}
}
