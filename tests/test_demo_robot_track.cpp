#include "demo_files/demo_robot_track.h"
#include "files.h"
#include "test_demo_files.h"
#include "tests.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

// both robots' paths from one coop demo (docs/re/demo_playback.md,
// "Both robots from one demo").
namespace p2sr::tests {
	namespace {
		using demos::robot_track_t;
		using demos::track_moment_t;
		using demos::track_source_t;

		const std::uint8_t* data( const std::vector< std::uint8_t >& bytes ) noexcept {
			return bytes.data( );
		}

		bool near( const vector_t& one, const vector_t& other, float within = 0.01f ) noexcept {
			return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y, one.m_z - other.m_z ) <= within;
		}

		vector_t along( float x ) noexcept {
			return { x, 0.0f, 0.0f };
		}

		std::vector< std::uint8_t > demos_test_bytes( ) {
			return demo_bytes( "mp_coop_doors", 10 );
		}

		// a host's demo: blue's view walks along x, its commands a tick ahead of each packet; orange (entity 2)
		// walks along y in the entity updates, leaves the view on server tick 104 and comes back on 107.
		std::vector< std::uint8_t > host_demo( ) {
			std::vector< std::uint8_t > bytes = demos_test_bytes( );
			add_robot_start( bytes, 0 );

			for( std::int32_t tick = 0; tick < 10; ++tick ) {
				const auto server = static_cast< std::uint32_t >( 100 + tick );
				add_tick_command( bytes, tick, 100 + tick - 1 );
				std::vector< robot_entity_t > players;
				const vector_t                orange{ 0.0f, static_cast< float >( tick ) * 5.0f, 0.0f };

				if( tick == 0 )
					players.push_back( { 1, true, false, along( 0.0f ), 0.0f, 90.0f, 1 } );

				if( tick == 0 || tick == 7 )
					players.push_back( { 2, true, false, orange, 10.0f, 180.0f, 1 | 2 } );
				else if( tick == 4 )
					players.push_back( { 2, false, true, { }, 0.0f, 0.0f, 0 } );
				else if( tick < 4 || tick > 7 )
					players.push_back( { 2, false, false, orange, 10.0f, 180.0f, 1 | 2 } );

				add_robot_packet( bytes, tick, server, along( static_cast< float >( tick ) * 10.0f ), { }, players );
			}

			add_frame( bytes, 7, 10 );
			return bytes;
		}

		// the recording player's own robot comes from its view, on the tick
		// after its last command; the other from its entity updates, with
		// the ticks it was out of view a gap.
		bool test_robot_track_online( ) {
			const std::vector< std::uint8_t > bytes     = host_demo( );
			const demos::recording_t          recording = demos::recording_robot( data( bytes ), bytes.size( ) );
			robot_track_t                     blue, orange;
			const bool                        read_blue   = demos::read_robot_track( data( bytes ), bytes.size( ), robot_t::blue, blue );
			const bool                        read_orange = demos::read_robot_track( data( bytes ), bytes.size( ), robot_t::orange, orange );

			// both are read, and the demo says it's blue's.
			bool good = recording.m_robot == robot_t::blue && !recording.m_split_screen && read_blue && read_orange;

			// blue has every tick, from its own view.
			good = good && blue.m_source == track_source_t::own && blue.m_moments.size( ) == 10 &&
			       blue.m_commands.size( ) == 10 && blue.m_gaps.empty( );
			for( std::size_t at = 0; good && at < blue.m_moments.size( ); ++at ) {
				const track_moment_t& moment = blue.m_moments[ at ];
				good                         = moment.m_tick == 100 + static_cast< std::int32_t >( at ) &&
				       near( moment.m_position, along( static_cast< float >( at ) * 10.0f ) );
			}

			// orange has seven ticks, with one gap while it was out of view.
			good = good && orange.m_source == track_source_t::entities && orange.m_commands.empty( ) &&
			       orange.m_moments.size( ) == 7;
			good = good && orange.m_gaps.size( ) == 1 && orange.m_gaps[ 0 ].m_from == 103 &&
			       orange.m_gaps[ 0 ].m_to == 107;

			// each of orange's ticks is where its entity was.
			for( const track_moment_t& moment : orange.m_moments ) {
				const float y = static_cast< float >( moment.m_tick - 100 ) * 5.0f;
				good          = good && near( moment.m_position, { 0.0f, y, 0.0f } ) && moment.m_ducked &&
				       near( moment.m_angles, { 10.0f, 180.0f, 0.0f } );
				good = good && ( moment.m_tick < 104 || moment.m_tick >= 107 );
			}

			if( !good )
				std::printf( "    robot track online: blue %d %zu moments, orange %d %zu moments %zu gaps\n", read_blue,
				             blue.m_moments.size( ), read_orange, orange.m_moments.size( ), orange.m_gaps.size( ) );

			return good;
		}

