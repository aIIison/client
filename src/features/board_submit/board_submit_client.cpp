#include "board_submit.h"

#include "boards/boards.h"
#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "demos/demos.h"
#include "find_or_add.h"
#include "leaderboard.h"
#include "run/timer.h"
#include "settings/open_settings.h"
#include "shell.h"
#include "ticks.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

// the account's and submitting's rows in Settings, where a key comes from, and each finished run.
namespace p2sr::board_submit {
	namespace {
		// p2sr_test_board_account <button>: a button of the boards account's row (tests/game/board_submit.cfg).
		void test_board_account_command( const sdk::CCommand& command ) {
			BoardSubmit& account = g_client.get< BoardSubmit >( );
			const auto   button  = static_cast< std::size_t >( std::atoi( command.Arg( 1 ) ) );

			console_print( "[p2sr] board submit: pressed \"%s\"\n", account.row( ).label( button ) );
			account.press( button );
		}
	}

	void BoardSubmit::install( ) {
		if( !install( client_sources( ) ) || !add_account_row( ) || !add_submit_row( ) ) {
			fail( "the boards account's rows couldn't be added" );
			return;
		}

		listen< &BoardSubmit::on_finish >( );
	}

	void BoardSubmit::first_frame( ) {
		if( client( ).test_mode( ) )
			game( ).add_command( "p2sr_test_board_account",
			                     "Press a button of the boards account's row, 0 for the one at the right (test mode "
			                     "only): p2sr_test_board_account <button>.",
			                     &test_board_account_command );
	}

	// the account on the boards, without anything of its key.
	std::string BoardSubmit::status( ) const {
		return std::string{ "board submit: " } + ( enabled( ) ? "on, " : "off, " ) + row( ).state_text( ) + ", " +
		       std::to_string( waiting_runs( ) ) + " waiting";
	}

	BoardSubmit::sources_t BoardSubmit::client_sources( ) const {
		sources_t sources{ };

		// what it works with.
		sources.m_leaderboard = &get< Leaderboard >( );
		sources.m_events      = &events( );
		sources.m_config      = &config( );
		sources.m_user_data   = client( ).user_data( ).c_str( );
		sources.m_test_mode   = client( ).test_mode( );
		sources.m_context     = &client( );

		// where a key comes from.
		sources.m_game_folder = component_callback< &BoardSubmit::sar_folder >;
		sources.m_downloads   = component_callback< &BoardSubmit::downloads_folder >;
		sources.m_open_url    = component_callback< &BoardSubmit::open_key_page >;
		sources.m_paste       = component_callback< &BoardSubmit::read_clipboard >;

		// what the player sees.
		sources.m_toast   = show_toast< toast_t::info >;
		sources.m_log     = &console_print_line;
		sources.m_changed = component_callback< &BoardSubmit::show_state >;

		return sources;
	}

	std::string BoardSubmit::sar_folder( ) const {
		return client( ).test_mode( ) ? client( ).user_data( ) + "/game" : Client::game_root( );
	}

	std::string BoardSubmit::downloads_folder( ) const {
		return client( ).test_mode( ) ? client( ).user_data( ) + "/downloads" : os::downloads_folder( );
	}

	bool BoardSubmit::open_key_page( const char* url ) const {
		return client( ).test_mode( ) || os::open_url( url );
	}

	bool BoardSubmit::read_clipboard( std::string& text ) const {
		return !client( ).test_mode( ) && os::paste_text( text );
	}

	bool BoardSubmit::add_account_row( ) {
		if( find_or_add( config( ), account_setting_info( ) ) == invalid_setting )
			return false;

		// its buttons change with the account.
		show_state( );
		return true;
	}

	// it shows what is so, not what a settings file says.
	bool BoardSubmit::add_submit_row( ) {
		settings::row_tool_t submit{ };
		submit.m_setting = submit_setting;
		submit.m_state   = component_callback< &BoardSubmit::enabled >;
		submit.m_act     = component_callback< &BoardSubmit::toggle_submitting >;
		submit.m_context = &client( );

		return get< settings::OpenSettings >( ).screen( ).set_row_tool( submit );
	}

	void BoardSubmit::show_state( ) {
		// the second button keeps its label while it fades away.
		if( second_button( ) )
			m_second_label = row( ).label( 1 );

		// the account's buttons as they are now.
		settings::row_tool_t account{ };
		account.m_setting      = account_setting;
		account.m_act          = component_callback< &BoardSubmit::press_account >;
		account.m_labels[ 0 ]  = row( ).label( 0 );
		account.m_labels[ 1 ]  = m_second_label;
		account.m_second_shown = component_callback< &BoardSubmit::second_button >;
		account.m_note         = component_callback< &BoardSubmit::account_note >;
		account.m_context      = &client( );
		get< settings::OpenSettings >( ).screen( ).set_row_tool( account );

		// what became of the run the panel is about.
		if( get< cm::CmFinishScreen >( ).showing( ) )
			get< cm::CmFinishScreen >( ).set_submit_line( finish_line( ) );
	}

	void BoardSubmit::press_account( std::int32_t button ) {
		press( static_cast< std::size_t >( button ) );
	}

	const char* BoardSubmit::account_note( ) {
		const leaderboard::standing_t* you = get< boards::Boards >( ).standing( );
		return note( get< boards::Boards >( ).profile( ), you ? you->m_name : "" );
	}

	void BoardSubmit::toggle_submitting( std::int32_t ) {
		toggle( );
	}

	void BoardSubmit::on_finish( const timer_finish_event_t& event ) {
		if( event.m_timer != timer_kind_t::challenge_mode )
			return;

		const timer::Timer& timer = get< timer::Timer >( );
		const char*         map   = timer.map( );

		// a demo's finish isn't the player's, and a coop guest's time is the host's.
		const bool finished = timer.state( ) == timer::timer_state_t::finished;
		const bool own      = !client( ).game_state( ).m_demo_playback && !timer.following( );

		run_check_t check{ };
		check.m_finished = finished && own;
		check.m_practice = timer.practice( );
		check.m_saved    = timer.saved( );
		check.m_coop     = cm::coop_map( map );

		// any reason the badge had keeps it back. a scripted test always has one, and only a fake board: there it's enough
		// that the run counts.
		check.m_reasons = client( ).test_mode( ) ? timer.not_legal( ) : timer.reasons( );

		// is it faster than the time on the boards? they are asked again before it goes.
		chamber_stats_t stats{ };
		const bool      known = store( ).chamber( map, timer::cm_category, stats );
		const auto      board = known ? stats.m_board_pb_ticks : no_time;
		check.m_faster        = board == no_time || event.m_ticks < board;

		// its demo is on its way into the demos folder, or there.
		const demos::Demos& demos = get< demos::Demos >( );
		run_t               run{ map, event.m_ticks, event.m_interval_per_tick, demos.finished_attempt( ), "" };
		if( demos.finished_filed( ) )
			run.m_demo = demos.finished_demo( );

		const char* why = submit( check, run );

		if( why && enabled( ) )
			console_print( "[p2sr] board submit: not submitted: %s\n", why );

		show_state( );
	}
}
