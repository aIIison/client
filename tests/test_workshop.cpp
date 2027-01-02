#include "cm_test_support.h"
#include "demos/demos.h"
#include "events.h"
#include "fake_game/fake_pause.h"
#include "fake_game/run_mode_test_support.h"
#include "game_state.h"
#include "private_member.h"
#include "run/restart.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "workshop/map_files.h"
#include "workshop/workshop_end.h"
#include "workshop/workshop_finish.h"
#include "workshop/workshop_run.h"
#include "workshop_map.h"
#include "workshop_test_support.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// a workshop map's ends, what an attempt at one stores, and the panel at its end.
namespace p2sr::tests {
	namespace {
		std::string demos::Demos::* g_finished_demo{ };
	}

	template struct private_member_t< g_finished_demo, &demos::Demos::m_finished >;

	namespace {
		using workshop::sign_t;

		constexpr const char*   first_map{ "workshop/1789036384593120/1737396944" };
		constexpr const char*   other_version{ "workshop/1789036384593121/1737396944" };
		constexpr std::uint32_t cheats{ run_mode::reason_bit( run_mode::reason_t::cheats ) };
		constexpr std::uint32_t practice{ run_mode::reason_bit( run_mode::reason_t::practice ) };

		// how far the player goes in an attempt: out of reach of the level's start.
		constexpr float far_away{ 1000.0f };

		// a game that plays maps, and what the end of one shows.
		struct workshop_rig_t : run_rig_t {
			TempFolder              m_folder{ "workshop" };
			Store&                  m_store{ m_client.store( ) };
			workshop::WorkshopRun&  m_run{ m_client.get< workshop::WorkshopRun >( ) };
			workshop::FinishScreen& m_panel{ m_client.get< workshop::FinishScreen >( ) };

			std::vector< workshop::result_t > m_shown;           // what the panel opened with, each time
			bool                              m_closes{ true };  // it closes after each, so the next one shows
			bool                              m_installed{ };
			std::size_t                       m_quiet{ };  // who hears frames while no map is timed

			~workshop_rig_t( ) {
				m_panel.remove( );

				// its folder goes before the client does.
				m_store.close( );
			}

			workshop_rig_t( ) {
				m_store.open( m_folder.path( ) );
				m_installed = install( ) && m_client.start< workshop::WorkshopRun >( );

				// the panel needs the Workshop page, which doesn't go in here.
				m_panel.install( );
				m_quiet = m_events.listener_count( event_t::frame );

				// the demos have one from now on.
				demos_told( );
			}

			// whether the demos heard of an end since the last look: they forget the demo of the attempt before it then.
			bool demos_told( ) {
				std::string& finished = m_client.get< demos::Demos >( ).*g_finished_demo;
				return std::exchange( finished, "an attempt's demo" ).empty( );
			}

			// what keeps an attempt from counting.
			void set_cheats( bool on ) {
				m_game.set_variable( "sv_cheats", on ? "1" : "0" );
			}

			// a map for two.
			void set_coop_map( bool coop ) {
				m_game.m_classes.clear( );

				if( coop )
					m_game.m_classes.insert( "info_coop_spawn" );
			}

			// whether the panel opened since the last look.
			void look( ) {
				if( !m_panel.showing( ) )
					return;

				m_shown.push_back( run_result( m_run ) );

				if( m_closes )
					m_panel.close( );
			}

			void start_level( std::int32_t tick, const char* map, bool from_save ) {
				m_game.m_from_save = from_save;
				copy_text( m_state.m_map, map );
				m_events.dispatch( level_start_event_t{ m_state.m_map, tick } );
			}

			// a level starts from its beginning, with the player there.
			void start( std::int32_t tick, const char* map = first_map ) {
				start_level( tick, map, false );
				frame( tick, 0.0f );
			}

			// and from a save, somewhere in it.
			void load_save( std::int32_t tick, const char* map = first_map ) {
				start_level( tick, map, true );
				frame( tick, far_away );
			}

			void end( std::int32_t tick ) {
				m_events.dispatch( level_end_event_t{ m_state.m_map, tick } );
			}

			// one with the player this far from the level's start.
			void frame( std::int32_t tick, float distance ) {
				m_state.m_tick              = tick;
				m_state.m_player.m_known    = true;
				m_state.m_player.m_position = { 512.0f + distance, -64.0f, 128.0f };
				step_frame( m_events, m_state );
				look( );
			}

			void input( std::int32_t tick, const char* target, const char* class_name, const char* name,
			            const char* parameter = "" ) {
				m_events.dispatch( entity_input_event_t{ target, class_name, name, parameter, tick } );
				look( );
			}

			// a coop guest hears of the end from its host.
			bool host_finished( const coop::workshop_end_t& end ) {
				const bool heard = m_run.host_finished( end );
				look( );

				return heard;
			}

			// the relay at a map's exit, with what it always does.
			void relay( std::int32_t tick ) {
				input( tick, "@relay_pti_level_end", "logic_relay", "Trigger" );
				input( tick, "@vote", "logic_script", "RunScriptCode", "callvote()" );
				input( tick, "@playtest", "playtest_manager", "StopRecording" );
			}

			void fade( std::int32_t tick ) {
				input( tick, "InstanceAuto35-exit_fade", "env_fade", "Fade" );
			}

