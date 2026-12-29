#include "partner_gates_support.h"
#include "recorded_partner/outcomes.h"
#include "recorded_partner/partner_relations.h"
#include "recorded_partner/recovery.h"
#include "recorded_partner/way_back.h"
#include "test_partner_run.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

// a partner that fell gets up and tries again (docs/recorded_partner.md, "Recoveries").
namespace p2sr::tests {
	namespace {
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::clock_save_t;
		using recorded_partner::fade_ticks;
		using recorded_partner::fall_most;
		using recorded_partner::follow_t;
		using recorded_partner::goal_reach;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::rest_ticks;
		using recorded_partner::room_ticks;
		using recorded_partner::settle_ticks;
		using recorded_partner::unseen_ticks;
		using recorded_partner::way_phase_t;

		using ticks_t = std::vector< std::int32_t >;

		constexpr std::int32_t bridge{ 12 };

		// our server's ticks: it is released, and lies still from the next one on.
		constexpr std::int32_t released_on{ 1060 };
		constexpr std::int32_t sets_off_on{ released_on + settle_ticks };
		constexpr std::int32_t plays_on{ sets_off_on + 2 * fade_ticks + unseen_ticks };

		// ---- the run and its game -----------------------------------------------

		// blue walks, jumps at 650 and lands at 680.
		replay_demo_t jump_run( ) {
			replay_demo_t demo = walking_run( );
			demo.m_robot       = robot_t::blue;
			demo.m_on_ground.assign( 700, true );
			std::fill( demo.m_on_ground.begin( ) + 651, demo.m_on_ground.begin( ) + 680, false );
			demo.m_flights.push_back( { 650, 680, 0, 0 } );

			return demo;
		}

		// it may recover, in a game with both pairs of portals up. a light bridge comes into its way in the air, and it
		// falls to where nothing of its run is.
		struct fall_rig_t : hold_rig_t {
			bool   m_blocks{ true };
			double m_blocks_from{ 659.0 };  // for three ticks of its track
			bool   m_ended{ };
			bool   m_failed{ };

			explicit fall_rig_t( replay_demo_t demo = jump_run( ), bool fades = true )
			    : hold_rig_t( std::move( demo ), true, fades ) {
				portal_world( *this, { 0.0f, 2000.0f, 0.0f }, { 1000.0f, 2000.0f, 0.0f }, true );
				m_entities[ bridge ].m_class = "projected_wall_entity";
				m_loose.m_position           = { 60.0f, 0.0f, -900.0f };
				m_loose.m_grounded           = true;
				set( 1, "m_hAttachedObject", -1 );
				set( 2, "m_hAttachedObject", -1 );
				m_replay.set_recovers( true );
				m_replay.start( 1000 );
			}

			way_phase_t phase( ) const {
				return m_replay.way_back( ).m_phase;
			}

			bool fell( ) const {
				return m_replay.fell( ) != body_reason_t::none;
			}

			// a server tick with the player where the game has it: where it fell, or where it was last put.
			void tick( std::int32_t server_tick ) {
				player_state_t player{ };
				player.m_position = m_moved_to;
				player.m_grounded = m_grounded;

				if( fell( ) && phase( ) == way_phase_t::none )
					player = m_loose;

				player.m_known = true;

				const double beyond = m_replay.track( ) - m_blocks_from;
				m_in_way            = m_blocks && beyond >= 0.0 && beyond <= 2.0 ? bridge : -1;
				m_replay.set_watched( m_runner );

				const follow_t did = m_replay.follow( server_tick, player );
				m_ended            = m_ended || did == follow_t::ended;
				m_failed           = m_failed || did == follow_t::failed;
			}

			void play( std::int32_t first, std::int32_t last ) {
				for( std::int32_t server_tick = first; server_tick <= last; ++server_tick )
					tick( server_tick );
			}

			// up to the first tick from one on, before another, on which it is in a phase; -1 when it never is.
			std::int32_t play_to( way_phase_t wanted, std::int32_t first, std::int32_t last ) {
				for( std::int32_t server_tick = first; server_tick <= last; ++server_tick ) {
					tick( server_tick );

					if( phase( ) == wanted )
						return server_tick;
				}

				return -1;
			}

			std::size_t lines_with( const char* text ) const {
				return static_cast< std::size_t >(
				    std::count_if( m_signals.begin( ), m_signals.end( ),
				                   [ & ]( const std::string& line ) { return line.find( text ) != std::string::npos; } ) );
			}
		};

		bool expect( bool passed, const char* what ) {
			if( !passed )
				std::printf( "    own fall: %s\n", what );

			return passed;
		}

		bool expect_tick( std::int32_t got, std::int32_t wanted, const char* what ) {
			if( got != wanted )
				std::printf( "    own fall: %s: %d, not %d\n", what, got, wanted );

			return got == wanted;
		}

		// where the first try goes back to after the fall at 660.
		std::int32_t first_target( fall_rig_t& rig ) {
			rig.play_to( way_phase_t::fades_out, 1000, released_on + fall_most );

			return rig.m_replay.way_back( ).m_target;
		}

		// the targets of its ways until it rests, or a number of them.
		ticks_t targets( fall_rig_t& rig, std::int32_t& now, std::size_t most ) {
			ticks_t found;

			while( found.size( ) < most && now < 20000 ) {
				now = rig.play_to( way_phase_t::fades_out, now + 1, now + 1000 );

				if( now < 0 )
					break;

				found.push_back( rig.m_replay.way_back( ).m_target );
				now = rig.play_to( way_phase_t::fades_in, now + 1, now + 1000 );
			}

			return found;
		}

		// ---- when it sets off ------------------------------------------------------

		bool test_lies_first( ) {
			fall_rig_t rig;
			rig.play( 1000, released_on );
			const bool fell = rig.fell( ) && rig.m_replay.track( ) == 660.0;
			rig.play( released_on + 1, sets_off_on - 1 );
			const bool lies = rig.phase( ) == way_phase_t::none;
			rig.tick( sets_off_on );

			return expect( fell, "it doesn't fall" ) && expect( lies, "it sets off too soon" ) &&
			       expect( rig.phase( ) == way_phase_t::fades_out, "it doesn't set off after 30 still ticks" );
		}

