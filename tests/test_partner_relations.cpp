#include "demo_files/demo_carriers.h"
#include "demo_files/demo_robot_track.h"
#include "demo_files/map_io.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/partner_relations.h"
#include "recorded_partner/replay.h"
#include "test_demo_files.h"
#include "test_partner_run.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <thread>
#include <vector>

// the partner's things, the runner's touches of them and their ties
// (docs/recorded_partner.md, "Ties"): each rule on recordings built here, then
// a report over every record pair.
namespace p2sr::tests {
	namespace {
		using recorded_partner::apart;
		using recorded_partner::build_body;
		using recorded_partner::build_relations;
		using recorded_partner::follow_tie;
		using recorded_partner::grounded;
		using recorded_partner::link_kind_name;
		using recorded_partner::link_side_t;
		using recorded_partner::link_t;
		using recorded_partner::loiter_reach;
		using recorded_partner::moment_at;
		using recorded_partner::outcome_early;
		using recorded_partner::outcome_kind_name;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::outcome_late;
		using recorded_partner::partner_drop_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::replay_demo_t;
		using recorded_partner::standing_tie;
		using recorded_partner::thing_kind_name;
		using recorded_partner::thing_kind_t;
		using recorded_partner::tie_kind_name;
		using recorded_partner::tie_kind_t;
		using recorded_partner::tie_state_t;
		using recorded_partner::tie_t;
		using recorded_partner::touch_t;
		using recorded_partner::trip;
		using recorded_partner::untied_t;

		void print( std::string& out, const char* format, ... ) {
			char    text[ 512 ];
			va_list arguments;
			va_start( arguments, format );
			std::vsnprintf( text, sizeof( text ), format, arguments );
			va_end( arguments );
			out += text;
		}

		// a touch in one line.
		std::string describe( const touch_t& touch ) {
			std::string out;
			print( out, "%s%s k %d..%d made %d e %d", thing_kind_name( touch.m_kind ), touch.m_hit ? " hit" : "",
			       touch.m_first, touch.m_last, touch.m_made, touch.m_end );

			if( touch.m_kind == thing_kind_t::portals || touch.m_kind == thing_kind_t::bridge ||
			    touch.m_kind == thing_kind_t::funnel )
				print( out, " (%s of %d, %s of %d)", touch.m_gates[ 0 ].m_name, touch.m_gates[ 0 ].m_open,
				       touch.m_gates[ 1 ].m_name, touch.m_gates[ 1 ].m_open );
			else if( touch.m_kind == thing_kind_t::gate )
				print( out, " (%s)", touch.m_gates[ 0 ].m_name );
			else if( touch.m_kind == thing_kind_t::object )
				print( out, " (entity %d)", touch.m_entity );

			return out;
		}

		// ---- a bridge's box from a demo ---------------------------------------------------

		// a wall's change in a packet: entering or changing its source and box,
		// or leaving the view.
		struct wall_packet_t {
			std::uint32_t m_server_tick;
			bool          m_enters;
			bool          m_leaves;
			std::uint32_t m_source;  // a handle; no_source from the projector itself
			vector_t      m_mins;
			vector_t      m_maxs;
		};

		constexpr std::int32_t  wall_entity{ 5 };
		constexpr std::uint32_t no_source{ 0x1fffff };

		// one prop of a send table, with a range of 0 to 1.
		void put_prop( bit_writer_t& tables, std::uint32_t type, const char* name, std::uint32_t flags,
		               std::uint32_t bits ) {
			tables.put( type, 5 );
			tables.put_string( name );
			tables.put( flags, 19 );
			tables.put( 128, 8 );
			tables.put_float( 0.0f );
			tables.put_float( 1.0f );
			tables.put( bits, 7 );
		}

		// a send table's start, naming how many props follow.
		void put_table( bit_writer_t& tables, const char* name, std::uint32_t props ) {
			tables.put( 1, 1 );
			tables.put( 0, 1 );
			tables.put_string( name );
			tables.put( props, 10 );
		}

		// the header frame, naming the map.
		void add_wall_header( std::vector< std::uint8_t >& bytes ) {
			bit_writer_t info;
			info.put( 8, 6 );
			info.put( 0, 162 );
			info.put( 0, 8 );
			info.put( 2, 8 );
			info.put_float( 1.0f / 60.0f );
			info.put( 'w', 8 );

			for( int text = 0; text < 4; ++text )
				info.put_string( "" );

			add_message_frame( bytes, 1, -1, { }, info );
		}

		// the send tables: the world's and the projected wall's.
		void add_wall_tables( std::vector< std::uint8_t >& bytes ) {
			bit_writer_t tables;
			put_table( tables, "DT_World", 1 );
			put_prop( tables, 0, "m_nWorld", 1, 4 );
			put_table( tables, "DT_ProjectedWallEntity", 3 );
			put_prop( tables, 0, "m_hSourcePortal", 1, 21 );
			put_prop( tables, 2, "m_vWorldSpace_WallMins", 1u << 2, 0 );  // whole floats
			put_prop( tables, 2, "m_vWorldSpace_WallMaxs", 1u << 2, 0 );
			tables.put( 0, 1 );
			tables.put( 2, 16 );
			tables.put( 0, 16 );
			tables.put_string( "CWorld" );
			tables.put_string( "DT_World" );
			tables.put( 1, 16 );
			tables.put_string( "CProjectedWallEntity" );
			tables.put_string( "DT_ProjectedWallEntity" );
			add_frame( bytes, 6, 0 );
			add_int( bytes, static_cast< std::int32_t >( tables.m_bytes.size( ) ) );
			bytes.insert( bytes.end( ), tables.m_bytes.begin( ), tables.m_bytes.end( ) );
		}

		// one entity packet with the wall's state in it.
		void add_wall_packet( std::vector< std::uint8_t >& bytes, const wall_packet_t& packet ) {
			// the entity's number, and whether it comes or goes.
			bit_writer_t entity;
			entity.put( wall_entity, 6 );
			entity.put( packet.m_leaves ? 1u : 0u, 1 );
			entity.put( packet.m_enters ? 1u : 0u, 1 );  // of one that leaves: not deleted

			if( packet.m_enters ) {
				entity.put( 1, 2 );
				entity.put( 0, 10 );
			}

			// its source and its box.
			if( !packet.m_leaves ) {
				entity.put( 1, 1 );
				entity.put( 1, 1 );
				entity.put( packet.m_source, 21 );

				for( const vector_t& corner : { packet.m_mins, packet.m_maxs } ) {
					entity.put( 1, 1 );
					entity.put_float( corner.m_x );
					entity.put_float( corner.m_y );
					entity.put_float( corner.m_z );
				}

				entity.put( 0, 2 );
				entity.put( 127, 7 );
				entity.put( 127, 7 );
			}

			// the message around it.
			bit_writer_t body;
			body.put( 4, 6 );
			body.put( packet.m_server_tick, 32 );
			body.put( 0, 32 );
			body.put( 26, 6 );
			body.put( 0, 11 );
			body.put( 0, 2 );
			body.put( 1, 11 );
			body.put( static_cast< std::uint32_t >( entity.m_bits ), 20 );
			body.put( 0, 1 );
			body.append( entity );
			add_message_frame( bytes, 2, static_cast< std::int32_t >( packet.m_server_tick ) - 1000, { }, body );
		}

		// a demo of one wall: a packet for each of its states.
		std::vector< std::uint8_t > wall_demo( const std::vector< wall_packet_t >& packets ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_wall_intro", 200 );
			add_wall_header( bytes );
			add_wall_tables( bytes );

			for( const wall_packet_t& packet : packets )
				add_wall_packet( bytes, packet );

			return bytes;
		}

		bool box_is( const demos::bridge_box_t& box, const demos::bridge_box_t& expected ) {
			return box.m_tick == expected.m_tick && box.m_until == expected.m_until &&
			       box.m_projected == expected.m_projected && box.m_source == expected.m_source &&
			       apart( box.m_mins, expected.m_mins ) == 0.0f && apart( box.m_maxs, expected.m_maxs ) == 0.0f;
		}