			void text( std::int32_t tick ) {
				input( tick, "@end_of_playtest_text", "game_text", "display" );
			}

			void way_out( std::int32_t tick ) {
				input( tick, "@transition_script", "portal_stats_controller", "OnLevelEnd", "5" );
			}

			// a whole attempt of that length, written by the store's worker.
			void play( std::int32_t ticks, const char* map = first_map ) {
				start( 70, map );
				frame( 80, far_away );
				relay( 70 + ticks );
				end( 270 + ticks );
				reopen_store( );
			}

			void reopen_store( ) {
				m_store.close( );
				m_store.open( m_folder.path( ) );
			}

			const workshop::result_t& last( ) const {
				return m_shown.back( );
			}

			// what the store has of a map.
			chamber_stats_t stored( const char* map = first_map ) {
				reopen_store( );

				chamber_stats_t stats{ };
				if( !m_store.chamber( map, workshop::category, stats ) )
					stats = { };

				return stats;
			}

			bool listens( ) const {
				return m_events.listener_count( event_t::entity_input ) > 0 ||
				       m_events.listener_count( event_t::frame ) > m_quiet;
			}

			// a level like this one is left alone: nothing listens in it, and its end shows and stores nothing.
			bool untimed( const char* map = first_map ) {
				start( 70, map );
				const bool heard = listens( );
				frame( 80, far_away );
				relay( 1070 );
				end( 1100 );

				return !heard && m_shown.empty( ) && stored( map ).m_attempts == 0;
			}
		};

		// -- what ends a map --

		sign_t sign_of( const char* target, const char* class_name, const char* input, const char* parameter = "" ) {
			return workshop::read_sign( { target, class_name, input, parameter, 0 } );
		}

		// maps write names and inputs in any case, and scripts call the two functions among other things.
		bool test_workshop_signs( ) {
			const bool vote = sign_of( "@vote", "logic_script", "RunScriptCode", "callvote()" ) == sign_t::vote &&
			                  sign_of( "", "logic_script", "runscriptcode", "CallVote( )" ) == sign_t::vote &&
			                  sign_of( "a", "func_button", "RunScriptCode", "x = 1; RequestMapRating()" ) == sign_t::vote;

			const bool text = sign_of( "@preview_complete_message", "game_text", "Display" ) == sign_t::text &&
			                  sign_of( "preview_complete_message", "game_text", "display" ) == sign_t::text &&
			                  sign_of( "@End_Of_Playtest_Text", "game_text", "Display" ) == sign_t::text &&
			                  sign_of( "end_of_playtest_text", "game_text", "DISPLAY" ) == sign_t::text;

			const bool change = sign_of( "@changelevel", "point_changelevel", "Changelevel", "x" ) == sign_t::change &&
			                    sign_of( "@CHANGELEVEL", "point_changelevel", "ChangeLevel" ) == sign_t::change;

			const bool others = sign_of( "exit_fade", "env_fade", "fade" ) == sign_t::fade &&
			                    sign_of( "", "portal_stats_controller", "OnLevelEnd", "5" ) == sign_t::way_out;

			return all_checks( "workshop signs", { vote, text, change, others } );
		}

		bool test_workshop_other_inputs( ) {
			const bool scripts = sign_of( "@script", "logic_script", "RunScriptCode", "OpenDoor()" ) == sign_t::none &&
			                     sign_of( "@vote", "logic_script", "Trigger", "callvote()" ) == sign_t::none;

			// the relay may be disabled, so only what it does counts.
			const bool relays = sign_of( "@relay_pti_level_end", "logic_relay", "Trigger" ) == sign_t::none &&
			                    sign_of( "message", "game_text", "Display" ) == sign_t::none &&
			                    sign_of( "@end_of_playtest_text", "game_text", "Kill" ) == sign_t::none;

			const bool others = sign_of( "to_the_hub", "point_changelevel", "ChangeLevel" ) == sign_t::none &&
			                    sign_of( "light", "light", "Fade" ) == sign_t::none &&
			                    sign_of( "", "portal_stats_controller", "Kill" ) == sign_t::none;

			const bool maps = workshop_map( first_map ) && workshop_map( "Workshop/1/a" ) &&
			                  !workshop_map( "sp_a1_intro1" ) && !workshop_map( "" ) &&
			                  !workshop_map( "puzzlemaker/preview" );

			return all_checks( "workshop other inputs", { scripts, relays, others, maps } );
		}

		// -- the time --

		// from the level's start to the first end, also with another in the same tick or a while later.
		bool test_workshop_first_end( ) {
			workshop_rig_t rig;
			rig.start( 70 );
			rig.frame( 80, far_away );
			rig.text( 1534 );
			const bool told = rig.demos_told( );
			rig.relay( 1534 );
			rig.relay( 1700 );
			rig.input( 1800, "@changelevel", "point_changelevel", "Changelevel", "next" );
			const bool told_once = told && !rig.demos_told( );
			const bool once      = rig.m_installed && rig.m_shown.size( ) == 1 && rig.last( ).m_ticks == 1464 &&
			                  !rig.last( ).m_last_part;
			const bool name = std::strcmp( rig.last( ).m_map, first_map ) == 0;

			// the way out alone ends nothing.
			workshop_rig_t door;
			door.start( 70 );
			door.frame( 80, far_away );
			door.way_out( 900 );
			const bool way_out = door.m_shown.empty( );
			door.relay( 1000 );
			const bool later = door.m_shown.size( ) == 1 && door.last( ).m_ticks == 930;

			const bool stored = rig.stored( ).m_attempts == 1 && door.stored( ).m_attempts == 1;
			return all_checks( "workshop first end", { once, told_once, name, way_out, later, stored } );
		}

