#include "fullgame_screen.h"

#include "clock.h"
#include "display_format.h"
#include "elements/row_window.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

// the Board tab: speedrun.com's runs, and watching or practising one, its
// demos downloaded first.
namespace p2sr::fullgame {
	namespace {
		// the row's runners and time, which name a watched run on the
		// playback controls: "a & b · 1:02:03.45".
		std::string run_title( const board_row_t& row ) {
			return std::string{ row.m_name } + " \xC2\xB7 " + row.m_time;
		}
	}

	void FullgameScreen::show_board( bool shown ) {
		if( shown && !m_board.m_offered )
			return;

		// the board is asked for again each time the tab shows: the boards' cache answers at once while it is
		// fresh.
		m_board_shown = shown;

		if( shown )
			m_board_category.clear( );

		refresh( );
	}

	bool FullgameScreen::open_board( const char* category ) {
		const category_t* wanted = find_category( category, experimental( ) );
		if( !wanted ) {
			notice( "Turn on Experimental categories in Settings to open this one" );
			return false;
		}

		if( !open( ) )
			return false;

		select_category( static_cast< std::int32_t >( wanted - categories ) );
		show_board( true );

		return true;
	}

	void FullgameScreen::pick_tab( std::int32_t board ) {
		show_board( board != 0 );
	}

	void FullgameScreen::set_board_transport( speedrun::Boards::transport_fn_t transport, void* context ) noexcept {
		m_board_transport         = transport;
		m_board_transport_context = context;
	}

	void FullgameScreen::set_demo_transport( run_demos::transport_fn_t transport, void* context ) noexcept {
		m_demo_transport         = transport;
		m_demo_transport_context = context;
	}

	// -- the board and its pages --

	void FullgameScreen::request_board( ) {
		const category_t& category = current( );
		if( m_board_category == category.m_id )
			return;

		// the boards' worker starts the first time.
		if( !m_speedrun.installed( ) ) {
			if( m_board_transport )
				m_speedrun.set_transport( m_board_transport, m_board_transport_context );

			m_speedrun.install( m_user_data.c_str( ) );
		}

		// a new board: no slot holds a run.
		m_board_category = category.m_id;
		m_runs.clear( );
		m_pages             = { };
		m_board.m_count     = 0;
		m_board.m_head[ 0 ] = '\0';

		for( board_row_t& row : m_board.m_rows )
			row.m_run = -1;

		// the list starts at the top.
		m_window.m_first    = 0;
		m_window.m_capacity = static_cast< std::int32_t >( board_window_rows );
		m_window.m_jump     = 0;
		++m_window.m_serial;

		ask_page( speedrun::board_top );

		m_board.m_loading = m_pages.m_asking;
		copy_text( m_board.m_note, m_board.m_loading ? "Loading the board\xE2\x80\xA6" : "The board couldn't load" );
		show_more( );
	}

	void FullgameScreen::ask_page( std::int32_t top ) {
		m_board_request  = m_speedrun.board( m_board_category.c_str( ), top );
		m_pages.m_asking = m_board_request != speedrun::invalid_request;
		m_pages.m_failed = !m_pages.m_asking;
	}

	bool FullgameScreen::poll_board( ) {
		if( !m_speedrun.installed( ) )
			return false;

		// whatever came since the last frame.
		bool               changed = false;
		speedrun::result_t result;

		while( m_speedrun.take_result( result ) ) {
			// an older request's answer comes too late.
			if( result.m_id != m_board_request )
				continue;

			take_answer( result );
			changed = true;
		}

		return changed;
	}

	void FullgameScreen::take_answer( speedrun::result_t& result ) {
		using speedrun::status_t;
		const bool loaded     = result.m_status == status_t::ok || result.m_status == status_t::stale;
		const bool first_page = m_pages.m_top == 0;

		m_board_request   = speedrun::invalid_request;
		m_board.m_loading = false;

		// a later page appends to the runs held.
		take_page( m_pages, loaded ? &result.m_runs : nullptr, m_runs );
		fill_rows( );
		format_board_head( m_runs.size( ), m_board.m_head, sizeof( m_board.m_head ) );
		show_more( );

		// only the first page sets the note.
		if( first_page )
			show_board_note( result );
	}