		// a bridge from its projector, then out of a portal, then the same again
		// (no new stretch), then turned upright, then out of view.
		bool test_bridge_boxes( ) {
			// the demo's wall at five ticks.
			const vector_t mins{ -32.0f, -500.0f, 172.0f }, maxs{ 32.0f, 500.0f, 172.0f }, up{ 32.0f, -480.0f, 672.0f };
			constexpr std::uint32_t           source{ 3u << 11 | 62u };  // a serial number over the index
			const std::vector< std::uint8_t > demo = wall_demo( {
			    { 1010, true, false, no_source, mins, maxs },
			    { 1020, false, false, source, mins, maxs },
			    { 1030, false, false, source, mins, maxs },
			    { 1040, false, false, source, mins, up },
			    { 1050, false, true, source, { }, {} },
			} );

			// read it back.
			std::vector< demos::carrier_use_t > uses;
			std::vector< demos::bridge_box_t >  boxes;
			const bool                          read = demos::read_carriers( demo.data( ), demo.size( ), uses, boxes );

			// one stretch for each place it was in.
			const bool ok = read && uses.empty( ) && boxes.size( ) == 3 &&
			                box_is( boxes[ 0 ], { 1010, 1020, wall_entity, -1, mins, maxs } ) &&
			                box_is( boxes[ 1 ], { 1020, 1040, wall_entity, 62, mins, maxs } ) &&
			                box_is( boxes[ 2 ], { 1040, 1050, wall_entity, 62, mins, up } );
			if( !ok ) {
				std::printf( "    bridge boxes: read %d, %zu boxes\n", read, boxes.size( ) );

				for( const demos::bridge_box_t& box : boxes )
					std::printf( "      %d..%d entity %d source %d top %.0f\n", box.m_tick, box.m_until,
					             box.m_projected, box.m_source, box.m_maxs.m_z );
			}

			return ok;
		}

		// ---- building a run ---------------------------------------------------------------

		using demos::gate_kind_t;
		using demos::robot_track_t;

		constexpr std::int32_t runner_entity{ 1 };
		constexpr std::int32_t partner_entity{ 2 };
		constexpr std::int32_t exit_entity{ 62 };  // the partner's portal its bridge comes out of
		constexpr std::int32_t ball_entity{ 70 };
		constexpr vector_t     entry_place{ 1000.0f, 0.0f, 0.0f };
		constexpr vector_t     exit_place{ 2000.0f, 0.0f, 0.0f };

		// orange plays the partner (its portals are player 2's), blue the
		// runner; both stand on the world until told otherwise.
		struct run_t {
			replay_demo_t           m_demo;
			robot_track_t           m_partner;
			robot_track_t           m_runner;
			demos::map_io_t         m_io;
			std::vector< untied_t > m_untied;

			run_t( ) {
				m_demo.m_robot     = robot_t::orange;
				m_demo.m_run_start = 0;
				m_partner.m_robot  = robot_t::orange;
				m_runner.m_robot   = robot_t::blue;
				m_partner.m_grounds.push_back( { 0, 0 } );
				m_runner.m_grounds.push_back( { 0, 0 } );
			}

			// a robot from its last moment on to a place it is at on a tick, a
			// moment a tick; its first is at 0, there already.
			void moves( robot_track_t& track, std::int32_t last, const vector_t& to ) {
				const std::int32_t first = track.m_moments.empty( ) ? 0 : track.m_moments.back( ).m_tick;
				const vector_t     from  = track.m_moments.empty( ) ? to : track.m_moments.back( ).m_position;

				for( std::int32_t tick = track.m_moments.empty( ) ? 0 : first + 1; tick <= last; ++tick ) {
					const float part = last > first
					                       ? static_cast< float >( tick - first ) / static_cast< float >( last - first )
					                       : 1.0f;
					track.m_moments.push_back(
					    { tick,
					      { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part,
					        from.m_z + ( to.m_z - from.m_z ) * part },
					      { },
					      false } );
				}
			}

			void runner( std::int32_t last, const vector_t& to ) {
				moves( m_runner, last, to );
			}

			void partner( std::int32_t last, const vector_t& to ) {
				moves( m_partner, last, to );
			}

			// a robot through a portal: at a place from one tick to the next.
			void trip( robot_track_t& track, const vector_t& to ) {
				moves( track, track.m_moments.back( ).m_tick + 1, to );
			}

			// off the ground from its first tick there to the tick it lands on:
			// the packet after each shows it.
			void flies( robot_track_t& track, std::int32_t from, std::int32_t landing ) {
				track.m_grounds.push_back( { from + 1, -1 } );
				track.m_grounds.push_back( { landing + 1, 0 } );
			}

			// the partner's portals: the first up from tick 10, the second as
			// given. the shots are outcome_early before what they changed.
			void pair( std::int32_t open, std::int32_t close ) {
				m_demo.m_gates.push_back(
				    gate( "orange portal 1", gate_kind_t::portal, 10, -1, entry_place, partner_entity ) );
				m_demo.m_gates.push_back(
				    gate( "orange portal 2", gate_kind_t::portal, open, close, exit_place, partner_entity ) );
				m_demo.m_gates.back( ).m_entity = exit_entity;

				for( std::size_t index = 0; index < 2; ++index )
					m_demo.m_gates[ index ].m_portal = static_cast< std::int32_t >( index ) + 1;
			}

			// the bridge out of its second portal: 1000 long, flat, at a height.
			void bridge( std::int32_t from, std::int32_t until, float height ) {
				m_demo.m_bridges.push_back(
				    { from, until, 50, exit_entity, { -32.0f, -500.0f, height }, { 32.0f, 500.0f, height } } );
			}

			void carried( demos::carrier_kind_t kind, std::int32_t from, std::int32_t until ) {
				m_demo.m_carriers.push_back( { from, until, runner_entity, kind, 50, 30, exit_entity } );
			}

			// a ball the partner held, let go of at a tick, that came to rest at
			// another; the runner took it.
			void ball( std::int32_t picked, std::int32_t dropped, std::int32_t rest, std::int32_t taken ) {
				partner_held_t held{ };
				held.m_entity = ball_entity;
				held.m_from   = picked;
				held.m_to     = dropped;
				m_demo.m_held.push_back( held );
				partner_drop_t drop{ };
				drop.m_entity = ball_entity;
				drop.m_from   = dropped;
				drop.m_to     = rest;
				drop.m_path   = { { dropped, { }, { }, { }, 0u, 0u, dropped }, { rest, { }, { }, { }, 0u, 0u, rest } };
				m_demo.m_drops.push_back( drop );
				demos::taken_t by_runner{ };
				by_runner.m_entity = ball_entity;
				by_runner.m_tick   = taken;
				m_demo.m_taken.push_back( by_runner );
			}

			void build( ) {
				for( const demos::track_moment_t& one : m_partner.m_moments )
					m_demo.m_moments.push_back( { one.m_tick, one.m_position, { }, { }, 0u, 0u, one.m_tick } );

				m_demo.m_last_server = m_demo.m_moments.back( ).m_tick;
				build_body( m_demo, m_partner, &m_runner );
				build_relations( m_demo, &m_io, m_runner, m_partner, &m_untied );
			}

			const tie_t* tie( tie_kind_t kind ) const noexcept {
				for( const tie_t& one : m_demo.m_ties ) {
					if( one.m_kind == kind )
						return &one;
				}

				return nullptr;
			}

			// the one touch of the run, tied or not; null for none.
			const touch_t* touched( ) const noexcept {
				if( !m_demo.m_ties.empty( ) )
					return &m_demo.m_ties.front( ).m_touch;

				return m_untied.empty( ) ? nullptr : &m_untied.front( ).m_touch;
			}

			bool touched( thing_kind_t kind, bool hit, std::int32_t first, std::int32_t last ) const noexcept {
				const touch_t* one = touched( );
				return one && one->m_kind == kind && one->m_hit == hit && one->m_first == first && one->m_last == last;
			}

			void print( const char* what ) const {
				std::printf( "    %s: %zu ties, %zu untied\n", what, m_demo.m_ties.size( ), m_untied.size( ) );

				for( const tie_t& one : m_demo.m_ties )
					std::printf( "      %s %s: b %d end %d a_R %d uses %d\n", tie_kind_name( one.m_kind ),
					             describe( one.m_touch ).c_str( ), one.m_block, one.m_end, one.m_takeoff, one.m_uses );

				for( const untied_t& one : m_untied )
					std::printf( "      no tie %s: %s\n", describe( one.m_touch ).c_str( ), one.m_why );
			}
		};

		// ---- hits ---------------------------------------------------------------------------

		// the runner jumps at 20 at 300 units a second and is stopped at 40, its
		// head at 172, or goes on.
		run_t jump_run( const vector_t& from, bool stopped ) {
			run_t run;
			run.partner( 80, { 600.0f, 0.0f, 0.0f } );
			run.runner( 20, from );
			run.runner( 40, { from.m_x, from.m_y, 100.0f } );
			run.runner( 60, { from.m_x, from.m_y, stopped ? 80.0f : 200.0f } );
			run.flies( run.m_runner, 21, 61 );
			run.pair( 12, -1 );
			run.bridge( 12, -1, 172.0f );

			return run;
		}

