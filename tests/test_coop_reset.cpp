// resetting coop progress: the game's calls, the wait for it and the lobby's button.

#include "coop/coop_lobby_screen.h"
#include "coop/test_session.h"
#include "coop_lobby_test_support.h"
#include "events.h"
#include "fake_object.h"
#include "game_state.h"
#include "match_lobby.h"
#include "report_test_support.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace p2sr::tests {
	namespace {
		// the partners' Steam IDs.
		constexpr std::uint64_t atlas{ 76561190000000001 };
		constexpr std::uint64_t p_body{ 76561190000000002 };

		// the game as the reset pass sees it: this game hosts a coop map with
		// its partner in it, or the menu.
		void host_map( game_state_t& game, const char* map, bool partner ) {
			copy_text( game.m_map, map );
			game.m_loading         = false;
			game.m_server_visible  = true;
			game.m_coop_role       = coop_role_t::host;
			game.m_partner.m_known = partner;
		}

		void at_menu( game_state_t& game ) {
			game             = { };
			game.m_coop_role = coop_role_t::none;
		}

		// the partner is done loading, too.
		void both_in( Events& events ) {
			events.dispatch( coop_level_resume_event_t{ "mp_coop_start", 0 } );
		}

		// frames of seconds each, as the game would send them.
		void run_frames( Events& events, game_state_t& game, std::size_t count, float seconds ) {
			for( std::size_t frame = 0; frame < count; ++frame )
				events.dispatch( frame_event_t{ frame + 1, seconds, &game } );
		}

		// logs a command and takes it.
		bool append_line( void* context, const char* line ) {
			*static_cast< std::string* >( context ) += std::string( line ) + " ";
			return true;
		}

		// records each flag set.
		bool log_global( void* context, const char* name, std::int32_t counter ) {
			*static_cast< std::string* >( context ) += std::string( name ) + "=" + std::to_string( counter ) + " ";
			return true;
		}

		// one flag fails to set.
		bool fail_one_global( void* context, const char* name, std::int32_t ) {
			*static_cast< std::string* >( context ) += "x";
			return std::string_view{ name } != "glados_spoken_flags1";
		}

		// no command runs.
		bool refuse_command( void* context, const char* ) {
			*static_cast< std::string* >( context ) += "refused ";
			return false;
		}

		// the reset on the host's server: the two commands, then every
		// dialogue flag back to 0; a missing or failing setter keeps them but
		// still resets progress; a refused command stops before the flags.
		bool test_reset_progress_calls( ) {
			std::string               log;
			coop_lobby::LastReset     last;
			coop_lobby::reset_calls_t calls{ };
			calls.m_context = &log;
			calls.m_command = append_line;

			// without the globals call the commands run, the dialogue is kept.
			const bool kept_without = coop_lobby::reset_progress( calls, last ) ==
			                              coop_lobby::reset_result_t::dialogue_kept &&
			                          log == "mp_mark_all_maps_incomplete mp_lock_all_taunts ";

			// with it, every flag goes back to 0.
			log.clear( );
			calls.m_set_global = log_global;

			const bool done =
			    coop_lobby::reset_progress( calls, last ) == coop_lobby::reset_result_t::done &&
			    log == "mp_mark_all_maps_incomplete mp_lock_all_taunts glados_spoken_flags0=0 glados_spoken_flags1=0 "
			           "glados_spoken_flags2=0 glados_spoken_flags3=0 have_seen_dlc_tubes_reveal=0 ";

			// one state missing: the rest still clear.
			log.clear( );
			calls.m_set_global = fail_one_global;

			// one fails: partly done.
			const bool partial = coop_lobby::reset_progress( calls, last ) == coop_lobby::reset_result_t::dialogue_kept &&
			                     log == "mp_mark_all_maps_incomplete mp_lock_all_taunts xxxxx";

			// a refused command stops before the flags.
			log.clear( );
			calls.m_command = refuse_command;

			const bool refused = coop_lobby::reset_progress( calls, last ) == coop_lobby::reset_result_t::refused &&
			                     log == "refused ";

			return kept_without && done && partial && refused;
		}

		// what the wait reads of the game.
		struct wait_game_t {
			coop_lobby::coop_progress_t m_progress{ coop_lobby::coop_progress_t::kept };
			std::uint32_t               m_asked{ };
			std::uint32_t               m_answered{ };
		};

		// asking the partner is recorded.
		bool ask_partner( void* context, std::uint32_t request ) {
			static_cast< wait_game_t* >( context )->m_asked = request;
			return true;
		}

		// frames of 1/64 s until the wait is over; -1 when it never is.
		std::int32_t frames_until_over( coop_lobby::ResetWait& wait, const coop_lobby::reset_wait_calls_t& calls,
		                                coop_partner_t partner, std::int32_t cleared_at, std::int32_t answer_at ) {
			wait_game_t& game = *static_cast< wait_game_t* >( calls.m_context );
			game              = { };
			wait.begin( );

			for( std::int32_t frame = 0; frame < 2000; ++frame ) {
				if( frame == cleared_at )
					game.m_progress = coop_lobby::coop_progress_t::cleared;

				if( frame == answer_at )
					game.m_answered = game.m_asked;

				if( wait.frame( calls, partner, 1.0f / 64.0f ) )
					return frame + 1;
			}

			return -1;
		}

		// the wait after the reset: over as soon as this player's
		// progress reads as cleared and a client partner confirmed; a fixed
		// time only where nothing can be read or nobody answers.
		bool test_reset_wait( ) {
			wait_game_t                    game;
			coop_lobby::reset_wait_calls_t calls{ };
			calls.m_progress  = []( void* context ) { return static_cast< wait_game_t* >( context )->m_progress; };
			calls.m_send      = ask_partner;
			calls.m_confirmed = []( void* context, std::uint32_t request ) {
				return static_cast< wait_game_t* >( context )->m_answered == request;
			};
			calls.m_context = &game;
			coop_lobby::ResetWait wait;

			// split screen: the frame the progress is cleared, but never
			// before the messages can be out, nor much later than a second.
			const bool split = frames_until_over( wait, calls, coop_partner_t::splitscreen, 20, -1 ) == 21 &&
			                   frames_until_over( wait, calls, coop_partner_t::splitscreen, 0, -1 ) == 7 &&
			                   frames_until_over( wait, calls, coop_partner_t::splitscreen, -1, -1 ) == 64;

			// a client partner: both, whichever is last; without an answer the limit.
			const bool client = frames_until_over( wait, calls, coop_partner_t::p2sr, 20, 30 ) == 31 &&
			                    wait.confirmed( ) &&
			                    frames_until_over( wait, calls, coop_partner_t::p2sr, 30, 20 ) == 31 &&
			                    frames_until_over( wait, calls, coop_partner_t::p2sr, 20, -1 ) == 12 * 64 &&
			                    !wait.confirmed( );

			// a stock partner can't answer, so its game gets the fixed time.
			const bool stock = frames_until_over( wait, calls, coop_partner_t::stock, 0, -1 ) == 64;

			// the frame that queued the game's commands asks nothing: their messages go first.
			wait.begin( );
			game.m_asked = 0;
			wait.frame( calls, coop_partner_t::p2sr, 1.0f / 64.0f );
			const bool commands_first = game.m_asked == 0;
			wait.frame( calls, coop_partner_t::p2sr, 1.0f / 64.0f );
			const bool then_asks = game.m_asked == wait.request( );

			// an answer shows that the messages are out.
			game.m_progress   = coop_lobby::coop_progress_t::cleared;
			game.m_answered   = game.m_asked;
			const bool prompt = wait.frame( calls, coop_partner_t::p2sr, 1.0f / 64.0f );

			// a late answer to the wait before this one doesn't count.
			const std::uint32_t old = wait.request( );
			wait.begin( );
			game.m_answered  = old;
			const bool fresh = wait.request( ) != old && !wait.frame( calls, coop_partner_t::p2sr, 2.0f ) &&
			                   !wait.confirmed( );

			return split && client && stock && commands_first && then_asks && prompt && fresh;
		}

		// the game's own MP.complete values: counted over the title's
		// description, other values skipped; -1 without them or a player.
		bool test_maps_complete( ) {
			fake_object_t player;
			player.m_table[ 5 ] = reinterpret_cast< void* >( &note1< 5 > );
			std::uint8_t block[ 4 ]{ };
			player.m_results[ 5 ] = block;
			auto* local           = reinterpret_cast< sdk::IPlayerLocal* >( &player );

			// save fields with the coop ones.
			using field_t = sdk::TitleDataFieldsDescription_t;
			const field_t fields[]{ { "CFG.sys.volume", field_t::DB_TD1, field_t::DT_U8, 0 },
			                        { "MP.complete.mp_coop_start", field_t::DB_TD2, field_t::single_bit, 8 },
			                        { "MP.complete.mp_coop_doors", field_t::DB_TD2, field_t::single_bit, 17 },
			                        { "MP.taunt", field_t::DB_TD2, field_t::single_bit, 9 },
			                        { "MP.complete.mp_coop_credits", field_t::DB_TD2, field_t::single_bit, 18 },
			                        { "MP.complete.mp_coop_lobby_3", field_t::DB_TD2, field_t::single_bit, 19 },
			                        {} };

			const bool none = MatchLobby::maps_complete( fields, local ) == 0 && player.m_slot == 5 &&
			                  player.m_argument == reinterpret_cast< void* >( static_cast< std::uintptr_t >( 1 ) );
			block[ 1 ]       = 0x02;
			const bool other = MatchLobby::maps_complete( fields, local ) == 0;

			// the credits and the hub stay complete through the game's own reset, so they don't count.
			block[ 2 ]         = 0x0c;
			const bool outside = MatchLobby::maps_complete( fields, local ) == 0;

			block[ 1 ]      = 0x01;
			block[ 2 ]      = 0x02;
			const bool both = MatchLobby::maps_complete( fields, local ) == 2;

			// no description, player or fields: unknown.
			const field_t without[]{ { "CFG.sys.volume", field_t::DB_TD1, field_t::DT_U8, 0 }, {} };
			const field_t wide[]{ { "MP.complete.mp_coop_start", field_t::DB_TD2, field_t::DT_U8, 1 }, {} };
			const bool    unknown = MatchLobby::maps_complete( nullptr, local ) == -1 &&
			                     MatchLobby::maps_complete( fields, nullptr ) == -1 &&
			                     MatchLobby::maps_complete( without, local ) == -1 &&
			                     MatchLobby::maps_complete( wide, local ) == -1;
			player.m_results[ 5 ] = nullptr;

			return none && other && outside && both && unknown && MatchLobby::maps_complete( fields, local ) == -1;
		}

		// leaving and sending are logged.
		bool append_menu( void* context ) {
			*static_cast< std::string* >( context ) += "menu ";
			return true;
		}

		bool append_ask( void* context, std::uint32_t request ) {
			*static_cast< std::string* >( context ) += "ask:" + std::to_string( request ) + " ";
			return true;
		}

		// the first request a client partner was asked, which it then confirms.
		std::uint32_t first_request{ };

		bool confirms_first( void*, std::uint32_t request ) {
			return request == first_request;
		}

		// the reset pass and what it ran.
		struct reset_rig_t {
			std::string                 m_log;
			coop_lobby::reset_actions_t m_actions{ };
			coop_lobby::ProgressReset   m_reset;
		};

		// it waits for the map and the partner, then runs the commands.
		bool reset_waits_and_runs( reset_rig_t& rig, coop_lobby::reset_frame_t& frame ) {
			std::string&               log   = rig.m_log;
			coop_lobby::ProgressReset& reset = rig.m_reset;

			// loading, then the map without the partner, then with it.
			const bool begun = reset.begin( no_partner ) && !reset.begin( no_partner ) &&
			                   reset.phase( ) == coop_lobby::reset_phase_t::loading;
			reset.frame( frame );
			frame.m_host_in_map = true;
			reset.frame( frame );
			const bool waits        = log.empty( ) && reset.phase( ) == coop_lobby::reset_phase_t::loading;
			frame.m_partner_present = true;
			reset.frame( frame );
			const bool ran = log == "mp_mark_all_maps_incomplete mp_lock_all_taunts " &&
			                 reset.phase( ) == coop_lobby::reset_phase_t::settling &&
			                 reset.you( ) == coop_lobby::reset_mark_t::none;

			return begun && waits && ran;
		}

		// a client partner is asked and waited for, then the menu.
		bool reset_asks_partner( reset_rig_t& rig, coop_lobby::reset_frame_t& frame ) {
			std::string&                 log     = rig.m_log;
			coop_lobby::reset_actions_t& actions = rig.m_actions;
			coop_lobby::ProgressReset&   reset   = rig.m_reset;

			// a client partner: asked once, waited for, then the menu.
			frame.m_partner = coop_partner_t::p2sr;
			reset.frame( frame );
			reset.frame( frame );
			reset.frame( frame );

			first_request           = reset.request( );
			const std::string ask   = "ask:" + std::to_string( first_request ) + " ";
			const bool        asked = first_request != 0 && log.find( ask ) != std::string::npos &&
			                   log.find( "ask:", log.find( ask ) + 1 ) == std::string::npos &&
			                   reset.phase( ) == coop_lobby::reset_phase_t::settling;
			actions.m_context   = &log;
			actions.m_confirmed = confirms_first;
			reset.set_actions( actions );
			reset.frame( frame );
			const bool left = reset.phase( ) == coop_lobby::reset_phase_t::leaving &&
			                  log.find( "menu " ) != std::string::npos &&
			                  reset.partner( ) == coop_lobby::reset_mark_t::reset;
			frame.m_host_in_map = false;
			frame.m_at_menu     = true;
			const bool done     = reset.frame( frame ) && !reset.active( ) && !reset.failure( )[ 0 ];

			return asked && left && done;
		}

		// a stock or silent partner stays unconfirmed.
		bool reset_without_answer( reset_rig_t& rig ) {
			std::string&                 log     = rig.m_log;
			coop_lobby::reset_actions_t& actions = rig.m_actions;
			coop_lobby::ProgressReset&   reset   = rig.m_reset;
			coop_lobby::reset_frame_t    frame{ };

			// a stock partner: no ask, unconfirmed after a moment.
			log.clear( );
			reset.begin( no_partner );
			frame = { true, true, false, coop_partner_t::stock, 0.6f };
			reset.frame( frame );
			reset.frame( frame );
			reset.frame( frame );
			const bool stock = log == "mp_mark_all_maps_incomplete mp_lock_all_taunts menu " &&
			                   reset.partner( ) == coop_lobby::reset_mark_t::unconfirmed &&
			                   reset.request( ) != first_request;
			frame.m_at_menu = true;
			reset.frame( frame );

			// a client partner that never answers: unconfirmed after the wait.
			log.clear( );
			actions.m_confirmed = nullptr;
			reset.set_actions( actions );
			reset.begin( no_partner );
			frame = { true, true, false, coop_partner_t::p2sr, 1.0f };

			// run until it leaves.
			for( int at = 0; at < 14 && reset.phase( ) != coop_lobby::reset_phase_t::leaving; ++at )
				reset.frame( frame );

			const bool silent = reset.partner( ) == coop_lobby::reset_mark_t::unconfirmed &&
			                    log.find( "menu " ) != std::string::npos;
			frame.m_at_menu = true;
			reset.frame( frame );

			return stock && silent;
		}

		// a map that never comes fails it.
		bool reset_fails_without_map( reset_rig_t& rig ) {
			std::string&               log   = rig.m_log;
			coop_lobby::ProgressReset& reset = rig.m_reset;
			coop_lobby::reset_frame_t  frame{ };

			// the map never loads: it fails and says why, nothing ran.
			log.clear( );
			reset.begin( no_partner );
			frame = { false, false, false, coop_partner_t::p2sr, 10.0f };

			// run until it ends.
			bool ended = false;
			for( int at = 0; at < 10 && !ended; ++at )
				ended = reset.frame( frame );

			const bool failed = ended && !reset.active( ) && reset.failure( )[ 0 ] && log.empty( );

			return failed;
		}

		// the marks, and what the screen says.
		bool reset_marks_and_words( reset_rig_t& rig ) {
			coop_lobby::ProgressReset& reset = rig.m_reset;

			// a guest's host reset it; a run starting clears the marks.
			reset.reset_by_host( coop_lobby::coop_progress_t::cleared, atlas );
			const bool guest = reset.you( ) == coop_lobby::reset_mark_t::reset &&
			                   reset.partner( ) == coop_lobby::reset_mark_t::reset;
			reset.run_started( no_partner );
			const bool cleared = reset.you( ) == coop_lobby::reset_mark_t::none &&
			                     reset.partner( ) == coop_lobby::reset_mark_t::none;

			// a guest whose own progress still shows maps isn't reset, whatever the host's game did.
			reset.reset_by_host( coop_lobby::coop_progress_t::kept, atlas );
			const bool kept = reset.you( ) == coop_lobby::reset_mark_t::kept &&
			                  text_is( coop_lobby::reset_status_text( false, reset.you( ), reset.partner( ), true ),
			                           "Your progress still shows completed maps. Ask the host to reset again" );
			reset.run_started( no_partner );

			// a silent partner might run the client too.
			const bool words = text_is( coop_lobby::reset_notice( coop_lobby::reset_mark_t::unconfirmed, true ),
			                            "Your progress is reset. Couldn't confirm your partner's progress" ) &&
			                   text_is( coop_lobby::reset_notice( coop_lobby::reset_mark_t::reset, true ),
			                            "Coop progress reset for both of you" ) &&
			                   text_is( coop_lobby::reset_status_text( false, coop_lobby::reset_mark_t::none,
			                                                           coop_lobby::reset_mark_t::none, false ),
			                            "Not reset since the last run: online runs start from reset progress" ) &&
			                   text_is( coop_lobby::reset_status_text( false, coop_lobby::reset_mark_t::reset,
			                                                           coop_lobby::reset_mark_t::reset, true ),
			                            "Reset by the host, for both of you" );

			return guest && cleared && kept && words;
		}

		// the reset pass alone: it waits for map and partner, runs the two commands, waits for a client
		// partner's answer, then goes to the menu. a map that never comes fails it.
		bool test_progress_reset( ) {
			reset_rig_t rig;
			rig.m_actions.m_context   = &rig.m_log;
			rig.m_actions.m_command   = append_line;
			rig.m_actions.m_leave_map = append_menu;
			rig.m_actions.m_send      = append_ask;

			// nothing to begin without actions.
			const bool bare = !rig.m_reset.begin( no_partner );
			rig.m_reset.set_actions( rig.m_actions );

			// the first two passes share the frame.
			coop_lobby::reset_frame_t frame{ false, false, false, coop_partner_t::unknown, 0.5f };

			return bare && reset_waits_and_runs( rig, frame ) && reset_asks_partner( rig, frame ) &&
			       reset_without_answer( rig ) && reset_fails_without_map( rig ) && reset_marks_and_words( rig );
		}

		// a timeout ends the pass. only the local readback can confirm this player's progress.
		bool test_reset_readback( ) {
			using coop_lobby::coop_progress_t;
			using coop_lobby::reset_mark_t;
			reset_rig_t rig;
			rig.m_actions.m_context   = &rig.m_log;
			rig.m_actions.m_command   = append_line;
			rig.m_actions.m_leave_map = append_menu;
			rig.m_actions.m_progress  = []( void* ) { return coop_progress_t::kept; };
			rig.m_reset.reset_by_host( coop_progress_t::cleared, atlas );

			for( reset_mark_t expected : { reset_mark_t::kept, reset_mark_t::unconfirmed, reset_mark_t::reset } ) {
				rig.m_reset.set_actions( rig.m_actions );
				if( !rig.m_reset.begin( no_partner ) || rig.m_reset.you( ) != reset_mark_t::none )
					return false;

				coop_lobby::reset_frame_t frame{ true, true, false, coop_partner_t::stock, 1.0f };
				rig.m_reset.frame( frame );
				rig.m_reset.frame( frame );
				frame.m_at_menu = true;
				if( !rig.m_reset.frame( frame ) || rig.m_reset.you( ) != expected ||
				    rig.m_reset.partner( ) != reset_mark_t::unconfirmed )
					return false;

				if( expected == reset_mark_t::kept )
					rig.m_actions.m_progress = nullptr;
				else
					rig.m_actions.m_progress = []( void* ) { return coop_progress_t::cleared; };
			}

			return true;
		}

		// only a campaign run has the step.
		bool reset_step_offered( screen_rig_t& rig ) {
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// a chamber has no reset step.
			const bool chamber = screen.open( "mp_coop_doors" ) && !screen.can_reset( ) && !screen.reset_progress( ) &&
			                     log.m_log == "host:mp_coop_doors ";
			screen.leave( );

			// a campaign run with a ready partner on the client.
			log.m_log           = "";
			const bool campaign = screen.open( "mp_coop_start", "Cooperative: All Main Courses" ) &&
			                      screen.can_reset( ) &&
			                      text_is( screen.reset_status( ),
			                               "Not reset since the last run: online runs start from reset progress" );
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			copy_text( log.m_state.m_partner_name, "Atlas" );
			screen.changed( );

			return chamber && campaign;
		}

		// the first press only asks; the second starts it.
		bool reset_asks_first( screen_rig_t& rig ) {
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// the first press only asks: nothing runs until the second. Cancel
			// and Escape take the question back, and Escape doesn't leave then.
			log.m_log          = "";
			const bool confirm = !screen.reset_progress( ) && screen.confirming( ) && log.m_log.empty( ) &&
			                     !screen.progress( ).active( );
			screen.cancel_reset( );
			const bool cancelled = !screen.confirming( ) && log.m_log.empty( );
			screen.reset_progress( );
			screen.key( ui_key::escape );
			const bool escaped = !screen.confirming( ) && screen.showing( ) && log.m_log.empty( ) &&
			                     !screen.progress( ).active( );

			// asked again from the start: a cancelled question doesn't carry over.
			const bool asks_again = !screen.reset_progress( ) && screen.confirming( ) && log.m_log.empty( );
			const bool started    = screen.reset_progress( ) && !screen.confirming( ) && log.m_log == "start " &&
			                     !screen.can_reset( ) && screen.progress( ).active( ) &&
			                     text_is( screen.reset_status( ),
			                              "Resetting: the run's first map loads" );
			const bool once = !screen.reset_progress( );

			return confirm && cancelled && escaped && asks_again && started && once;
		}

		// both are reset, the lobby comes back, and the next map clears the marks.
		bool reset_runs_for_both( screen_rig_t& rig ) {
			Events&                      events = rig.m_events;
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// the map loads for both: the host's server resets them, the partner's client confirms.
			game.m_loading = true;
			run_frames( events, game, 2, 0.1f );
			host_map( game, "mp_coop_start", true );
			log.m_state.m_phase = lobby_phase_t::game;
			run_frames( events, game, 20, 0.1f );
			const bool waits = log.m_log == "start ";
			both_in( events );
			run_frames( events, game, 1, 0.1f );
			const bool ran  = log.m_log == "start cmd:mp_mark_all_maps_incomplete cmd:mp_lock_all_taunts ";
			log.m_confirmed = true;
			run_frames( events, game, 12, 0.1f );
			const bool asked = log.m_log.find( "ask:" + std::to_string( screen.progress( ).request( ) ) + " " ) !=
			                       std::string::npos &&
			                   log.m_log.find( "menu " ) != std::string::npos;

			// back at the menu: the run is hosted again and Atlas invited again.
			at_menu( game );
			log.m_state.m_phase = lobby_phase_t::lobby;
			run_frames( events, game, 1, 0.1f );
			const bool again =
			    log.m_log.find( "host:mp_coop_start:campaign ", log.m_log.find( "menu " ) ) != std::string::npos &&
			    log.m_log.find( "invite:7 " ) != std::string::npos && screen.showing( ) &&
			    !screen.progress( ).active( ) && screen.progress( ).you( ) == coop_lobby::reset_mark_t::reset &&
			    screen.progress( ).partner( ) == coop_lobby::reset_mark_t::reset &&
			    text_is( screen.reset_status( ), "Reset for both of you" ) &&
			    text_is( screen.campaign_label( ), "Campaign run: Cooperative: All Main Courses" );

			// Start then; the run's map loading clears the marks.
			log.m_log        = "";
			const bool start = screen.primary( ) && log.m_log == "start ";
			events.dispatch( map_loaded_event_t{ "mp_coop_start" } );
			const bool fresh = screen.progress( ).you( ) == coop_lobby::reset_mark_t::none;

			// without a reset Start asks, and Start anyway starts. only Start's own question offers that.
			log.m_log         = "";
			const bool asks   = !screen.primary( ) && screen.confirming( ) && log.m_log.empty( );
			const bool anyway = screen.start_anyway( ) && !screen.confirming( ) && log.m_log == "start ";
			const bool refuse = !screen.start_anyway( ) && !screen.reset_progress( ) && !screen.start_anyway( );
			screen.leave( );

			return waits && ran && asked && again && start && fresh && asks && anyway && refuse;
		}

		// alone it resets in a splitscreen game.
		bool reset_alone( screen_rig_t& rig ) {
			Events&                      events = rig.m_events;
			game_state_t&                game   = rig.m_game;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// alone: a splitscreen game of its own; nobody to invite again.
			log.m_log = "";
			screen.open( "mp_coop_start", "Cooperative: All Main Courses" );
			log.m_log        = "";
			const bool alone = !screen.reset_progress( ) && log.m_log.empty( ) && screen.reset_progress( ) &&
			                   log.m_log == "leave cmd:ss_map mp_coop_start ";
			host_map( game, "mp_coop_start", false );
			run_frames( events, game, 15, 0.1f );
			at_menu( game );
			run_frames( events, game, 1, 0.1f );
			const bool own = log.m_log.find( "cmd:mp_lock_all_taunts menu " ) != std::string::npos &&
			                 log.m_log.find( "invite:" ) == std::string::npos &&
			                 screen.progress( ).you( ) == coop_lobby::reset_mark_t::reset &&
			                 screen.progress( ).partner( ) == coop_lobby::reset_mark_t::none &&
			                 text_is( screen.reset_status( ),
			                          "Yours is reset, your partner's isn't: reset again with them in the lobby" );

			return own && alone;
		}

		// a reset counts only for the partner who was there: whoever joins later isn't reset by it.
		bool reset_before_the_partner( screen_rig_t& rig ) {
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// reset alone, then the partner joins: Start asks, and Reset for everyone resets with them.
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			copy_text( log.m_state.m_partner_name, "Atlas" );
			screen.changed( );
			log.m_log       = "";
			const bool asks = !screen.primary( ) && screen.confirming( ) && log.m_log.empty( );
			const bool runs = screen.reset_progress( ) && screen.progress( ).active( ) && log.m_log == "start ";

			// the host's server resets both, and Atlas confirms.
			log.m_confirmed = true;
			host_map( rig.m_game, "mp_coop_start", true );
			both_in( rig.m_events );
			run_frames( rig.m_events, rig.m_game, 15, 0.1f );
			at_menu( rig.m_game );
			run_frames( rig.m_events, rig.m_game, 1, 0.1f );
			const bool both = text_is( screen.reset_status( ), "Reset for both of you" );

			// somebody else in Atlas's place wasn't there.
			copy_text( log.m_state.m_partner_name, "P-body" );
			screen.changed( );
			log.m_log          = "";
			const bool another = !screen.primary( ) && screen.confirming( ) && log.m_log.empty( );
			screen.cancel_reset( );

			// Practice needs no reset.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool practice = screen.primary( ) && log.m_log == "start ";
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			// Atlas again: the reset still counts, and the run starts at once.
			copy_text( log.m_state.m_partner_name, "Atlas" );
			screen.changed( );
			log.m_log        = "";
			const bool start = screen.primary( ) && log.m_log == "start ";
			screen.leave( );

			return asks && runs && both && another && practice && start;
		}

		// a stock partner's reset can't be confirmed, however often it is repeated: the run starts.
		bool reset_with_stock_partner( screen_rig_t& rig ) {
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// the lobby with them.
			screen.open( "mp_coop_start", "Cooperative: All Main Courses" );
			log.m_partner               = coop_partner_t::stock;
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			copy_text( log.m_state.m_partner_name, "Atlas" );
			screen.changed( );

			// the reset.
			screen.reset_progress( );
			screen.reset_progress( );
			host_map( rig.m_game, "mp_coop_start", true );
			both_in( rig.m_events );
			run_frames( rig.m_events, rig.m_game, 15, 0.1f );
			at_menu( rig.m_game );
			run_frames( rig.m_events, rig.m_game, 1, 0.1f );
			const bool open_part = screen.progress( ).partner( ) == coop_lobby::reset_mark_t::unconfirmed;

			log.m_log        = "";
			const bool start = screen.primary( ) && log.m_log == "start ";
			screen.leave( );

			return open_part && start;
		}

		bool log_restart( void* context ) {
			lobby_log_t::of( context ).m_log += "restart ";
			return true;
		}

		// a run with a partner starts again in the session it has: no menu, and nobody is invited again.
		bool test_reset_in_session( ) {
			screen_rig_t rig;
			auto         actions  = rig.m_log.actions( );
			actions.m_restart_run = &log_restart;

			rig.m_screen.switch_to( true );
			if( !rig.m_screen.install( { &rig.m_ui, &rig.m_events, &rig.m_game, actions, nullptr } ) )
				return false;

			// the run's lobby, with Atlas in it.
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;
			screen.open( "mp_coop_start", "Cooperative: All Main Courses" );
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			copy_text( log.m_state.m_partner_name, "Atlas" );
			screen.changed( );

			// the map loads, and the run starts again once Atlas is in, too.
			log.m_log = "";
			screen.reset_progress( );
			screen.reset_progress( );
			host_map( rig.m_game, "mp_coop_start", true );
			run_frames( rig.m_events, rig.m_game, 20, 0.1f );
			const bool waits = log.m_log == "start " && screen.progress( ).active( );
			both_in( rig.m_events );
			run_frames( rig.m_events, rig.m_game, 20, 0.1f );
			const bool restarts = log.m_log == "start restart " && !screen.progress( ).active( );

			// alone it resets in a splitscreen game, and the lobby comes back.
			at_menu( rig.m_game );
			log.m_state = { };
			screen.open( "mp_coop_start", "Cooperative: All Main Courses" );
			log.m_log = "";
			screen.reset_progress( );
			screen.reset_progress( );
			host_map( rig.m_game, "mp_coop_start", false );
			run_frames( rig.m_events, rig.m_game, 20, 0.1f );
			const bool alone = log.m_log.find( "restart " ) == std::string::npos &&
			                   log.m_log.find( "menu " ) != std::string::npos;
			screen.remove( );

			return waits && restarts && alone;
		}

		// a guest can't reset; its host's shows on it.
		bool reset_by_the_host( screen_rig_t& rig ) {
			Events&                      events = rig.m_events;
			lobby_log_t&                 log    = rig.m_log;
			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;

			// a guest can't; its host's reset shows on it.
			log.m_state                 = { };
			log.m_state.m_role          = lobby_role_t::guest;
			log.m_state.m_phase         = lobby_phase_t::lobby;
			log.m_state.m_partner       = true;
			log.m_state.m_partner_ready = true;
			copy_text( log.m_state.m_mode, "coop" );
			copy_text( log.m_state.m_map, "mp_coop_start" );
			events.dispatch( map_loaded_event_t{ "mp_coop_start" } );
			screen.changed( );
			log.m_log        = "";
			const bool guest = screen.showing( ) && !screen.can_reset( ) && !screen.reset_progress( ) &&
			                   !screen.confirming( ) && log.m_log.empty( );
			const bool cleared = screen.reset_by_host( true );
			const bool by_host = cleared && text_is( screen.reset_status( ), "Reset by the host, for both of you" );

			screen.remove( );
			return guest && by_host;
		}

		// the lobby's Reset progress step, campaign runs only: it asks first, resets both on the run's first
		// map and brings the lobby back. alone it resets in splitscreen; a guest is reset by its host.
		bool test_screen_reset( ) {
			screen_rig_t rig;

			// this game reports a successful reset.
			auto actions       = rig.m_log.actions( );
			actions.m_progress = []( void* ) { return coop_lobby::coop_progress_t::cleared; };
			rig.m_screen.switch_to( true );
			if( !rig.m_screen.install( { &rig.m_ui, &rig.m_events, &rig.m_game, actions, nullptr } ) )
				return false;

			return reset_step_offered( rig ) && reset_asks_first( rig ) && reset_runs_for_both( rig ) &&
			       reset_alone( rig ) && reset_before_the_partner( rig ) && reset_with_stock_partner( rig ) &&
			       reset_by_the_host( rig );
		}

		// what a guest's game shows after its host's reset, and whether the host's run goes on.
		coop_lobby::coop_progress_t guest_progress{ };
		bool                        guest_in_run{ };

		// a guest hears of its host's reset once its game shows it, or at the last look. the run that began in that level
		// takes nothing of it along into the next one.
		bool test_guest_reset( ) {
			screen_rig_t rig;
			auto         actions = rig.m_log.actions( );
			actions.m_progress   = []( void* ) { return guest_progress; };
			actions.m_in_run     = []( void* ) { return guest_in_run; };
			rig.m_screen.switch_to( true );

			if( !rig.m_screen.install( { &rig.m_ui, &rig.m_events, &rig.m_game, actions, nullptr } ) )
				return false;

			coop_lobby::CoopLobbyScreen& screen = rig.m_screen;
			rig.m_game.m_coop_role              = coop_role_t::guest;

			// the new values aren't there yet.
			guest_progress     = coop_lobby::coop_progress_t::kept;
			const bool waits   = !screen.reset_by_host( false ) && screen.progress( ).you( ) == coop_lobby::reset_mark_t::none;
			const bool too_old = !screen.reset_by_host( true ) && screen.progress( ).you( ) == coop_lobby::reset_mark_t::kept;

			// they are.
			guest_progress     = coop_lobby::coop_progress_t::cleared;
			const bool cleared = screen.reset_by_host( false ) &&
			                     states_of( screen )[ "coop_progress_reset" ] == "idle own=reset partner=unknown failed=off";

			// the next level of the run that began there.
			guest_in_run = true;
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_lobby_3" } );
			const bool later = states_of( screen )[ "coop_progress_reset" ] == "idle own=unknown partner=unknown failed=off";

			screen.remove( );
			return waits && too_old && cleared && later;
		}

		// a lobby for a campaign run, with a setter that refuses one flag, no setter or one that takes all.
		void open_lobby( screen_rig_t& rig, bool ( *set_global )( void*, const char*, std::int32_t ) ) {
			auto actions         = rig.m_log.actions( );
			actions.m_progress   = []( void* ) { return coop_lobby::coop_progress_t::cleared; };
			actions.m_set_global = set_global;

			rig.m_screen.remove( );
			rig.m_screen.install( { &rig.m_ui, &rig.m_events, &rig.m_game, actions, nullptr } );
			rig.m_screen.open( "mp_coop_start", "Cooperative: All Main Courses" );
		}

		// the lobby's pass on the host, long enough for a silent partner.
		void reset_in_lobby( screen_rig_t& rig ) {
			// the first press asks.
			rig.m_screen.reset_progress( );
			rig.m_screen.reset_progress( );

			// on the map, and back at the menu, where a wait for the partner ends first.
			host_map( rig.m_game, "mp_coop_start", true );
			both_in( rig.m_events );
			run_frames( rig.m_events, rig.m_game, 130, 0.1f );
			at_menu( rig.m_game );
			run_frames( rig.m_events, rig.m_game, 2, 0.1f );
		}

		// what a demo that opens on the next level has.
		states_t states_at_load( screen_rig_t& rig, coop_role_t role ) {
			host_map( rig.m_game, "mp_coop_start", true );
			rig.m_game.m_coop_role = role;
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_start" } );

			return states_of( rig.m_screen );
		}

		std::string dialogue_at_load( screen_rig_t& rig, coop_role_t role ) {
			return states_at_load( rig, role )[ "coop_dialogue_reset" ];
		}

		// the run's first demo has each flag's outcome, the next level's and a guest's have none, and every reset has its
		// own.
		bool test_dialogue_in_demos( ) {
			screen_rig_t rig;
			rig.m_screen.switch_to( true );

			// one is refused.
			const auto refuse_one = []( void*, const char* name, std::int32_t ) {
				return std::string_view{ name } != "glados_spoken_flags1";
			};

			open_lobby( rig, refuse_one );
			reset_in_lobby( rig );
			const std::string partial = dialogue_at_load( rig, coop_role_t::host );
			const bool        failed  = partial == "kept glados_spoken_flags0=cleared glados_spoken_flags1=failed "
			                                       "glados_spoken_flags2=cleared glados_spoken_flags3=cleared "
			                                       "have_seen_dlc_tubes_reveal=cleared";

			// the level after it had no reset.
			const std::string later   = dialogue_at_load( rig, coop_role_t::host );
			const std::string untried = "none glados_spoken_flags0=not_tried glados_spoken_flags1=not_tried "
			                            "glados_spoken_flags2=not_tried glados_spoken_flags3=not_tried "
			                            "have_seen_dlc_tubes_reveal=not_tried";

			// nothing can set them.
			open_lobby( rig, nullptr );
			reset_in_lobby( rig );
			const std::string missing     = dialogue_at_load( rig, coop_role_t::host );
			const bool        unavailable = missing.rfind( "kept glados_spoken_flags0=unavailable ", 0 ) == 0 &&
			                         missing.find( "cleared" ) == std::string::npos;

			// all of them, and then as a guest, whose own progress the host's reset cleared.
			open_lobby( rig, []( void*, const char*, std::int32_t ) { return true; } );
			reset_in_lobby( rig );
			const std::string every = dialogue_at_load( rig, coop_role_t::host );
			const bool        all   = every.rfind( "reset glados_spoken_flags0=cleared ", 0 ) == 0;
			const bool        guest = rig.m_screen.reset_by_host( true ) && dialogue_at_load( rig, coop_role_t::guest ) == "unknown";

			const bool passed = failed && later == untried && unavailable && all && guest;

			if( !passed )
				std::printf( "\n  %s\n  %s\n  %s\n  %s\n  guest=%d\n", partial.c_str( ), later.c_str( ),
				             missing.c_str( ), every.c_str( ), guest );

			rig.m_screen.remove( );
			return passed;
		}

		void join( screen_rig_t& rig, const char* partner, std::uint64_t id ) {
			rig.m_log.m_state.m_partner       = true;
			rig.m_log.m_state.m_partner_ready = true;
			rig.m_log.m_state.m_partner_id    = id;
			copy_text( rig.m_log.m_state.m_partner_name, partner );
			rig.m_screen.changed( );
		}

		// a reset with Atlas, whose client answers it or doesn't.
		void reset_with_atlas( screen_rig_t& rig, coop_partner_t client, bool answers ) {
			rig.m_log.m_partner   = client;
			rig.m_log.m_confirmed = answers;

			join( rig, "Atlas", atlas );
			reset_in_lobby( rig );
		}

		// the run's first demo, played with this partner after a reset that Atlas confirmed.
		std::string confirmed_then_with( screen_rig_t& rig, const char* partner, std::uint64_t id ) {
			reset_with_atlas( rig, coop_partner_t::p2sr, true );
			join( rig, partner, id );

			return states_at_load( rig, coop_role_t::host )[ "coop_progress_reset" ];
		}

		// the run's first demo says how the reset showed on both sides, for the partner who was there and for no later
		// level.
		bool test_progress_in_demos( ) {
			screen_rig_t rig;
			rig.m_screen.switch_to( true );
			open_lobby( rig, []( void*, const char*, std::int32_t ) { return true; } );

			// their client answers, and the next level had no reset.
			reset_with_atlas( rig, coop_partner_t::p2sr, true );
			states_t          answered = states_at_load( rig, coop_role_t::host );
			const std::string later    = states_at_load( rig, coop_role_t::host )[ "coop_progress_reset" ];

			// it stays silent, right after a reset it answered: only the partner's side differs.
			reset_with_atlas( rig, coop_partner_t::p2sr, true );
			reset_with_atlas( rig, coop_partner_t::p2sr, false );
			states_t silent = states_at_load( rig, coop_role_t::host );

			// the stock game can't be asked.
			reset_with_atlas( rig, coop_partner_t::stock, false );
			const std::string stock = states_at_load( rig, coop_role_t::host )[ "coop_progress_reset" ];

			// the run is with somebody else, who may have the same name. the name isn't who they are.
			const std::string other     = confirmed_then_with( rig, "P-body", p_body );
			const std::string same_name = confirmed_then_with( rig, "Atlas", p_body );
			const std::string renamed   = confirmed_then_with( rig, "Blue", atlas );
			const std::string left      = confirmed_then_with( rig, "", no_partner );

			// the session doesn't say who it is, then or at the reset already.
			const std::string untold = confirmed_then_with( rig, "Partner", unknown_partner );

			join( rig, "Partner", unknown_partner );
			reset_in_lobby( rig );
			const std::string never_told = states_at_load( rig, coop_role_t::host )[ "coop_progress_reset" ];

			// a guest that heard of no reset, and one whose host did it.
			const std::string unheard = states_at_load( rig, coop_role_t::guest )[ "coop_progress_reset" ];
			rig.m_screen.reset_by_host( true );
			const std::string guest = states_at_load( rig, coop_role_t::guest )[ "coop_progress_reset" ];

			rig.m_screen.remove( );

			const bool told = answered[ "coop_progress_reset" ] == "idle own=reset partner=answered failed=off" &&
			                  silent[ "coop_progress_reset" ] == "idle own=reset partner=no_answer failed=off" &&
			                  stock == "idle own=reset partner=not_asked failed=off" &&
			                  answered[ "coop_dialogue_reset" ] == silent[ "coop_dialogue_reset" ];

			const char* const nobodys = "idle own=reset partner=none failed=off";
			const char* const unknown = "idle own=reset partner=unknown failed=off";

			const bool dropped = later == "idle own=none partner=none failed=off" && other == nobodys && same_name == nobodys &&
			                     left == nobodys && untold == unknown && never_told == unknown;

			const bool kept = renamed == answered[ "coop_progress_reset" ];

			const bool as_guest = unheard == "idle own=unknown partner=unknown failed=off" &&
			                      guest == unknown;

			if( told && dropped && kept && as_guest )
				return true;

			for( const std::string& state : { answered[ "coop_progress_reset" ], silent[ "coop_progress_reset" ], stock, later,
			                                  other, same_name, renamed, left, untold, never_told, unheard, guest } )
				std::printf( "\n  %s", state.c_str( ) );

			return false;
		}

		// two copies' pretended progress: the game's own reset clears it, but for the maps that no reset reaches.
		bool test_pretended_progress( ) {
			coop_lobby::TestSession session;
			if( session.progress( ) != coop_lobby::coop_progress_t::unknown )
				return false;

			session.finish_maps( { "mp_coop_doors", "mp_coop_race_2", "mp_coop_credits" } );
			session.take_line( "PlayerLocal((>_<))::UpdatePlayerTitleData: MP.complete.mp_coop_doors = 0 (0x00)" );
			const bool half = session.progress( ) == coop_lobby::coop_progress_t::kept;

			session.take_line( "PlayerLocal((>_<))::UpdatePlayerTitleData: MP.complete.mp_coop_race_2 = 0 (0x00)" );
			const bool reset = session.progress( ) == coop_lobby::coop_progress_t::cleared;

			// a level's end finishes it again.
			session.take_line( "PlayerLocal((>_<))::UpdatePlayerTitleData: MP.complete.mp_coop_doors = 255 (0xFF)" );
			return half && reset && session.progress( ) == coop_lobby::coop_progress_t::kept;
		}

		constexpr test_t tests[]{
		    { "coop reset of a pretended progress", &test_pretended_progress },
		    { "coop progress reset", &test_progress_reset },
		    { "coop progress reset readback", &test_reset_readback },
		    { "coop progress reset wait", &test_reset_wait },
		    { "coop maps complete", &test_maps_complete },
		    { "coop progress reset calls", &test_reset_progress_calls },
		    { "coop lobby resets progress", &test_screen_reset },
		    { "coop lobby reset goes on in the session", &test_reset_in_session },
		    { "coop lobby hears of its host's reset", &test_guest_reset },
		    { "coop dialogue reset in demos", &test_dialogue_in_demos },
		    { "coop progress reset in demos", &test_progress_in_demos },
		};
	}

	const add_tests_t add{ tests };
}