		// a Solo Co-op demo: both slots' commands and views are in it, so
		// both robots come from their own views, and neither has gaps.
		bool test_robot_track_split_screen( ) {
			// five ticks with a command and a view for each slot.
			std::vector< std::uint8_t > bytes = demos_test_bytes( );
			add_robot_start( bytes, 0 );

			for( std::int32_t tick = 0; tick < 5; ++tick ) {
				add_slot_command( bytes, tick, 0, 200 + tick - 1 );
				add_slot_command( bytes, tick, 1, 200 + tick - 1 );
				const std::vector< robot_entity_t > players{
				    { 1, tick == 0, false, along( static_cast< float >( tick ) ), 0.0f, 0.0f, 1 },
				    { 2, tick == 0, false, { 0.0f, 0.0f, static_cast< float >( tick ) }, 0.0f, 0.0f, 1 | 2 } };
				add_robot_packet( bytes, tick, static_cast< std::uint32_t >( 200 + tick ),
				                  along( static_cast< float >( tick ) ),
				                  { 0.0f, static_cast< float >( tick ) * 3.0f, 0.0f }, players );
			}

			add_frame( bytes, 7, 5 );

			// read the recording and orange's track.
			const demos::recording_t recording = demos::recording_robot( data( bytes ), bytes.size( ) );
			robot_track_t            orange;
			const bool               read = demos::read_robot_track( data( bytes ), bytes.size( ), robot_t::orange, orange );
			bool                     good = recording.m_robot == robot_t::blue && recording.m_split_screen && read &&
			            orange.m_source == track_source_t::split_screen;

			// every tick of orange's, from its own view.
			good = good && orange.m_moments.size( ) == 5 && orange.m_commands.size( ) == 5 && orange.m_gaps.empty( );
			for( std::size_t at = 0; good && at < orange.m_moments.size( ); ++at ) {
				const track_moment_t& moment = orange.m_moments[ at ];
				good                         = moment.m_tick == 200 + static_cast< std::int32_t >( at ) &&
				       near( moment.m_position, { 0.0f, static_cast< float >( at ) * 3.0f, 0.0f } ) && moment.m_ducked;
			}

			if( !good )
				std::printf( "    robot track split screen: split %d read %d, %zu moments, %zu commands\n",
				             recording.m_split_screen, read, orange.m_moments.size( ), orange.m_commands.size( ) );

			return good;
		}

		// a single player demo has no robots.
		bool test_robot_track_single_player( ) {
			// read a single player demo as blue's.
			const std::string text  = walking_demo( "sp_a1_intro1" );
			const auto*       bytes = reinterpret_cast< const std::uint8_t* >( text.data( ) );
			robot_track_t     track;
			const bool        read = demos::read_robot_track( bytes, text.size( ), robot_t::blue, track );

			// nothing is read.
			const bool good = !read && demos::recording_robot( bytes, text.size( ) ).m_robot == robot_t::none &&
			                  track.m_moments.empty( );
			if( !good )
				std::printf( "    robot track single player: read %d\n", read );

			return good;
		}

		// how many ticks both demos have, and how far apart they are on them.
		struct apart_t {
			std::size_t m_compared{ };
			std::size_t m_off{ };
			float       m_worst{ };
		};

		bool moment_after( std::int32_t wanted, const track_moment_t& moment ) noexcept {
			return wanted < moment.m_tick;
		}

		apart_t compare_tracks( const robot_track_t& seen, const robot_track_t& own ) {
			apart_t apart;

			for( const track_moment_t& moment : seen.m_moments ) {
				const auto after = std::upper_bound( own.m_moments.begin( ), own.m_moments.end( ), moment.m_tick,
				                                     moment_after );

				// only ticks both demos have count.
				if( after == own.m_moments.begin( ) || after == own.m_moments.end( ) ||
				    std::prev( after )->m_tick != moment.m_tick )
					continue;

				const vector_t& at       = std::prev( after )->m_position;
				const float     distance = std::hypot( at.m_x - moment.m_position.m_x, at.m_y - moment.m_position.m_y,
				                                       at.m_z - moment.m_position.m_z );
				apart.m_worst            = std::max( apart.m_worst, distance );
				apart.m_off += distance > 16.0f ? 1u : 0u;
				++apart.m_compared;
			}

			return apart;
		}