		// beside the start nothing happens at all, and the end still counts once the player was away.
		bool test_workshop_start_reach( ) {
			workshop_rig_t rig;
			rig.start( 70 );
			rig.relay( 80 );
			rig.frame( 90, 182.0f );
			rig.relay( 90 );
			rig.frame( 100, workshop::start_reach );
			rig.relay( 100 );
			rig.text( 100 );
			const bool nothing = rig.m_shown.empty( ) && rig.stored( ).m_attempts == 0;

			// back beside the start, where some maps end.
			rig.frame( 200, workshop::start_reach + 1.0f );
			rig.frame( 900, 0.0f );
			rig.relay( 1070 );
			const bool counts = rig.m_shown.size( ) == 1 && rig.last( ).m_ticks == 1000 && rig.last( ).m_saved;

			// the player comes in a few frames after the level: what the state has before that isn't their place.
			workshop_rig_t late;
			late.start_level( 70, first_map, false );
			step_frame( late.m_events, late.m_state );
			late.relay( 70 );
			late.frame( 71, 0.0f );
			late.relay( 72 );
			const bool spawn = late.m_shown.empty( );

			return all_checks( "workshop start reach", { nothing, counts, spawn } );
		}

		// a death loads the map's last save, and the attempt goes on: every try is in its time.
		bool test_workshop_tries( ) {
			workshop_rig_t death;
			death.start( 70 );
			death.frame( 80, far_away );
			death.end( 3070 );
			death.load_save( 2070 );
			death.relay( 4070 );
			const bool tries = death.last( ).m_ticks == 3000 + 2000 && death.last( ).m_saved && !death.last( ).m_from_save &&
			                   death.last( ).m_last_part && death.stored( ).m_attempts == 1;

			// each load a little past its save: the level's own clock is the least that it took.
			workshop_rig_t loads;
			loads.start( 70 );
			for( std::int32_t tick = 1000; tick < 3000; tick += 100 ) {
				loads.end( tick );
				loads.load_save( tick + 34 );
			}
			loads.relay( 3070 );
			const bool clock = loads.last( ).m_ticks == 3000 && loads.last( ).m_saved;

			// a save that a restart or the end came before isn't the attempt's.
			workshop_rig_t restarted;
			restarted.start( 70 );
			restarted.end( 1070 );
			restarted.start( 70 );
			restarted.frame( 80, far_away );
			restarted.relay( 570 );
			const bool fresh = restarted.last( ).m_ticks == 500 && restarted.last( ).m_saved;
			restarted.end( 700 );
			restarted.load_save( 400 );
			restarted.relay( 600 );
			const bool after_end = restarted.last( ).m_from_save && !restarted.last( ).m_saved;

			const bool stored = death.stored( ).m_pb_ticks == 5000 && restarted.stored( ).m_attempts == 1;
			return all_checks( "workshop tries", { tries, clock, fresh, after_end, stored } );
		}

		// an attempt that began from a save shows its time, but nobody knows what came before it.
		bool test_workshop_from_save( ) {
			workshop_rig_t rig;
			rig.load_save( 2070 );
			rig.relay( 2570 );
			const bool loaded = rig.last( ).m_from_save && !rig.last( ).m_saved && rig.last( ).m_ticks == 500;

			// a death in it goes on with it.
			rig.end( 2600 );
			rig.load_save( 2070 );
			rig.end( 2170 );
			rig.load_save( 2070 );
			rig.relay( 2270 );
			const bool death = rig.last( ).m_from_save && !rig.last( ).m_saved && rig.last( ).m_ticks == 300;

			// another map's attempt isn't that save's.
			workshop_rig_t other;
			other.start( 70, other_version );
			other.end( 1070 );
			other.load_save( 500 );
			other.relay( 700 );
			const bool map = other.last( ).m_from_save && other.last( ).m_ticks == 200;

			const bool stored = rig.stored( ).m_attempts == 0 && other.stored( ).m_attempts == 0;
			return all_checks( "workshop from a save", { loaded, death, map, stored } );
		}

		// a savestate from before the end goes back into the attempt, whose end comes again.
		bool test_workshop_savestate( ) {
			workshop_rig_t rig;
			rig.start( 70 );
			rig.frame( 80, far_away );
			rig.relay( 1070 );
			rig.frame( 1080, far_away );
			rig.relay( 1090 );
			const bool once = rig.m_shown.size( ) == 1;

			rig.frame( 870, far_away );
			rig.relay( 970 );
			const bool again = rig.m_shown.size( ) == 2 && rig.last( ).m_ticks == 900;

			return all_checks( "workshop savestate", { once, again } );
		}

		// -- what counts --