		// a slide in between begins the count again, and one that never rests sets off all the same.
		bool test_never_rests( ) {
			fall_rig_t slides;
			slides.play( 1000, sets_off_on - 5 );
			slides.m_loose.m_velocity = { 0.0f, 5.0f, 0.0f };
			slides.tick( sets_off_on - 4 );
			slides.m_loose.m_velocity = { };
			const std::int32_t again  = slides.play_to( way_phase_t::fades_out, sets_off_on - 3, 1400 );

			fall_rig_t swims;
			swims.m_loose.m_grounded = false;
			const std::int32_t late  = swims.play_to( way_phase_t::fades_out, 1000, 1400 );

			return expect_tick( again, sets_off_on - 4 + settle_ticks, "after a slide it sets off on" ) &&
			       expect_tick( late, released_on + fall_most, "never at rest it sets off on" );
		}

		// a jump it can take up again is taken up, without a way back.
		bool test_takes_up_first( ) {
			fall_rig_t rig;
			rig.play( 1000, released_on );
			rig.m_blocks           = false;
			rig.m_loose.m_grounded = false;
			rig.m_loose.m_position = { 62.0f, 5.0f, 0.0f };
			rig.play( released_on + 1, 1090 );

			return expect( !rig.fell( ) && rig.m_fades == 0 && rig.m_replay.redo_until( ) < 0, "a jump isn't taken up" );
		}

		// the test drive's player is let fall in the middle of its jump: it doesn't take that up again, and gets up.
		bool test_let_fall( ) {
			fall_rig_t rig;
			rig.m_blocks = false;
			rig.play( 1000, released_on );
			const bool falls       = rig.m_replay.let_fall( released_on );
			rig.m_loose.m_position = { 60.0f, 0.0f, 0.0f };
			const std::int32_t up  = rig.play_to( way_phase_t::fades_out, released_on + 1, 1400 );
			rig.play( up + 1, 1400 );

			return expect( falls, "it isn't let fall" ) && expect_tick( up, sets_off_on, "let fall it sets off on" ) &&
			       expect( !rig.fell( ) && rig.m_ended, "let fall it doesn't go on" );
		}

		// off, a fall ends the try as ever.
		bool test_off( ) {
			fall_rig_t rig;
			rig.m_replay.set_recovers( false );
			rig.m_replay.start( 1000 );
			rig.play( 1000, released_on );
			const std::uint32_t placed = rig.m_placements;
			const std::size_t   lines  = rig.m_signals.size( );
			const std::uint32_t jumps  = rig.m_replay.jumps( );
			rig.play( released_on + 1, 4000 );

			const bool still = rig.m_placements == placed && rig.m_signals.size( ) == lines &&
			                   rig.m_replay.jumps( ) == jumps && rig.m_fades == 0;
			const bool stays = rig.m_replay.fell( ) == body_reason_t::bridge &&
			                   rig.m_replay.stand( ) == body_reason_t::bridge && rig.m_replay.track( ) == 660.0 &&
			                   rig.m_replay.redo_until( ) < 0 && rig.m_replay.way_counts( ).m_set_off == 0;

			return expect( still, "off, it does something after its fall" ) && expect( stays, "off, it gets up" );
		}

		// ---- the way back ----------------------------------------------------------

		// each phase as long as it should be, never put anywhere while it is seen, and its clock goes back at the end.
		bool plays_through( bool fades ) {
			fall_rig_t rig( jump_run( ), fades );
			rig.play( 1000, sets_off_on );
			rig.m_blocks            = false;
			const std::int32_t from = sets_off_on;
			const std::int32_t put  = rig.play_to( way_phase_t::unseen, from + 1, 1300 );
			const bool         at   = rig.m_moved && rig.m_moved_to.m_x == 50.0f && rig.m_velocity.m_x == 0.0f;
			const std::int32_t seen = rig.play_to( way_phase_t::fades_in, put + 1, 1300 );
			const bool         late = rig.fell( ) && rig.m_replay.track( ) == 660.0;
			const std::int32_t on   = rig.play_to( way_phase_t::none, seen + 1, 1300 );
			const bool         back = !rig.fell( ) && rig.m_replay.track( ) == 650.0;
			rig.play( on + 1, on + 60 );

			return expect_tick( put, from + fade_ticks, "it is put there on" ) && expect( at, "it isn't at its target" ) &&
			       expect_tick( seen, put + unseen_ticks, "it fades in on" ) && expect( late, "its clock went back early" ) &&
			       expect_tick( on, seen + fade_ticks, "it plays on on" ) && expect( back, "it isn't on its run again" ) &&
			       expect( rig.m_ended && !rig.fell( ), "it doesn't get to its run's end" );
		}

		bool test_way( ) {
			fall_rig_t rig;
			rig.m_moved = rig.m_pops = false;
			rig.play( 1000, sets_off_on );
			rig.m_blocks    = false;
			rig.m_pops      = false;
			const bool gone = !rig.m_shown;
			rig.play( sets_off_on + 1, plays_on + 5 );

			return expect( gone && rig.m_shown && rig.m_fades == 1, "it isn't faded out and in once" ) &&
			       expect( !rig.m_pops, "it is teleported while seen" ) && plays_through( true ) && plays_through( false );
		}

		// under way it gets a still command, and neither our timer nor what is pressed changes anything.
		bool test_under_way( ) {
			replay_demo_t demo = jump_run( );
			demo.m_timer_start = 600;
			demo.m_outcomes    = { outcome( 662, outcome_kind_t::press, "button", 9 ) };
			fall_rig_t rig( demo );
			rig.play( 1000, sets_off_on );
			const std::int32_t start  = rig.m_replay.start_tick( );
			const std::int32_t waited = rig.m_replay.waited( );
			bool               still  = true;

			for( std::int32_t tick = sets_off_on + 1; tick < plays_on; ++tick ) {
				rig.m_replay.timer_ticks( tick, tick - start - ( tick == sets_off_on + 10 ? 1 : 0 ) );
				rig.m_replay.heard( recorded_partner::outcome_relay, "FireUser4", "p2sr 0 9 1", tick );
				rig.tick( tick );
				const player_command_t made = rig.command( tick + 1 );
				still                       = still && made.m_forward == 0.0f && ( made.m_buttons & sdk::IN_JUMP ) == 0 &&
				        rig.m_replay.track( ) == 660.0;
			}

			const bool said = rig.m_replay.stand( ) == body_reason_t::back;
			rig.m_blocks    = false;
			rig.tick( plays_on );

			return expect( still, "it moves on its way" ) && expect( said, "it doesn't say it comes back" ) &&
			       expect( rig.m_replay.track( ) == 650.0, "the timer moved its target" ) &&
			       expect( rig.m_replay.waited( ) == waited, "its way counts as a wait" ) &&
			       expect( rig.m_replay.outcomes_landed( ) == 0, "a press on its way counts for its run" );
		}