		bool test_hit_bridge( ) {
			// into the bridge from below.
			run_t rising = jump_run( { }, true );
			rising.build( );
			const touch_t* bump = rising.touched( );
			const bool stopped  = bump && bump->m_kind == thing_kind_t::bridge && bump->m_hit && bump->m_first >= 38 &&
			                     bump->m_first <= 40;

			// beside it, by 2 units.
			run_t past = jump_run( { 50.0f, 0.0f, 0.0f }, false );
			past.build( );

			// walking under a bridge lower than its head.
			run_t walking;
			walking.partner( 80, { 600.0f, 0.0f, 0.0f } );
			walking.runner( 0, { -300.0f, 0.0f, 0.0f } );
			walking.runner( 60, { 300.0f, 0.0f, 0.0f } );
			walking.runner( 80, { 300.0f, 0.0f, 0.0f } );
			walking.pair( 12, -1 );
			walking.bridge( 12, -1, 75.0f );
			walking.build( );

			// only the one into it is a touch.
			const bool ok = stopped && !past.touched( ) && !walking.touched( );
			if( !ok ) {
				rising.print( "rising" );
				past.print( "past" );
				walking.print( "walking" );
			}

			return ok;
		}

		bool test_hit_body( ) {
			// the partner stands at x 200; the runner flies at it at 480 units a
			// second, 20 up, and is stopped at 41.
			// the partner has one thing left to do in the first run only.
			run_t flying;
			flying.partner( 80, { 200.0f, 0.0f, 0.0f } );
			flying.runner( 20, { 0.0f, 0.0f, 20.0f } );
			flying.runner( 41, { 168.0f, 0.0f, 20.0f } );
			flying.runner( 60, { 168.0f, 0.0f, 20.0f } );
			flying.flies( flying.m_runner, 21, 61 );
			run_t way_out = flying;
			flying.m_demo.m_outcomes.push_back( outcome( 70, outcome_kind_t::use, "button", 9 ) );
			flying.build( );

			// the same with nothing left to do for either: a bump on the way out.
			way_out.build( );

			// only the run with something left to do was stopped by the partner.
			const touch_t* bump    = flying.touched( );
			const bool     stopped = bump && bump->m_kind == thing_kind_t::body && bump->m_hit && bump->m_first >= 40 &&
			                     bump->m_first <= 41;

			// the other way: away from the partner, as fast, then slower.
			run_t leaving;
			leaving.partner( 80, { 200.0f, 0.0f, 0.0f } );
			leaving.runner( 38, { 168.0f, 0.0f, 20.0f } );
			leaving.runner( 39, { 160.0f, 0.0f, 20.0f } );
			leaving.runner( 60, { 160.0f, 0.0f, 20.0f } );
			leaving.flies( leaving.m_runner, 21, 61 );
			leaving.m_demo.m_outcomes = flying.m_demo.m_outcomes;
			leaving.build( );

			// side by side, a little more than two hulls apart.
			run_t beside;
			beside.runner( 0, { 0.0f, 34.0f, 0.0f } );
			beside.runner( 80, { 240.0f, 34.0f, 0.0f } );
			beside.partner( 0, { } );
			beside.partner( 80, { 240.0f, 0.0f, 0.0f } );
			beside.m_demo.m_outcomes = flying.m_demo.m_outcomes;
			beside.build( );

			// none of the others is a touch.
			const bool ok = stopped && !way_out.touched( ) && !leaving.touched( ) && !beside.touched( );
			if( !ok ) {
				flying.print( "flying" );
				way_out.print( "way out" );
				leaving.print( "leaving" );
				beside.print( "side by side" );
			}

			return ok;
		}

		// ---- the touch table --------------------------------------------------------------------

		// the runner walks to the entry by 49 and is out of the exit at 50.
		run_t trip_run( std::int32_t open, std::int32_t close ) {
			run_t run;
			run.runner( 0, { 800.0f, 0.0f, 0.0f } );
			run.runner( 49, { 980.0f, 0.0f, 0.0f } );
			run.trip( run.m_runner, { 2020.0f, 0.0f, 0.0f } );
			run.runner( 200, { 2200.0f, 0.0f, 0.0f } );
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.pair( open, close );

			return run;
		}

		bool test_touch_portals( ) {
			// the runner takes the partner's portals.
			run_t run = trip_run( 30, 106 );
			run.build( );
			const touch_t* one = run.touched( );

			// neither someone else's pair, nor one that isn't up yet.
			run_t others = trip_run( 30, 106 );
			for( demos::gate_t& portal : others.m_demo.m_gates )
				portal.m_owner = runner_entity;

			others.build( );
			run_t later = trip_run( 70, 106 );
			later.build( );

			// only the partner's pair, up by then, is a touch of its thing.
			const bool ok = run.touched( thing_kind_t::portals, false, 49, 49 ) && one->m_made == 24 &&
			                one->m_end == 100 && one->m_gates[ 1 ].m_entity == exit_entity && !others.touched( ) &&
			                !later.touched( );
			if( !ok ) {
				run.print( "portals" );
				others.print( "the runner's" );
				later.print( "not up" );
			}

			return ok;
		}

		// the runner's own pair is a thing of the partner's from its portal
		// placed over one of the two (at 106, shot at 100).
		void own_pair( run_t& run, std::int32_t taken, const vector_t& over ) {
			for( demos::gate_t& portal : run.m_demo.m_gates )
				portal.m_owner = runner_entity;

			run.m_demo.m_gates.push_back(
			    gate( "orange portal 1", gate_kind_t::portal, taken, -1, over, partner_entity ) );
			run.m_demo.m_gates.back( ).m_portal = 1;
		}

		bool test_touch_own_portals( ) {
			// its own pair, then one of them taken over by the partner.
			run_t run = trip_run( 30, 106 );
			own_pair( run, 106, exit_place );
			run.build( );

			// the runner keeps the pair until the partner's portal is over its own.
			const tie_t* keep = run.tie( tie_kind_t::keep );
			const bool   kept = keep && run.m_demo.m_ties.size( ) == 1 &&
			                  run.touched( thing_kind_t::portals, false, 49, 49 ) && keep->m_touch.m_made == -1 &&
			                  keep->m_end == 100 && keep->m_block == 99 && keep->m_uses == 1 &&
			                  keep->m_touch.m_gates[ 0 ].m_owner == runner_entity;

			// placed beside it as the runner moves its own, and where it was
			// once it is gone.
			run_t beside = trip_run( 30, 106 );
			own_pair( beside, 106, { exit_place.m_x + 80.0f, 0.0f, 0.0f } );
			beside.build( );
			run_t gone = trip_run( 30, 106 );
			own_pair( gone, 107, exit_place );
			gone.build( );

			// the runner moves its exit at 80, the partner takes its entry at 106.
			run_t moved = trip_run( 30, 80 );
			own_pair( moved, 106, entry_place );
			moved.m_demo.m_gates.front( ).m_close = 106;
			moved.build( );
			const tie_t* other = moved.tie( tie_kind_t::keep );
			const bool   later = other && other->m_end == 100 && other->m_block == 99;

			// its bridge out of its own pair.
			run_t bridge;
			bridge.runner( 200, { 0.0f, 0.0f, 172.0f } );
			bridge.partner( 200, { 0.0f, 600.0f, 0.0f } );
			bridge.pair( 30, 106 );
			own_pair( bridge, 106, exit_place );
			bridge.carried( demos::carrier_kind_t::bridge, 40, 60 );
			bridge.build( );
			const tie_t* stood = bridge.tie( tie_kind_t::keep );
			const bool   rides = stood && bridge.touched( thing_kind_t::bridge, false, 40, 60 ) && stood->m_end == 100;

			// a portal beside the pair, or after it is gone, is no touch.
			const bool ok = kept && later && rides && !beside.touched( ) && !gone.touched( );
			if( !ok ) {
				run.print( "own pair" );
				beside.print( "beside" );
				gone.print( "gone before" );
				moved.print( "moved" );
				bridge.print( "own bridge" );
			}

			return ok;
		}

		// on its bridge, or in its funnel, from 40 to 60.
		bool carrier_touched( demos::carrier_kind_t kind, thing_kind_t thing ) {
			run_t run;
			run.runner( 200, { 0.0f, 0.0f, 172.0f } );
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.pair( 30, 106 );
			run.carried( kind, 40, 60 );

			// the same from the projector itself, which isn't the partner's thing.
			run_t projectors                               = run;
			projectors.m_demo.m_carriers.front( ).m_source = -1;
			run.build( );
			projectors.build( );
			const touch_t* one = run.touched( );

			// only the one out of its portal is a touch.
			const bool ok = run.touched( thing, false, 40, 60 ) && one->m_made == 24 && one->m_end == 100 &&
			                !projectors.touched( );
			if( !ok ) {
				run.print( "carrier" );
				projectors.print( "the projector's own" );
			}

			return ok;
		}

