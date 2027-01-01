#include "console.h"
#include "events.h"
#include "partner_gates_support.h"
#include "recorded_partner/test_drive.h"
#include "tests.h"
#include "text.h"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

// what the full-run tests are told of a recorded partner that does what a player would notice at once
// (TestDrive::watch_partner).
namespace p2sr::tests {
	namespace {
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::test_drive_sources_t;
		using recorded_partner::TestDrive;

		constexpr std::int32_t cube{ 33 };
		constexpr std::int32_t door{ 5 };

		// ---- what the log gets ----------------------------------------------------------

		std::string g_told;

		void keep_told( const char* format, ... ) {
			char    text[ 256 ];
			va_list arguments;
			va_start( arguments, format );
			std::vsnprintf( text, sizeof( text ), format, arguments );
			va_end( arguments );

			if( std::strstr( text, "test_drive: " ) )
				g_told += text;
		}

		bool told( const char* expected, const char* what ) {
			const bool as_expected = g_told == expected;

			if( !as_expected )
				std::printf( "    partner watch: %s: told '%s'\n", what, g_told.c_str( ) );

			g_told.clear( );
			return as_expected;
		}

		// ---- the run, and its game --------------------------------------------------------

		// it stands all the way, but for a crouch from 640 to 660, and goes through a door near its end.
		replay_demo_t watched_run( ) {
			replay_demo_t demo = walking_run( );
			demo.m_robot       = robot_t::blue;
			demo.m_on_ground.assign( 700, true );
			demo.m_runner_states = { { 600, -1.0f, false, true }, { 640, -1.0f, true, true }, { 660, -1.0f, false, true } };

			gate_t way_out        = named( "exit_door", gate_kind_t::door );
			way_out.m_entity      = door;
			way_out.m_prop        = gate_prop_t::sequence;
			way_out.m_values[ 0 ] = 1;
			way_out.m_value_count = 1;
			demo.m_gates          = { way_out };
			demo.m_gate_changes   = { change( 690, door, "exit_door", gate_prop_t::sequence, 1, 1 ) };

			body_item_t past_it{ };
			past_it.m_kind       = body_item_kind_t::gate;
			past_it.m_tick       = 690;
			past_it.m_until      = 695;
			past_it.m_gates[ 0 ] = 0;
			past_it.m_state      = 0;
			demo.m_items         = { past_it };

			return demo;
		}

		std::uint32_t g_deadly_hits{ };

		std::uint32_t deadly_hits( std::int32_t ) {
			return g_deadly_hits;
		}

		// a partner that plays its run, watched by a test drive that drives nobody.
		struct watch_rig_t : hold_rig_t {
			player_state_t m_body{ };  // the partner, as the server has it
			std::int32_t   m_now{ 999 };
			Events         m_events;
			TestDrive      m_drive;

			explicit watch_rig_t( replay_demo_t demo = watched_run( ) ) : hold_rig_t( std::move( demo ) ) {
				door_world( *this, 0 );
				m_entities[ door ].m_name  = "exit_door";
				m_entities[ cube ].m_class = "prop_weighted_cube";
				hold( -1, -1 );
				m_body.m_known    = true;
				m_body.m_grounded = true;

				test_drive_sources_t sources{ };
				sources.m_replay          = idle_sources( static_cast< hold_rig_t* >( this ) );
				sources.m_replay.m_run    = run;
				sources.m_replay.m_entity = entity;
				sources.m_replay.m_field  = read_field;
				sources.m_replay.m_sweep  = sweep;
				sources.m_events          = &m_events;
				sources.m_player          = body_of;
				sources.m_partner         = replay_of_rig;
				sources.m_deadly_hits     = deadly_hits;

				m_drive.install( sources );
				m_replay.start( 1000 );

				console_connect( &keep_told );
				g_told.clear( );
			}

			~watch_rig_t( ) {
				console_connect( nullptr );
			}

			static player_state_t body_of( void* context, std::int32_t ) {
				return static_cast< watch_rig_t& >( of( context ) ).m_body;
			}

			static const Replay& replay_of_rig( void* context ) {
				return of( context ).m_replay;
			}

			// what the partner, the first player, and the one beside it have in their hands.
			void hold( std::int32_t partner, std::int32_t player ) {
				set( 1, "m_hAttachedObject", partner );
				set( 2, "m_hAttachedObject", player );
			}

