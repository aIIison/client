#include "demo_files/demo_entities.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_presses.h"
#include "partner_gates_support.h"
#include "recorded_partner/falls.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
#include "tests.h"
#include "text.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using recorded_partner::apart;
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::clock_save_t;
		using recorded_partner::facing;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::partner_drop_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::place_clear;
		using recorded_partner::portal_owner;
		using recorded_partner::view_apart;

		// is a portal of the run's put at wanted, with these portals live and no
		// surface under usable_from along y?
		bool placed_at_spot( const gate_t& gate, const std::vector< vector_t >& live, float usable_from,
		                     const vector_t& wanted ) {
			const auto usable = []( void* context, const vector_t& at ) {
				return at.m_y >= *static_cast< const float* >( context );
			};

			vector_t   place{ };
			const bool found = place_clear( gate, live, usable, &usable_from, place );

			return found && apart( place, wanted ) < 0.1f;
		}

		// where a portal of the run's goes when others are in its place.
		bool test_place_clear( ) {
			gate_t gate     = named( "blue portal 1", gate_kind_t::portal );
			gate.m_position = { 896.0f, 516.3f, -208.7f };
			gate.m_angles   = { 0.0f, 180.0f, 0.0f };
			constexpr vector_t theirs{ 896.0f, 494.8f, -232.9f };
			vector_t           none{ };

			// the run's own place: nothing there, or their portal where the run had it.
			const bool stays = placed_at_spot( gate, { }, -1e6f, gate.m_position ) &&
			                   placed_at_spot( gate, { { 896.0f, 419.2f, -264.0f } }, -1e6f, gate.m_position );

			// Team Retrieval: beside theirs; on its other side, where a third is in the way.
			const bool beside = placed_at_spot( gate, { theirs }, -1e6f, { 896.0f, 559.8f, -208.7f } );
			const bool other  = placed_at_spot( gate, { theirs, { 896.0f, 590.0f, -208.7f } }, -1e6f,
			                                    { 896.0f, 429.8f, -208.7f } );

			// and nowhere when no surface takes it.
			const auto nowhere = []( void*, const vector_t& ) { return false; };
			const bool no_way  = !place_clear( gate, { theirs }, nowhere, nullptr, none );
			if( !( stays && beside && other && no_way ) )
				std::printf( "    place clear: stays %d beside %d other %d no way %d\n", stays, beside, other, no_way );

			return stays && beside && other && no_way;
		}

		constexpr vector_t spare_place{ 896.0f, 516.3f, -208.7f };  // the run's shot lands here

		constexpr vector_t spare_eye{ 50.0f, 0.0f, 64.0f };

		constexpr vector_t spare_low{ 50.0f, 0.0f, 28.0f };  // the crouched eye

		enum class spare_run_t {
			as_is,
			took,
			moved,
			own_pair,
			over,
			over_needed,
			ducked,
			ahead,     // the player has their pair up before the run did
			fits,      // theirs stood a little further off as the run made its shot, and stayed up
			later,     // a second trip, through one they shoot again, comes after it needs its own there
			driven,    // the player the test drives, with a body
			on_clock,  // the same on its run's own clock
		};

		// the player's portal in our game and what the run was like.
		struct spare_case_t {
			vector_t    m_theirs;
			bool        m_room{ true };
			bool        m_trips{ true };  // a trip through that pair is to come
			spare_run_t m_run{ spare_run_t::as_is };
		};

		// the first command with the trigger down.
		struct shot_made_t {
			std::uint32_t m_buttons;
			vector_t      m_angles;
		};

		// the run: a trip through orange's pair, its shot at 650.
		replay_demo_t spare_demo( const spare_case_t& one ) {
			const spare_run_t run  = one.m_run;
			replay_demo_t     demo = walking_run( );
			demo.m_gates.assign( 2, named( "orange portal 2", gate_kind_t::portal ) );
			demo.m_gates[ 0 ].m_position = { 896.0f, 419.2f, -264.0f };
			demo.m_gates[ 0 ].m_angles   = { 0.0f, 180.0f, 0.0f };
			demo.m_gates[ 1 ].m_position = { 512.0f, 1058.0f, -375.1f };

			for( gate_t& gate : demo.m_gates ) {
				gate.m_owner = run == spare_run_t::own_pair ? portal_owner( demo.m_robot )
				                                            : 3 - portal_owner( demo.m_robot );
				gate.m_open  = run == spare_run_t::ahead ? 660 : 610;
				gate.m_close = -1;
			}

			if( run == spare_run_t::took || run == spare_run_t::moved ) {
				demo.m_gates.push_back( demo.m_gates[ 0 ] );
				demo.m_gates.back( ).m_owner    = 3 - portal_owner( demo.m_robot );
				demo.m_gates.back( ).m_open     = 620;
				demo.m_gates.back( ).m_close    = run == spare_run_t::took ? 651 : 640;
				demo.m_gates.back( ).m_position = one.m_theirs;
			}

			// just clear of the shot's place on the wall.
			if( run == spare_run_t::fits ) {
				demo.m_gates[ 0 ].m_position = spare_place;
				demo.m_gates[ 0 ].m_position.m_y -= 65.0f;
			}

			if( one.m_trips ) {
				body_item_t trip{ };
				trip.m_kind       = body_item_kind_t::trip;
				trip.m_tick       = 670;
				trip.m_until      = 670;
				trip.m_gates[ 0 ] = 0;
				trip.m_gates[ 1 ] = 1;
				demo.m_items.push_back( trip );
			}

			if( run == spare_run_t::later ) {
				gate_t anew     = demo.m_gates[ 0 ];
				anew.m_open     = 685;
				anew.m_position = { 896.0f, 440.0f, -264.0f };
				demo.m_gates.push_back( anew );

				body_item_t trip  = demo.m_items.back( );
				trip.m_tick       = 690;
				trip.m_until      = 690;
				trip.m_gates[ 0 ] = 2;
				demo.m_items.push_back( trip );
			}

			const bool        needed = run == spare_run_t::over_needed || run == spare_run_t::later;
			partner_outcome_t shot{ };
			shot.m_kind     = outcome_kind_t::portal;
			shot.m_tick     = 651;
			shot.m_entity   = -1;
			shot.m_portal   = 1;
			shot.m_position = spare_place;
			shot.m_angles   = { 0.0f, 180.0f, 0.0f };
			shot.m_needed   = needed ? 680 : -1;
			demo.m_outcomes.push_back( shot );

			if( run == spare_run_t::ducked )
				demo.m_runner_states = { { 600, -1.0f, true, true } };

			const vector_t& from = run == spare_run_t::ducked ? spare_low : spare_eye;

			for( std::size_t index = 50; index < 53; ++index ) {
				demo.m_commands[ index ].m_command.m_buttons |= sdk::IN_ATTACK;
				demo.m_commands[ index ].m_command.m_angles = facing( from, spare_place );
			}

			return demo;
		}

		// the shot the partner makes; ran: the console lines.
		shot_made_t spare_shot( const spare_case_t& one, std::vector< std::string >& ran ) {
			hold_rig_t rig( spare_demo( one ) );
			rig.m_replay.set_gives_way( one.m_run != spare_run_t::driven && one.m_run != spare_run_t::on_clock );
			rig.m_replay.set_exact( one.m_run == spare_run_t::on_clock );
			portal_world( rig, { 512.0f, 963.4f, -377.5f }, one.m_theirs, true );
			rig.m_floor = one.m_room;

			if( one.m_run == spare_run_t::over || one.m_run == spare_run_t::over_needed )
				rig.m_floor_from = -200.0f;

			rig.m_replay.start( 1000 );
			shot_made_t made{ };

			for( std::int32_t tick = 1000; tick < 1090; ++tick ) {
				rig.follow( tick, tick );
				player_command_t command{ };

				if( !rig.m_source( rig.m_source_context, tick, command ) ||
				    ( command.m_buttons & sdk::IN_ATTACK ) == 0 )
					continue;

				if( made.m_buttons == 0 )
					made = { command.m_buttons, command.m_angles };
			}

			ran = rig.m_signals;
			return made;
		}

		// is a shot made, aimed at this place from the standing eye?
		bool aims_at( const shot_made_t& made, const vector_t& at ) {
			return made.m_buttons != 0 && view_apart( made.m_angles, facing( spare_eye, at ) ) < 0.1f;
		}

		// Team Retrieval's blue: its shot at 639 (650 here) lands beside the player's
		// portal in the run and on it in our game, with a trip through that pair to come.
		bool test_spares_portals( ) {
			constexpr vector_t         on{ 896.0f, 494.8f, -232.9f }, off{ 896.0f, 419.2f, -264.0f };
			std::vector< std::string > ran;

			const bool beside = aims_at( spare_shot( { on }, ran ), { 896.0f, 559.8f, -208.7f } );

			// their pair came up after its shot in the run: here it is the late one (Team Retrieval's 543). the player
			// the test drives needs theirs as much.
			const bool ahead  = aims_at( spare_shot( { on, true, true, spare_run_t::ahead }, ran ),
			                             { 896.0f, 559.8f, -208.7f } );
			const bool driven = aims_at( spare_shot( { on, true, true, spare_run_t::driven }, ran ),
			                             { 896.0f, 559.8f, -208.7f } );

			// what it needs theirs for after its own doesn't matter: the first trip does.
			const bool later = aims_at( spare_shot( { on, true, true, spare_run_t::later }, ran ),
			                            { 896.0f, 559.8f, -208.7f } );

			const bool as_run = aims_at( spare_shot( { off }, ran ), spare_place ) &&
			                    aims_at( spare_shot( { on, true, false }, ran ), spare_place );

			// no room: as in the run.
			const bool no_room = aims_at( spare_shot( { on, false }, ran ), spare_place );

			// the run's own shot took theirs down there (Funnel Maze's 758); the trip is
			// through its own pair (Maintenance's 1455).
			const bool took = aims_at( spare_shot( { on, true, true, spare_run_t::took }, ran ), spare_place ) &&
			                  aims_at( spare_shot( { on, true, true, spare_run_t::own_pair }, ran ), spare_place );

			// it stood there in the run and a late player hasn't moved it yet; on its run's
			// own clock it needs none.
			const bool left = aims_at( spare_shot( { on, true, true, spare_run_t::moved }, ran ), spare_place ) &&
			                  aims_at( spare_shot( { on, true, true, spare_run_t::on_clock }, ran ), spare_place );

			// the run made its shot right beside theirs, and ours is a little nearer (Crazier Box's 630).
			constexpr vector_t nearer{ 896.0f, 455.3f, -208.7f }, further{ 896.0f, 475.3f, -208.7f };
			const bool         fits = aims_at( spare_shot( { nearer, true, true, spare_run_t::fits }, ran ), spare_place ) &&
			                  !aims_at( spare_shot( { further, true, true, spare_run_t::fits }, ran ), spare_place );

			// only over theirs is room, too far up for its own way through there later.
			constexpr vector_t high{ 896.0f, 494.8f, -190.0f };
			const bool         over = aims_at( spare_shot( { high, true, true, spare_run_t::over }, ran ),
			                                   { 896.0f, 516.3f, -77.0f } ) &&
			                  aims_at( spare_shot( { high, true, true, spare_run_t::over_needed }, ran ), spare_place );

			// crouched, from the crouched eye.
			const shot_made_t ducked   = spare_shot( { on, true, true, spare_run_t::ducked }, ran );
			const vector_t    low_view = facing( spare_low, { 896.0f, 559.8f, -208.7f } );
			const bool        crouched = view_apart( ducked.m_angles, low_view ) < 0.02f;

			if( !( left && over && crouched ) )
				std::printf( "    spares portals: left alone %d over %d crouched %d\n", left, over, crouched );

			if( !( beside && as_run && no_room && took ) )
				std::printf( "    spares portals: beside %d as the run %d no room %d left alone %d\n", beside, as_run,
				             no_room, took );

			if( !( ahead && driven && later ) )
				std::printf( "    spares portals: of one ahead %d driven %d later %d\n", ahead, driven, later );

			if( !fits )
				std::printf( "    spares portals: one that fits beside theirs is moved\n" );

			const bool aside = beside && ahead && driven && later && over && crouched;

			return aside && as_run && no_room && took && left && fits;
		}

		// does the runner going through the partner's pair, its first portal at at,
		// let the partner go?
		bool passes_beside( const vector_t& at ) {
			hold_rig_t rig( tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } ) );
			portal_world( rig, { }, { }, true );
			rig.m_entities[ 22 ].m_position = at;
			rig.m_replay.start( 1000 );
			rig.m_runner.m_position = at;
			rig.follow( 1000, 1055 );

			if( rig.m_replay.track( ) != 650.0 )
				return false;

			rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f };
			rig.follow( 1056, 1060 );

			return rig.m_replay.track( ) > 650.0;
		}

		// the runner through their pair where it stands beside the recording's: it
		// is the tie's. one on another surface isn't.
		bool test_clock_tie_portals_beside( ) {
			return passes_beside( { 0.0f, 315.4f, 0.0f } ) && !passes_beside( { 40.0f, 315.4f, 0.0f } );
		}

		// one kind of touch: what isn't the partner's, then what is.
		struct touch_case_t {
			const char*  m_what;
			thing_kind_t m_kind;
			void ( *m_wrong )( hold_rig_t& rig );
			void ( *m_right )( hold_rig_t& rig );
		};

		void on_other_ground( hold_rig_t& rig ) {
			rig.set( 2, "m_hGroundEntity", 31 );
		}

		void on_own_bridge( hold_rig_t& rig ) {
			rig.set( 2, "m_hGroundEntity", 30 );
		}

		void over_other_bridge( hold_rig_t& rig ) {
			rig.m_runner.m_grounded = false;
			rig.m_under             = 31;
		}

		void over_own_bridge( hold_rig_t& rig ) {
			rig.m_runner.m_grounded = false;
			rig.m_under             = 30;
		}

		void airborne_near_body( hold_rig_t& rig ) {
			rig.m_runner.m_grounded = false;
			rig.m_runner.m_position = { 90.0f, 0.0f, 0.0f };
		}

		void airborne_on_body( hold_rig_t& rig ) {
			rig.m_runner.m_grounded = false;
			rig.m_runner.m_position = { 83.0f, 0.0f, 0.0f };
		}

		// a bridge and a funnel out of the partner's portals, and one of each out of
		// nothing of theirs.
		void add_projections( hold_rig_t& rig ) {
			rig.m_entities[ 30 ].m_class = rig.m_entities[ 31 ].m_class = "projected_wall_entity";
			rig.m_entities[ 40 ].m_class = rig.m_entities[ 42 ].m_class = "projected_tractor_beam_entity";
			rig.set( 30, "m_hSourcePortal", 22 );
			rig.set( 31, "m_hSourcePortal", -1 );
			rig.set( 40, "m_hSourcePortal", 23 );
			rig.set( 40, "m_hTractorBeamTrigger", 41 );
			rig.set( 42, "m_hSourcePortal", -1 );
			rig.set( 42, "m_hTractorBeamTrigger", 43 );
		}

		// the runner away from everything, on the floor, holding nothing.
		void runner_away( hold_rig_t& rig ) {
			rig.m_runner.m_position = { 1000.0f, 1000.0f, 1000.0f };
			rig.m_runner.m_grounded = true;
			rig.m_under             = -1;
			rig.set( 2, "m_hGroundEntity", 0 );
			rig.set( 2, "m_PortalLocal.m_hTractorBeam", -1 );
			rig.set( 2, "m_hAttachedObject", -1 );
		}

		// standing at 650 for the tie.
		bool stands_for_tie( const hold_rig_t& rig ) {
			return rig.m_replay.track( ) == 650.0 && rig.m_replay.stand( ) == body_reason_t::keep &&
			       rig.m_replay.stand_tie( ) == 0;
		}

		// at 650 the partner keeps the thing until the runner has touched it and is
		// off it again; the same of a thing that isn't the partner's isn't one.
		bool touch_is_kept( const touch_case_t& one ) {
			hold_rig_t rig( tied_run( { tie_at( one.m_kind, 650, 610 ) } ) );
			portal_world( rig, { }, { }, true );
			add_projections( rig );

			runner_away( rig );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1100 );
			const bool waits = stands_for_tie( rig );

			// touching what isn't theirs.
			one.m_wrong( rig );
			rig.follow( 1101, 1110 );
			const bool not_theirs = rig.m_replay.track( ) == 650.0;

			if( one.m_kind != thing_kind_t::portals )
				runner_away( rig );

			rig.follow( 1111, 1112 );
			const bool still = stands_for_tie( rig );

			// then what is.
			one.m_right( rig );
			rig.follow( 1113, 1120 );

			// a trip and a taken object are done at once; the rest until they are off it.
			const bool at_once = one.m_kind == thing_kind_t::portals || one.m_kind == thing_kind_t::object;
			const bool on      = at_once ? rig.m_replay.track( ) > 650.0 : stands_for_tie( rig );
			runner_away( rig );
			rig.follow( 1121, 1125 );

			const bool goes = rig.m_replay.track( ) > 650.0 && rig.m_replay.stand( ) == body_reason_t::none;
			if( !( waits && not_theirs && still && on && goes ) ) {
				std::printf( "    clock tie touches, %s: waits %d not theirs %d still %d on %d goes %d (%.2f, %s)\n",
				             one.m_what, waits, not_theirs, still, on, goes, rig.m_replay.track( ),
				             body_reason_name( rig.m_replay.stand( ) ) );

				return false;
			}

			return true;
		}

		// each of the runner's touches (Rule 5's table) as our game tells it.
		bool test_clock_tie_touches( ) {
			static constexpr touch_case_t cases[]{
			    { "portals", thing_kind_t::portals,
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 0.0f, 500.0f, 0.0f }; },
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f }; } },
			    { "bridge", thing_kind_t::bridge, on_other_ground, on_own_bridge },
			    { "bridge, in the air", thing_kind_t::bridge, over_other_bridge, over_own_bridge },
			    { "funnel", thing_kind_t::funnel,
			      []( hold_rig_t& rig ) { rig.set( 2, "m_PortalLocal.m_hTractorBeam", 43 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_PortalLocal.m_hTractorBeam", 41 ); } },
			    { "gate", thing_kind_t::gate,
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 400.0f, 0.0f, 0.0f }; },
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = tie_gate; } },
			    { "body", thing_kind_t::body, []( hold_rig_t& rig ) { rig.set( 2, "m_hGroundEntity", 3 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_hGroundEntity", 1 ); } },
			    { "body, in the air", thing_kind_t::body, airborne_near_body, airborne_on_body },
			    { "object", thing_kind_t::object, []( hold_rig_t& rig ) { rig.set( 2, "m_hAttachedObject", 8 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_hAttachedObject", 7 ); } },
			};

			bool passed = true;

			for( const touch_case_t& one : cases )
				passed = touch_is_kept( one ) && passed;

			return passed;
		}

		// where the runner is each time through the partner's pair.
		void through_pair( hold_rig_t& rig, std::int32_t tick ) {
			rig.m_runner.m_position = { 0.0f, 500.0f, 0.0f };
			rig.follow( tick, tick );
			rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f };
			rig.follow( tick + 1, tick + 1 );
		}

		// the runner's shot takes a portal of its pair down: nothing to keep. one that
		// never was up is still to come.
		bool pair_taken_down( bool was_up ) {
			hold_rig_t taken( tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } ) );
			portal_world( taken, { }, { }, was_up );
			taken.m_replay.start( 1000 );
			taken.follow( 1000, 1080 );
			const bool stood = taken.m_replay.track( ) == 650.0 && taken.m_replay.stand( ) == body_reason_t::keep;

			taken.m_entities[ 23 ].m_placed = false;
			taken.follow( 1081, 1090 );

			return stood && ( taken.m_replay.track( ) > 655.0 ) == was_up;
		}

		// a keep of its pair for two trips, with the door's link where it stands
		// too: each holds it alone. a savestate puts back how far the runner was. a
		// field the game hasn't keeps nothing.
		bool test_clock_tie_keep( ) {
			// two trips to keep its pair for, and a shut door's link.
			replay_demo_t demo         = tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } );
			demo.m_ties[ 0 ].m_uses    = 2;
			demo.m_links               = { link_at( link_kind_t::gate ) };
			demo.m_links[ 0 ].m_loiter = 650;
			hold_rig_t rig( demo );
			portal_world( rig, { }, { }, true );
			rig.set( 5, "m_nSequence", 0 );
			Replay& replay = rig.m_replay;
			replay.start( 1000 );
			rig.follow( 1000, 1100 );

			// one trip and the door opening: still tied.
			through_pair( rig, 1101 );
			rig.set( 5, "m_nSequence", 1 );
			rig.follow( 1103, 1110 );
			const bool tied = replay.track( ) == 650.0 && replay.stand( ) == body_reason_t::keep &&
			                  replay.link_states( )[ 0 ].m_free;
			clock_save_t save;
			replay.save_clock( save );

			// the second trip frees it.
			through_pair( rig, 1111 );
			rig.follow( 1113, 1120 );
			const bool freed = replay.track( ) > 655.0;

			// a load puts the count back.
			replay.load_clock( save );
			rig.follow( 1111, 1120 );
			const bool loaded = replay.track( ) == 650.0 && replay.stand( ) == body_reason_t::keep;
			through_pair( rig, 1121 );
			rig.follow( 1123, 1130 );
			const bool again = replay.track( ) > 655.0;

			// the runner first, the door still shut.
			hold_rig_t shut( demo );
			portal_world( shut, { }, { }, true );
			shut.set( 5, "m_nSequence", 0 );
			shut.m_replay.start( 1000 );
			shut.follow( 1000, 1100 );
			through_pair( shut, 1101 );
			through_pair( shut, 1103 );
			shut.follow( 1105, 1110 );
			const bool linked = shut.m_replay.track( ) == 650.0 && shut.m_replay.stand( ) == body_reason_t::none &&
			                    shut.m_replay.blocked_link( ) == 0;

			// a field the game hasn't keeps nothing.
			hold_rig_t unread( tied_run( { tie_at( thing_kind_t::funnel, 650, 610 ) } ) );
			portal_world( unread, { }, { }, true );
			unread.m_replay.start( 1000 );
			unread.follow( 1000, 1080 );
			const bool nothing = unread.m_replay.track( ) == 680.0;

			// a pair taken down.
			const bool gone = pair_taken_down( true ) && pair_taken_down( false );
			if( !( tied && freed && loaded && again && linked && nothing && gone ) )
				std::printf(
				    "    clock tie keep: tied %d freed %d loaded %d again %d linked %d unread %d (%.2f) gone %d\n",
				    tied, freed, loaded, again, linked, nothing, unread.m_replay.track( ), gone );

			return tied && freed && loaded && again && linked && nothing && gone;
		}

		// late behind a link, it skips its loitering before the next up to a tie on
		// the way, not past it.
		bool test_clock_tie_loitering( ) {
			// a late press, a tie, then a gate with a loitering.
			link_t late        = link_at( link_kind_t::press, 620 );
			late.m_place       = tie_gate;
			late.m_reach       = 10.0f;
			link_t next        = link_at( link_kind_t::gate, 675 );
			next.m_loiter      = 650;
			replay_demo_t demo = tied_run( { tie_at( thing_kind_t::portals, 660, 630 ) } );
			demo.m_links       = { late, next };
			hold_rig_t rig( demo );
			portal_world( rig, { }, { }, true );
			rig.set( 5, "m_nSequence", 1 );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1100 );

			// freed late, it skips up to the tie only.
			const bool stood        = rig.m_replay.track( ) == 620.0;
			rig.m_runner.m_position = tie_gate;
			rig.follow( 1101, 1135 );
			const bool skipped = rig.m_replay.track( ) == 660.0 && rig.m_replay.stand( ) == body_reason_t::keep;
			rig.follow( 1136, 1200 );

			const bool stays = rig.m_replay.track( ) == 660.0;
			if( !( stood && skipped && stays ) )
				std::printf( "    clock tie loitering: stood %d skipped %d stays %d (%.2f)\n", stood, skipped, stays,
				             rig.m_replay.track( ) );

			return stood && skipped && stays;
		}

		// they are where the run's runner landed without the pair: one who stands there in the air is there (Rat Maze), one
		// who flies by isn't.
		bool test_clock_tie_stands_in_air( ) {
			tie_t tie               = tie_at( thing_kind_t::portals, 650, 610 );
			tie.m_landing           = 640;
			replay_demo_t      demo = tied_run( { tie } );
			constexpr vector_t landing{ 2000.0f, 0.0f, 0.0f };

			for( std::int32_t tick = 600; tick < 700; ++tick )
				demo.m_runner_moments.push_back( { tick, tick < tie.m_landing ? vector_t{ } : landing, { }, false } );

			hold_rig_t rig( demo );
			portal_world( rig, { }, { }, true );
			rig.m_runner.m_known    = true;
			rig.m_runner.m_position = { 4000.0f, 0.0f, 0.0f };
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1080 );

			for( std::int32_t tick = 1081; tick <= 1090; ++tick ) {
				rig.m_runner.m_position = { landing.m_x, static_cast< float >( tick - 1081 ) * 5.0f, 50.0f };
				rig.follow( tick, tick );
			}

			const bool stood = rig.m_replay.track( ) == 650.0 && rig.m_replay.stand( ) == body_reason_t::keep;
			rig.follow( 1091, 1100 );
			const bool goes_on = rig.m_replay.track( ) > 650.0;

			if( !( stood && goes_on ) )
				std::printf( "    clock tie stands in the air: stood %d goes on %d\n", stood, goes_on );

			return stood && goes_on;
		}

		// what it hands over: the run's flight of the object isn't played before
		// the runner has it, nor out of their hands after. what it threw to them flies as in the run.
		bool test_clock_tie_hands_over( ) {
			bool passed = true;

			// the run drops object 7 at 645: nobody takes it, out of its hands, or long after the throw.
			for( const std::int32_t taken : { -1, 641, 660 } ) {
				replay_demo_t demo = tied_run( { } );
				const bool    tied = taken == 641;

				if( taken >= 0 ) {
					demo.m_ties                      = { tie_at( thing_kind_t::object, 650, 640 ) };
					demo.m_ties[ 0 ].m_touch.m_first = taken;
					demo.m_ties[ 0 ].m_touch.m_last  = taken;
				}

				partner_drop_t drop{ };
				drop.m_entity = 7;
				drop.m_from   = 645;
				drop.m_to     = 670;
				drop.m_check  = 695;

				for( std::int32_t tick = 645; tick <= 670; ++tick )
					drop.m_path.push_back(
					    { tick, { static_cast< float >( tick - 600 ), 40.0f, 0.0f }, { }, { }, 0, 0, tick } );

				demo.m_drops.push_back( drop );
				hold_rig_t rig( demo, true );
				door_world( rig, 0 );
				rig.m_entities[ 1 ].m_class = rig.m_entities[ 2 ].m_class = "player";
				rig.m_entities[ 7 ].m_class                               = "prop_weighted_cube";
				rig.m_entities[ 7 ].m_position                            = { 50.0f, 0.0f, 40.0f };
				rig.set( 2, "m_hAttachedObject", -1 );
				rig.m_replay.start( 1000 );
				rig.follow( 1000, 1100 );
				const bool stays = rig.m_entities[ 7 ].m_position.m_y == 0.0f && rig.m_replay.track( ) == 650.0;
				rig.set( 2, "m_hAttachedObject", 7 );
				rig.follow( 1101, 1115 );

				const bool theirs = rig.m_entities[ 7 ].m_position.m_y == 0.0f && rig.m_replay.track( ) > 660.0;
				if( ( stays && theirs ) != tied ) {
					std::printf( "    clock tie hands over: taken at %d stays %d theirs %d\n", taken, stays, theirs );
					passed = false;
				}
			}

			return passed;
		}

		// gate waits by a field's value and by m_bDisabled; a field the game
		// hasn't is never waited for.
		bool test_clock_gate_wait( ) {
			// a door's sequence.
			hold_rig_t door( linked_run( { link_at( link_kind_t::gate ) } ) );
			door_world( door, 0 );
			const bool by_value = stands_then_goes( door, [ & ] { door.m_value = 1; }, "gate wait by value" );

			// a fizzler's m_bDisabled.
			link_t fizzler              = link_at( link_kind_t::gate );
			fizzler.m_gates[ 0 ].m_prop = gate_prop_t::disabled;
			hold_rig_t field( linked_run( { fizzler } ) );
			door_world( field, 0 );
			field.m_field = "m_bDisabled";
			const bool by_disabled =
			    stands_then_goes( field, [ & ] { field.m_value = 1; }, "gate wait by m_bDisabled" );

			// a field the game hasn't.
			hold_rig_t unreadable( linked_run( { link_at( link_kind_t::gate ) } ) );
			door_world( unreadable, 0 );
			unreadable.m_field = "m_bSomethingElse";
			unreadable.m_replay.start( 1000 );

			const bool never = on_time( unreadable, 1000, 1080 ) && unreadable.m_replay.waited( ) == 0;
			if( !never )
				std::printf( "    gate wait unreadable: %.2f\n", unreadable.m_replay.track( ) );

			return by_value && by_disabled && never;
		}

		constexpr test_t tests[]{
		    { "partner clock tie touches", test_clock_tie_touches },
		    { "partner place clear", test_place_clear },
		    { "partner spares portals", test_spares_portals },
		    { "partner clock tie portals beside", test_clock_tie_portals_beside },
		    { "partner clock tie keep", test_clock_tie_keep },
		    { "partner clock tie loitering", test_clock_tie_loitering },
		    { "partner clock tie stands in the air", test_clock_tie_stands_in_air },
		    { "partner clock tie hands over", test_clock_tie_hands_over },
		    { "partner clock gate wait", test_clock_gate_wait },
		};
	}

	// partner tie tests go here, in this file only.
	test_table_t partner_ties_tests( ) noexcept {
		return make_table( tests );
	}
}
