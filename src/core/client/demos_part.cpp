#include "demos_part.h"

#include "console.h"
#include "feature_table.h"
#include "fullgame/fullgame_categories.h"
#include "game_part.h"
#include "menus_part.h"
#include "part_callbacks.h"
#include "run_part.h"

// recording demos, and following the ones the client plays.
namespace p2sr {

	// -- recording --

	void DemosPart::install_recording( ) {
		demos::demos_sources_t sources{ };
		sources.m_context = m_client;

		// what it follows, and where it puts the demos.
		sources.m_events   = &m_client->events( );
		sources.m_store    = &m_client->store( );
		sources.m_recorder = &m_demo_recorder;
		sources.m_folder   = m_demo_folder;
		sources.m_print    = &console_print_line;
		sources.m_notice   = &show_toast< toast_t::warning >;

		// which ones can be a PB: a chamber's attempt or a run that counts.
		sources.m_counts     = member_callback< &Client::run, &RunPart::m_timer, &timer::Timer::counts >;
		sources.m_run_counts = member_callback< &Client::run, &RunPart::m_fullgame, &fullgame::Timer::counts >;

		// only the demo requested with the level can set its first tick.
		sources.m_level_demo = member_callback< &Client::run, &RunPart::m_fullgame, &fullgame::Timer::expect_level_demo >;

		// which maps are the run's.
		sources.m_run_map = demos_callback< &DemosPart::in_run_map >;

		const bool installed = m_demos.install( sources );

		m_client->require( feature_t::auto_demos, installed, "automatic demos unavailable: no demos folder" );

		// how many it keeps, as the setting says from now on.
		const bool follows = m_demos.follow_keep( m_client->config( ) );

		m_client->require( follows,
		                   "a new number of demos to keep waits for the next start: no room for its listener" );

		// the commands inside a demo pass the block on their way to the console.
		if( m_demo_commands.install( m_client->config( ) ) )
			DemoPlayer::set_command_filter( &demos::CommandBlock::filter_command, &m_demo_commands );
		else
			m_client->require( false, "demo command block unavailable: the config refused its settings" );
	}

	// an attempt at a chamber is none of the run's, whatever map it is on.
	bool DemosPart::in_run_map( const char* map ) const {
		const fullgame::category_t& category = m_client->run( ).m_fullgame.category( );

		return !m_client->game_state( ).m_challenge_mode && fullgame::run_map( category, map );
	}

	// -- playing --

	// a demo counts as started once its start is aligned.
	void DemosPart::install_start( ) {
		m_demo_start_engine.connect( &m_client->game( ).m_engine );

		demos::demo_start_sources_t sources{ };
		sources.m_context = m_client;
		sources.m_events  = &m_client->events( );
		sources.m_engine  = &m_demo_start_engine;
		sources.m_started = demos_callback< &DemosPart::m_watched_run, &demos::WatchedRun::watch >;

		// it listens before the timer, so the timer follows the demo from the frame it is aligned.
		const bool installed = m_demo_start.install( sources );

		m_client->require( installed, "demos start without alignment: no room for their event listener" );
	}

	// a challenge mode demo shows its run on the timer: read from the file, never stored.
	void DemosPart::install_watched_run( ) {
		demos::watched_run_sources_t sources{ };
		sources.m_context = m_client;

		// the timer that shows it, and the files it is read with.
		sources.m_timer     = &m_client->run( ).m_timer;
		sources.m_store     = &m_client->store( );
		sources.m_folder    = m_demo_folder;
		sources.m_user_data = m_client->user_data( );
		sources.m_game_root = &Client::game_root;

		// a board run's time is the board's.
		sources.m_board_run = member_callback< &Client::menus, &MenusPart::m_boards, &boards::Boards::watched_run >;

		const bool installed = m_watched_run.install( sources );

		m_client->require( installed, "watched demos' runs unavailable: no timer" );
	}
}
