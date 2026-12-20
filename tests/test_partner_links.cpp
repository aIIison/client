#include "demos/demo_entities.h"
#include "files.h"
#include "user_data.h"
#include "recorded_partner/replay.h"
#include "meetings/meetings.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>

namespace p2sr::tests {
	namespace {
		struct scan_t {
			demos::DemoEntities                    ents;
			std::int32_t                           ground[ 3 ]{ -1, -1, -1 };
			std::int32_t                           tick{ };
			std::map< std::string, std::int64_t > last;
		};
		void on_prop( void* c, std::int32_t e, const demos::send_prop_t& p, const demos::prop_value_t& v ) {
			auto&       x  = *static_cast< scan_t* >( c );
			const char* cn = x.ents.entity_class( e );
			if( !cn )
				return;
			if( ( e == 1 || e == 2 ) && p.m_name == "m_hGroundEntity" ) {
				const std::int32_t g = static_cast< std::uint64_t >( v.m_integer ) == demos::no_handle ? -1 : static_cast< std::int32_t >( v.m_integer & demos::handle_index_mask );
				if( g != x.ground[ e ] ) {
					if( g == 1 || g == 2 || x.ground[ e ] == 1 || x.ground[ e ] == 2 )
						std::printf( "  ground %d: player %d stands on %d (was %d)%s\n", x.tick, e, g, x.ground[ e ], x.ents.from_baseline( ) ? " baseline" : "" );
					x.ground[ e ] = g;
				}
			}
			if( std::strcmp( cn, "CPropFloorButton" ) == 0 && ( p.m_name == "m_nSequence" || p.m_name == "m_iName" ) )
				std::printf( "  %d floor %d %s %lld %s%s\n", x.tick, e, p.m_name.c_str( ), static_cast< long long >( v.m_integer ), p.m_name == "m_iName" ? v.m_text : "", x.ents.from_baseline( ) ? " baseline" : "" );
			if( p.m_name == "m_bNever" ) {
				const std::string key = std::string( cn ) + "#" + std::to_string( e ) + p.m_name;
				auto              at  = x.last.find( key );
				if( at == x.last.end( ) || at->second != v.m_integer )
					std::printf( "  %d %s %d %s = %lld\n", x.tick, cn, e, p.m_name.c_str( ), static_cast< long long >( v.m_integer ) );
				x.last[ key ] = v.m_integer;
			}
		}
		void on_packet( void* c, std::int32_t tick ) {
			static_cast< scan_t* >( c )->tick = tick;
		}
		bool test_scan( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			const std::string ids    = os::environment_variable( "P2SR_SCAN" );
			if( ids.empty( ) )
				return true;
			std::size_t from = 0;
			while( from < ids.size( ) ) {
				std::size_t       to = ids.find( ',', from );
				const std::string id = ids.substr( from, to == std::string::npos ? std::string::npos : to - from );
				from                 = to == std::string::npos ? ids.size( ) : to + 1;
				std::string bytes;
				if( !read_file( folder + "/board_" + id + ".dem", bytes, 64u << 20 ) )
					continue;
				std::printf( "SCAN %s\n", id.c_str( ) );
				auto x = std::make_unique< scan_t >( );
				x->ents.follow( demos::every_entity, &on_prop, x.get( ) );
				demos::walk_entity_packets( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), x->ents, &on_packet, x.get( ) );
			}
			return true;
		}
		using namespace recorded_partner;
		const std::uint8_t* bytes_of( const std::string& text ) noexcept {
			return reinterpret_cast< const std::uint8_t* >( text.data( ) );
		}
		// a board pair read as Replay::load reads it, with its track and links built.
		bool board_links( const char* id, const char* other, replay_demo_t& demo ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			const std::string game   = os::environment_variable( "P2SR_TEST_GAME" );
			std::string       bytes, other_bytes;
			if( folder.empty( ) || game.empty( ) || !read_file( folder + "/board_" + id + ".dem", bytes, 64u << 20 ) )
				return false;
			// without the runner's demo, the runner as the partner's saw it.
			if( !other[ 0 ] || !read_file( folder + "/board_" + other + ".dem", other_bytes, 64u << 20 ) )
				other_bytes = bytes;
			const robot_t robot = demos::recorded_robot( bytes_of( bytes ), bytes.size( ) );
			if( !read_replay( bytes_of( bytes ), bytes.size( ), robot == robot_t::orange ? 1 : 0, 0, demo ) )
				return false;
			demos::robot_track_t runner, partner;
			demos::read_robot_track( bytes_of( other_bytes ), other_bytes.size( ), robot == robot_t::blue ? robot_t::orange : robot_t::blue, runner );
			demos::read_robot_track( bytes_of( bytes ), bytes.size( ), robot, partner );
			for( const demos::press_change_t& p : runner.m_presses )
				std::printf( "      RUNNER PRESS %d %s %s ent %d\n", p.m_tick, p.m_down ? "down" : "up", p.m_name, p.m_entity );
			share_timer( bytes_of( other_bytes ), other_bytes.size( ), demo );
			share_gates( bytes_of( other_bytes ), other_bytes.size( ), demo );
			share_outcomes( bytes_of( other_bytes ), other_bytes.size( ), demo );
			meetings::meetings_t meetings;
			demos::map_io_t      io;
			std::string          error;
			const bool has_meetings = meetings::read_meetings( fixture_path( "../src/features/meetings/base" ), demo.m_map, meetings, error );
			const bool has_io       = demos::read_map_io( demos::map_file( game, demo.m_map ), io );
			for( const std::string& wanted : { std::string( "counter_startdoor" ), std::string( "transition_exit_doorway_1" ), std::string( "button_fling_2" ), std::string( "button_timer_1" ) } )
				for( const demos::map_io_entity_t& e : io.m_entities )
					for( std::size_t at = 0; at < e.m_output_count; ++at ) {
						const demos::map_io_output_t& o = io.m_outputs[ e.m_first_output + at ];
						if( targets( o.m_target, wanted ) || equal_without_case( e.m_target_name, wanted.c_str( ) ) )
							std::printf( "      IO %s (%s) %s -> %s.%s(%s)\n", e.m_target_name.c_str( ), e.m_class_name.c_str( ), o.m_output.c_str( ), o.m_target.c_str( ), o.m_input.c_str( ), o.m_parameter.c_str( ) );
					}
			build_track( demo, has_meetings ? &meetings : nullptr, has_io ? &io : nullptr, &runner );
			build_links( demo, has_meetings ? &meetings : nullptr, has_io ? &io : nullptr, &runner, &partner );
			return true;
		}
		void print_links( const char* what, const replay_demo_t& demo ) {
			std::printf( "    %s (%s, run start %d):\n", what, demo.m_map, demo.m_run_start );
			for( const link_t& link : demo.m_links ) {
				std::printf( "      %s %s p %d c/k %d e %d b %d loiter %d lag %d", link_kind_name( link.m_kind ), link_side_name( link.m_side ), link.m_made, link.m_used, link.m_end,
				             link.m_block, link.m_loiter, link.m_lag );
				if( link.m_kind == link_kind_t::portal )
					std::printf( " %s (%d) -> %s (%d)", link.m_gates[ 0 ].m_name, link.m_gates[ 0 ].m_open, link.m_gates[ 1 ].m_name, link.m_gates[ 1 ].m_open );
				else if( link.m_kind == link_kind_t::gate )
					std::printf( " %s %s", demos::gate_kind_name( link.m_gates[ 0 ].m_kind ), link.m_gates[ 0 ].m_name );
				else if( link.m_kind == link_kind_t::join )
					std::printf( " %s", demo.m_meetings[ static_cast< std::size_t >( link.m_meeting ) ].m_name );
				else if( link.m_kind == link_kind_t::press )
					std::printf( " %s", link.m_target );
				std::printf( "\n" );
			}
		}
		bool test_dump( ) {
			const std::string pairs = os::environment_variable( "P2SR_PAIRS" );
			for( std::size_t from = 0; from < pairs.size( ); ) {
				std::size_t       to  = pairs.find( ',', from );
				const std::string one = pairs.substr( from, to == std::string::npos ? std::string::npos : to - from );
				from                  = to == std::string::npos ? pairs.size( ) : to + 1;
				const std::size_t colon = one.find( ':' );
				replay_demo_t     demo;
				if( board_links( one.substr( 0, colon ).c_str( ), one.substr( colon + 1 ).c_str( ), demo ) ) {
					print_links( one.c_str( ), demo );
					for( const partner_outcome_t& o : demo.m_outcomes )
						std::printf( "      OUT %d %s %s ent %d\n", o.m_tick, outcome_kind_name( o.m_kind ), o.m_name, o.m_entity );
					for( const demos::gate_t& g : demo.m_gates )
						std::printf( "      GATE %s %s open %d close %d ent %d prop %d values %d\n", demos::gate_kind_name( g.m_kind ), g.m_name, g.m_open, g.m_close, g.m_entity, (int)g.m_prop, g.m_value_count );
				}
			}
			return true;
		}
		constexpr test_t tests[]{
		    { "partner links dump", test_dump },
		    { "partner links scan", test_scan },
		};
	}
	test_table_t partner_links_tests( ) noexcept {
		return make_table( tests );
	}
}