		// the runner stands in its place: it waits unseen for them, then comes in beside them.
		bool test_room( ) {
			fall_rig_t leaves;
			leaves.m_runner.m_position = { 50.0f, 0.0f, 0.0f };
			leaves.play_to( way_phase_t::waits, 1000, 1300 );
			const std::int32_t since = leaves.m_replay.way_back( ).m_since;
			leaves.play( since + 1, since + 20 );
			const bool waits           = leaves.phase( ) == way_phase_t::waits && !leaves.m_shown;
			leaves.m_runner.m_position = { 50.0f, 300.0f, 0.0f };
			leaves.tick( since + 21 );
			const bool comes = leaves.m_shown && leaves.m_moved_to.m_x == 50.0f && leaves.m_moved_to.m_y == 0.0f;

			fall_rig_t stays;
			stays.m_runner.m_position = { 50.0f, -10.0f, 0.0f };
			stays.play_to( way_phase_t::waits, 1000, 1300 );
			const std::int32_t seen = stays.play_to( way_phase_t::fades_in, since + 1, 1300 );

			return expect( waits, "it comes in on the runner" ) && expect( comes, "it doesn't come in once they left" ) &&
			       expect_tick( seen, since + room_ticks, "with them there it comes in on" ) &&
			       expect( stays.m_moved_to.m_y >= 22.0f, "it isn't beside them" );
		}

		// what it fell into doesn't move it on as it fades.
		bool test_held( ) {
			fall_rig_t rig;
			rig.m_loose.m_grounded     = false;
			rig.m_loose.m_velocity     = { 0.0f, 0.0f, -900.0f };
			const std::int32_t  off    = rig.play_to( way_phase_t::fades_out, 1000, 1400 );
			const std::uint32_t placed = rig.m_placements;
			bool                held   = off > 0 && rig.m_moved_to.m_z == -900.0f && rig.m_velocity.m_z == 0.0f;
			rig.play( off + 1, off + fade_ticks - 1 );
			held = held && rig.m_moved_to.m_z == -900.0f && !rig.m_moved &&
			       rig.m_placements == placed + static_cast< std::uint32_t >( fade_ticks - 1 );

			return expect( held, "it isn't held still as it fades out" );
		}

		// the runner goes through its pair on two ticks from one on.
		void go_through( fall_rig_t& rig, std::int32_t first ) {
			const vector_t away     = rig.m_runner.m_position;
			rig.m_runner.m_position = { 0.0f, 500.0f, 0.0f };
			rig.tick( first );
			rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f };
			rig.tick( first + 1 );
			rig.m_runner.m_position = away;
		}

		replay_demo_t kept_run( thing_kind_t kind ) {
			replay_demo_t demo = jump_run( );
			demo.m_ties        = { tie_at( kind, 685, 610 ) };

			return demo;
		}

		// what the runner does on its way back or in its rest is done: it doesn't stand for it afterwards.
		bool test_way_watches( ) {
			fall_rig_t waits( kept_run( thing_kind_t::portals ) );
			waits.play( 1000, sets_off_on );
			waits.m_blocks = false;
			waits.play( sets_off_on + 1, plays_on + 100 );
			const bool stands = !waits.m_ended && waits.m_replay.track( ) == 685.0;

			fall_rig_t used( kept_run( thing_kind_t::portals ) );
			used.play( 1000, sets_off_on );
			used.m_blocks = false;
			go_through( used, sets_off_on + 1 );
			used.play( sets_off_on + 3, plays_on + 100 );

			// as long into its rest as the runner likes.
			fall_rig_t   rests( kept_run( thing_kind_t::portals ) );
			std::int32_t now = 999;
			targets( rests, now, 5 );
			now = rests.play_to( way_phase_t::rests, now + 1, now + 100 );
			rests.play( now + 1, now + 200 );
			const bool still = rests.phase( ) == way_phase_t::rests;
			go_through( rests, now + 201 );
			rests.m_blocks = false;
			rests.play( now + 203, now + 300 );

			return expect( stands, "it doesn't stand for a tie" ) &&
			       expect( used.m_ended, "it forgets a trip made while it was on its way" ) &&
			       expect( still && rests.m_ended, "it forgets a trip made in its rest" );
		}

		// a portal of theirs that was there in the meantime counts too, but not that they stand on it.
		bool test_way_links( ) {
			replay_demo_t demo           = jump_run( );
			link_t        link           = link_at( link_kind_t::portal, 685 );
			link.m_gates[ 0 ]            = named( "orange portal 1", gate_kind_t::portal );
			link.m_gates[ 0 ].m_position = { 0.0f, 2000.0f, 0.0f };
			demo.m_links.push_back( link );
			fall_rig_t rig( demo );
			rig.m_entities[ 20 ].m_placed = false;
			rig.play( 1000, sets_off_on );
			rig.m_blocks                  = false;
			rig.m_entities[ 20 ].m_placed = true;
			rig.play( sets_off_on + 1, sets_off_on + 5 );
			rig.m_entities[ 20 ].m_placed = false;
			rig.play( sets_off_on + 6, plays_on + 100 );

			fall_rig_t body( kept_run( thing_kind_t::body ) );
			body.play( 1000, sets_off_on );
			body.m_blocks            = false;
			body.m_runner.m_grounded = true;
			body.set( 2, "m_hGroundEntity", 1 );
			body.play( sets_off_on + 1, sets_off_on + 5 );
			body.set( 2, "m_hGroundEntity", -1 );
			body.play( sets_off_on + 6, plays_on + 100 );

			// a pair of its own that goes meanwhile, and that it makes again, is kept for them all the same.
			fall_rig_t pair( kept_run( thing_kind_t::portals ) );
			pair.play( 1000, sets_off_on );
			pair.m_blocks                  = false;
			pair.m_entities[ 22 ].m_placed = false;
			pair.play( sets_off_on + 1, sets_off_on + 5 );
			pair.m_entities[ 22 ].m_placed = true;
			pair.play( sets_off_on + 6, plays_on + 100 );

			return expect( rig.m_ended, "it forgets a portal that was there on its way" ) &&
			       expect( !pair.m_ended && pair.m_replay.track( ) == 685.0, "it doesn't keep a pair that went" ) &&
			       expect( !body.m_ended && body.m_replay.track( ) == 685.0, "a touch of it on its way counts for its run" );
		}

