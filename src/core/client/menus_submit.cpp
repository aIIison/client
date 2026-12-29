#include "menus_part.h"

#include "console.h"
#include "demos_part.h"
#include "feature_table.h"
#include "find_or_add.h"
#include "part_callbacks.h"
#include "run/timer.h"
#include "settings_part.h"
#include "shell.h"
#include "ticks.h"

#include <cstdint>
#include <string>

// the player's account on the boards and submitting runs: their rows in Settings, and each finished run.
namespace p2sr {
	using board_submit::BoardSubmit;

	namespace {
		template < auto function >
		constexpr auto submit_callback = menus_callback< &MenusPart::m_board_submit, function >;
	}

	void MenusPart::install_submitting( ) {
		if( !m_client->feature_available( feature_t::leaderboards ) )
			return;

		const bool installed = m_board_submit.install( submit_sources( ) ) && add_account_row( ) && add_submit_row( );
		m_client->require( installed, "the boards account's rows couldn't be added" );
	}

	BoardSubmit::sources_t MenusPart::submit_sources( ) {
		BoardSubmit::sources_t sources{ };

		// what it works with.
		sources.m_leaderboard = &m_leaderboard;
		sources.m_events      = &m_client->events( );
		sources.m_config      = &m_client->config( );
		sources.m_user_data   = m_client->user_data( ).c_str( );
		sources.m_test_mode   = m_client->test_mode( );
		sources.m_context     = m_client;

		// where a key comes from.
		sources.m_game_folder = menus_callback< &MenusPart::sar_folder >;
		sources.m_downloads   = menus_callback< &MenusPart::downloads_folder >;
		sources.m_open_url    = menus_callback< &MenusPart::open_key_page >;
		sources.m_paste       = menus_callback< &MenusPart::read_clipboard >;

		// what the player sees.
		sources.m_toast   = show_toast< toast_t::info >;
		sources.m_log     = &console_print_line;
		sources.m_changed = menus_callback< &MenusPart::submitting_changed >;

		return sources;
	}

	// -- where a key comes from --

	std::string MenusPart::sar_folder( ) const {
		return m_client->test_mode( ) ? m_client->user_data( ) + "/game" : Client::game_root( );
	}

	std::string MenusPart::downloads_folder( ) const {
		return m_client->test_mode( ) ? m_client->user_data( ) + "/downloads" : os::downloads_folder( );
	}

	bool MenusPart::open_key_page( const char* url ) const {
		return m_client->test_mode( ) || os::open_url( url );
	}

	bool MenusPart::read_clipboard( std::string& text ) const {
		return !m_client->test_mode( ) && os::paste_text( text );
	}

	// -- their rows in Settings --

	bool MenusPart::add_account_row( ) {
		if( find_or_add( m_client->config( ), board_submit::account_setting_info( ) ) == invalid_setting )
			return false;

		// its buttons change with the account.
		submitting_changed( );
		return true;
	}

	// it shows what is so, not what a settings file says.
	bool MenusPart::add_submit_row( ) {
		settings::row_tool_t submit{ };
		submit.m_setting = board_submit::submit_setting;
		submit.m_state   = submit_callback< &BoardSubmit::enabled >;
		submit.m_act     = menus_callback< &MenusPart::toggle_submitting >;

		return m_client->settings( ).add_tool_row( submit );
	}

	void MenusPart::submitting_changed( ) {
		// the second button keeps its label while it fades away.
		if( m_board_submit.second_button( ) )
			m_account_button = m_board_submit.row( ).label( 1 );

		// the account's buttons as they are now.
		settings::row_tool_t account{ };
		account.m_setting      = board_submit::account_setting;
		account.m_act          = menus_callback< &MenusPart::press_account >;
		account.m_labels[ 0 ]  = m_board_submit.row( ).label( 0 );
		account.m_labels[ 1 ]  = m_account_button;
		account.m_second_shown = submit_callback< &BoardSubmit::second_button >;
		account.m_note         = menus_callback< &MenusPart::account_note >;
		m_client->settings( ).add_tool_row( account );

		// what became of the run the panel is about.
		if( m_cm_finish.showing( ) )
			m_cm_finish.set_submit_line( m_board_submit.finish_line( ) );
	}

	void MenusPart::press_account( std::int32_t button ) {
		m_board_submit.press( static_cast< std::size_t >( button ) );
	}

	const char* MenusPart::account_note( ) {
		const leaderboard::standing_t* you = m_boards.standing( );
		return m_board_submit.note( m_boards.profile( ), you ? you->m_name : "" );
	}

	void MenusPart::toggle_submitting( std::int32_t ) {
		m_board_submit.toggle( );
	}

	// -- a finished run --

	void MenusPart::submit_finished( const timer_finish_event_t& event ) {
		const timer::Timer& timer = m_client->get< timer::Timer >( );
		const char*         map   = timer.map( );

		// a demo's finish isn't the player's, and a coop guest's time is the host's.
		const bool finished = timer.state( ) == timer::timer_state_t::finished;
		const bool own      = !m_client->game_state( ).m_demo_playback && !timer.following( );

		board_submit::run_check_t check{ };
		check.m_finished  = finished && own;
		check.m_practice  = timer.practice( );
		check.m_not_legal = timer.not_legal( );
		check.m_verified  = m_client->run_status( ) == run_status_t::allowed;
		check.m_saved     = timer.saved( );
		check.m_coop      = cm::coop_map( map );

		// is it faster than the time on the boards? they are asked again before it goes.
		chamber_stats_t stats{ };
		const bool      known = m_client->store( ).chamber( map, timer::cm_category, stats );
		const auto      board = known ? stats.m_board_pb_ticks : no_time;
		check.m_faster        = board == no_time || event.m_ticks < board;

		const board_submit::run_t run{ map, event.m_ticks, event.m_interval_per_tick,
		                               m_client->demos( ).m_demos.finished_demo( ) };
		const char*               why = m_board_submit.submit( check, run );

		if( why && m_board_submit.enabled( ) )
			console_print( "[p2sr] board submit: not submitted: %s\n", why );

		submitting_changed( );
	}

	// the browser lists its boards and runs again when either has something new.
	std::uint32_t MenusPart::board_revision( ) const {
		return m_boards.revision( ) + m_board_submit.revision( );
	}
}
