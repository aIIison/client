#include "takeover/run_points.h"

#include "player_size.h"
#include "recorded_partner/outcomes.h"
#include "recorded_partner/portal_spots.h"
#include "recorded_partner/run_lookup.h"
#include "recorded_partner/run_path.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

// finds the points of a run: everything that happens in it, then the ones worth a row in the list, then their names.
namespace p2sr::takeover {
	namespace {
		using demos::demo_moment_t;
		using demos::gate_kind_t;
		using demos::gate_t;
		using recorded_partner::replay_demo_t;

		// -- everything that happens --

		// the points found so far, and the run they are in.
		struct found_t {
			std::int32_t               m_run_start;
			std::int32_t               m_final_ticks;
			std::int32_t               m_last_input;
			std::vector< run_point_t > m_points;

			void add( point_kind_t kind, std::int32_t tick, const char* name ) {
				const std::int32_t ticks = tick - m_run_start;

				// before the run, at its very start, or too near its end.
				if( ticks <= 0 || ticks > m_final_ticks - end_ticks )
					return;

				// a demo cut short: the run doesn't get there.
				if( tick > m_last_input )
					return;

				run_point_t point{ };
				point.m_tick  = tick;
				point.m_ticks = ticks;
				point.m_kind  = kind;
				copy_text( point.m_name, name );

				m_points.push_back( point );
			}
		};

		void add_splits( found_t& found, const split_t* splits, std::size_t count ) {
			for( std::size_t index = 0; index < count; ++index ) {
				const split_t& split = splits[ index ];

				if( split.m_ticks != no_time )
					found.add( point_kind_t::split, found.m_run_start + split.m_ticks, split.m_name );
			}
		}

		// a door by what the map calls it: "@exit_door", "r1_entrance_door", "door_0".
		const char* door_name( const char* map_name ) {
			const std::string name = lowercase( std::string{ map_name } );

			if( name.find( "exit" ) != std::string::npos )
				return "Exit door opens";

			if( name.find( "entry" ) != std::string::npos || name.find( "entrance" ) != std::string::npos )
				return "Entry door opens";

			return "Door opens";
		}

		// a test chamber door the demo first shows open plays backwards when it shuts: that is no opening.
		bool shuts( const gate_t& gate ) noexcept {
			return gate.m_prop == demos::gate_prop_t::playback_rate && gate.m_values[ 0 ] < 0;
		}

		// a portal by its colour. each robot in coop has a pair of its own.
		const char* portal_name( robot_t robot, std::int32_t portal ) noexcept {
			const bool first = portal == 1;

			switch( robot ) {
			case robot_t::blue:
				return first ? "Blue portal" : "Purple portal";

			case robot_t::orange:
				return first ? "Orange portal" : "Red portal";

			default:
				return first ? "Blue portal" : "Orange portal";
			}
		}

		void add_gates( found_t& found, const replay_demo_t& demo ) {
			// 0 in single player, where every portal is the player's.
			const std::int32_t player = recorded_partner::portal_owner( demo.m_robot );

			for( const gate_t& gate : demo.m_gates ) {
				if( gate.m_kind == gate_kind_t::door && !shuts( gate ) )
					found.add( point_kind_t::door, gate.m_open, door_name( gate.m_name ) );

				if( gate.m_kind == gate_kind_t::fizzler )
					found.add( point_kind_t::fizzler, gate.m_open, "Fizzler off" );

				// the other robot's portals aren't this player's to take over.
				const bool own = player == 0 || gate.m_owner == player;

				if( gate.m_kind == gate_kind_t::portal && own )
					found.add( point_kind_t::portal, gate.m_open, portal_name( demo.m_robot, gate.m_portal ) );
			}
		}

		void add_pickups( found_t& found, const replay_demo_t& demo ) {
			for( const recorded_partner::partner_held_t& held : demo.m_held )
				found.add( point_kind_t::pickup, held.m_from, "Pickup" );
		}

		// the step from one moment to the next went through a portal.
		bool went_through( const std::vector< gate_t >& gates, const demo_moment_t& from,
		                   const demo_moment_t& to ) noexcept {
			// marked as one, or faster than a player moves.
			if( to.m_portal || recorded_partner::trip( from.m_tick, from.m_position, to.m_tick, to.m_position ) )
				return true;

			// between near portals it isn't, but the way through them is the shorter one.
			const vector_t from_middle = recorded_partner::raised( from.m_position, middle_height );
			const vector_t to_middle   = recorded_partner::raised( to.m_position, middle_height );
			const float    straight    = recorded_partner::apart( from_middle, to_middle );

			return recorded_partner::use_distance( gates, from.m_tick, from_middle, to_middle ) < straight;
		}

		bool stood_still( const demo_moment_t& from, const demo_moment_t& to ) noexcept {
			// nothing is known of a gap in the demo.
			if( !recorded_partner::drawn_step( from, to ) )
				return false;

			const float seconds = static_cast< float >( to.m_tick - from.m_tick ) / ticks_per_second;

			return recorded_partner::apart( from.m_position, to.m_position ) <= stop_speed * seconds;
		}