		// whatever ends its way, it is seen again.
		bool test_seen_again( ) {
			fall_rig_t released;
			released.play( 1000, sets_off_on );
			released.m_replay.release( );
			const bool release = released.m_shown;

			fall_rig_t restarted;
			restarted.play( 1000, sets_off_on + fade_ticks );
			restarted.m_replay.start( 2000 );
			const bool start = restarted.m_shown && restarted.phase( ) == way_phase_t::none;

			fall_rig_t cleared;
			cleared.play( 1000, sets_off_on );
			cleared.m_replay.clear( );
			const bool clear = cleared.m_shown;

			fall_rig_t refused;
			refused.play( 1000, sets_off_on );
			refused.m_refuses = true;
			refused.play( sets_off_on + 1, sets_off_on + fade_ticks );
			const bool fails = refused.m_shown && refused.m_failed;

			fall_rig_t strict;
			strict.play( 1000, sets_off_on );
			strict.m_replay.keep_in_step( true );
			strict.tick( sets_off_on + 1 );
			const bool exact = strict.m_shown && strict.phase( ) == way_phase_t::none;

			return expect( release, "released, it stays unseen" ) && expect( start, "a start leaves it unseen" ) &&
			       expect( clear, "cleared, it stays unseen" ) && expect( fails, "refused, it stays unseen" ) &&
			       expect( exact, "in Exact it goes on its way" );
		}

		// ---- where it goes back to ---------------------------------------------------

		body_item_t item_at( body_item_kind_t kind, std::int32_t first, std::int32_t last, std::int32_t entry = -1,
		                     std::int32_t exit = -1 ) {
			body_item_t item{ };
			item.m_kind       = kind;
			item.m_tick       = first;
			item.m_until      = last;
			item.m_gates[ 0 ] = entry;
			item.m_gates[ 1 ] = exit;

			return item;
		}

		// not to where it rests in a funnel, nor to a floor that is gone.
		bool test_target_floor( ) {
			fall_rig_t plain;

			replay_demo_t funnel = jump_run( );
			funnel.m_rests.assign( 700, false );
			std::fill( funnel.m_rests.begin( ) + 641, funnel.m_rests.begin( ) + 651, true );
			fall_rig_t rides( funnel );

			// a bridge or a lift under it from 631 on, which the game has until it fell.
			replay_demo_t lift = jump_run( );
			lift.m_items.push_back( item_at( body_item_kind_t::floor, 631, 650 ) );
			fall_rig_t left( lift );
			left.play( 1000, released_on );
			left.m_floor = false;
			left.play( released_on + 1, sets_off_on );

			// where it jumps from, it only grazes the floor on its way out of a portal.
			replay_demo_t portal = jump_run( );
			portal.m_items.push_back( item_at( body_item_kind_t::trip, 650, 650 ) );
			fall_rig_t grazes( portal );

			// the packets show its jump two ticks late.
			replay_demo_t late = jump_run( );

			for( demos::demo_moment_t& moment : late.m_moments ) {
				if( moment.m_tick == 649 || moment.m_tick == 650 )
					moment.m_position.m_z += 4.0f * static_cast< float >( moment.m_tick - 648 );
			}

			fall_rig_t jumped( late );

			return expect_tick( first_target( plain ), 650, "from its jump it goes back to" ) &&
			       expect_tick( first_target( grazes ), 648, "from a jump out of a portal it goes back to" ) &&
			       expect_tick( first_target( jumped ), 648, "from a jump that shows late it goes back to" ) &&
			       expect_tick( first_target( rides ), 640, "from a funnel it goes back to" ) &&
			       expect( left.m_replay.way_back( ).m_target < 631, "it goes back onto a lift that left" );
		}

		// nor into a wall: its run stood in a portal's hole there, and the pair is gone.
		bool test_target_wall( ) {
			fall_rig_t rig;
			rig.play( 1000, released_on );
			rig.m_solids = { { 0, { -2000.0f, -2000.0f, -100.0f }, { 2000.0f, 2000.0f, 0.0f } },
			                 { 0, { 45.0f, -50.0f, 0.0f }, { 60.0f, 50.0f, 6.0f } } };
			rig.play( released_on + 1, sets_off_on );
			const std::int32_t target = rig.m_replay.way_back( ).m_target;

			return expect( target > 620 && target <= 632, "it goes back into a wall" );
		}

		// not into the middle of a carry, unless it has the object.
		bool test_target_carry( ) {
			replay_demo_t  demo = jump_run( );
			partner_held_t held{ };
			held.m_entity = 33;
			held.m_from   = 640;
			held.m_to     = 670;

			// it moves along with the run.
			held.m_path.resize( 2 );
			held.m_path[ 0 ].m_tick     = 640;
			held.m_path[ 0 ].m_position = { 40.0f, 0.0f, 0.0f };
			held.m_path[ 1 ].m_tick     = 670;
			held.m_path[ 1 ].m_position = { 70.0f, 0.0f, 0.0f };

			demo.m_held.push_back( held );

			fall_rig_t lost( demo );
			fall_rig_t has( demo );

			for( fall_rig_t* rig : { &lost, &has } ) {
				rig->m_entities[ 33 ].m_class    = "prop_weighted_cube";
				rig->m_entities[ 33 ].m_position = { 40.0f, 0.0f, 0.0f };
				rig->m_entities[ 33 ].m_weapon   = -1;
			}

			has.set( 1, "m_hAttachedObject", 33 );

			// it waits for another a little before it took that one.
			return expect_tick( first_target( lost ), 633, "without its cube it goes back to" ) &&
			       expect_tick( first_target( has ), 650, "with its cube it goes back to" ) &&
			       expect( has.lines_with( "ForceDropPhysObjects" ) == 0, "it lets go of what its run holds" );
		}

		// what its run doesn't hold there stays where it fell.
		bool test_leaves_object( ) {
			fall_rig_t rig;
			rig.set( 1, "m_hAttachedObject", 40 );
			first_target( rig );

			return expect( rig.lines_with( "ForceDropPhysObjects" ) == 1, "it takes along what its run doesn't hold" );
		}

		gate_t pair_gate( const char* name, std::int32_t owner, std::int32_t portal, std::int32_t open, float x ) {
			gate_t made   = gate( name, gate_kind_t::portal, open, -1, { x, 500.0f, 0.0f }, owner );
			made.m_portal = portal;

			return made;
		}

		// a trip on the step it falls on, through a pair of a player's shot at 610 and 630; its portal 1 is up, not its 2.
		std::int32_t trip_target( std::int32_t owner, bool up ) {
			replay_demo_t demo = jump_run( );
			demo.m_gates       = { pair_gate( "one", owner, 1, 610, 0.0f ), pair_gate( "two", owner, 2, 630, 1000.0f ) };
			demo.m_items.push_back( item_at( body_item_kind_t::trip, 661, 661, 0, 1 ) );
			fall_rig_t rig( demo );
			rig.play( 1000, released_on );

			if( !up ) {
				rig.m_entities[ 21 ].m_placed = false;
				rig.m_entities[ 23 ].m_placed = false;
			}

			return first_target( rig );
		}