		// one board run's two demos, by board id.
		struct demo_pair_t {
			const char* m_map;
			const char* m_one;
			const char* m_other;
		};

		// does the guest's path in the host's demo match the guest's own demo?
		bool guest_track_matches( const std::string& folder, const demo_pair_t& pair ) {
			std::string one, other;

			// both demos have to be there.
			if( !read_file( folder + "/board_" + pair.m_one + ".dem", one, 64u << 20 ) ||
			    !read_file( folder + "/board_" + pair.m_other + ".dem", other, 64u << 20 ) ) {
				std::printf( "    robot track board runs: %s missing\n", pair.m_map );
				return false;
			}

			// which of the two is the host's?
			const auto* one_bytes   = reinterpret_cast< const std::uint8_t* >( one.data( ) );
			const auto* other_bytes = reinterpret_cast< const std::uint8_t* >( other.data( ) );
			const bool  one_hosts   = demos::recording_robot( one_bytes, one.size( ) ).m_robot == robot_t::blue;
			const auto* host        = one_hosts ? one_bytes : other_bytes;
			const auto* guest       = one_hosts ? other_bytes : one_bytes;
			const auto  host_size   = one_hosts ? one.size( ) : other.size( );
			const auto  guest_size  = one_hosts ? other.size( ) : one.size( );

			// orange as the host saw it, and as it saw itself.
			robot_track_t seen, own;
			const bool    read = demos::read_robot_track( host, host_size, robot_t::orange, seen ) &&
			                  demos::read_robot_track( guest, guest_size, robot_t::orange, own );
			const apart_t apart = compare_tracks( seen, own );

			std::printf( "    robot track board runs: %s %zu ticks compared, worst %.2f units, %zu over 16, %zu "
			             "gaps, %zu portals, %zu presses\n",
			             pair.m_map, apart.m_compared, static_cast< double >( apart.m_worst ), apart.m_off,
			             seen.m_gaps.size( ), seen.m_portals.size( ), seen.m_presses.size( ) );

			// the guest's own demo has its client's predicted view, which can be off the server's for a few
			// ticks after a fast move or a portal; the rest is the same to the unit.
			return read && seen.m_source == track_source_t::entities && own.m_source == track_source_t::own &&
			       apart.m_compared >= 100 && apart.m_off * 10 <= apart.m_compared;
		}

