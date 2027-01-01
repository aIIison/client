#include "coop/coop_lobby_screen.h"
#include "coop_lobby_test_support.h"
#include "events.h"
#include "match_lobby_state.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <string>

// an online full game run that lost its partner: the lobby goes on with it in its level, or starts it over.
namespace p2sr::tests {
	namespace {
		constexpr const char* run_name{ "Cooperative: All Main Courses" };

		// the run that is under way.
		coop_lobby::lobby_run_t current_run{ };

		coop_lobby::lobby_run_t run_now( void* ) {
			return current_run;
		}

		bool install( screen_rig_t& rig ) {
			coop_lobby::coop_lobby_actions_t actions = rig.m_log.actions( );
			actions.m_own_run                        = run_now;
			rig.m_screen.switch_to( true );

			return rig.m_screen.install( { &rig.m_ui, &rig.m_events, &rig.m_game, actions, nullptr } );
		}

		// Atlas leaves a run that is in this level, "" without one, and the lobby comes back. the log has what that took.
		void lose_partner( screen_rig_t& rig, const char* level, bool session_stays = false ) {
			lobby_state_t& session = rig.m_log.m_state;

			// both play. the session still names the map that it started with.
			current_run       = { level, "mp_coop_start", run_name };
			session.m_phase   = lobby_phase_t::game;
			session.m_partner = true;
			copy_text( session.m_partner_name, "Atlas" );
			copy_text( rig.m_game.m_map, "mp_coop_doors" );
			rig.frame( );

			// then the menu.
			rig.m_log.m_log.clear( );
			rig.m_screen.disconnected( disconnect_reason_t::partner_left, session, false );
			rig.m_game.m_map[ 0 ] = '\0';

			if( session_stays )
				session.m_phase = lobby_phase_t::lobby;

			for( int frame = 0; frame < 3; ++frame )
				rig.frame( );
		}

		void partner_comes_back( screen_rig_t& rig ) {
			lobby_state_t& session  = rig.m_log.m_state;
			session.m_partner       = true;
			session.m_partner_ready = true;
			copy_text( session.m_partner_name, "Atlas" );

			rig.m_screen.changed( );
			rig.m_log.m_log.clear( );
		}

		bool open_for_run( screen_rig_t& rig ) {
			return install( rig ) && rig.m_screen.open( "mp_coop_start", run_name );
		}

		// the lobby is back on the run's level, and Start goes on there without a word about a reset.
		bool test_run_goes_on( ) {
			screen_rig_t                       rig;
			const coop_lobby::CoopLobbyScreen& lobby = rig.m_screen;
			const std::string&                 log   = rig.m_log.m_log;
			if( !open_for_run( rig ) )
				return false;

			lose_partner( rig, "mp_coop_doors" );
			const bool hosts = log == "leave host:mp_coop_doors:campaign " && lobby.view( ).m_goes_on;
			const bool says  = text_is( lobby.view( ).m_status,
			                            "Invite your partner back: the run goes on once they're in and ready" );

			partner_comes_back( rig );
			const bool keeps_progress = !lobby.can_reset( ) && !rig.m_screen.reset_progress( ) && !lobby.confirming( );
			const bool starts         = rig.m_screen.primary( ) && log == "start ";

			return hosts && says && keeps_progress && starts;
		}

		// Start over is one press away and asks for the reset, as a new run does. Go on takes it back.
		bool test_run_starts_over( ) {
			screen_rig_t                       rig;
			const coop_lobby::CoopLobbyScreen& lobby = rig.m_screen;
			const std::string&                 log   = rig.m_log.m_log;
			if( !open_for_run( rig ) )
				return false;

			lose_partner( rig, "mp_coop_doors" );
			partner_comes_back( rig );

			const bool over = rig.m_screen.pick_start( false ) && log == "host:mp_coop_start:campaign ";
			const bool asks = lobby.can_reset( ) && !rig.m_screen.primary( ) && lobby.confirming( );

			rig.m_log.m_log.clear( );
			const bool on_again = rig.m_screen.pick_start( true ) && !lobby.confirming( ) && rig.m_screen.primary( ) &&
			                      log == "host:mp_coop_doors:campaign start ";

			return over && asks && on_again;
		}

		// without a run, and on its first map, the lobby hosts a new one and has nothing to choose.
		bool test_no_run_to_go_on( ) {
			screen_rig_t                       rig;
			const coop_lobby::CoopLobbyScreen& lobby = rig.m_screen;
			if( !open_for_run( rig ) )
				return false;

			for( const char* level : { "", "mp_coop_start" } ) {
				lose_partner( rig, level );
				const bool first_map = rig.m_log.m_log == "leave host:mp_coop_start:campaign ";
				const bool no_choice = !lobby.view( ).m_goes_on && lobby.can_reset( ) && !rig.m_screen.pick_start( true );

				if( !first_map || !no_choice )
					return false;
			}

			return true;
		}

		// a run that began in a lobby for something else starts over as itself: on its own first map, with the reset.
		bool test_run_of_other_lobby( ) {
			screen_rig_t                       rig;
			const coop_lobby::CoopLobbyScreen& lobby = rig.m_screen;
			const std::string&                 log   = rig.m_log.m_log;
			if( !install( rig ) || !rig.m_screen.open( "mp_coop_lobby_3" ) )
				return false;

			lose_partner( rig, "mp_coop_doors" );
			const bool goes_on = log == "leave host:mp_coop_doors:campaign " && lobby.view( ).m_goes_on &&
			                     text_is( lobby.campaign_label( ), "Campaign run: Cooperative: All Main Courses" );

			partner_comes_back( rig );
			const bool over = rig.m_screen.pick_start( false ) && log == "host:mp_coop_start:campaign ";

			return goes_on && over && !rig.m_screen.primary( ) && lobby.confirming( );
		}

		// once a map loaded the choice is gone, also from a lobby that the game's session outlived.
		bool test_choice_is_over( ) {
			screen_rig_t rig;
			if( !open_for_run( rig ) )
				return false;

			lose_partner( rig, "mp_coop_doors" );
			const bool offered = rig.m_screen.view( ).m_goes_on;

			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			rig.m_screen.close( );
			const bool opened = rig.m_screen.open( );

			return offered && opened && !rig.m_screen.view( ).m_goes_on && !rig.m_screen.pick_start( true );
		}

		// a session that the game kept moves to the level, and so does a new one after that failed.
		bool test_run_keeps_level( ) {
			screen_rig_t       rig;
			const std::string& log = rig.m_log.m_log;
			if( !open_for_run( rig ) )
				return false;

			lose_partner( rig, "mp_coop_doors", true );
			const bool kept = log == "host:mp_coop_doors:campaign ";

			rig.m_log.m_state = { };
			rig.m_screen.changed( );
			rig.m_log.m_log.clear( );
			const bool created = rig.m_screen.primary( ) && log == "host:mp_coop_doors:campaign ";

			return kept && created;
		}

		constexpr test_t tests[]{
		    { "coop lobby goes on with a run", &test_run_goes_on },
		    { "coop lobby starts a run over", &test_run_starts_over },
		    { "coop lobby without a run to go on with", &test_no_run_to_go_on },
		    { "coop lobby goes on with another lobby's run", &test_run_of_other_lobby },
		    { "coop lobby's choice is over", &test_choice_is_over },
		    { "coop lobby keeps a run's level", &test_run_keeps_level },
		};
	}

	const add_tests_t add{ tests };
}