		// before its own shot of a pair that is gone, but not for the runner's.
		bool test_target_pair( ) {
			const std::int32_t own = trip_target( 1, false );

			return expect_tick( trip_target( 1, true ), 650, "with its pair up it goes back to" ) &&
			       expect( own < 630 && own >= 610, "it doesn't go back before the shot of its missing portal" ) &&
			       expect_tick( trip_target( 2, false ), 650, "for the runner's pair it goes back to" );
		}

		// the run moves the portal its funnel comes out of under its ride: it rides on when ours moves a little later, and
		// falls when ours stays.
		bool test_ride_portal_moves( ) {
			replay_demo_t demo = jump_run( );
			demo.m_gates       = { pair_gate( "one", 1, 1, 610, 0.0f ), pair_gate( "two", 1, 2, 630, 1000.0f ),
			                       pair_gate( "two", 1, 2, 665, 1200.0f ) };

			demo.m_gates[ 1 ].m_close  = 665;
			demo.m_gates[ 1 ].m_entity = 23;
			demo.m_gates[ 2 ].m_entity = 23;

			demo.m_carriers.push_back( { 655, 679, 1, demos::carrier_kind_t::funnel, 60, 61, 23 } );
			demo.m_items.push_back( item_at( body_item_kind_t::funnel, 655, 678 ) );
			demo.m_items[ 0 ].m_carrier = 0;

			bool passed = true;

			for( const bool moves : { true, false } ) {
				fall_rig_t rig( demo );
				rig.m_blocks = false;
				rig.play( 1000, 1068 );

				if( moves )
					rig.m_entities[ 23 ].m_position.m_x = 1200.0f;

				rig.play( 1069, 1078 );
				passed &= expect( rig.fell( ) != moves, moves ? "it falls as its portal moves" : "it rides on nothing" );
			}

			return passed;
		}

		// it falls at a trip whose pair, a player's, isn't up. the run's runner walks along x, 20 a tick, ours is on it.
		struct late_rig_t : fall_rig_t {
			explicit late_rig_t( std::int32_t owner ) : late_rig_t( late_run( owner ) ) {
			}

			explicit late_rig_t( replay_demo_t demo ) : fall_rig_t( std::move( demo ) ) {
				m_runner.m_known = true;
				runner_on( 620 );
				play( 1000, released_on );
				pair_up( false );
			}

			static vector_t way( std::int32_t tick ) {
				return { static_cast< float >( tick - 600 ) * 20.0f, 3000.0f, 0.0f };
			}

			static replay_demo_t late_run( std::int32_t owner ) {
				replay_demo_t demo = jump_run( );
				demo.m_gates       = { pair_gate( "one", owner, 1, 610, 0.0f ), pair_gate( "two", owner, 2, 630, 1000.0f ) };
				demo.m_items.push_back( item_at( body_item_kind_t::trip, 661, 661, 0, 1 ) );

				if( owner == 1 ) {
					demo.m_outcomes               = { outcome( 610, outcome_kind_t::portal, "", -1, { 0.0f, 500.0f, 0.0f } ) };
					demo.m_outcomes[ 0 ].m_portal = 1;
				}

				for( std::int32_t tick = 600; tick < 700; ++tick )
					demo.m_runner_moments.push_back( { tick, way( tick ), { }, false } );

				return demo;
			}

			void runner_on( std::int32_t tick ) {
				m_runner.m_position = way( tick );
			}

			void pair_up( bool up ) {
				for( const std::int32_t portal : { 20, 21, 22, 23 } )
					m_entities[ static_cast< std::size_t >( portal ) ].m_placed = up;
			}
		};

		// it stays down while a late runner is still to bring what is missing, and sets off once that is there, or once
		// they are as far as the run's and it still isn't. it doesn't wait for a thing of its own.
		bool test_waits_for_late( ) {
			late_rig_t brings( 2 );
			brings.play( released_on + 1, released_on + 400 );
			const bool waits = brings.fell( ) && brings.phase( ) == way_phase_t::none;
			brings.pair_up( true );
			const std::int32_t there = brings.play_to( way_phase_t::fades_out, released_on + 401, released_on + 500 );

			late_rig_t comes( 2 );
			comes.play( released_on + 1, released_on + 400 );
			comes.runner_on( 665 );
			const std::int32_t after = comes.play_to( way_phase_t::fades_out, released_on + 401, released_on + 500 );

			late_rig_t         own( 1 );
			const std::int32_t at_once = own.play_to( way_phase_t::fades_out, released_on + 1, released_on + 500 );

			return expect( waits, "it gets up for what they are still to bring" ) &&
			       expect_tick( there, released_on + 400 + settle_ticks, "with it there it sets off on" ) &&
			       expect_tick( after, released_on + 400 + settle_ticks, "with them there it sets off on" ) &&
			       expect_tick( at_once, sets_off_on, "for its own pair it sets off on" );
		}

		// nor for one who can't come on: they need a thing of its from before its fall, which it ended since. it gets up, and
		// goes back for them.
		bool test_gets_up_for_runner( ) {
			for( const thing_kind_t kind : { thing_kind_t::portals, thing_kind_t::body } ) {
				recorded_partner::touch_t touch = tie_at( kind, 639, 625 ).m_touch;
				touch.m_first                   = 630;
				touch.m_last                    = 631;
				touch.m_end                     = 640;
				touch.m_gates[ 0 ]              = pair_gate( "first", 1, 1, 624, 0.0f );
				touch.m_gates[ 1 ]              = pair_gate( "second", 1, 2, 625, 1000.0f );
				touch.m_gates[ 0 ].m_close      = 640;

				replay_demo_t demo = late_rig_t::late_run( 2 );
				demo.m_uses        = { { touch, 600, 645 } };

				// it doesn't jump again without the runner's pair.
				demo.m_flights[ 0 ].m_item_count = 1;
				demo.m_items[ 0 ].m_verdict      = recorded_partner::body_verdict_t::required;

				late_rig_t         rig( demo );
				const std::int32_t up = rig.play_to( way_phase_t::fades_out, released_on + 1, released_on + 500 );
				rig.play( up + 1, up + 600 );

				if( !expect_tick( up, sets_off_on, "with a thing of its that they need gone it sets off on" ) ||
				    !expect( rig.m_replay.way_counts( ).m_for_player == 1, "it doesn't go back for them then" ) )
					return false;
			}

			return true;
		}