		bool test_touch_bridge( ) {
			// hops along it from 40, off its end at 60: one touch, until it is
			// no longer over it. then on the floor, and on it again: another.
			run_t run;
			run.runner( 50, { 0.0f, 0.0f, 180.0f } );
			run.runner( 60, { 0.0f, 500.0f, 180.0f } );
			run.runner( 65, { 0.0f, 600.0f, 180.0f } );
			run.runner( 90, { 0.0f, 0.0f, 180.0f } );
			run.runner( 200, { 0.0f, 0.0f, 180.0f } );
			run.m_runner.m_grounds = { { 0, 0 },   { 40, 50 }, { 42, -1 }, { 52, 50 },
			                           { 54, -1 }, { 70, 0 },  { 90, 50 }, { 95, 0 } };
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.pair( 30, 106 );
			run.bridge( 30, 106, 172.0f );

			// three times carried: the first two are one touch.
			for( const std::int32_t from : { 40, 52, 90 } )
				run.carried( demos::carrier_kind_t::bridge, from, from == 90 ? 95 : from + 2 );

			run.build( );
			const std::vector< tie_t >& ties = run.m_demo.m_ties;

			const bool hops = ties.size( ) == 2 && ties[ 0 ].m_touch.m_first == 40 && ties[ 0 ].m_touch.m_last == 61 &&
			                  ties[ 1 ].m_touch.m_first == 90 && ties[ 1 ].m_touch.m_last == 95 &&
			                  ties[ 0 ].m_uses == 0;
			if( !hops )
				run.print( "hops" );

			return hops && carrier_touched( demos::carrier_kind_t::bridge, thing_kind_t::bridge );
		}

		bool test_touch_funnel( ) {
			return carrier_touched( demos::carrier_kind_t::funnel, thing_kind_t::funnel );
		}

		// the partner stands on the plate from 100 to 202; the door it holds
		// open is at x 1000, where the runner passes.
		bool test_touch_gate( ) {
			run_t run;
			run.runner( 0, { } );
			run.runner( 250, { 2000.0f, 0.0f, 0.0f } );
			run.partner( 300, { 0.0f, 600.0f, 0.0f } );

			// the map's plate and door.
			add_entity( run.m_io, "prop_floor_button", "plate", { 0.0f, 600.0f, 0.0f },
			            { { "OnPressed", "door_a-*", "Open" } } );
			add_entity( run.m_io, "prop_dynamic", "door_a-door_lower", { 1000.0f, 0.0f, 0.0f } );

			// the door open while the plate is pressed.
			run.m_demo.m_gates.push_back( gate( "door_a", gate_kind_t::door, 110, 210, { 1000.0f, 0.0f, 0.0f } ) );
			run.m_demo.m_outcomes.push_back( outcome( 100, outcome_kind_t::press, "plate", 9 ) );
			run.m_demo.m_outcomes.push_back( outcome( 202, outcome_kind_t::release, "plate", 9 ) );
			run.m_demo.m_presses.push_back( press( 100, true, "plate" ) );
			run.m_demo.m_presses.push_back( press( 202, false, "plate" ) );
			run.build( );
			const touch_t* one = run.touched( );

			// the touch is where the runner passes through, made by the press.
			const bool ok = one && one->m_kind == thing_kind_t::gate && one->m_first > 100 && one->m_first < 125 &&
			                one->m_last > 125 && one->m_last < 145 && one->m_made == 100 && one->m_end > one->m_last &&
			                one->m_end <= 202;
			if( !ok )
				run.print( "gate" );

			return ok;
		}

		// the runner on the partner's head from 40 to 60; the partner came there
		// at 30 and walks off at 100.
		run_t head_run( ) {
			run_t run;
			run.partner( 20, { 300.0f, 0.0f, 0.0f } );
			run.partner( 34, { 0.0f, 0.0f, 0.0f } );
			run.partner( 100, { 0.0f, 0.0f, 0.0f } );
			run.partner( 200, { 400.0f, 0.0f, 0.0f } );
			run.runner( 200, { 0.0f, 0.0f, 72.0f } );
			run.m_runner.m_grounds.push_back( { 40, partner_entity } );
			run.m_runner.m_grounds.push_back( { 60, 0 } );

			return run;
		}

		bool test_touch_body( ) {
			// something left to do in the first run.
			run_t run     = head_run( );
			run_t way_out = run;
			run.m_demo.m_outcomes.push_back( outcome( 150, outcome_kind_t::use, "button", 9 ) );
			run.build( );

			// nothing left to do for either.
			way_out.build( );
			const touch_t* one = run.touched( );

			const bool ok = run.touched( thing_kind_t::body, false, 40, 60 ) && one->m_made > 30 && one->m_made <= 34 &&
			                one->m_end > 100 && one->m_end < 110 && !way_out.touched( );
			if( !ok )
				run.print( "body" );

			return ok;
		}

		// both stand, the runner takes the ball out of the partner's hands.
		bool test_touch_object( ) {
			// the ball the partner held is the runner's touch of it.
			run_t run;
			run.partner( 200, { } );
			run.runner( 200, { 100.0f, 0.0f, 0.0f } );
			run.ball( 30, 100, 101, 100 );
			run.build( );
			const touch_t* one = run.touched( );

			// one it never held.
			run_t found;
			found.partner( 200, { } );
			found.runner( 200, { 100.0f, 0.0f, 0.0f } );
			found.ball( 30, 100, 101, 100 );
			found.m_demo.m_held.clear( );
			found.build( );

			const bool ok = run.touched( thing_kind_t::object, false, 100, 100 ) && one->m_entity == ball_entity &&
			                one->m_made == 30 - outcome_early && !found.touched( );
			if( !ok ) {
				run.print( "object" );
				found.print( "not its" );
			}

			return ok;
		}

		// ---- the tie table ------------------------------------------------------------------------

		// the pair is gone at 106, shot away at 100.
		bool test_tie_keep( ) {
			run_t run = trip_run( 30, 106 );
			run.build( );

			// once through it: kept until it is gone.
			const tie_t* once = run.tie( tie_kind_t::keep );
			const bool   kept = once && run.m_demo.m_ties.size( ) == 1 && once->m_touch.m_first == 49 &&
			                  once->m_block == 99 && once->m_end == 100 && once->m_uses == 1;

			// back through it at 80, and again at 150, when it isn't there: two uses.
			run_t twice = trip_run( 30, 106 );
			twice.m_runner.m_moments.resize( 51 );
			twice.trip( twice.m_runner, { 2010.0f, 0.0f, 0.0f } );
			twice.runner( 80, { 2010.0f, 0.0f, 0.0f } );
			twice.trip( twice.m_runner, { 980.0f, 0.0f, 0.0f } );
			twice.runner( 150, { 980.0f, 0.0f, 0.0f } );
			twice.trip( twice.m_runner, { 2010.0f, 0.0f, 0.0f } );
			twice.runner( 200, { 2010.0f, 0.0f, 0.0f } );
			twice.build( );
			const tie_t* both = twice.tie( tie_kind_t::keep );

			const bool used = both && twice.m_demo.m_ties.size( ) == 1 && both->m_touch.m_first == 49 &&
			                  both->m_block == 99 && both->m_uses == 2;
			if( !( kept && used ) ) {
				run.print( "keep" );
				twice.print( "used twice" );
			}

			return kept && used;
		}