	void FullgameScreen::show_board_note( const speedrun::result_t& result ) {
		// an answer needs no note.
		switch( result.m_status ) {
		case speedrun::status_t::ok:
			m_board.m_note[ 0 ] = '\0';
			break;
		case speedrun::status_t::stale: {
			// from the cache: say how old it is.
			char ago[ 32 ]{ };
			display::format_ago( unix_time( ) - result.m_fetched_at, ago, sizeof( ago ) );
			std::snprintf( m_board.m_note, sizeof( m_board.m_note ), "Offline \xC2\xB7 last loaded %s", ago );
			break;
		}
		case speedrun::status_t::offline:
			// nothing to show: the note says why.
			m_board.m_head[ 0 ] = '\0';
			copy_text( m_board.m_note, "speedrun.com couldn't be reached" );
			break;
		default:
			m_board.m_head[ 0 ] = '\0';
			copy_text( m_board.m_note, "speedrun.com's answer couldn't be read" );
			break;
		}
	}

	void FullgameScreen::show_more( ) {
		const auto runs = static_cast< std::int32_t >( m_runs.size( ) );
		const bool more = runs > 0 && ( m_pages.m_asking || m_pages.m_failed );

		// it keeps its row while it fades out under the new runs.
		if( more && !m_board.m_more )
			m_board.m_more_row = runs;

		m_board.m_more        = more;
		m_board.m_more_failed = m_pages.m_failed;
		m_window.m_total      = runs + ( more ? 1 : 0 );
	}

	// -- scrolling --

	void FullgameScreen::fill_rows( ) {
		m_board.m_count = fill_board_window( m_runs, m_window.m_first, m_board.m_rows.data( ), m_board.m_rows.size( ) );
	}

	void FullgameScreen::scroll_board( std::int32_t first ) {
		const auto total = static_cast< std::int32_t >( m_runs.size( ) );
		if( total == 0 )
			return;

		// the rows from there on.
		m_window.m_first = std::clamp( first, 0, std::max( 0, total - m_window.m_capacity ) );
		fill_rows( );

		// does the window come near the end of the runs held?
		const std::int32_t window_end = m_window.m_first + static_cast< std::int32_t >( m_board.m_count );
		if( const std::int32_t top = next_page( m_pages, m_runs.size( ), window_end ) )
			ask_page( top );

		show_more( );
		publish_rows( );
	}

	void FullgameScreen::jump_board( std::int32_t row ) {
		const auto total = static_cast< std::int32_t >( m_runs.size( ) );
		if( row < 0 || row >= total )
			return;

		m_window.m_jump = row;
		++m_window.m_serial;
		scroll_board( row_window_around( total, m_window.m_capacity, row ) );
	}

	void FullgameScreen::retry_board( ) {
		if( const std::int32_t top = retry_page( m_pages ) )
			ask_page( top );

		show_more( );
		publish_rows( );
	}

	// a scroll changes the rows, the window and the loading row only: the
	// rest of the screen's model isn't read again.
	void FullgameScreen::publish_rows( ) {
		if( !m_sources.m_ui || m_model == invalid_model )
			return;

		for( const char* name : { "board_rows", "board_window", "board_more", "board_more_failed", "board_more_row" } )
			m_sources.m_ui->dirty( m_model, name );
	}

	// -- a run of the board --

	const speedrun::run_t* FullgameScreen::row_run( std::int32_t row ) const noexcept {
		if( row < 0 || static_cast< std::size_t >( row ) >= m_runs.size( ) )
			return nullptr;

		return &m_runs[ static_cast< std::size_t >( row ) ];
	}

	bool FullgameScreen::watch_run( std::int32_t row ) {
		if( !m_sources.m_actions.m_play_demo ) {
			notice( "Demos can't play here" );
			return false;
		}

		return start_fetch( row, after_fetch_t::watch );
	}

	bool FullgameScreen::watch_video( std::int32_t row ) {
		const speedrun::run_t* run = row_run( row );
		if( !run || run->m_videos.empty( ) || !m_sources.m_actions.m_open_url )
			return false;

		const fullgame_actions_t& actions = m_sources.m_actions;

		return actions.m_open_url( actions.m_context, run->m_videos.front( ).c_str( ) );
	}

	bool FullgameScreen::open_run( std::int32_t row ) {
		const speedrun::run_t* run = row_run( row );
		if( !run || run->m_weblink.empty( ) || !m_sources.m_actions.m_open_url )
			return false;

		const fullgame_actions_t& actions = m_sources.m_actions;

		return actions.m_open_url( actions.m_context, run->m_weblink.c_str( ) );
	}