		// where it goes back to with a pair of its own that is gone, shot at 610 and 630, which only the runner needs still.
		std::int32_t kept_target( bool used ) {
			replay_demo_t demo = kept_run( thing_kind_t::portals );
			demo.m_gates       = { pair_gate( "one", 1, 1, 610, 0.0f ), pair_gate( "two", 1, 2, 630, 1000.0f ) };

			tie_t& tie               = demo.m_ties[ 0 ];
			tie.m_touch.m_gates[ 0 ] = demo.m_gates[ 0 ];
			tie.m_touch.m_gates[ 1 ] = demo.m_gates[ 1 ];
			tie.m_touch.m_first      = 670;
			tie.m_touch.m_last       = 671;
			tie.m_block              = 661;
			fall_rig_t rig( demo );
			rig.play( 1000, released_on );

			if( used )
				go_through( rig, released_on + 1 );

			rig.m_entities[ 23 ].m_placed = false;

			for( std::int32_t tick = released_on + 3; rig.phase( ) != way_phase_t::fades_out && tick < 1400; ++tick )
				rig.tick( tick );

			return rig.m_replay.way_back( ).m_target;
		}

		// it would stand there for nothing, for good.
		bool test_target_kept_pair( ) {
			const std::int32_t needed = kept_target( false );

			return expect( needed < 630 && needed >= 610, "it doesn't make a pair again that it keeps for them" ) &&
			       expect_tick( kept_target( true ), 650, "for a pair they have used it goes back to" );
		}

		// what is there as it sets off can be gone as it comes: then it goes on to an earlier tick, unseen.
		bool test_target_moves( ) {
			replay_demo_t demo = jump_run( );
			demo.m_items.push_back( item_at( body_item_kind_t::floor, 631, 650 ) );
			fall_rig_t         rig( demo );
			const std::int32_t first = first_target( rig );
			rig.m_floor              = false;
			rig.play( sets_off_on + 1, sets_off_on + fade_ticks + unseen_ticks );

			return expect_tick( first, 650, "with its lift there it goes back to" ) &&
			       expect( rig.m_replay.way_back( ).m_target < 631 && rig.m_replay.way_back( ).m_moves == 1,
			               "it comes to a lift that left" ) &&
			       expect( !rig.m_shown && rig.phase( ) == way_phase_t::unseen, "it is seen going on" );
		}

		// ---- its tries ---------------------------------------------------------------

		// two at the same place, two more each an act of its own further back, then it rests at the first.
		bool test_tries( ) {
			replay_demo_t demo = jump_run( );
			demo.m_outcomes    = { outcome( 620, outcome_kind_t::drop, "" ), outcome( 640, outcome_kind_t::drop, "" ) };
			fall_rig_t    rig( demo );
			std::int32_t  now   = 999;
			const ticks_t found = targets( rig, now, 5 );
			now                 = rig.play_to( way_phase_t::rests, now + 1, now + 100 );

			const bool rests = now > 0 && rig.m_shown && rig.fell( ) && rig.m_moved_to.m_x == 50.0f &&
			                   rig.m_replay.way_back( ).m_missing == body_reason_t::bridge;
			const bool counts = rig.m_replay.way_counts( ).m_set_off == 5 && rig.m_replay.way_counts( ).m_tries == 4;

			// long enough it tries once more, from the same place.
			const std::int32_t again = rig.play_to( way_phase_t::none, now + 1, now + 2 * rest_ticks );
			const bool         plays = !rig.fell( ) && rig.m_replay.track( ) == 650.0 &&
			                   rig.m_replay.way_counts( ).m_tries == 5;

			// and rests again after that, until it gets through.
			std::int32_t  later     = again;
			const ticks_t once      = targets( rig, later, 1 );
			later                   = rig.play_to( way_phase_t::rests, later + 1, later + 100 );
			rig.m_blocks            = false;
			const std::int32_t free = rig.play_to( way_phase_t::none, later + 1, later + 100 );
			rig.play( free + 1, free + 60 );

			return expect( found == ticks_t{ 650, 650, 628, 608, 650 }, "its tries go to other ticks" ) &&
			       expect( rests, "it doesn't rest at its target" ) && expect( counts, "its tries are counted wrong" ) &&
			       expect_tick( again, now + rest_ticks, "it tries again on" ) && expect( plays, "it doesn't try again" ) &&
			       expect( once == ticks_t{ 650 }, "it doesn't rest again" ) &&
			       expect_tick( free, later + 1, "with nothing missing it goes on on" ) &&
			       expect( rig.m_ended, "it doesn't get to its end after a rest" );
		}

		// it used up its tries, and rests from the tick given back on.
		std::int32_t to_rest( fall_rig_t& rig ) {
			std::int32_t now = 999;
			targets( rig, now, 5 );

			return rig.play_to( way_phase_t::rests, now + 1, now + 100 );
		}

		// a portal of either player's that comes up elsewhere ends its rest. one from before it doesn't, nor its own shot
		// that lands late or once more in its place.
		bool test_rest_ends( ) {
			fall_rig_t   rig;
			std::int32_t now = 999;
			targets( rig, now, 5 );
			rig.m_entities[ 20 ].m_position.m_x += 200.0f;
			rig.m_replay.portal( { 1, 0, rig.m_entities[ 20 ].m_position, now } );
			now = rig.play_to( way_phase_t::rests, now + 1, now + 100 );
			rig.play( now + 1, now + 50 );
			rig.m_replay.portal( { 0, 0, rig.m_entities[ 22 ].m_position, now + 50 } );
			rig.play( now + 51, now + 100 );
			const bool rests = rig.phase( ) == way_phase_t::rests;
			rig.m_entities[ 21 ].m_position.m_x += 200.0f;
			rig.tick( now + 101 );

			return expect( rests, "it ends its rest by itself" ) &&
			       expect( rig.phase( ) == way_phase_t::none && !rig.fell( ), "a moved portal doesn't end its rest" );
		}

		// what it fell for went away before its rest: it goes on at once. but it rests when that didn't help.
		bool test_no_rest( ) {
			fall_rig_t   rig;
			std::int32_t now = 999;
			targets( rig, now, 5 );
			rig.m_blocks    = false;
			now             = rig.play_to( way_phase_t::none, now + 1, now + fade_ticks );
			const bool goes = now > 0 && !rig.fell( ) && rig.m_replay.way_counts( ).m_tries == 5;
			rig.m_blocks    = true;
			targets( rig, now, 1 );
			rig.m_blocks             = false;
			const std::int32_t rests = rig.play_to( way_phase_t::rests, now + 1, now + fade_ticks );

			return expect( goes, "it rests with nothing missing" ) && expect( rests > 0, "it never rests again" );
		}