		// the partner in the air from 41 to 140: it can't stand between the trip
		// and the shot, so it stands before its jump.
		bool test_tie_no_ground( ) {
			run_t run;
			run.runner( 0, { 800.0f, 0.0f, 0.0f } );
			run.runner( 49, { 980.0f, 0.0f, 0.0f } );
			run.trip( run.m_runner, { 2020.0f, 0.0f, 0.0f } );
			run.runner( 200, { 2200.0f, 0.0f, 0.0f } );
			run.partner( 40, { 0.0f, 600.0f, 0.0f } );
			run.partner( 90, { 0.0f, 600.0f, 200.0f } );
			run.partner( 140, { 0.0f, 600.0f, 0.0f } );
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.flies( run.m_partner, 41, 140 );
			run.pair( 30, 106 );
			// kept for the run that never stands.
			run_t never = run;

			// off at 61, and the runner back through at 80 and 84: one more tie, for both.
			run_t back = run;
			back.m_runner.m_moments.resize( 51 );

			for( const std::int32_t tick : { 80, 84 } ) {
				back.runner( tick, { tick == 80 ? 2010.0f : 980.0f, 0.0f, 0.0f } );
				back.trip( back.m_runner, { tick == 80 ? 980.0f : 2010.0f, 0.0f, 0.0f } );
			}

			back.runner( 200, { 2010.0f, 0.0f, 0.0f } );
			back.m_partner.m_moments.clear( );
			back.partner( 60, { 0.0f, 600.0f, 0.0f } );
			back.partner( 100, { 0.0f, 600.0f, 200.0f } );
			back.partner( 140, { 0.0f, 600.0f, 0.0f } );
			back.partner( 200, { 0.0f, 600.0f, 0.0f } );
			back.m_partner.m_grounds = { { 0, 0 } };
			back.flies( back.m_partner, 61, 140 );
			back.build( );
			const std::vector< tie_t >& two = back.m_demo.m_ties;
			const bool again = two.size( ) == 2 && two[ 0 ].m_kind == tie_kind_t::keep && two[ 0 ].m_uses == 1 &&
			                   two[ 1 ].m_kind == tie_kind_t::ready && two[ 0 ].m_block == two[ 1 ].m_block &&
			                   two[ 1 ].m_touch.m_first == 80 && two[ 1 ].m_touch.m_last == 84;

			// it stands ready before its jump.
			run.build( );
			const tie_t* ready = run.tie( tie_kind_t::ready );
			const bool   jumps = ready && run.m_demo.m_ties.size( ) == 1 && ready->m_block >= 39 &&
			                   ready->m_block <= 40 && ready->m_end == 100 && ready->m_touch.m_first == 49;

			// in the air from the start: nowhere to stand.
			never.m_partner.m_grounds = { { 0, -1 }, { 140, 0 } };
			never.build( );

			const bool none = never.m_demo.m_ties.empty( ) && never.m_untied.size( ) == 1 &&
			                  never.touched( thing_kind_t::portals, false, 49, 49 );
			if( !( jumps && again && none ) ) {
				run.print( "no ground" );
				back.print( "twice" );
				never.print( "never" );
			}

			return jumps && again && none;
		}

		// the runner takes off after 30 and is caught by a portal shot at 44
		// (up at 50) as it falls to the wall at 69.
		run_t catch_run( ) {
			run_t run;
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.runner( 0, { 700.0f, 0.0f, 0.0f } );
			run.runner( 30, { 850.0f, 0.0f, 0.0f } );
			run.runner( 50, { 920.0f, 0.0f, 100.0f } );
			run.runner( 69, { 980.0f, 0.0f, 20.0f } );
			run.trip( run.m_runner, { 2020.0f, 0.0f, 20.0f } );
			run.runner( 90, { 2200.0f, 0.0f, 0.0f } );
			run.runner( 200, { 2200.0f, 0.0f, 0.0f } );
			run.flies( run.m_runner, 31, 90 );
			run.pair( 50, -1 );

			return run;
		}

		bool test_tie_sync( ) {
			run_t run    = catch_run( );
			run_t before = run;
			run_t flown  = run;
			run.build( );

			// the catch is tied in step with the flight.
			const tie_t* sync = run.tie( tie_kind_t::sync );
			const bool tied = sync && run.m_demo.m_ties.size( ) == 1 && sync->m_takeoff == 30 && sync->m_block == 31 &&
			                  sync->m_end == 69 && sync->m_landing == 90;

			// placed before the runner took off, and never moved: nothing to wait for.
			before.m_demo.m_gates.back( ).m_open = 25;
			before.build( );
			const bool untied = before.m_demo.m_ties.empty( ) && before.m_untied.size( ) == 1;

			// shot by a partner in the air since 20: it stands before its jump.
			flown.flies( flown.m_partner, 20, 60 );
			flown.build( );
			const tie_t* ready = flown.tie( tie_kind_t::ready );

			const bool jumps = ready && flown.m_demo.m_ties.size( ) == 1 && ready->m_block == 19 &&
			                   ready->m_end == 44 && ready->m_touch.m_first == 69;
			if( !( tied && untied && jumps ) ) {
				run.print( "sync" );
				flown.print( "flown" );
				before.print( "made before" );
			}

			return tied && untied && jumps;
		}

		// the partner lets go at 100 (its press at 94), the ball rolls to 130.
		run_t throw_run( std::int32_t taken, std::int32_t takeoff ) {
			run_t run;
			run.partner( 200, { } );
			run.runner( takeoff, { 300.0f, 0.0f, 0.0f } );

			if( takeoff < 200 ) {
				run.runner( takeoff + 20, { 300.0f, 0.0f, 100.0f } );
				run.runner( takeoff + 40, { 300.0f, 0.0f, 0.0f } );
				run.runner( 200, { 300.0f, 0.0f, 0.0f } );
				run.flies( run.m_runner, takeoff + 1, takeoff + 40 );
			}

			run.ball( 30, 100, 130, taken );
			run.build( );

			return run;
		}

		bool test_tie_ready( ) {
			// taken off the ground by a standing runner: ready for the throw.
			const run_t  standing = throw_run( 120, 200 );
			const tie_t* ready    = standing.tie( tie_kind_t::ready );
			const bool   thrown   = ready && standing.m_demo.m_ties.size( ) == 1 && ready->m_end == 94 &&
			                    ready->m_block == 93 && ready->m_touch.m_first == 120;

			// caught in the air, thrown during the jump: in step with it.
			const run_t  flying = throw_run( 110, 85 );
			const tie_t* sync   = flying.tie( tie_kind_t::sync );
			const bool   caught = sync && flying.m_demo.m_ties.size( ) == 1 && sync->m_takeoff == 85 &&
			                    sync->m_block == 86 && sync->m_end == 110;

			// at rest for a while: anyone's.
			const run_t resting = throw_run( 160, 200 );
			const bool  free    = resting.m_demo.m_ties.empty( ) && !resting.touched( );
			if( !( thrown && caught && free ) ) {
				standing.print( "thrown" );
				flying.print( "caught" );
				resting.print( "at rest" );
			}

			return thrown && caught && free;
		}

		// ---- the ties, played -------------------------------------------------------------------

		// the first tie of a run, played against a runner of ours, a server tick a step.
		struct play_t {
			run_t                      m_run;
			std::vector< tie_state_t > m_states;
			float                      m_speed{ 100.0f };
			std::int32_t               m_behind{ };  // ticks the newest command is behind the track

			explicit play_t( const run_t& run ) : m_run( run ) {
				m_run.build( );
				m_states.resize( m_run.m_demo.m_ties.size( ) );
			}

			const tie_t& tie( ) const noexcept {
				return m_run.m_demo.m_ties.front( );
			}

			// the runner's next tick.
			player_state_t next( const vector_t& place, bool grounded, bool touching = false ) {
				player_state_t runner{ };
				runner.m_position = place;
				runner.m_velocity = { m_speed, 0.0f, 0.0f };
				runner.m_grounded = grounded;
				runner.m_known    = true;
				follow_tie( m_run.m_demo, tie( ), runner, touching, m_states.front( ) );

				return runner;
			}

			// and whether the tie then holds a partner at a tick of its track.
			bool holds( std::int32_t track, const vector_t& place, bool grounded, bool touching = false ) {
				const player_state_t runner = next( place, grounded, touching );
				return standing_tie( m_run.m_demo, runner, track, m_behind, m_states ) == 0;
			}

			// the run's own runner, at a tick of the partner's track.
			bool holds( std::int32_t track, std::int32_t runner ) {
				return holds( track, moment_at( m_run.m_demo.m_runner_moments, runner + 1 )->m_position,
				              demos::ground_at( m_run.m_runner, runner + 1 ) >= 0 );
			}
		};

		// far from everything the run's runner did.
		constexpr vector_t elsewhere{ -5000.0f, 0.0f, 0.0f };

		bool test_play_keep_trips( ) {
			run_t run = trip_run( 30, 106 );
			run.m_runner.m_moments.resize( 51 );
			run.trip( run.m_runner, { 2010.0f, 0.0f, 0.0f } );
			run.runner( 80, { 2010.0f, 0.0f, 0.0f } );
			run.trip( run.m_runner, { 980.0f, 0.0f, 0.0f } );
			run.runner( 200, { 980.0f, 0.0f, 0.0f } );
			play_t play( run );

			// one tie for both trips.
			if( play.m_states.size( ) != 1 || play.tie( ).m_block != 99 || play.tie( ).m_uses != 2 )
				return false;

			// only at its tick, until the second trip.
			return !play.holds( 98, elsewhere, true ) && play.holds( 99, elsewhere, true ) &&
			       play.holds( 99, elsewhere, true, true ) && play.holds( 99, elsewhere, true ) &&
			       !play.holds( 100, elsewhere, true ) && ( play.holds( 99, elsewhere, true, true ), true ) &&
			       !play.holds( 99, elsewhere, true );
		}

		// on its bridge or in its funnel from 40 to until; shot away at 100.
		run_t ride_run( std::int32_t until ) {
			run_t run;
			run.runner( 0, { } );
			run.runner( 200, { 0.0f, 0.0f, 172.0f } );
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.pair( 30, 106 );
			run.carried( demos::carrier_kind_t::funnel, 40, until );

			return run;
		}