	bool FullgameScreen::practise_run( std::int32_t row ) {
		return m_board.m_can_practise_run && start_fetch( row, after_fetch_t::practise );
	}

	bool FullgameScreen::practise_partner( ) {
		const fullgame_actions_t& actions = m_sources.m_actions;

		return m_board.m_can_practise_partner && actions.m_practise_partner( actions.m_context );
	}

	// -- a run's demos --

	bool FullgameScreen::start_fetch( std::int32_t row, after_fetch_t after ) {
		const speedrun::run_t* run = row_run( row );
		if( !run )
			return false;

		if( m_fetching ) {
			notice( "A run's demos are downloading already" );
			return false;
		}

		// can the client fetch them?
		const board_row_t shown = board_row( *run, row );
		if( shown.m_demos != static_cast< std::int32_t >( demo_links_t::downloadable ) ) {
			notice( shown.m_demos_note );
			return false;
		}

		// what the thread is asked: it reads nothing the game thread changes.
		m_after          = after;
		m_fetch_run      = *run;
		m_fetch_root     = m_sources.m_game_root ? m_sources.m_game_root( ) : std::string{ };
		m_fetch_category = &current( );
		m_fetch_result   = { };
		m_fetch_done.store( false );
		m_fetch_cancel.store( false );
		m_fetch_bytes.store( 0 );
		m_fetch_total.store( 0 );

		// the download as the screen shows it.
		m_fetching                 = true;
		m_shown_percent            = -1;
		m_board.m_downloading      = true;
		m_board.m_download_percent = 0;
		copy_text( m_board.m_download, "Downloading the run's demos" );

		// poll_fetch sees when it is done.
		m_fetch = std::thread( &FullgameScreen::run_fetch, this );
		publish( );

		return true;
	}

	void FullgameScreen::run_fetch( ) {
		// the run's links; the demos go to run_demos/<run id> in the user data folder.
		run_demos::options_t options{ };
		options.m_user_data         = m_user_data.c_str( );
		options.m_user_agent        = m_user_agent.c_str( );
		options.m_transport         = m_demo_transport;
		options.m_transport_context = m_demo_transport_context;
		options.m_cancel            = &m_fetch_cancel;
		options.m_progress          = member_callback< &FullgameScreen::fetch_progress >;
		options.m_progress_context  = this;
		run_demos::fetch( m_fetch_run, options, m_fetch_result );

		// what Watch plays, and where the run starts and ends in it.
		if( m_after == after_fetch_t::watch && !m_fetch_cancel.load( std::memory_order_relaxed ) ) {
			// the board's time, in ticks, ends the run where the board does.
			std::int32_t board_ticks = no_time;
			if( m_fetch_run.m_time_ms > 0 ) {
				const double ticks = static_cast< double >( m_fetch_run.m_time_ms ) / 1000.0 /
				                     default_interval_per_tick;
				board_ticks = static_cast< std::int32_t >( std::llround( ticks ) );
			}

			m_fetch_paths  = watch_paths( m_fetch_result.m_demos );
			m_fetch_bounds = watch_bounds( *m_fetch_category, m_fetch_paths, m_fetch_root, board_ticks );
		}

		// the game thread takes it from here.
		m_fetch_done.store( true, std::memory_order_release );
	}

	bool FullgameScreen::fetch_progress( std::uint64_t received, std::uint64_t total ) {
		m_fetch_bytes.store( received, std::memory_order_relaxed );
		m_fetch_total.store( total, std::memory_order_relaxed );

		return !m_fetch_cancel.load( std::memory_order_relaxed );
	}

	bool FullgameScreen::poll_fetch( ) {
		if( !m_fetching )
			return false;

		// the thread is done.
		if( m_fetch_done.load( std::memory_order_acquire ) ) {
			finish_fetch( );
			return true;
		}

		// the text changes only with the percent shown.
		const std::uint64_t total   = m_fetch_total.load( std::memory_order_relaxed );
		const std::uint64_t bytes   = std::min( m_fetch_bytes.load( std::memory_order_relaxed ), total );
		const std::int32_t  percent = total > 0 ? static_cast< std::int32_t >( bytes * 100 / total ) : 0;
		if( percent == m_shown_percent )
			return false;

		m_shown_percent            = percent;
		m_board.m_download_percent = percent;

		// no size known, no percent.
		if( total > 0 )
			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "Downloading the run's demos \xC2\xB7 %d%%", static_cast< int >( percent ) );