		// what kept it from counting for one frame marks the attempt, and the next one counts again.
		bool test_workshop_not_counting( ) {
			workshop_rig_t rig;
			rig.start( 70 );
			rig.set_cheats( true );
			rig.frame( 80, far_away );
			rig.set_cheats( false );
			rig.frame( 90, far_away );
			rig.relay( 170 );
			const bool cheated = rig.last( ).m_not_legal == cheats && !rig.last( ).m_saved && rig.last( ).m_ticks == 100;
			rig.end( 200 );

			// also between the last frame and the end.
			rig.start( 70 );
			rig.frame( 80, far_away );
			rig.set_mode( run_mode_t::practice );
			rig.relay( 170 );
			rig.set_mode( run_mode_t::run );
			const bool at_end  = rig.last( ).m_not_legal == practice && !rig.last( ).m_saved;
			const bool nothing = rig.stored( ).m_attempts == 0;
			rig.end( 200 );

			// a death doesn't wash it away, a restart does.
			rig.start( 70 );
			rig.set_cheats( true );
			rig.frame( 80, far_away );
			rig.set_cheats( false );
			rig.end( 100 );
			rig.load_save( 90 );
			rig.relay( 170 );
			const bool death = rig.last( ).m_not_legal == cheats && !rig.last( ).m_saved;
			rig.end( 200 );
			rig.play( 500 );
			const bool restart = !rig.last( ).m_not_legal && rig.last( ).m_saved && rig.stored( ).m_pb_ticks == 500;

			return all_checks( "workshop not counting", { cheated, at_end, nothing, death, restart } );
		}

		// each file has a PB of its own, whatever the case of its name, and no chamber's list has it.
		bool test_workshop_pb( ) {
			workshop_rig_t rig;
			rig.play( 1000 );
			const bool first = rig.last( ).m_previous_pb == no_time && rig.last( ).m_saved;
			rig.play( 1200 );
			const bool slower = rig.last( ).m_previous_pb == 1000 && rig.last( ).m_saved;
			rig.play( 900 );
			const bool faster = rig.last( ).m_previous_pb == 1000;

			// a new version of the map starts without one.
			rig.play( 1100, other_version );
			const bool version = rig.last( ).m_previous_pb == no_time;

			// the game writes a map's name as it was asked for.
			rig.play( 950, "workshop/42/My_Map" );
			rig.play( 940, "Workshop/42/my_map" );
			const bool letters = rig.last( ).m_previous_pb == 950;
			const bool shown   = std::strcmp( rig.last( ).m_map, "Workshop/42/my_map" ) == 0;

			const chamber_stats_t stats  = rig.stored( );
			const bool            stored = stats.m_pb_ticks == 900 && stats.m_finished == 3 &&
			                    rig.stored( other_version ).m_pb_ticks == 1100 &&
			                    rig.stored( "workshop/42/my_map" ).m_finished == 2;

			chamber_stats_t chamber{ };
			const bool      apart = !rig.m_store.chamber( first_map, timer::cm_category, chamber );

			return all_checks( "workshop pb", { first, slower, faster, version, letters, shown, stored, apart } );
		}

		// -- where nothing is timed --

		// any other map, a map for one with a partner, challenge mode and a demo.
		bool test_workshop_untimed( ) {
			workshop_rig_t rig;
			const bool     campaign = rig.untimed( "sp_a1_intro1" );

			rig.m_state.m_coop_role = coop_role_t::host;
			const bool host         = rig.untimed( );
			rig.m_state.m_coop_role = coop_role_t::none;

			// a coop map that somebody starts alone.
			rig.set_coop_map( true );
			const bool alone = rig.untimed( );
			rig.set_coop_map( false );

			rig.m_state.m_challenge_mode = true;
			const bool challenge         = rig.untimed( );
			rig.m_state.m_challenge_mode = false;

			rig.m_state.m_demo_playback = true;
			const bool demo             = rig.untimed( );
			rig.m_state.m_demo_playback = false;

			// and a map that is.
			rig.start( 70 );
			const bool timed = rig.listens( );
			rig.end( 100 );
			const bool stops = !rig.listens( );

			return all_checks( "workshop untimed", { campaign, host, alone, challenge, demo, timed, stops } );
		}

		// a map for two: its time begins once both players are there, and it has a PB of its own kind.
		bool test_workshop_coop_host( ) {
			workshop_rig_t rig;
			rig.set_coop_map( true );
			rig.m_state.m_coop_role = coop_role_t::host;

			rig.start( 70 );
			rig.m_events.dispatch( coop_level_resume_event_t{ first_map, 170 } );
			rig.frame( 180, far_away );
			rig.relay( 1170 );
			const bool timed = rig.last( ).m_ticks == 1000 && rig.last( ).m_coop && rig.last( ).m_shown && rig.last( ).m_saved;
			rig.end( 1300 );
			rig.reopen_store( );

			chamber_stats_t coop{ };
			chamber_stats_t alone{ };
			chamber_stats_t either{ };
			const bool      kept  = rig.m_store.chamber( first_map, workshop::coop_category, coop ) && coop.m_pb_ticks == 1000;
			const bool      apart = !rig.m_store.chamber( first_map, workshop::category, alone );
			const bool      found = workshop::read_stats( rig.m_store, first_map, either ) && either.m_pb_ticks == 1000;

			return all_checks( "workshop coop host", { timed, kept, apart, found } );
		}