		// board runs with both players' demos (P2SR_TEST_DEMOS, as
		// board_<id>.dem): the guest's path read from the host's demo
		// matches the guest's own demo within 16 units outside the gaps.
		bool test_robot_track_board_runs( ) {
			// the runs' demos, by board id.
			const std::string     folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			constexpr demo_pair_t pairs[]{ { "Doors", "261284", "261285" },
			                               { "Buttons", "252961", "252962" },
			                               { "Lasers", "228155", "228156" },
			                               { "Flings", "310304", "310305" } };
			std::string           probe;

			if( folder.empty( ) || !read_file( folder + "/board_261284.dem", probe, 64u << 20 ) ) {
				std::printf( "    robot track board runs: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			// each pair's host demo against the guest's own.
			bool all = true;

			for( const demo_pair_t& pair : pairs ) {
				if( !guest_track_matches( folder, pair ) )
					all = false;
			}

			return all;
		}

		// Bridge Repulsion's blue (P2SR_TEST_DEMOS) dies on purpose, once.
		bool test_robot_track_deaths( ) {
			// the run's demo, when it's there.
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       bytes;

			if( folder.empty( ) || !read_file( folder + "/board_63892.dem", bytes, 64u << 20 ) ) {
				std::printf( "    robot track deaths: skipped (P2SR_TEST_DEMOS has no board_63892.dem)\n" );
				return true;
			}

			// read both robots.
			const auto*   data_bytes = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			robot_track_t blue, orange;
			const bool    read = demos::read_robot_track( data_bytes, bytes.size( ), robot_t::blue, blue ) &&
			                  demos::read_robot_track( data_bytes, bytes.size( ), robot_t::orange, orange );

			// blue dies on tick 681 and orange never.
			const bool good = read && blue.m_deaths == std::vector< std::int32_t >{ 681 } && orange.m_deaths.empty( );
			if( !good )
				std::printf( "    robot track deaths: read %d, blue %zu (first %d), orange %zu\n", read,
				             blue.m_deaths.size( ), blue.m_deaths.empty( ) ? -1 : blue.m_deaths[ 0 ],
				             orange.m_deaths.size( ) );

			return good;
		}

		// a Solo Co-op demo recorded in a hidden run (P2SR_TEST_DEMOS, as
		// solo_coop.dem): both robots read from their own views, with their
		// commands; their last places are printed for the run's getpos_exact.
		bool test_robot_track_solo_coop( ) {
			// the recorded demo, when it's there.
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       bytes;

			if( folder.empty( ) || !read_file( folder + "/solo_coop.dem", bytes, 64u << 20 ) ) {
				std::printf( "    robot track solo coop: skipped (P2SR_TEST_DEMOS has no solo_coop.dem)\n" );
				return true;
			}

			// read the recording and both robots.
			const auto*              data_bytes = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			const demos::recording_t recording  = demos::recording_robot( data_bytes, bytes.size( ) );
			robot_track_t            blue, orange;
			const bool               read_blue   = demos::read_robot_track( data_bytes, bytes.size( ), robot_t::blue, blue );
			const bool               read_orange = demos::read_robot_track( data_bytes, bytes.size( ), robot_t::orange, orange );
			const bool               read        = read_blue && read_orange;
			std::printf( "    robot track solo coop: read %d %d, split %d, sources %d %d\n", read_blue, read_orange,
			             recording.m_split_screen, static_cast< int >( blue.m_source ),
			             static_cast< int >( orange.m_source ) );
			// both slots' own tracks, with moments and commands.
			bool good = read && recording.m_split_screen && blue.m_source == track_source_t::own &&
			            orange.m_source == track_source_t::split_screen;
			good = good && !blue.m_moments.empty( ) && !orange.m_moments.empty( ) && !blue.m_commands.empty( ) &&
			       !orange.m_commands.empty( );

			// print where each ended.
			for( const robot_track_t* track : { &blue, &orange } ) {
				if( track->m_moments.empty( ) )
					continue;

				const track_moment_t& last = track->m_moments.back( );
				std::printf(
				    "    robot track solo coop: %s %zu moments, %zu commands, last on tick %d at %.3f %.3f %.3f\n",
				    robot_name( track->m_robot ), track->m_moments.size( ), track->m_commands.size( ), last.m_tick,
				    static_cast< double >( last.m_position.m_x ), static_cast< double >( last.m_position.m_y ),
				    static_cast< double >( last.m_position.m_z ) );
			}

			return good;
		}

		// a guest's ground from the host's demo, but its own while the host
		// didn't see it (12 to 20) and after the host's last tick (30).
		bool test_take_grounds( ) {
			// the guest's own grounds, and what the host saw with a gap.
			robot_track_t own, host;
			own.m_grounds  = { { 1, 0 }, { 7, 5 }, { 13, -1 }, { 16, 6 }, { 25, 0 }, { 34, 7 } };
			host.m_grounds = { { 1, 0 }, { 6, 5 }, { 10, -1 }, { 24, 0 } };
			host.m_moments = { { 1, { }, { }, false }, { 30, { }, { }, false } };
			host.m_gaps    = { { 12, 20 } };
			demos::take_grounds( own, host );

			// the ground on each tick: the host's, or its own where the host didn't see it.
			for( const auto& [ tick, ground ] : { std::pair{ 0, -1 },
			                                      { 5, 0 },
			                                      { 6, 5 },
			                                      { 9, 5 },
			                                      { 10, -1 },
			                                      { 13, -1 },
			                                      { 15, -1 },
			                                      { 16, 6 },
			                                      { 19, 6 },
			                                      { 20, -1 },
			                                      { 24, 0 },
			                                      { 33, 0 },
			                                      { 34, 7 } } ) {
				if( demos::ground_at( own, tick ) != ground )
					return false;
			}

			// with nothing from a host, its own grounds stay.
			robot_track_t alone;
			alone.m_grounds = { { 3, 4 } };
			demos::take_grounds( alone, { } );

			return demos::ground_at( alone, 3 ) == 4;
		}

		const test_t tests[]{
		    { "robot track take grounds", test_take_grounds },
		    { "robot track online", test_robot_track_online },
		    { "robot track split screen", test_robot_track_split_screen },
		    { "robot track single player", test_robot_track_single_player },
		    { "robot track board runs", test_robot_track_board_runs },
		    { "robot track deaths", test_robot_track_deaths },
		    { "robot track solo coop", test_robot_track_solo_coop },
		};
	}

	// robot track tests go here, in this file only.
	test_table_t demo_robot_track_tests( ) noexcept {
		return make_table( tests );
	}
}
