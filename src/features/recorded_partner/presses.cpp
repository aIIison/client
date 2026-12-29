#include "replay.h"

#include "console.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

// presses made together with the other player's (docs/recorded_partner.md, "Presses made together"): found
// in the run, then played as close together in our game.
namespace p2sr::recorded_partner {
	namespace {
		// the tick of the player's last use (a command pressing it that the
		// one before didn't) from earliest to latest; -1 for none.
		std::int32_t last_use( const std::vector< demos::demo_usercmd_t >& commands, std::int32_t earliest,
		                       std::int32_t latest ) noexcept {
			auto at = std::upper_bound(
			    commands.begin( ), commands.end( ), latest,
			    []( std::int32_t wanted, const demos::demo_usercmd_t& one ) { return wanted < one.m_tick; } );

			// back from the latest.
			while( at != commands.begin( ) ) {
				--at;

				if( at->m_tick < earliest )
					break;

				const std::uint32_t before = at == commands.begin( ) ? 0u : std::prev( at )->m_command.m_buttons;

				if( ( at->m_command.m_buttons & ~before & sdk::IN_USE ) != 0 )
					return at->m_tick;
			}

			return -1;
		}

		// how far apart two angles are around the circle, in degrees.
		float angle_apart( float one, float other ) noexcept {
			const float by = std::fmod( std::fabs( one - other ), 360.0f );

			return std::min( by, 360.0f - by );
		}

		// the most any of two views' angles differ by, in degrees.
		float turned( const vector_t& one, const vector_t& other ) noexcept {
			const float pitch = angle_apart( one.m_x, other.m_x );
			const float yaw   = angle_apart( one.m_y, other.m_y );
			const float roll  = angle_apart( one.m_z, other.m_z );

			return std::max( { pitch, yaw, roll } );
		}

		// a mover with a known end to its move.
		bool moves( const demos::gate_t& gate ) noexcept {
			return gate.m_kind == demos::gate_kind_t::mover && gate.m_close > gate.m_open;
		}

		// two movers of one make: their moves as long, within twin_slack.
		bool twins( const demos::gate_t& one, const demos::gate_t& other ) noexcept {
			return moves( one ) && moves( other ) &&
			       std::abs( ( one.m_close - one.m_open ) - ( other.m_close - other.m_open ) ) <= twin_slack;
		}

		// a mover's twin that opened nearest to it in time, by either player; null for none.
		const demos::gate_t* twin_of( const replay_demo_t& demo, const demos::gate_t& own ) noexcept {
			const demos::gate_t* twin = nullptr;

			for( const demos::gate_t& gate : demo.m_gates ) {
				if( &gate == &own || !twins( gate, own ) || std::strcmp( gate.m_name, own.m_name ) == 0 )
					continue;

				const std::int32_t between = std::abs( gate.m_open - own.m_open );

				if( between > pair_window )
					continue;

				if( !twin || between < std::abs( twin->m_open - own.m_open ) )
					twin = &gate;
			}

			return twin;
		}
	}

	// -- in the run --

	std::int32_t own_press( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
		if( !moves( gate ) || gate.m_open <= demo.m_run_start )
			return -1;

		// did it use something just before?
		const std::int32_t use = last_use( demo.m_commands, gate.m_open - use_lead, gate.m_open );
		path_t             at{ };

		if( use < 0 || !path_at( demo.m_moments, use, at ) )
			return -1;

		// near enough to its eye?
		const vector_t eye{ at.m_position.m_x, at.m_position.m_y, at.m_position.m_z + eye_height };
		const float    away = apart( eye, gate.m_position );

		if( away > use_reach )
			return -1;

		// a mover nearer the eye that started moving by then took the use. one that started later was set off by this one:
		// Fan's door opens beside its levers.
		for( const demos::gate_t& other : demo.m_gates ) {
			if( &other == &gate || !moves( other ) )
				continue;

			if( other.m_open < use || other.m_open > gate.m_open )
				continue;

			if( apart( eye, other.m_position ) < away )
				return -1;
		}

		return use;
	}

	void press_pairs( const replay_demo_t& demo, std::vector< press_pair_t >& pairs ) {
		pairs.clear( );

		for( const demos::gate_t& own : demo.m_gates ) {
			const std::int32_t use = own_press( demo, own );

			if( use < 0 )
				continue;

			const demos::gate_t* other = twin_of( demo, own );

			if( !other )
				continue;

			press_pair_t pair{ };
			pair.m_own    = own;
			pair.m_other  = *other;
			pair.m_use    = use;
			pair.m_theirs = own_press( demo, *other ) < 0;

			pairs.push_back( pair );
		}
	}

	void not_pressed( press_pair_t& pair ) noexcept {
		pair.m_own_mover.m_moved   = -1;
		pair.m_other_mover.m_moved = -1;
		pair.m_pressed_from        = -1;
		pair.m_pressed_at          = -1;
		pair.m_presses             = 0;
		pair.m_done                = false;
	}