		// a guest's game sees no end, so the host's client says when it was.
		bool test_workshop_coop_guest( ) {
			workshop_rig_t             rig;
			const coop::workshop_end_t end{ 1000, 0, true, true };
			const bool                 nothing = !rig.host_finished( end );

			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.start( 70 );
			rig.frame( 80, far_away );
			const bool told  = rig.host_finished( end ) && rig.m_shown.size( ) == 1;
			const bool saved = rig.last( ).m_ticks == 1000 && rig.last( ).m_saved && rig.last( ).m_can_go_on;
			rig.end( 1200 );
			rig.reopen_store( );

			// what kept the host's attempt from counting keeps this one too.
			rig.start( 70 );
			const bool cheated = rig.host_finished( { 900, 1, true, false } ) && !rig.last( ).m_saved &&
			                     rig.last( ).m_previous_pb == 1000;
			rig.end( 1200 );

			// another level loads at once: no panel.
			rig.start( 70 );
			const bool hidden = rig.host_finished( { 1100, 0, false, false } ) && rig.m_shown.size( ) == 2;

			return all_checks( "workshop coop guest", { nothing, told, saved, cheated, hidden } );
		}

		// a demo of the map doesn't go on with the attempt before it.
		bool test_workshop_demo_between( ) {
			workshop_rig_t rig;
			rig.start( 70 );
			rig.end( 1070 );

			rig.m_state.m_demo_playback = true;
			rig.load_save( 500 );
			rig.relay( 600 );
			rig.end( 700 );
			rig.m_state.m_demo_playback = false;
			const bool demo             = rig.m_shown.empty( );

			rig.load_save( 500 );
			rig.relay( 700 );
			const bool after = rig.last( ).m_from_save && rig.last( ).m_ticks == 200;

			return all_checks( "workshop demo between", { demo, after } );
		}

		// without room for its listeners the map isn't timed, and none of them stays.
		bool test_workshop_no_room( ) {
			workshop_rig_t rig;
			const auto     other = []( void*, const frame_event_t& ) {};

			char contexts[ Events::max_listeners ]{ };
			for( char& context : contexts )
				rig.m_events.add_listener< frame_event_t >( other, &context );

			rig.start( 70 );
			const bool nothing = rig.m_events.listener_count( event_t::entity_input ) == 0;
			rig.relay( 1070 );
			rig.end( 1100 );

			// nor does it go in without room for those that hear of the levels.
			const auto other_level = []( void*, const level_start_event_t& ) {};
			TestClient crowded;

			for( char& context : contexts )
				crowded.events( ).add_listener< level_start_event_t >( other_level, &context );

			const bool refused = !crowded.start< workshop::WorkshopRun >( );

			return all_checks( "workshop no room", { nothing, rig.m_shown.empty( ), refused } );
		}

		// -- what the end shows --

		// another level loads at once: the time is kept, but nobody could read a panel.
		bool test_workshop_change_level( ) {
			workshop_rig_t rig;
			rig.start( 70 );
			rig.frame( 80, far_away );
			rig.input( 1070, "@changelevel", "point_changelevel", "Changelevel", "sp_a1_intro1" );

			const bool hidden = rig.m_shown.empty( ) && rig.demos_told( );

			// its map isn't there: the level is still running a second later.
			rig.frame( 1070 + workshop::change_ticks - 1, far_away );
			const bool waits = rig.m_shown.empty( );
			rig.frame( 1070 + workshop::change_ticks, far_away );
			rig.frame( 1071 + workshop::change_ticks, far_away );
			const bool missing = rig.m_shown.size( ) == 1 && !rig.last( ).m_can_go_on && rig.last( ).m_ticks == 1000 &&
			                     !rig.demos_told( );

			const chamber_stats_t stats  = rig.stored( );
			const bool            stored = stats.m_pb_ticks == 1000 && stats.m_attempts == 1;

			return all_checks( "workshop change of level", { hidden, waits, missing, stored } );
		}

		// whether Keep playing is offered at an end this long after a fade.
		bool goes_on_after_fade( std::int32_t ticks ) {
			workshop_rig_t rig;
			rig.start( 70 );
			rig.frame( 80, far_away );
			rig.fade( 9000 - ticks );
			rig.relay( 9000 );

			return rig.last( ).m_can_go_on;
		}

		// Keep playing needs a picture to go on with.
		bool test_workshop_can_go_on( ) {
			const bool faded = goes_on_after_fade( 0 ) || goes_on_after_fade( 100 ) ||
			                   goes_on_after_fade( workshop::fade_ticks - 1 );
			const bool long_ago = goes_on_after_fade( workshop::fade_ticks );

			// the level's own fade-in, with the player still at the start, doesn't count.
			workshop_rig_t start;
			start.start( 70 );
			start.fade( 72 );
			start.frame( 80, far_away );
			start.relay( 1070 );
			const bool fade_in = start.last( ).m_can_go_on;

			// a text says that nothing comes any more.
			workshop_rig_t text;
			text.start( 70 );
			text.frame( 80, far_away );
			text.text( 1070 );
			const bool over = !text.last( ).m_can_go_on;

			return all_checks( "workshop can go on", { !faded, long_ago, fade_in, over } );
		}