		// the lift it rests on leaves: it rests where there is a floor, and is never seen going there.
		bool test_rest_floor( ) {
			replay_demo_t demo = jump_run( );
			demo.m_items.push_back( item_at( body_item_kind_t::floor, 631, 650 ) );
			fall_rig_t         rig( demo );
			const std::int32_t now = to_rest( rig );
			rig.m_floor            = false;
			rig.m_pops             = false;
			const std::int32_t put = rig.play_to( way_phase_t::unseen, now + 1, now + 100 );
			const std::int32_t on  = rig.play_to( way_phase_t::rests, now + 1, now + 100 );

			return expect( now > 0 && put > 0 && on > 0, "it hangs where its lift was" ) &&
			       expect( !rig.m_pops && rig.m_shown, "it is seen going there" ) &&
			       expect( rig.m_replay.way_back( ).m_target < 631 && rig.m_moved_to.m_x < 31.0f, "it rests elsewhere" );
		}

		// its own pair goes as it rests: it goes on from before it shot that.
		bool test_rest_target( ) {
			replay_demo_t demo = jump_run( );
			demo.m_gates       = { pair_gate( "one", 1, 1, 610, 0.0f ), pair_gate( "two", 1, 2, 630, 1000.0f ) };
			demo.m_items.push_back( item_at( body_item_kind_t::trip, 661, 661, 0, 1 ) );
			fall_rig_t         rig( demo );
			const std::int32_t now        = to_rest( rig );
			const std::int32_t first      = rig.m_replay.way_back( ).m_target;
			rig.m_entities[ 22 ].m_placed = false;
			rig.m_entities[ 23 ].m_placed = false;
			const std::int32_t on         = rig.play_to( way_phase_t::none, now + 1, now + 100 );

			return expect_tick( first, 650, "with its pair up it rests at" ) &&
			       expect( on > 0 && rig.m_replay.track( ) < 610.0, "it goes on from after its shots" );
		}

		// each place it falls at has its own tries.
		bool test_tries_goals( ) {
			replay_demo_t demo = jump_run( );
			demo.m_outcomes    = { outcome( 620, outcome_kind_t::drop, "" ), outcome( 640, outcome_kind_t::drop, "" ) };
			fall_rig_t    rig( demo );
			std::int32_t  now    = 999;
			const ticks_t first  = targets( rig, now, 2 );
			rig.m_blocks_from    = 651.0;
			const ticks_t before = targets( rig, now, 1 );
			rig.m_blocks_from    = 659.0;
			const ticks_t again  = targets( rig, now, 1 );

			// past where it fell, still in the air.
			fall_rig_t further( demo );
			now = 999;
			targets( further, now, 2 );
			further.m_blocks_from = 670.0;
			const ticks_t past    = targets( further, now, 1 );

			return expect( first == ticks_t{ 650, 650 } && before == ticks_t{ 650 }, "a fall before it counts for it" ) &&
			       expect( again == ticks_t{ 628 }, "its tries there are forgotten" ) &&
			       expect( past == ticks_t{ 650 }, "a fall after it counts for it" );
		}

		// past where it fell by more than a fall may be off, the next one is another.
		bool test_tries_over( ) {
			fall_rig_t rig;
			rig.play( 1000, sets_off_on );
			clock_save_t save{ };
			rig.m_blocks = false;
			rig.play( sets_off_on + 1, plays_on + 10 + goal_reach );
			rig.m_replay.save_clock( save );
			const bool counts = save.m_recovery.m_goal_count == 1 && save.m_recovery.m_goals[ 0 ].m_tries == 1;
			rig.tick( plays_on + 11 + goal_reach );
			rig.m_replay.save_clock( save );

			return expect( counts, "a try isn't counted" ) &&
			       expect( save.m_recovery.m_goal_count == 0, "its tries are never over" );
		}

		// ---- a death its run has -------------------------------------------------------

		// blue dies at 620 and respawns 900 units on at 635.
		replay_demo_t death_run( ) {
			replay_demo_t demo = jump_run( );
			demo.m_deaths      = { 620 };

			for( demos::demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick >= 635 )
					moment.m_position.m_x += 900.0f;
			}

