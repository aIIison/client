#include "map_gates.h"

#include "json.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace p2sr::recorded_partner {
	namespace {
		constexpr demos::gate_kind_t kinds[]{ demos::gate_kind_t::door, demos::gate_kind_t::fizzler, demos::gate_kind_t::mover, demos::gate_kind_t::portal,
		                                      demos::gate_kind_t::pickup };

		// "airlock_1-door2" is the second door of an airlock: "airlock door 2".
		bool airlock_door( const char* name, char* text, std::size_t size ) {
			const auto digits = []( const char* at ) {
				while( *at >= '0' && *at <= '9' )
					++at;
				return at;
			};
			if( std::strncmp( name, "airlock_", 8 ) != 0 )
				return false;
			const char* at = digits( name + 8 );
			if( at == name + 8 || std::strncmp( at, "-door", 5 ) != 0 )
				return false;
			const char* door = at + 5;
			const char* end  = digits( door );
			if( end == door || *end != '\0' )
				return false;
			std::snprintf( text, size, "airlock door %s", door );
			return true;
		}
	}

	const map_gate_t* map_gate( const std::vector< map_gate_t >& list, const char* name ) noexcept {
		for( const map_gate_t& gate : list ) {
			if( gate.m_name == name )
				return &gate;
		}
		return nullptr;
	}

	bool read_map_gates( const std::string& text, std::vector< map_gate_t >& gates, std::string& error ) {
		gates.clear( );
		json::value_t root;
		if( !json::parse( text.data( ), text.size( ), root, &error ) )
			return false;
		const json::value_t* list = json::member( root, "gates" );
		if( json::integer( root, "version" ) != 1 || !list || list->m_type != json::type_t::array ) {
			error = "not a version 1 gate list";
			return false;
		}

		for( const json::value_t& entry : list->m_items ) {
			map_gate_t gate;
			gate.m_name  = json::text( entry, "name" );
			gate.m_label = json::text( entry, "label" );
			gate.m_skip  = json::boolean( entry, "skip" );
			gate.m_input = json::text( entry, "input" );
			if( gate.m_name.empty( ) ) {
				error = "a gate without a name";
				return false;
			}
			const std::int64_t window = json::integer( entry, "window" );
			if( window < 0 || window > hold_give_up || gate.m_input.size( ) >= sizeof( replay_hold_t::m_input ) ) {
				error = "gate " + gate.m_name + " has an input longer than 31 characters or a window outside 0 to " + std::to_string( hold_give_up ) + " ticks";
				return false;
			}
			gate.m_window = static_cast< std::int32_t >( window );

			// an input says what opens it: a door's hold unless a kind is given.
			std::string          kind     = json::text( entry, "kind" );
			const json::value_t* position = json::member( entry, "position" );
			if( kind.empty( ) && !position && gate.m_input.empty( ) ) {
				gates.push_back( gate );
				continue;
			}
			if( kind.empty( ) && !gate.m_input.empty( ) )
				kind = demos::gate_kind_name( demos::gate_kind_t::door );
			const auto found = std::find_if( std::begin( kinds ), std::end( kinds ), [ & ]( demos::gate_kind_t one ) {
				return kind == demos::gate_kind_name( one );
			} );
			if( found == std::end( kinds ) || !position || position->m_type != json::type_t::array || position->m_items.size( ) != 3 ||
			    std::any_of( position->m_items.begin( ), position->m_items.end( ), []( const json::value_t& axis ) {
				    return axis.m_type != json::type_t::number;
			    } ) ) {
				error = "gate " + gate.m_name + " needs a kind (door, fizzler, mover) or an input, and a position [ x, y, z ]";
				return false;
			}
			gate.m_kind     = *found;
			gate.m_position = { static_cast< float >( position->m_items[ 0 ].m_number ), static_cast< float >( position->m_items[ 1 ].m_number ),
			                    static_cast< float >( position->m_items[ 2 ].m_number ) };
			gate.m_add      = true;
			gates.push_back( gate );
		}
		return true;
	}

	void apply_map_gates( const std::vector< map_gate_t >& list, const replay_demo_t& demo, std::vector< run_hold_t >& holds ) {
		holds.erase( std::remove_if( holds.begin( ), holds.end( ),
		                             [ & ]( const run_hold_t& hold ) {
			                             const map_gate_t* gate = map_gate( list, hold.m_gate.m_name );
			                             return gate && gate->m_skip;
		                             } ),
		             holds.end( ) );

		for( const map_gate_t& added : list ) {
			if( !added.m_add || added.m_skip )
				continue;
			demos::gate_t gate{ };
			copy_text( gate.m_name, added.m_name.c_str( ) );
			gate.m_kind           = added.m_kind;
			gate.m_open           = demo.m_run_start;
			gate.m_close          = -1;
			gate.m_position       = added.m_position;
			const std::int32_t at = hold_tick( gate, demo.m_moments );
			if( at >= 0 )
				holds.push_back( { at, gate, 0, false } );
		}
		std::stable_sort( holds.begin( ), holds.end( ), []( const run_hold_t& one, const run_hold_t& other ) {
			return one.m_tick < other.m_tick;
		} );
	}

	void wait_cue( const demos::gate_t& gate, const std::vector< map_gate_t >& list, char* text, std::size_t size ) {
		char              what[ 96 ]{ };
		const map_gate_t* entry = map_gate( list, gate.m_name );
		if( entry && !entry->m_label.empty( ) )
			copy_text( what, entry->m_label.c_str( ) );
		else if( gate.m_kind == demos::gate_kind_t::door && std::strcmp( gate.m_name, "@exit_door" ) == 0 )
			copy_text( what, "the exit door" );
		else if( gate.m_kind != demos::gate_kind_t::door || !airlock_door( gate.m_name, what, sizeof( what ) ) ) {
			switch( gate.m_kind ) {
			case demos::gate_kind_t::door:
				copy_text( what, "a door" );
				break;
			case demos::gate_kind_t::fizzler:
				copy_text( what, "a fizzler" );
				break;
			case demos::gate_kind_t::mover:
				copy_text( what, "a moving part" );
				break;
			case demos::gate_kind_t::portal:
				copy_text( what, "your portal" );
				break;
			case demos::gate_kind_t::pickup:
				copy_text( what, "something" );
				break;
			}
		}
		std::snprintf( text, size, gate.m_kind == demos::gate_kind_t::pickup ? "Partner waiting for you to pick up %s" : "Partner waiting for %s", what );
	}
}
