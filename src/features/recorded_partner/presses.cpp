#include "replay.h"

#include "console.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

// presses made together with the other player's (#1032, docs/recorded_partner.md,
// "Presses made together"): Bridge Testing's two end levers each hold their
// state only while they swing open, so the two robots' presses must come
// close together, as in the run.
namespace p2sr::recorded_partner {
	namespace {
		float apart( const vector_t& one, const vector_t& other ) noexcept {
			return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y, one.m_z - other.m_z );
		}

		// the tick of the player's last use (a command pressing it that the
		// one before didn't) from earliest to latest; -1 for none.
		std::int32_t last_use( const std::vector< demos::demo_usercmd_t >& commands, std::int32_t earliest, std::int32_t latest ) noexcept {
			auto at = std::upper_bound( commands.begin( ), commands.end( ), latest, []( std::int32_t wanted, const demos::demo_usercmd_t& one ) {
				return wanted < one.m_tick;
			} );
			while( at != commands.begin( ) ) {
				--at;
				if( at->m_tick < earliest )
					break;
				const std::uint32_t before = at == commands.begin( ) ? 0u : std::prev( at )->m_command.m_buttons;
				if( ( at->m_command.m_buttons & ~before & button_use ) != 0 )
					return at->m_tick;
			}
			return -1;
		}

		// the most any of two views' angles differ by, in degrees.
		float turned( const vector_t& one, const vector_t& other ) noexcept {
			const auto part = []( float left, float right ) {
				const float by = std::fmod( std::fabs( left - right ), 360.0f );
				return std::min( by, 360.0f - by );
			};
			return std::max( { part( one.m_x, other.m_x ), part( one.m_y, other.m_y ), part( one.m_z, other.m_z ) } );
		}

		// a mover with a known end to its move.
		bool moves( const demos::gate_t& gate ) noexcept {
			return gate.m_kind == demos::gate_kind_t::mover && gate.m_close > gate.m_open;
		}