		void add_trips( found_t& found, const replay_demo_t& demo ) {
			const std::vector< demo_moment_t >& moments = demo.m_moments;

			for( std::size_t index = 1; index < moments.size( ); ++index ) {
				const demo_moment_t& before = moments[ index - 1 ];

				if( went_through( demo.m_gates, before, moments[ index ] ) )
					found.add( point_kind_t::trip, before.m_tick, "Portal trip" );
			}
		}

		// the first moment the runner is out of the start; the count of them when they never are.
		std::size_t left_start( const found_t& found, const std::vector< demo_moment_t >& moments ) noexcept {
			std::size_t start{ };

			// a coop demo has moments from before the run.
			while( start < moments.size( ) && moments[ start ].m_tick < found.m_run_start )
				++start;

			for( std::size_t index = start; index < moments.size( ); ++index ) {
				const vector_t& from = moments[ start ].m_position;
				const vector_t& at   = moments[ index ].m_position;

				if( std::hypot( at.m_x - from.m_x, at.m_y - from.m_y ) > start_reach )
					return index;
			}

			return moments.size( );
		}

		void add_stops( found_t& found, const std::vector< demo_moment_t >& moments ) {
			std::size_t first = left_start( found, moments );

			// each stretch without a move, from its first moment to its last.
			for( std::size_t index = first + 1; index <= moments.size( ); ++index ) {
				if( index < moments.size( ) && stood_still( moments[ index - 1 ], moments[ index ] ) )
					continue;

				const std::int32_t began = moments[ first ].m_tick;

				if( moments[ index - 1 ].m_tick - began >= stop_ticks )
					found.add( point_kind_t::stop, began, "Stop" );

				first = index;
			}
		}

		// -- the ones worth a row --

		bool more_telling( const run_point_t& left, const run_point_t& right ) noexcept {
			return left.m_kind != right.m_kind ? left.m_kind < right.m_kind : left.m_tick < right.m_tick;
		}

		// the points more than apart ticks away from every more telling one.
		std::vector< run_point_t > spread_out( const std::vector< run_point_t >& points, std::int32_t apart ) {
			std::vector< run_point_t > kept;

			for( const run_point_t& point : points ) {
				const bool taken = std::any_of( kept.begin( ), kept.end( ), [ & ]( const run_point_t& other ) {
					return std::abs( other.m_tick - point.m_tick ) <= apart;
				} );

				if( !taken )
					kept.push_back( point );
			}

			return kept;
		}

		// -- their names --

		// numbers the names the run has more than once: "Blue portal 1", "Blue portal 2".
		void number_names( std::vector< run_point_t >& points ) {
			const std::vector< run_point_t > plain = points;

			for( std::size_t index = 0; index < points.size( ); ++index ) {
				run_point_t& point = points[ index ];

				// a split keeps the name the player knows it by.
				if( point.m_kind == point_kind_t::split )
					continue;

				const auto same_name = [ & ]( const run_point_t& other ) {
					return other.m_kind == point.m_kind && std::strcmp( other.m_name, plain[ index ].m_name ) == 0;
				};

				// which of them is it?
				const auto here   = plain.begin( ) + static_cast< std::ptrdiff_t >( index );
				const auto before = std::count_if( plain.begin( ), here, same_name );
				const auto all    = std::count_if( plain.begin( ), plain.end( ), same_name );

				if( all > 1 )
					copy_text( point.m_name, std::string{ point.m_name } + " " + std::to_string( before + 1 ) );
			}
		}
	}

	std::vector< run_point_t > find_points( const replay_demo_t& demo, std::int32_t final_ticks, const split_t* splits,
	                                        std::size_t split_count ) {
		if( demo.m_commands.empty( ) )
			return { };

		found_t found{ demo.m_run_start, final_ticks, demo.m_commands.back( ).m_tick, {} };

		// everything that happens in the run.
		add_splits( found, splits, split_count );
		add_gates( found, demo );
		add_pickups( found, demo );
		add_trips( found, demo );
		add_stops( found, demo.m_moments );

		// the most telling first, so those are kept where several fall together.
		std::sort( found.m_points.begin( ), found.m_points.end( ), more_telling );

		// too many for the list? then they lie further apart, so it still covers the whole run.
		std::int32_t               apart  = merge_ticks;
		std::vector< run_point_t > points = spread_out( found.m_points, apart );

		while( points.size( ) > max_points ) {
			apart += merge_ticks;
			points = spread_out( found.m_points, apart );
		}

		// in the order they happen, with names that tell them apart.
		std::sort( points.begin( ), points.end( ),
		           []( const run_point_t& left, const run_point_t& right ) { return left.m_tick < right.m_tick; } );
		number_names( points );

		return points;
	}

	std::int32_t takeover_tick( const replay_demo_t& demo, std::int32_t tick ) {
		const std::vector< demo_moment_t >& moments = demo.m_moments;

		// from the last moment up to the tick back to the first one too near it.
		for( std::size_t index = moments.size( ); index-- > 1; ) {
			const demo_moment_t& before = moments[ index - 1 ];
			const demo_moment_t& after  = moments[ index ];

			if( before.m_tick >= tick )
				continue;

			if( after.m_tick < tick - trip_ticks )
				break;

			if( went_through( demo.m_gates, before, after ) )
				return before.m_tick;
		}

		return tick;
	}
}