			// so many server ticks; the run's 600 is played on the first.
			void play( std::int32_t ticks ) {
				game_state_t state{ };
				copy_text( state.m_map, "mp_coop_doors" );

				for( std::int32_t count = 0; count < ticks; ++count ) {
					state.m_tick = ++m_now;
					follow( m_now, m_now );
					m_events.dispatch( frame_event_t{ 1, 0.016f, &state } );
				}
			}

			void crouch( bool crouched ) {
				m_body.m_ducked   = crouched;
				m_body.m_grounded = !crouched;
			}
		};

		// ---- what it does wrong -------------------------------------------------------------

		// crouched in the air for more than three ticks, told once; never where its run crouched.
		bool test_watch_crouch( ) {
			watch_rig_t rig;
			rig.play( 10 );
			rig.crouch( true );
			rig.play( 3 );
			rig.crouch( false );
			rig.play( 1 );
			const bool briefly = told( "", "a brief crouch" );

			rig.crouch( true );
			rig.play( 6 );
			rig.crouch( false );
			const bool long_one = told( "[p2sr] test_drive: FAULT on mp_coop_doors at run tick 617: the partner has been "
			                            "crouched in the air for 4 ticks where its run stood\n",
			                            "a long crouch" );

			rig.play( 20 );
			rig.crouch( true );
			rig.play( 10 );

			return told( "", "its run's crouch" ) && briefly && long_one;
		}

		// it takes what the player holds; what they let go of before is nobody's.
		bool test_watch_theft( ) {
			watch_rig_t rig;
			rig.hold( -1, cube );
			rig.play( 10 );
			rig.hold( cube, -1 );
			rig.play( 5 );
			const bool stolen = told( "[p2sr] test_drive: FAULT on mp_coop_doors at run tick 610: the partner took the "
			                          "player's prop_weighted_cube 33, and its run didn't\n",
			                          "a theft" );

			rig.hold( -1, cube );
			rig.play( 5 );
			rig.hold( -1, -1 );
			rig.play( 1 );
			rig.hold( cube, -1 );
			rig.play( 5 );

			return told( "", "a pickup" ) && stolen;
		}

		// its run took something out of the runner's hands there too. their demo shows it two ticks before the partner's.
		bool test_watch_handover( ) {
			demos::taken_t theirs{ };
			theirs.m_entity  = 40;
			theirs.m_tick    = 600;
			theirs.m_dropped = 610;

			partner_held_t held{ };
			held.m_entity = 40;
			held.m_from   = 612;
			held.m_to     = 680;

			replay_demo_t demo = watched_run( );
			demo.m_taken       = { theirs };
			demo.m_held        = { held };

			watch_rig_t rig( demo );
			rig.hold( -1, cube );
			rig.play( 5 );
			rig.hold( cube, -1 );
			rig.play( 3 );

			return told( "", "a handover" );
		}

		// hits in a row are told once, and one where its run died too isn't.
		bool test_watch_hits( ) {
			replay_demo_t demo = watched_run( );
			demo.m_deaths      = { 640 };

			for( demos::demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick >= 660 )
					moment.m_position.m_x -= 660.0f;
			}

			g_deadly_hits = 7;
			watch_rig_t rig( demo );
			rig.play( 10 );
			const bool before = told( "", "hits of a game before" );

			for( std::int32_t hit = 0; hit < 3; ++hit ) {
				++g_deadly_hits;
				rig.play( 1 );
			}

			const bool hits = told( "[p2sr] test_drive: FAULT on mp_coop_doors at run tick 610: a hit that would kill "
			                        "reached the partner\n",
			                        "hits" );

			rig.play( 23 );
			++g_deadly_hits;
			rig.play( 1 );

			return told( "", "its run's death" ) && before && hits;
		}

		// its full width in a door is only noted, after more than three ticks.
		bool test_watch_door( ) {
			watch_rig_t rig;
			rig.play( 10 );
			rig.m_under = door;
			rig.play( 3 );
			const bool briefly = told( "", "a door for a moment" );
			rig.play( 3 );

			return told( "[p2sr] test_drive: NOTE on mp_coop_doors at run tick 613: the partner's full width has been in "
			             "exit_door for 4 ticks\n",
			             "a door" ) &&
			       briefly;
		}

		constexpr test_t tests[]{
		    { "partner watch crouch", test_watch_crouch },
		    { "partner watch theft", test_watch_theft },
		    { "partner watch handover", test_watch_handover },
		    { "partner watch hits", test_watch_hits },
		    { "partner watch door", test_watch_door },
		};
	}

	const add_tests_t add{ tests };
}