		// after Keep playing the map's way out shows the same result again, with nothing left to go on with.
		bool test_workshop_way_out( ) {
			workshop_rig_t rig;
			rig.start( 70 );
			rig.frame( 80, far_away );
			rig.relay( 1070 );
			const bool offered = rig.last( ).m_can_go_on;

			rig.fade( 1170 );
			rig.relay( 1180 );
			const bool quiet = rig.m_shown.size( ) == 1;

			rig.way_out( 1192 );
			const bool back = rig.m_shown.size( ) == 2 && !rig.last( ).m_can_go_on && rig.last( ).m_ticks == 1000 &&
			                  rig.last( ).m_previous_pb == no_time && rig.last( ).m_saved;

			rig.text( 1198 );
			const bool text   = rig.m_shown.size( ) == 3 && !rig.last( ).m_can_go_on;
			const bool stored = rig.stored( ).m_attempts == 1;

			return all_checks( "workshop way out", { offered, quiet, back, text, stored } );
		}

		// -- the panel --

		// 24.40 against a PB of 24.85.
		workshop::result_t finished( ) {
			workshop::result_t result{ };
			copy_text( result.m_map, first_map );
			result.m_ticks       = 1464;
			result.m_previous_pb = 1491;
			result.m_saved       = true;
			result.m_can_go_on   = true;

			return result;
		}

		workshop::finish_view_t view_of( const workshop::result_t& result ) {
			workshop::finish_view_t view{ };
			workshop::build_finish( result, view );

			return view;
		}

		// the time, the PB from before it and the difference.
		bool test_workshop_finish_times( ) {
			const workshop::finish_view_t pb     = view_of( finished( ) );
			const bool                    faster = text_is( pb.m_name, "1737396944" ) && text_is( pb.m_time, "24.40" ) &&
			                    text_is( pb.m_delta, "-0.45" ) && !pb.m_behind && pb.m_new_pb &&
			                    text_is( pb.m_pb_label, "Previous PB" ) && text_is( pb.m_pb, "24.85" ) &&
			                    text_is( pb.m_status, "Saved" ) && text_is( pb.m_fix, "" ) && pb.m_can_go_on;

			workshop::result_t result            = finished( );
			result.m_ticks                       = 1530;
			const workshop::finish_view_t slow   = view_of( result );
			const bool                    slower = text_is( slow.m_time, "25.50" ) && text_is( slow.m_delta, "+0.65" ) && slow.m_behind &&
			                    !slow.m_new_pb && text_is( slow.m_pb_label, "PB" ) && text_is( slow.m_pb, "24.85" );

			// the first time on a map is a PB too.
			result.m_previous_pb                  = no_time;
			result.m_can_go_on                    = false;
			const workshop::finish_view_t first   = view_of( result );
			const bool                    new_map = first.m_new_pb && !first.m_has_delta && text_is( first.m_delta, dash ) &&
			                     text_is( first.m_pb, dash ) && !first.m_can_go_on;

			return all_checks( "workshop finish times", { faster, slower, new_map } );
		}

		// an attempt that isn't kept is no PB, and the panel says what makes the next one count.
		bool test_workshop_finish_not_saved( ) {
			workshop::result_t result             = finished( );
			result.m_not_legal                    = cheats;
			result.m_from_save                    = true;
			result.m_saved                        = false;
			const workshop::finish_view_t cheated = view_of( result );
			const bool                    cheat   = !cheated.m_new_pb && !cheated.m_saved && text_is( cheated.m_delta, "-0.45" ) &&
			                   text_is( cheated.m_status, "Not saved \xC2\xB7 cheats were on" ) &&
			                   text_is( cheated.m_fix, "Turn off sv_cheats" ) && text_is( cheated.m_pb_label, "PB" );

			result.m_not_legal                      = practice;
			const workshop::finish_view_t practised = view_of( result );
			const bool                    mode      = text_is( practised.m_status, "Not saved \xC2\xB7 practice mode was on" ) &&
			                  text_is( practised.m_fix, "Switch to Run mode" );

			result.m_not_legal                   = 0;
			const workshop::finish_view_t loaded = view_of( result );
			const bool                    save   = !loaded.m_new_pb &&
			                  text_is( loaded.m_status, "Not saved \xC2\xB7 the map was loaded from a save" ) &&
			                  text_is( loaded.m_fix, "Restart to time the whole map" );

			// the store couldn't open.
			result.m_from_save                    = false;
			const workshop::finish_view_t dropped = view_of( result );
			const bool                    store   = !dropped.m_new_pb && text_is( dropped.m_status, "Not saved" );

			return all_checks( "workshop finish not saved", { cheat, mode, save, store } );
		}

		// the panel over a running map that the Workshop page didn't start.
		struct panel_rig_t : workshop_page_rig_t {
			workshop::FinishScreen& m_panel{ m_client.get< workshop::FinishScreen >( ) };

			~panel_rig_t( ) {
				m_panel.remove( );
			}

			panel_rig_t( ) {
				copy_text( m_state.m_map, first_map );
			}

			bool install( ) {
				m_panel.install( );
				return m_client.start< restart::Restart >( ) && m_panel.installed( );
			}