		// the run's was off again: until ours is.
		bool holds_until_off( ) {
			play_t off( ride_run( 60 ) );

			if( off.tie( ).m_block != 99 || !off.holds( 99, elsewhere, true ) )
				return false;

			for( int tick = 0; tick < 200; ++tick ) {
				if( !off.holds( 99, elsewhere, false, true ) )
					return false;
			}

			return !off.holds( 99, elsewhere, false );
		}

		// the run's was still in it at 99: until ours is as far, however long that
		// takes, or is out.
		bool holds_until_as_far( ) {
			play_t still( ride_run( 150 ) );

			for( int tick = 0; tick < 200; ++tick ) {
				if( !still.holds( 99, { 0.0f, 0.0f, 60.0f }, false, true ) )
					return false;
			}

			for( int height = 60; height < 85; ++height ) {
				if( !still.holds( 99, { 0.0f, 0.0f, static_cast< float >( height ) }, false, true ) )
					return false;
			}

			if( still.holds( 99, { 0.0f, 0.0f, 86.0f }, false, true ) )
				return false;

			// and past it, still in it.
			for( int height = 86; height < 300; ++height ) {
				if( still.holds( 99, { 0.0f, 0.0f, static_cast< float >( height ) }, false, true ) )
					return false;
			}

			// out of it early.
			play_t quick( ride_run( 150 ) );
			return quick.holds( 99, elsewhere, false, true ) && !quick.holds( 99, elsewhere, false );
		}

		// taken out of its hands: theirs, however long they hold it.
		bool holds_until_taken( ) {
			run_t ball;
			ball.partner( 110, { } );
			ball.partner( 200, { 300.0f, 0.0f, 0.0f } );
			ball.runner( 200, { 100.0f, 0.0f, 0.0f } );
			ball.ball( 30, 100, 101, 100 );
			play_t taken( ball );

			const bool theirs = taken.m_states.size( ) == 1 && taken.tie( ).m_kind == tie_kind_t::keep &&
			                    taken.holds( taken.tie( ).m_block, elsewhere, true ) &&
			                    !taken.holds( taken.tie( ).m_block, elsewhere, true, true );
			if( !theirs )
				taken.m_run.print( "taken" );

			return theirs;
		}

		bool test_play_keep_touch( ) {
			return holds_until_off( ) && holds_until_as_far( ) && holds_until_taken( );
		}

		// it holds before the takeoff, then flies tick for tick with them.
		bool flies_with_them( ) {
			play_t late( catch_run( ) );

			// b 31, the runner's flight from 30 to the trip at 69.
			if( late.tie( ).m_kind != tie_kind_t::sync || late.tie( ).m_block != 31 ||
			    late.holds( 30, elsewhere, true ) )
				return false;

			// not on the ground at its takeoff, nor in the air somewhere else.
			for( int tick = 0; tick < 100; ++tick ) {
				if( !late.holds( 31, 28 ) || !late.holds( 31, elsewhere, false ) )
					return false;
			}

			// off the ground: tick for tick with them, from the first or second on.
			std::int32_t track{ 31 }, stood{ };

			for( std::int32_t runner = 32; runner <= 69; ++runner ) {
				if( late.holds( track, runner ) )
					++stood;
				else
					++track;
			}

			return stood <= 1 && track >= 68;
		}

		// with their newest command a tick behind the track, a runner as far as
		// the run's was then is on time, and one another tick behind isn't.
		bool allows_commands_behind( ) {
			play_t level( catch_run( ) );
			level.m_behind = 1;

			for( std::int32_t tick = 31; tick <= 68; ++tick ) {
				if( level.holds( tick, tick - 1 ) )
					return false;
			}

			play_t slow( catch_run( ) );
			slow.m_behind = 1;

			for( std::int32_t runner = 28; runner <= 40; ++runner )
				slow.next( moment_at( slow.m_run.m_demo.m_runner_moments, runner + 1 )->m_position, runner < 30 );

			return slow.holds( 43, 41 ) && !slow.holds( 43, 42 );
		}

		// a partner that is late goes at once; one that is ahead waits for them.
		bool waits_when_ahead( ) {
			play_t behind( catch_run( ) );
			behind.holds( 31, 45 );

			if( behind.holds( 31, 46 ) || behind.holds( 45, 46 ) || !behind.holds( 60, 46 ) )
				return false;

			// a hop on the way counts, off the way doesn't: it stands again.
			return !behind.holds( 47, moment_at( behind.m_run.m_demo.m_runner_moments, 48 )->m_position, true ) &&
			       behind.holds( 48, elsewhere, false );
		}

		// a hop before it that comes by there isn't that flight, wherever it began.
		bool ignores_earlier_hop( ) {
			run_t hops;
			hops.partner( 200, { 0.0f, 600.0f, 0.0f } );
			hops.runner( 0, { 700.0f, 0.0f, 0.0f } );
			hops.runner( 10, { 775.0f, 0.0f, 60.0f } );
			hops.runner( 20, { 850.0f, 0.0f, 0.0f } );
			hops.runner( 30, { 850.0f, 0.0f, 0.0f } );
			hops.runner( 50, { 920.0f, 0.0f, 100.0f } );
			hops.runner( 69, { 980.0f, 0.0f, 20.0f } );
			hops.trip( hops.m_runner, { 2020.0f, 0.0f, 20.0f } );
			hops.runner( 90, { 2200.0f, 0.0f, 0.0f } );
			hops.runner( 200, { 2200.0f, 0.0f, 0.0f } );
			hops.flies( hops.m_runner, 1, 20 );
			hops.flies( hops.m_runner, 31, 90 );
			hops.pair( 50, -1 );
			play_t hop( hops );

			if( hop.tie( ).m_kind != tie_kind_t::sync || hop.tie( ).m_takeoff != 30 )
				return false;

			for( std::int32_t runner = 2; runner < 20; ++runner ) {
				if( !hop.holds( 31, runner ) )
					return false;
			}

			return !hop.holds( 31, { 890.0f, 60.0f, 60.0f }, false );
		}

		// a partner off the ground a tick after their takeoff: the tie is at that tick,
		// and only a runner who is late for their jump holds it there.
		bool holds_only_late_runner( std::int32_t gap ) {
			run_t leaves = catch_run( );
			leaves.flies( leaves.m_partner, 31, 90 );
			play_t punctual( leaves ), tardy( leaves );
			punctual.m_behind = tardy.m_behind = gap;

			if( punctual.m_states.empty( ) || punctual.tie( ).m_kind != tie_kind_t::sync ||
			    punctual.tie( ).m_block != 30 ) {
				punctual.m_run.print( "leaves" );
				return false;
			}

			return !punctual.holds( 30, 30 - gap ) && tardy.holds( 30, 20 - gap );
		}

		// a hop onto a bridge right above their takeoff: landed on it, they aren't back.
		bool knows_they_landed_above( ) {
			run_t up;
			up.partner( 200, { 0.0f, 600.0f, 0.0f } );
			up.runner( 44, { } );
			up.runner( 45, { 5.0f, 0.0f, 30.0f } );
			up.runner( 200, { 5.0f, 0.0f, 30.0f } );
			up.flies( up.m_runner, 31, 45 );
			up.pair( 40, -1 );
			up.carried( demos::carrier_kind_t::bridge, 46, 60 );
			play_t onto( up );

			if( onto.m_states.empty( ) || onto.tie( ).m_kind != tie_kind_t::sync || onto.tie( ).m_end < 44 ) {
				onto.m_run.print( "onto" );
				return false;
			}

			bool stands = true;

			for( std::int32_t runner = 31; runner <= 50; ++runner )
				stands = onto.holds( 44, runner );

			return !stands;
		}

		bool test_play_sync( ) {
			// the flight itself, and how far behind they may be.
			if( !flies_with_them( ) || !allows_commands_behind( ) || !waits_when_ahead( ) || !ignores_earlier_hop( ) )
				return false;

			// they made the touch before it got there.
			play_t early( catch_run( ) );
			early.holds( 20, elsewhere, true, true );

			if( early.holds( 31, elsewhere, true ) )
				return false;

			// a takeoff right before the tie.
			for( const std::int32_t gap : { 0, 1 } ) {
				if( !holds_only_late_runner( gap ) )
					return false;
			}

			return knows_they_landed_above( );
		}