		return true;
	}

	void FullgameScreen::finish_fetch( ) {
		m_fetch.join( );

		m_fetching              = false;
		m_board.m_downloading   = false;
		m_board.m_download[ 0 ] = '\0';

		// the player stopped it.
		const run_demos::result_t& result = m_fetch_result;
		if( m_fetch_cancel.load( std::memory_order_relaxed ) || result.m_status == run_demos::status_t::cancelled )
			return;

		// nothing came: say why.
		if( result.m_demos.empty( ) ) {
			const char* reason = "the links held no demos";
			if( !result.m_problems.empty( ) )
				reason = result.m_problems.front( ).m_reason.c_str( );

			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "The run's demos couldn't be downloaded: %s", reason );
			notice( m_board.m_download );

			return;
		}

		// some of it came.
		if( result.m_status == run_demos::status_t::partial )
			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "%u demos; some of the run's links couldn't be fetched",
			               static_cast< unsigned >( result.m_demos.size( ) ) );

		// what the player asked for.
		if( m_after == after_fetch_t::practise )
			practise_fetched( );
		else
			watch_fetched( );
	}

	void FullgameScreen::practise_fetched( ) {
		// the partner set takes every demo: both robots where the run has them.
		std::vector< std::string > paths;

		for( const run_demos::demo_t& demo : m_fetch_result.m_demos )
			paths.push_back( demo.m_path );

		const fullgame_actions_t& actions = m_sources.m_actions;
		if( !actions.m_practise_run || !actions.m_practise_run( actions.m_context, m_fetch_run.m_id.c_str( ), paths ) )
			notice( "The recorded partner couldn't start with this run" );
	}

	void FullgameScreen::watch_fetched( ) {
		// the row of the run, for its title; the board may have reloaded.
		std::string title = m_fetch_run.m_id;

		for( std::size_t row = 0; row < m_runs.size( ); ++row ) {
			if( m_runs[ row ].m_id == m_fetch_run.m_id )
				title = run_title( board_row( m_runs[ row ], static_cast< std::int32_t >( row ) ) );
		}

		if( !watch_list( m_fetch_paths, title.c_str( ), m_fetch_bounds ) )
			notice( "The run's demos couldn't play" );
	}

	void FullgameScreen::cancel_download( ) {
		if( !m_fetching )
			return;

		m_fetch_cancel.store( true, std::memory_order_relaxed );
		copy_text( m_board.m_download, "Stopping the download\xE2\x80\xA6" );
		publish( );
	}

	void FullgameScreen::stop_fetch( ) {
		m_fetch_cancel.store( true, std::memory_order_relaxed );

		if( m_fetch.joinable( ) )
			m_fetch.join( );

		m_fetching            = false;
		m_board.m_downloading = false;
	}

	// -- the list that plays --

	bool FullgameScreen::watch_list( const std::vector< std::string >& paths, const char* title,
	                                 const watch_bounds_t& bounds ) {
		if( !m_watch.play_list( paths, title ) )
			return false;

		if( m_sources.m_timer )
			m_sources.m_timer->watch( member_callback< &FullgameScreen::watched_run >, this, bounds );

		return true;
	}

	bool FullgameScreen::play_watched( const char* path, const char* title ) {
		const fullgame_actions_t& actions = m_sources.m_actions;

		return actions.m_play_demo && actions.m_play_demo( actions.m_context, path, title );
	}

	std::uint32_t FullgameScreen::watch_ends( ) {
		const fullgame_actions_t& actions = m_sources.m_actions;

		return actions.m_demo_ends ? actions.m_demo_ends( actions.m_context ) : 0;
	}

	bool FullgameScreen::watched_run( watched_t& run ) {
		const fullgame_actions_t& actions = m_sources.m_actions;

		run.m_demo = m_watch.list_index( );
		run.m_tick = actions.m_demo_tick ? actions.m_demo_tick( actions.m_context ) : 0;

		return m_watch.waiting( ) && m_watch.list_size( ) > 0;
	}

	void FullgameScreen::watch_back( ) {
		// the screen, on the board it played from.
		if( open( ) )
			show_board( true );
	}
}