	bool press_command( const char* name, std::string& command ) {
		command.clear( );

		// no quotes, and no separators of an output.
		if( !name || !name[ 0 ] || std::strpbrk( name, "\":,;{}" ) )
			return false;

		char      line[ 256 ];
		const int written = std::snprintf( line, sizeof( line ), R"(cmd1 script {EntFire("%s","Open","",0,null)})",
		                                   name );

		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( line ) )
			return false;

		command = line;

		return true;
	}

	// -- in our game --

	// before its press, the other's mover is watched; after it, its own that didn't move is pressed again, and
	// pressed again each time the other's moves later than the run's lead and slack allow, until they moved together.
	void Replay::press_together( std::int32_t tick, std::int32_t server_tick ) {
		for( press_pair_t& pair : m_pairs ) {
			if( tick < pair.m_use - pair_watch || pair.m_done )
				continue;

			watch( pair.m_own_mover, pair.m_own.m_name, server_tick );
			watch( pair.m_other_mover, pair.m_other.m_name, server_tick );

			if( tick < pair.m_use )
				continue;

			if( pair.m_pressed_from < 0 )
				pair.m_pressed_from = server_tick;

			// has its own had the time to move? counted on the server's clock: a hold for its own mover stops the
			// run's.
			if( server_tick - pair.m_pressed_from < pair.m_own.m_open - pair.m_use + press_late )
				continue;

			if( pair.m_pressed_at >= 0 && server_tick - pair.m_pressed_at < press_gap )
				continue;

			// did it, and did the other's come in time?
			const watched_t&   own   = pair.m_own_mover;
			const watched_t&   other = pair.m_other_mover;
			const bool         moved = own.m_moved >= pair.m_pressed_from - press_late;
			const std::int32_t lead  = std::max( pair.m_other.m_open - pair.m_own.m_open, 0 );
			const bool         late  = moved && other.m_moved > own.m_moved + lead + pair_slack &&
			                  other.m_moved > pair.m_pressed_at;

			// how far off the run's are the two?
			const std::int32_t between = other.m_moved - own.m_moved - ( pair.m_other.m_open - pair.m_own.m_open );

			if( !moved || late )
				press_again( pair, late, tick, server_tick );
			else
				pair.m_done = other.m_moved >= 0 && std::abs( between ) <= pair_slack;
		}
	}

	// late: the other's moved too long after its own; else its own didn't move.
	void Replay::press_again( press_pair_t& pair, bool late, std::int32_t tick, std::int32_t server_tick ) {
		std::string command;

		// it can't be pressed: not tried again.
		if( !m_sources.m_run || !press_command( pair.m_own.m_name, command ) ||
		    !m_sources.m_run( m_sources.m_context, command.c_str( ) ) ) {
			pair.m_done = true;
			return;
		}

		// the other player may try as often as they like.
		pair.m_presses += late ? 0 : 1;
		pair.m_done       = pair.m_presses >= press_most;
		pair.m_pressed_at = server_tick;

		// pressed while swinging back, it opens again without coming to rest.
		watched_t& own = pair.m_own_mover;

		if( own.m_moving )
			own.m_moved = server_tick;

		if( late )
			console_detail( "[p2sr] %s: %s moved %d ticks after its %s (the run's %d), so it is pressed again "
			                "(Open) at run tick %d\n",
			                m_name, pair.m_other.m_name, pair.m_other_mover.m_moved - own.m_moved, pair.m_own.m_name,
			                pair.m_other.m_open - pair.m_own.m_open, tick );
		else
			console_detail( "[p2sr] %s: its press of %s at run tick %d didn't move it in our game, so it is "
			                "pressed again (Open) at run tick %d\n",
			                m_name, pair.m_own.m_name, pair.m_use, tick );
	}

	void Replay::watch( watched_t& watched, const char* name, std::int32_t server_tick ) {
		if( watched.m_index == -1 || !m_sources.m_entity )
			return;

		if( watched.m_index < 0 )
			find_watched( watched, name );

		server_entity_t found{ };

		if( watched.m_index < 0 || !m_sources.m_entity( m_sources.m_context, watched.m_index, found ) )
			return;

		// is it away from where it was first seen?
		const bool moving = apart( found.m_position, watched.m_rest ) > moved_least ||
		                    turned( found.m_angles, watched.m_rest_angle ) > moved_least;

		if( moving && !watched.m_moving )
			watched.m_moved = server_tick;

		watched.m_moving = moving;
	}

	void Replay::find_watched( watched_t& watched, const char* name ) {
		server_entity_t found{ };
		watched.m_index = -1;

		for( std::int32_t index = 1; index < max_entity_index; ++index ) {
			if( m_sources.m_entity( m_sources.m_context, index, found ) && found.m_name &&
			    equal_without_case( found.m_name, name ) ) {
				watched.m_index      = index;
				watched.m_rest       = found.m_position;
				watched.m_rest_angle = found.m_angles;
				return;
			}
		}

		console_detail( "[p2sr] %s: nothing of ours is named %s, which it watches\n", m_name, name );
	}
}