		bool test_play_ready( ) {
			// the runner walks from 0 (their moment of 93) to 400 as the partner throws at 94,
			// with them at 14; taken at 120.
			run_t run;
			run.partner( 200, { } );
			run.runner( 0, { } );
			run.runner( 93, { } );
			run.runner( 120, { 400.0f, 0.0f, 0.0f } );
			run.runner( 200, { 400.0f, 0.0f, 0.0f } );
			run.ball( 30, 100, 130, 120 );
			play_t play( run );

			if( play.tie( ).m_kind != tie_kind_t::ready || play.tie( ).m_block != 93 ||
			    !play.holds( 93, { -115.0f, 0.0f, 0.0f }, true ) || play.holds( 93, { -113.0f, 0.0f, 0.0f }, true ) ||
			    play.holds( 93, { 400.0f, 127.0f, 0.0f }, true ) || !play.holds( 93, { 529.0f, 0.0f, 0.0f }, true ) ||
			    play.holds( 92, elsewhere, true ) )
				return false;

			// they stand where the run's was moving off, are in the air there, or wait for it where it was taken.
			play.m_speed = 0.0f;
			return play.holds( 93, { }, true ) && !play.holds( 93, { }, false ) &&
			       !play.holds( 93, { 400.0f, 0.0f, 0.0f }, true );
		}

		bool test_play_did_without( ) {
			// past the partner's pair at 49, on to 2200.
			play_t play( trip_run( 30, 106 ) );

			// their next touch comes right as they land: past that one they are past both (Bridge Catch).
			play.m_run.m_demo.m_ties.push_back( play.tie( ) );
			play.m_run.m_demo.m_ties.back( ).m_touch.m_first = play.tie( ).m_landing + 1;

			// where the run's went before it too, nowhere, or in the air: not yet.
			return play.holds( 99, { 800.0f, 0.0f, 0.0f }, true ) && play.holds( 99, elsewhere, true ) &&
			       play.holds( 99, { 2100.0f, 0.0f, 0.0f }, false ) &&
			       !play.holds( 99, { 2100.0f, 0.0f, 0.0f }, true ) && !play.holds( 99, elsewhere, true );
		}

		// off the ground it can't stand.
		bool test_play_in_the_air( ) {
			play_t play( catch_run( ) );
			play.m_run.m_demo.m_on_ground[ 35 ] = false;

			return play.holds( 34, elsewhere, true ) && !play.holds( 35, elsewhere, true ) &&
			       play.holds( 36, elsewhere, true );
		}

		// ---- the report over the record pairs -------------------------------------------

		// a stretch this long, in ticks, within loiter_reach is a wait; what the
		// runner did this long before its end ended it.
		constexpr std::int32_t wait_ticks{ 30 };

		// one side of a board run: its partner's demo and both robots' tracks.
		struct side_t {
			replay_demo_t           m_demo;
			demos::robot_track_t    m_runner;
			demos::robot_track_t    m_partner;
			std::vector< untied_t > m_untied;
			bool                    m_read{ };
		};

		// what the whole report counts, by name.
		using counts_t = std::map< std::string, int >;

		// what the runner did in (from, to], by its own demo's outcomes and its track.
		std::string acts( const side_t& side, const replay_demo_t& runner, std::int32_t from, std::int32_t to ) {
			std::vector< std::pair< std::int32_t, std::string > > found;
			const auto in = [ & ]( std::int32_t tick ) { return tick > from && tick <= to; };

			// its presses and shots.
			for( const partner_outcome_t& outcome : runner.m_outcomes ) {
				if( in( outcome.m_tick ) )
					found.push_back( { outcome.m_tick, outcome_kind_name( outcome.m_kind ) } );
			}

			// its takeoffs and landings.
			const std::vector< demos::track_ground_t >& grounds = side.m_runner.m_grounds;
			for( std::size_t index = 1; index < grounds.size( ); ++index ) {
				if( in( grounds[ index ].m_tick ) &&
				    ( grounds[ index ].m_entity < 0 ) != ( grounds[ index - 1 ].m_entity < 0 ) )
					found.push_back(
					    { grounds[ index ].m_tick, grounds[ index ].m_entity < 0 ? "took off" : "landed" } );
			}

			// its trips through portals.
			const std::vector< demos::track_moment_t >& moments = side.m_runner.m_moments;
			for( std::size_t index = 1; index < moments.size( ); ++index ) {
				if( in( moments[ index ].m_tick ) && trip( moments[ index - 1 ].m_tick, moments[ index - 1 ].m_position,
				                                           moments[ index ].m_tick, moments[ index ].m_position ) )
					found.push_back( { moments[ index ].m_tick, "trip" } );
			}

			// all in the order they happened.
			std::stable_sort( found.begin( ), found.end( ),
			                  []( const auto& left, const auto& right ) { return left.first < right.first; } );
			std::string out;

			for( const auto& one : found )
				print( out, "%s%s %d", out.empty( ) ? "" : ", ", one.second.c_str( ), one.first );

			return out.empty( ) ? "nothing" : out;
		}

		// the partner's waits that no tie explains.
		void waits( const side_t& side, const replay_demo_t& runner, std::string& out, counts_t& counts ) {
			const replay_demo_t&                       demo    = side.m_demo;
			const std::vector< demos::demo_moment_t >& moments = demo.m_moments;
			for( std::size_t from = 0; from < moments.size( ); ) {
				// a wait starts on the ground, after the run does.
				if( moments[ from ].m_tick <= demo.m_run_start || !grounded( demo, from ) ) {
					++from;
					continue;
				}

				// as far as it stays near there.
				std::size_t until = from;
				while( until + 1 < moments.size( ) && grounded( demo, until + 1 ) &&
				       apart( moments[ until + 1 ].m_position, moments[ from ].m_position ) <= loiter_reach )
					++until;

				const std::int32_t first = moments[ from ].m_tick, last = moments[ until ].m_tick;
				if( last - first < wait_ticks ) {
					++from;
					continue;
				}

				// a tie that covers it explains it.
				from            = until + 1;
				const bool tied = std::any_of( demo.m_ties.begin( ), demo.m_ties.end( ), [ & ]( const tie_t& tie ) {
					return tie.m_kind == tie_kind_t::sync ? tie.m_block <= last && tie.m_end >= first
					                                      : tie.m_block >= first && tie.m_block <= last;
				} );

				if( tied )
					continue;

				// its own need: a link of its that stands there, or whose thing the
				// runner made in the meantime.
				std::string need;

				for( const link_t& link : demo.m_links ) {
					const bool here = link.m_block >= first && link.m_block <= last,
					           made = link.m_side == link_side_t::wait && link.m_made > first &&
					                  link.m_made <= last + outcome_late;
					if( ( here || made ) && need.empty( ) )
						need = link_kind_name( link.m_kind );
				}

				const std::string did = until + 1 == moments.size( ) ? "the run's end"
				                                                     : acts( side, runner, last - wait_ticks, last );
				++counts[ need.empty( ) ? "wait unexplained" : "wait for its own need, " + need ];
				print( out, "      wait %d..%d, %s: the runner: %s\n", first, last,
				       need.empty( ) ? "unexplained" : ( "its own need (" + need + ")" ).c_str( ), did.c_str( ) );
			}
		}

		void report( const char* name, const side_t& side, const replay_demo_t& runner, std::string& out,
		             counts_t& counts ) {
			const replay_demo_t& demo = side.m_demo;
			print( out, "    %s, partner %s (%s, run start %d)\n", name,
			       demo.m_robot == robot_t::blue ? "blue" : "orange", demo.m_map, demo.m_run_start );

			// each tie.
			for( const tie_t& tie : demo.m_ties ) {
				++counts[ std::string( "tie " ) + tie_kind_name( tie.m_kind ) + " " +
				          thing_kind_name( tie.m_touch.m_kind ) + ( tie.m_touch.m_hit ? " hit" : "" ) ];
				print( out, "      %s %s: b %d end %d", tie_kind_name( tie.m_kind ), describe( tie.m_touch ).c_str( ),
				       tie.m_block, tie.m_end );

				if( tie.m_kind == tie_kind_t::sync )
					print( out, " a_R %d", tie.m_takeoff );
				else if( tie.m_kind == tie_kind_t::keep )
					print( out, " uses %d", tie.m_uses );

				out += '\n';
			}

			// each touch without one.
			for( const untied_t& one : side.m_untied ) {
				++counts[ std::string( "no tie " ) + thing_kind_name( one.m_touch.m_kind ) +
				          ( one.m_touch.m_hit ? " hit" : "" ) + ": " + one.m_why ];
				print( out, "      no tie: %s: %s\n", describe( one.m_touch ).c_str( ), one.m_why );
			}

			waits( side, runner, out, counts );
		}

		// whether the partner is off the ground at a tick it is stood at, and say so.
		bool in_air( const char* name, const replay_demo_t& demo, std::int32_t block, const char* what,
		             std::string& out ) {
			if( block < 0 || demo.m_on_ground[ static_cast< std::size_t >( block ) ] )
				return false;

			print( out, "    %s, partner %s: its %s stands it in the air at %d\n", name,
			       demo.m_robot == robot_t::blue ? "blue" : "orange", what, block );

			return true;
		}