			// whether the panel, newly opened, has the game do just that at this key.
			bool key_does( std::int32_t key, const char* wanted ) {
				m_panel.open( finished( ) );
				commands( );
				m_panel.key( key );

				return text_is( commands( ).c_str( ), wanted );
			}

			const workshop::finish_view_t& shown( ) const {
				return shown_finish( m_panel );
			}
		};

		// Restart and Keep playing let the game run again first. Back's pause ends with the map.
		bool test_workshop_finish_keys( ) {
			panel_rig_t rig;
			const bool  opens = rig.install( ) && rig.m_panel.open( finished( ) ) && rig.m_panel.showing( ) &&
			                   rig.m_panel.holding( ) && rig.commands( ) == "gameui_activate;";

			// the restart lets it run too, as the pause menu's.
			const char* const restarts = "gameui_hide;gameui_hide;restart_level;";
			const bool        closes   = rig.key_does( ui_key::r, restarts ) && !rig.m_panel.showing( ) &&
			                    rig.key_does( ui_key::enter, restarts ) && rig.key_does( ui_key::numpad_enter, restarts ) &&
			                    rig.key_does( ui_key::escape, "gameui_hide;" ) && !rig.m_panel.showing( ) &&
			                    rig.key_does( ui_key::b, "disconnect;" ) && !rig.m_panel.showing( ) && !rig.m_panel.holding( );

			// without a next map its key does nothing, and any other key neither.
			const bool none = !rig.shown( ).m_has_next && rig.key_does( ui_key::n, "" ) && rig.toasted( "There is no next map" ) &&
			                  rig.key_does( ui_key::w, "" ) && rig.m_panel.showing( );

			return all_checks( "workshop finish keys", { opens, closes, none } );
		}

		// the map after this one in the page's list: one that isn't on this PC says so, and one that is starts.
		bool test_workshop_finish_next( ) {
			panel_rig_t rig;
			rig.m_state.m_map[ 0 ] = '\0';
			rig.add_own( "1001", "map" );

			if( !rig.install( ) || !rig.open( ) )
				return false;

			rig.m_screen.key( ui_key::enter );
			copy_text( rig.m_state.m_map, "workshop/1001/map" );
			const bool away = rig.key_does( ui_key::n, "" ) && !rig.shown( ).m_has_next &&
			                  text_is( rig.shown( ).m_next_note, "The next map isn't on this PC yet: Map 2" ) &&
			                  rig.toasted( "The next map isn't on this PC yet: Map 2" );

			// the panel stays until this map goes.
			rig.add_own( "1002", "map" );
			const bool here = rig.read_folders( ) && rig.key_does( ui_key::n, "gameui_hide;disconnect; map workshop/1002/map;" ) &&
			                  rig.m_panel.showing( ) && rig.m_panel.holding( );

			return all_checks( "workshop finish next", { away, here } );
		}

		// the panel says the map's name once Steam gave one, else its file's.
		bool test_workshop_finish_name( ) {
			panel_rig_t rig;
			if( !rig.install( ) || !rig.connect( ) )
				return false;

			workshop::map_t known;
			known.m_id   = workshop::map_number( first_map );
			known.m_name = "Laser Relay";
			rig.add_own( "1789036384593120", "1737396944" );
			rig.read_folders( );
			rig.m_here.learn( known );

			workshop::result_t other = finished( );
			copy_text( other.m_map, "workshop/42/my_map" );

			return rig.m_panel.open( finished( ) ) && text_is( rig.shown( ).m_name, "Laser Relay" ) &&
			       rig.m_panel.open( other ) && text_is( rig.shown( ).m_name, "my_map" );
		}

		// nothing behind it but a black picture: only the buttons that do something close it.
		bool test_workshop_finish_over_black( ) {
			panel_rig_t rig;
			rig.install( );
			workshop::result_t result = finished( );
			result.m_can_go_on        = false;

			rig.m_panel.open( result );
			rig.m_panel.key( ui_key::escape );
			rig.m_panel.key( ui_key::escape );
			const bool stays = rig.m_panel.showing( ) && rig.m_panel.holding( ) && rig.commands( ) == "gameui_activate;";

			// not even the game running on without it, as after a second Esc that the engine took.
			rig.m_pause.set_paused( true );
			rig.frame( );
			rig.m_pause.set_paused( false );
			rig.frame( );
			const bool runs_on = rig.m_panel.showing( ) && !rig.m_panel.holding( );

			// a restart may still be cancelled in the pre-run check, so it stays until the map goes, with its pause.
			rig.m_panel.close( );
			rig.m_panel.open( result );
			rig.m_panel.key( ui_key::r );
			const bool waits = rig.m_panel.showing( ) && rig.m_panel.holding( ) &&
			                   rig.commands( ) == "gameui_activate;gameui_hide;restart_level;";

			rig.m_state.m_loading = true;
			rig.frame( );
			rig.m_state.m_loading = false;
			const bool restart    = waits && !rig.m_panel.showing( );

			// a Back that didn't work leaves it there, still holding the pause.
			rig.m_panel.open( result );
			rig.m_client.game( ).m_takes_commands = false;
			rig.m_panel.key( ui_key::b );
			const bool refused = rig.m_panel.showing( ) && rig.m_panel.holding( ) && rig.commands( ) == "gameui_activate;" &&
			                     rig.toasted( "Couldn't leave the map" );

			return all_checks( "workshop finish over black", { stays, runs_on, restart, refused } );
		}