		// two movers of one make: their moves as long, within twin_slack.
		bool twins( const demos::gate_t& one, const demos::gate_t& other ) noexcept {
			return moves( one ) && moves( other ) && std::abs( ( one.m_close - one.m_open ) - ( other.m_close - other.m_open ) ) <= twin_slack;
		}
	}

	std::int32_t own_press( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
		if( !moves( gate ) || gate.m_open <= demo.m_run_start )
			return -1;
		const std::int32_t use = last_use( demo.m_commands, gate.m_open - use_lead, gate.m_open );
		path_t             at{ };
		if( use < 0 || !path_at( demo.m_moments, use, at ) )
			return -1;
		const vector_t eye{ at.m_position.m_x, at.m_position.m_y, at.m_position.m_z + eye_height };
		const float    away = apart( eye, gate.m_position );
		if( away > use_reach )
			return -1;
		// a mover nearer the eye that started moving soon after took the use.
		for( const demos::gate_t& other : demo.m_gates ) {
			if( &other != &gate && moves( other ) && other.m_open >= use && other.m_open <= use + use_lead && apart( eye, other.m_position ) < away )
				return -1;
		}
		return use;
	}

	bool has_twin( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept {
		return std::any_of( demo.m_gates.begin( ), demo.m_gates.end( ), [ & ]( const demos::gate_t& other ) {
			return &other != &gate && std::strcmp( other.m_name, gate.m_name ) != 0 && twins( other, gate ) && std::abs( other.m_open - gate.m_open ) <= pair_window;
		} );
	}

	void press_pairs( const replay_demo_t& demo, std::vector< press_pair_t >& pairs ) {
		pairs.clear( );
		for( const demos::gate_t& own : demo.m_gates ) {
			const std::int32_t use = own_press( demo, own );
			if( use < 0 )
				continue;
			// its twin opened nearest in time, by either player.
			const demos::gate_t* other = nullptr;
			for( const demos::gate_t& gate : demo.m_gates ) {
				if( &gate == &own || !twins( gate, own ) || std::abs( gate.m_open - own.m_open ) > pair_window || std::strcmp( gate.m_name, own.m_name ) == 0 )
					continue;
				if( !other || std::abs( gate.m_open - own.m_open ) < std::abs( other->m_open - own.m_open ) )
					other = &gate;
			}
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

	bool press_command( const char* name, std::string& command ) {
		command.clear( );
		if( !name || !name[ 0 ] || std::strpbrk( name, "\":,;{}" ) )
			return false;
		char      line[ 256 ];
		const int written = std::snprintf( line, sizeof( line ), R"(cmd1 script {EntFire("%s","Open","",0,null)})", name );
		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( line ) )
			return false;
		command = line;
		return true;
	}

	void Replay::gate_moved( const char* name, std::int32_t server_tick ) {
		for( replay_hold_t& hold : m_holds ) {
			if( hold.m_open || hold.m_ticks >= 0 || hold.m_opened >= 0 || std::strcmp( hold.m_gate.m_name, name ) != 0 )
				continue;
			hold.m_opened = server_tick;
			console_detail( "[p2sr] %s: %s started moving at server tick %d; the run waits for it at run tick %d, %d ticks after it opens\n", m_name, name, server_tick,
			                hold.m_tick, hold.m_after );
		}
	}

	// ours of a watched mover, found by its name once; started moving: away
	// from where it was first seen, back there when it stops.
	void Replay::watch( watched_t& watched, const char* name, std::int32_t server_tick ) {
		if( watched.m_index == -1 || !m_sources.m_entity )
			return;
		server_entity_t found{ };
		if( watched.m_index < 0 ) {
			watched.m_index = -1;
			for( std::int32_t index = 1; index < max_entity_index; ++index ) {
				if( m_sources.m_entity( m_sources.m_context, index, found ) && found.m_name && equal_without_case( found.m_name, name ) ) {
					watched.m_index      = index;
					watched.m_rest       = found.m_position;
					watched.m_rest_angle = found.m_angles;
					break;
				}
			}
			if( watched.m_index < 0 ) {
				console_detail( "[p2sr] %s: nothing of ours is named %s, a mover it presses together with the other player's\n", m_name, name );
				return;
			}
		}
		if( !m_sources.m_entity( m_sources.m_context, watched.m_index, found ) )
			return;
		const bool moving = apart( found.m_position, watched.m_rest ) > moved_least || turned( found.m_angles, watched.m_rest_angle ) > moved_least;
		if( moving && !watched.m_moving ) {
			watched.m_moved = server_tick;
			gate_moved( name, server_tick );
		}
		watched.m_moving = moving;
	}

	void Replay::watch_movers( std::int32_t tick, std::int32_t server_tick ) {
		for( replay_hold_t& hold : m_holds ) {
			if( hold.m_twin && !hold.m_open && hold.m_opened < 0 && tick >= hold.m_gate.m_open - pair_watch )
				watch( hold.m_mover, hold.m_gate.m_name, server_tick );
		}
	}

	// before its press, the other's mover is watched; after it, its own
	// mover that didn't move is pressed again, and pressed again when the
	// other's moves later than the run's lead and slack allow.
	void Replay::press_together( std::int32_t tick, std::int32_t server_tick ) {
		for( press_pair_t& pair : m_pairs ) {
			if( tick < pair.m_use - pair_watch || tick > pair.m_own.m_open + pair_give_up || pair.m_presses >= press_most )
				continue;
			watch( pair.m_own_mover, pair.m_own.m_name, server_tick );
			watch( pair.m_other_mover, pair.m_other.m_name, server_tick );
			if( tick < pair.m_use )
				continue;
			if( pair.m_pressed_from < 0 )
				pair.m_pressed_from = server_tick;
			// counted on the server's clock: a hold for its own mover stops
			// the run's.
			if( server_tick - pair.m_pressed_from < pair.m_own.m_open - pair.m_use + press_late ||
			    ( pair.m_pressed_at >= 0 && server_tick - pair.m_pressed_at < press_gap ) )
				continue;
			const watched_t&   own   = pair.m_own_mover;
			const watched_t&   other = pair.m_other_mover;
			const bool         moved = own.m_moved >= pair.m_pressed_from - press_late;
			const std::int32_t lead  = std::max( pair.m_other.m_open - pair.m_own.m_open, 0 );
			const bool         late  = moved && other.m_moved > own.m_moved + lead + pair_slack && other.m_moved > pair.m_pressed_at;
			if( moved && !late )
				continue;
			std::string command;
			if( !m_sources.m_run || !press_command( pair.m_own.m_name, command ) || !m_sources.m_run( m_sources.m_context, command.c_str( ) ) ) {
				pair.m_presses = press_most;
				continue;
			}
			++pair.m_presses;
			pair.m_pressed_at = server_tick;
			// pressed while swinging back, it opens again without coming to rest.
			if( own.m_moving )
				pair.m_own_mover.m_moved = server_tick;
			if( late )
				console_detail( "[p2sr] %s: %s moved %d ticks after its %s (the run's %d), so it is pressed again (Open) at run tick %d\n", m_name, pair.m_other.m_name,
				                other.m_moved - own.m_moved, pair.m_own.m_name, pair.m_other.m_open - pair.m_own.m_open, tick );
			else
				console_detail( "[p2sr] %s: its press of %s at run tick %d didn't move it in our game, so it is pressed again (Open) at run tick %d\n", m_name,
				                pair.m_own.m_name, pair.m_use, tick );
		}
	}
}