			return demo;
		}

		// it goes on through it, also where the game has nothing under it.
		bool test_run_death( ) {
			replay_demo_t demo = death_run( );
			demo.m_items.push_back( item_at( body_item_kind_t::floor, 621, 634 ) );
			std::fill( demo.m_on_ground.begin( ) + 622, demo.m_on_ground.begin( ) + 630, false );
			fall_rig_t rig( demo );
			rig.play( 1000, 1015 );
			rig.m_floor  = false;
			rig.m_blocks = false;
			rig.play( 1016, 1034 );
			const bool dead = !rig.fell( ) && rig.m_replay.track( ) == 634.0;
			rig.m_floor     = true;
			rig.play( 1035, 1045 );

			return expect( dead, "a death of its run is a fall" ) &&
			       expect( !rig.fell( ) && rig.m_replay.track( ) == 645.0, "it doesn't play on from its respawn" );
		}

		// and never goes back to before its respawn.
		bool test_after_respawn( ) {
			// nothing to stand on from its respawn to its jump.
			replay_demo_t demo = death_run( );
			demo.m_items.push_back( item_at( body_item_kind_t::floor, 636, 650 ) );
			fall_rig_t rig( demo );
			rig.play( 1000, released_on );
			rig.m_floor               = false;
			const std::int32_t target = first_target( rig );

			// nor on its tries further back.
			replay_demo_t acts = death_run( );
			acts.m_outcomes    = { outcome( 615, outcome_kind_t::drop, "" ), outcome( 640, outcome_kind_t::drop, "" ) };
			fall_rig_t    tries( acts );
			std::int32_t  now   = 999;
			const ticks_t found = targets( tries, now, 4 );

			return expect_tick( target, 635, "after its respawn it goes back to" ) &&
			       expect( found == ticks_t{ 650, 650, 635, 635 }, "a try goes back to before its respawn" );
		}

		// ---- savestates --------------------------------------------------------------

		// saved on a tick, played on, and loaded: it is seen, tries again and gets to its run's end.
		bool loads_at( std::int32_t saved, std::int32_t loaded, const char* what ) {
			fall_rig_t rig;
			rig.play( 1000, saved );
			const bool   fell = rig.fell( );
			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.play( saved + 1, loaded );
			rig.m_replay.load_clock( save );
			const bool there = rig.m_shown && rig.phase( ) == way_phase_t::none && rig.fell( ) == fell;
			rig.m_blocks     = false;
			rig.play( saved + 1, saved + 200 );

			return expect( there && rig.m_ended && rig.m_shown && !rig.fell( ), what );
		}

		// the game has it back as unseen as it was, however it is seen by then.
		bool test_save_unseen( ) {
			fall_rig_t rig;
			rig.play( 1000, sets_off_on + fade_ticks + 2 );
			clock_save_t save{ };
			rig.m_replay.save_clock( save );
			rig.m_blocks = false;
			rig.play( sets_off_on + fade_ticks + 3, plays_on + 5 );
			const bool seen = rig.m_shown;
			rig.m_shown     = false;
			rig.m_replay.load_clock( save );

			return expect( seen && rig.m_shown, "a save made while it was unseen leaves it so" );
		}

		bool test_savestates( ) {
			const std::int32_t put = sets_off_on + fade_ticks;

			return loads_at( released_on + 10, plays_on + 5, "saved where it fell, loaded on its run" ) &&
			       loads_at( released_on + 10, put + 2, "saved where it fell, loaded unseen" ) &&
			       loads_at( sets_off_on + 5, plays_on + 5, "saved as it fades out" ) &&
			       loads_at( put + 2, plays_on + 5, "saved unseen" ) &&
			       loads_at( put + unseen_ticks + 5, plays_on + 5, "saved as it fades in" ) &&
			       loads_at( plays_on + 3, plays_on + 8, "saved as it plays that again" ) &&
			       loads_at( 1040, sets_off_on + 5, "saved before its fall" );
		}

		// ---- on a lift --------------------------------------------------------------

		constexpr std::int32_t lands{ 680 };
		constexpr std::int32_t lift{ 13 };

		// it lands on a lift that rises a unit a tick, and rides it to its run's end.
		replay_demo_t lift_run( ) {
			replay_demo_t demo = jump_run( );

			for( demos::demo_moment_t& moment : demo.m_moments )
				moment.m_position.m_z = static_cast< float >( std::max( moment.m_tick - lands, 0 ) );

			body_item_t ride{ };
			ride.m_kind  = body_item_kind_t::floor;
			ride.m_tick  = lands;
			ride.m_until = 700;
			ride.m_state = 0;
			demo.m_items.push_back( ride );
			demo.m_gate_changes.emplace_back( );

			return demo;
		}

		// ours is 60 up as it lands there on tick 1080, and it lies on it then. from that tick on it sinks for so many, and
		// comes up again.
		struct lift_rig_t : fall_rig_t {
			std::int32_t m_turns;

			explicit lift_rig_t( std::int32_t sinks ) : fall_rig_t( lift_run( ) ), m_turns( 1080 + sinks ) {
				m_blocks = false;
			}

			float height( std::int32_t server_tick ) const {
				const std::int32_t sinks = std::clamp( server_tick - 1080, 0, m_turns - 1080 );
				const std::int32_t rises = std::max( server_tick - m_turns, 0 );

				return static_cast< float >( 60 - sinks + ( m_turns > 1080 ? rises : 0 ) );
			}

			// up to a tick on which it is on its run again, or on its way back; -1 when it only lies there.
			std::int32_t play_up( std::int32_t first, std::int32_t last ) {
				for( std::int32_t server_tick = first; server_tick <= last; ++server_tick ) {
					const float at     = height( server_tick );
					m_solids           = { { lift, { 0.0f, -100.0f, at - 10.0f }, { 200.0f, 100.0f, at } } };
					m_loose.m_position = { 85.0f, 0.0f, at };
					const bool was     = fell( );
					tick( server_tick );

					if( ( was && !fell( ) ) || phase( ) != way_phase_t::none )
						return server_tick;
				}

				return -1;
			}
		};

		// it stays on it as it sinks and rises, and goes on once that has it where its run was; not as it passes there on
		// its way down. on one that stays up it gets up as ever.
		bool test_lift( ) {
			lift_rig_t         rig( 100 );
			const std::int32_t on   = rig.play_up( 1000, 1300 );
			const std::int32_t at   = rig.m_replay.whole_tick( );
			const float        high = rig.height( on );
			rig.play_up( on + 1, on + 30 );

			lift_rig_t         stays( 0 );
			const std::int32_t up = stays.play_up( 1000, 1300 );

			return expect( on > rig.m_turns, "it doesn't go on once the lift is there again" ) &&
			       expect( std::fabs( high - static_cast< float >( at - lands ) ) <= 2.0f, "it goes on elsewhere than on the lift" ) &&
			       expect( rig.m_replay.way_counts( ).m_set_off == 0 && rig.m_fades == 0, "it leaves the lift" ) &&
			       expect( rig.m_ended, "it doesn't ride to its run's end" ) &&
			       expect( up > 0 && stays.phase( ) != way_phase_t::none, "it lies on a lift that stays up for good" );
		}

		// ---- the tests ---------------------------------------------------------------

		constexpr test_t tests[]{
		    { "partner own fall lift", test_lift },
		    { "partner own fall lies first", test_lies_first },
		    { "partner own fall never rests", test_never_rests },
		    { "partner own fall takes up first", test_takes_up_first },
		    { "partner own fall let fall", test_let_fall },
		    { "partner own fall off", test_off },
		    { "partner own fall way", test_way },
		    { "partner own fall under way", test_under_way },
		    { "partner own fall room", test_room },
		    { "partner own fall held", test_held },
		    { "partner own fall way watches", test_way_watches },
		    { "partner own fall way links", test_way_links },
		    { "partner own fall seen again", test_seen_again },
		    { "partner own fall target floor", test_target_floor },
		    { "partner own fall target wall", test_target_wall },
		    { "partner own fall target carry", test_target_carry },
		    { "partner own fall leaves object", test_leaves_object },
		    { "partner own fall target pair", test_target_pair },
		    { "partner own fall ride portal moves", test_ride_portal_moves },
		    { "partner own fall waits for late", test_waits_for_late },
		    { "partner own fall gets up for runner", test_gets_up_for_runner },
		    { "partner own fall target kept pair", test_target_kept_pair },
		    { "partner own fall target moves", test_target_moves },
		    { "partner own fall tries", test_tries },
		    { "partner own fall rest ends", test_rest_ends },
		    { "partner own fall no rest", test_no_rest },
		    { "partner own fall rest floor", test_rest_floor },
		    { "partner own fall rest target", test_rest_target },
		    { "partner own fall tries goals", test_tries_goals },
		    { "partner own fall tries over", test_tries_over },
		    { "partner own fall run death", test_run_death },
		    { "partner own fall after respawn", test_after_respawn },
		    { "partner own fall save unseen", test_save_unseen },
		    { "partner own fall savestates", test_savestates },
		};
	}

	// partner own fall tests go here, in this file only.
	test_table_t partner_own_fall_tests( ) noexcept {
		return make_table( tests );
	}
}