		// what else ends the panel, and that no pause is ended twice.
		bool test_workshop_finish_endings( ) {
			panel_rig_t rig;
			const bool  uninstalled = !rig.m_panel.open( finished( ) ) && !rig.m_panel.showing( );
			rig.install( );
			const std::size_t quiet = rig.frame_listeners( );

			// the map loads: its pause went with it.
			rig.m_panel.open( finished( ) );
			rig.m_state.m_loading = true;
			rig.frame( );
			rig.m_state.m_loading = false;
			const bool loads      = !rig.m_panel.showing( ) && !rig.m_panel.holding( ) && rig.commands( ) == "gameui_activate;";

			// the pause ends without it, once it began.
			rig.m_panel.open( finished( ) );
			rig.frame( );
			const bool waits = rig.m_panel.showing( );
			rig.m_pause.set_paused( true );
			rig.frame( );
			rig.m_pause.set_paused( false );
			rig.frame( );
			const bool elsewhere = waits && !rig.m_panel.showing( ) && rig.commands( ) == "gameui_activate;";

			// a game that can't pause runs on behind it.
			rig.m_client.game( ).m_takes_commands = false;
			rig.m_panel.open( finished( ) );
			rig.m_client.game( ).m_takes_commands = true;
			const bool unpaused                   = rig.m_panel.showing( ) && !rig.m_panel.holding( );
			rig.m_panel.key( ui_key::escape );
			const bool runs = unpaused && !rig.m_panel.showing( ) && rig.commands( ).empty( );

			// the client goes while it is open: nothing listens any more.
			rig.m_panel.open( finished( ) );
			rig.m_panel.remove( );
			const bool removed = !rig.m_panel.showing( ) && rig.frame_listeners( ) == quiet;

			return all_checks( "workshop finish endings", { uninstalled, loads, elsewhere, runs, removed } );
		}

		// the run and its panel: the end pauses the game, Keep playing lets the map's own exit run, and its black
		// picture brings the same result back.
		bool test_workshop_finish_comes_back( ) {
			workshop_rig_t                 rig;
			const FakePause                pause{ rig.m_client.client( ) };
			workshop::FinishScreen&        panel = rig.m_panel;
			const workshop::finish_view_t& view  = shown_finish( panel );
			rig.m_closes                         = false;

			rig.start( 70 );
			rig.frame( 80, far_away );
			rig.relay( 1070 );
			const bool opens = panel.showing( ) && view.m_can_go_on;
			panel.key( ui_key::escape );
			const bool plays = !panel.showing( ) && !panel.holding( );

			rig.fade( 1172 );
			rig.way_out( 1192 );
			const bool back = panel.showing( ) && panel.holding( ) && !view.m_can_go_on && text_is( view.m_time, "16.66" ) &&
			                  view.m_new_pb;

			// a text after it changes the panel that is there.
			rig.text( 1198 );
			const std::vector< std::string > pauses{ "gameui_activate", "gameui_hide", "gameui_activate" };
			const bool                       same = panel.showing( ) && rig.m_game.m_commands == pauses;

			return all_checks( "workshop finish comes back", { opens, plays, back, same } );
		}

		// the time is kept without the panel too: its document or the whole UI missing.
		bool test_workshop_finish_missing( ) {
			workshop_rig_t rig;
			rig.m_panel.remove( );
			rig.play( 1000 );

			return !rig.m_panel.showing( ) && rig.stored( ).m_pb_ticks == 1000;
		}

		constexpr test_t tests[]{
		    { "workshop signs", test_workshop_signs },
		    { "workshop other inputs", test_workshop_other_inputs },
		    { "workshop first end", test_workshop_first_end },
		    { "workshop start reach", test_workshop_start_reach },
		    { "workshop tries", test_workshop_tries },
		    { "workshop from a save", test_workshop_from_save },
		    { "workshop savestate", test_workshop_savestate },
		    { "workshop not counting", test_workshop_not_counting },
		    { "workshop pb", test_workshop_pb },
		    { "workshop untimed", test_workshop_untimed },
		    { "workshop coop host", test_workshop_coop_host },
		    { "workshop coop guest", test_workshop_coop_guest },
		    { "workshop demo between", test_workshop_demo_between },
		    { "workshop no room", test_workshop_no_room },
		    { "workshop change of level", test_workshop_change_level },
		    { "workshop can go on", test_workshop_can_go_on },
		    { "workshop way out", test_workshop_way_out },
		    { "workshop finish times", test_workshop_finish_times },
		    { "workshop finish not saved", test_workshop_finish_not_saved },
		    { "workshop finish keys", test_workshop_finish_keys },
		    { "workshop finish next", test_workshop_finish_next },
		    { "workshop finish name", test_workshop_finish_name },
		    { "workshop finish over black", test_workshop_finish_over_black },
		    { "workshop finish endings", test_workshop_finish_endings },
		    { "workshop finish comes back", test_workshop_finish_comes_back },
		    { "workshop finish missing", test_workshop_finish_missing },
		};
	}

	const add_tests_t add{ tests };
}