		// a link or tie would stand the partner in the air.
		bool stands_in_air( const char* name, const replay_demo_t& demo, std::string& out ) {
			bool       found{ };
			const auto look = [ & ]( std::int32_t block, const char* what ) {
				found |= in_air( name, demo, block, what, out );
			};

			for( const link_t& link : demo.m_links )
				look( link.m_block, link_kind_name( link.m_kind ) );

			for( const tie_t& tie : demo.m_ties )
				look( tie.m_block, tie_kind_name( tie.m_kind ) );

			return found;
		}

		struct record_pair_t {
			const char* m_name;
			const char* m_blue;
			const char* m_orange;
		};

		// what the record pairs' workers share: each pair's text, counts and verdict.
		struct record_run_t {
			const record_pair_t*        m_pairs;
			std::size_t                 m_pair_count;
			std::vector< std::string >  m_texts;
			std::vector< counts_t >     m_counts;
			std::vector< std::uint8_t > m_good;
			std::atomic_size_t          m_next{ };
		};

		// one worker: takes the next pair until none is left.
		void check_record_pairs( record_run_t& run ) {
			for( std::size_t at = run.m_next++; at < run.m_pair_count; at = run.m_next++ ) {
				const record_pair_t& pair = run.m_pairs[ at ];
				side_t               sides[ 2 ];

				for( std::size_t side = 0; side < 2; ++side ) {
					demos::map_io_t io;
					side_t&         one = sides[ side ];
					one.m_read          = board_links( side == 0 ? pair.m_blue : pair.m_orange,
                                              side == 0 ? pair.m_orange : pair.m_blue, one.m_demo, one.m_runner,
					                          one.m_partner, io );
					build_relations( one.m_demo, &io, one.m_runner, one.m_partner, &one.m_untied );
				}

				// both demos are of one run, so it starts once.
				run.m_good[ at ] = !sides[ 0 ].m_read || !sides[ 1 ].m_read ||
				                   sides[ 0 ].m_demo.m_run_start == sides[ 1 ].m_demo.m_run_start;

				if( !run.m_good[ at ] )
					print( run.m_texts[ at ], "    %s: its two sides start at %d and %d\n", pair.m_name,
					       sides[ 0 ].m_demo.m_run_start, sides[ 1 ].m_demo.m_run_start );

				for( std::size_t side = 0; side < 2; ++side ) {
					if( !sides[ side ].m_read ) {
						print( run.m_texts[ at ], "    %s: a demo or the map is missing\n", pair.m_name );
						continue;
					}

					report( pair.m_name, sides[ side ], sides[ 1 - side ].m_demo, run.m_texts[ at ],
					        run.m_counts[ at ] );
					++run.m_counts[ at ][ "sides read" ];

					if( stands_in_air( pair.m_name, sides[ side ].m_demo, run.m_texts[ at ] ) )
						run.m_good[ at ] = false;

					for( const tie_t& tie : sides[ side ].m_demo.m_ties ) {
						const bool inside = tie.m_touch.m_first <= tie.m_block && tie.m_block < tie.m_end;
						const bool right  = tie.m_kind == tie_kind_t::keep ? inside : tie.m_block <= tie.m_end;
						run.m_good[ at ]  = run.m_good[ at ] && right;
					}
				}
			}
		}

		// every record pair (tests/game/partner_full_runs.ps1), both sides:
		// reports only, but fails when a pair's sides start apart, a tie
		// breaks its rule's own order or something stands the partner in the air.
		bool test_record_pairs( ) {
			static constexpr record_pair_t pairs[]{
			    { "Doors", "184545", "184544" },
			    { "Buttons", "111781", "111780" },
			    { "Lasers", "67590", "67591" },
			    { "Rat Maze", "185505", "185504" },
			    { "Laser Crusher", "156180", "156179" },
			    { "Behind the Scenes", "84064", "84065" },
			    { "Flings", "131849", "131850" },
			    { "Infinifling", "160256", "160257" },
			    { "Team Retrieval", "126674", "126673" },
			    { "Vertical Flings", "95163", "95164" },
			    { "Catapults", "174733", "174734" },
			    { "Multifling", "139389", "139388" },
			    { "Fling Crushers", "124195", "124194" },
			    { "Industrial Fan", "159484", "159483" },
			    { "Cooperative Bridges", "158705", "158704" },
			    { "Bridge Swap", "58948", "58947" },
			    { "Fling Block", "144537", "144538" },
			    { "Catapult Block", "111166", "111165" },
			    { "Bridge Fling", "84830", "84831" },
			    { "Turret Walls", "106471", "106472" },
			    { "Turret Assassin", "111201", "111200" },
			    { "Bridge Testing", "129454", "129453" },
			    { "Cooperative Funnels", "158095", "158096" },
			    { "Funnel Drill", "109592", "109591" },
			    { "Funnel Catch", "143921", "143923" },
			    { "Funnel Laser", "111799", "111800" },
			    { "Cooperative Polarity", "85113", "85112" },
			    { "Funnel Hop", "145642", "145643" },
			    { "Advanced Polarity", "160008", "160009" },
			    { "Funnel Maze", "158499", "158500" },
			    { "Turret Warehouse", "184368", "184367" },
			    { "Repulsion Jumps", "127362", "127363" },
			    { "Double Bounce", "109520", "109519" },
			    { "Bridge Repulsion", "63892", "63893" },
			    { "Wall Repulsion", "85066", "85067" },
			    { "Propulsion Crushers", "144628", "144627" },
			    { "Turret Ninja", "97171", "97172" },
			    { "Propulsion Retrieval", "151101", "151102" },
			    { "Vault Entrance", "175094", "175095" },
			    { "Separation", "144261", "144260" },
			    { "Triple Axis", "96211", "96212" },
			    { "Catapult Catch", "56453", "56452" },
			    { "Bridge Gels", "139238", "139239" },
			    { "Maintenance", "171525", "171526" },
			    { "Bridge Catch", "89245", "89246" },
			    { "Double Lift", "187335", "187336" },
			    { "Gel Maze", "183767", "183768" },
			    { "Crazier Box", "145511", "145512" },
			};

			constexpr std::size_t count = std::size( pairs );

			if( os::environment_variable( "P2SR_TEST_DEMOS" ).empty( ) ||
			    os::environment_variable( "P2SR_TEST_GAME" ).empty( ) ) {
				std::printf( "    record pair relations: skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME)\n" );
				return true;
			}

			record_run_t run{ pairs, count, std::vector< std::string >( count ), std::vector< counts_t >( count ),
			                  std::vector< std::uint8_t >( count ) };

			// eight workers go through the pairs.
			std::vector< std::thread > workers;

			for( int index = 0; index < 8; ++index )
				workers.emplace_back( check_record_pairs, std::ref( run ) );

			for( std::thread& worker : workers )
				worker.join( );

			// each pair's text in order, then the counts of them all.
			counts_t total;

			for( std::size_t at = 0; at < count; ++at ) {
				std::fputs( run.m_texts[ at ].c_str( ), stdout );

				for( const auto& one : run.m_counts[ at ] )
					total[ one.first ] += one.second;
			}

			for( const auto& one : total )
				std::printf( "    %4d %s\n", one.second, one.first.c_str( ) );

			return std::all_of( run.m_good.begin( ), run.m_good.end( ), []( std::uint8_t one ) { return one != 0; } );
		}

		constexpr test_t tests[]{
		    { "partner relations bridge boxes", test_bridge_boxes },
		    { "partner relations hit bridge", test_hit_bridge },
		    { "partner relations hit body", test_hit_body },
		    { "partner relations touch portals", test_touch_portals },
		    { "partner relations touch own portals", test_touch_own_portals },
		    { "partner relations touch bridge", test_touch_bridge },
		    { "partner relations touch funnel", test_touch_funnel },
		    { "partner relations touch gate", test_touch_gate },
		    { "partner relations touch body", test_touch_body },
		    { "partner relations touch object", test_touch_object },
		    { "partner relations tie keep", test_tie_keep },
		    { "partner relations tie no ground", test_tie_no_ground },
		    { "partner relations tie sync", test_tie_sync },
		    { "partner relations tie ready", test_tie_ready },
		    { "partner relations play keep trips", test_play_keep_trips },
		    { "partner relations play keep touch", test_play_keep_touch },
		    { "partner relations play sync", test_play_sync },
		    { "partner relations play ready", test_play_ready },
		    { "partner relations play did without", test_play_did_without },
		    { "partner relations play in the air", test_play_in_the_air },
		    { "partner relations record pairs", test_record_pairs },
		};
	}

	// partner relation tests go here, in this file only.
	test_table_t partner_relations_tests( ) noexcept {
		return make_table( tests );
	}
}
