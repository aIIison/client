#include "partner_session.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "command_arguments.h"
#include "console.h"
#include "coop/lobby_gate.h"
#include "fullgame/fullgame.h"
#include "match_lobby.h"
#include "menus/game_menu.h"
#include "partner_sets/partner_sets.h"
#include "recorded_partner/test_drive.h"
#include "run/map_start.h"
#include "takeover/takeover.h"
#include "ui.h"

#include <cstring>

// what a full run with a partner asks of the client, and its command for the tests.
namespace p2sr::partner_session {
	namespace {
		// p2sr_test_full_run <map> <blue|orange> [drive] | stop: starts a session there as that robot. with drive the
		// player plays the other half of each level's run (tests/game/amc_session.ps1).
		void test_full_run_command( const sdk::CCommand& command ) {
			PartnerSession& session = g_client.get< PartnerSession >( );

			if( argument_is( command, 1, "stop" ) ) {
				session.stop( );
				return;
			}

			const bool blue   = argument_is( command, 2, "blue" );
			const bool drives = argument_is( command, 3, "drive" );

			if( command.ArgC( ) < 3 || ( !blue && !argument_is( command, 2, "orange" ) ) ) {
				console_print( "[p2sr] usage: p2sr_test_full_run <map> <blue|orange> [drive] | stop\n" );
				return;
			}

			start_point_t from{ };
			from.m_map = command.Arg( 1 );

			session.drive_player( drives );
			const char* const why = session.start( blue ? robot_t::blue : robot_t::orange, from );

			console_print( "[p2sr] full run from %s: %s\n", from.m_map, why ? why : "starts" );
		}
	}

	void PartnerSession::install( ) {
		if( !install( client_sources( ) ) )
			fail( "there is no room for its listeners" );
	}

	sources_t PartnerSession::client_sources( ) const {
		sources_t sources{ };
		sources.m_context = &client( );

		// what it follows, the run's demos and who plays them.
		sources.m_events  = &events( );
		sources.m_sets    = &get< partner_sets::PartnerSets >( );
		sources.m_partner = &get< recorded_partner::RecordedPartner >( );

		// how a session starts.
		sources.m_leave_lobby = component_callback< &PartnerSession::leave_lobby >;
		sources.m_partner_on  = component_callback< &recorded_partner::RecordedPartner::switched_on >;
		sources.m_practise    = component_callback< &PartnerSession::practise >;
		sources.m_start_map   = component_callback< &PartnerSession::start_level >;
		sources.m_changed     = component_callback< &PartnerSession::run_changed >;

		// the saved progress is safe from a match session.
		sources.m_match_session = component_callback< &PartnerSession::match_session >;
		sources.m_marks_unsaved = engine_callback< &EngineBridge::marks_unsaved >;
		sources.m_leave_map     = component_callback< &menu::GameMenu::leave_map >;

		sources.m_notice = &show_toast< toast_t::info >;

		// the hub as in a real run.
		sources.m_set_finished = engine_callback< &EngineBridge::set_finished_courses >;
		sources.m_set_global   = engine_callback< &EngineBridge::set_server_global >;

		if( client( ).test_mode( ) )
			sources.m_drive = component_callback< &recorded_partner::TestDrive::play_level >;

		return sources;
	}

	// a match session would save the levels that are finished with the partner.
	const char* PartnerSession::leave_lobby( ) {
		get< coop_lobby::LobbyGate >( ).drop( );

		if( !match_session( ) )
			return nullptr;

		get< MatchLobby >( ).leave( );

		return match_session( ) ? "The coop lobby couldn't be closed or checked, so a full run can't start" : nullptr;
	}

	// until the game's matchmaking was asked there may be one.
	bool PartnerSession::match_session( ) const {
		return get< coop_lobby::LobbyGate >( ).pretends_session( ) ||
		       std::strcmp( get< MatchLobby >( ).any_session( ), "0" ) != 0;
	}

	bool PartnerSession::practise( ) {
		client( ).set_mode( run_mode_t::practice );

		return client( ).mode( ) == run_mode_t::practice;
	}

	// never in challenge mode, and without a takeover of an earlier start.
	bool PartnerSession::start_level( const char* map ) {
		get< takeover::Takeover >( ).stop( );

		return get< map_start::MapStart >( ).start_solo_coop( map );
	}

	// it is practice alone: a fullgame run that goes ends as a reset, and none starts meanwhile.
	void PartnerSession::run_changed( bool active ) {
		fullgame::Timer& timer = get< fullgame::Timer >( );

		if( active )
			timer.reset_run( );

		timer.set_enabled( !active && timer.on( ) );
	}

	void PartnerSession::first_frame( ) {
		if( client( ).test_mode( ) )
			game( ).add_command( "p2sr_test_full_run",
			                     "Start a full run with a recorded partner (test mode only): p2sr_test_full_run <map> "
			                     "<blue|orange> [drive] | stop.",
			                     &test_full_run_command );
	}
}
