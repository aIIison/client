#include "fullgame_screen.h"

#include "display_format.h"
#include "elements/row_window.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>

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

		m_board_shown = shown;

		if( shown )
			m_board_category.clear( );

		refresh( );
	}

	void FullgameScreen::set_board_transport( speedrun::Boards::transport_fn_t transport, void* context ) noexcept {
		m_board_transport         = transport;
		m_board_transport_context = context;
	}

	void FullgameScreen::set_demo_transport( run_demos::transport_fn_t transport, void* context ) noexcept {
		m_demo_transport         = transport;
		m_demo_transport_context = context;
	}

	// the selected category's board, unless it is the one shown or asked
	// for. the boards' worker starts the first time.
	void FullgameScreen::request_board( ) {
		const category_t& category = current( );
		if( m_board_category == category.m_id )
			return;

		if( !m_speedrun.installed( ) ) {
			if( m_board_transport )
				m_speedrun.set_transport( m_board_transport, m_board_transport_context );

			m_speedrun.install( m_user_data.c_str( ) );
		}

		// a new board: no slot holds a run, and the list starts at the top.
		m_board_category = category.m_id;
		m_runs.clear( );
		m_pages = { };

		for( board_row_t& row : m_board.m_rows )
			row.m_run = -1;

		m_board.m_count     = 0;
		m_board.m_head[ 0 ] = '\0';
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

	// the loading row under the runs: while a page after the first is out
	// or failed. it keeps its row while it fades out under the new runs.
	void FullgameScreen::show_more( ) {
		const bool more = !m_runs.empty( ) && ( m_pages.m_asking || m_pages.m_failed );
		if( more && !m_board.m_more )
			m_board.m_more_row = static_cast< std::int32_t >( m_runs.size( ) );

		m_board.m_more        = more;
		m_board.m_more_failed = m_pages.m_failed;
		m_window.m_total      = static_cast< std::int32_t >( m_runs.size( ) ) + ( more ? 1 : 0 );
	}

	void FullgameScreen::scroll_board( std::int32_t first ) {
		const auto total = static_cast< std::int32_t >( m_runs.size( ) );
		if( total == 0 )
			return;

		m_window.m_first = std::clamp( first, 0, std::max( 0, total - m_window.m_capacity ) );
		m_board.m_count = fill_board_window( m_runs, m_window.m_first, m_board.m_rows.data( ), m_board.m_rows.size( ) );

		if( const std::int32_t top = next_page( m_pages, m_runs.size( ),
		                                        m_window.m_first + static_cast< std::int32_t >( m_board.m_count ) ) )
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

	// the answer to the board asked for; older answers are dropped.
	bool FullgameScreen::poll_board( ) {
		if( !m_speedrun.installed( ) )
			return false;

		bool               changed = false;
		speedrun::result_t result;
		while( m_speedrun.take_result( result ) ) {
			if( result.m_id != m_board_request )
				continue;

			// a later page appends; only the first sets the notes.
			const bool first  = m_pages.m_top == 0;
			const bool loaded = result.m_status == speedrun::status_t::ok ||
			                    result.m_status == speedrun::status_t::stale;
			m_board_request   = speedrun::invalid_request;
			m_board.m_loading = false;
			changed           = true;
			take_page( m_pages, loaded ? &result.m_runs : nullptr, m_runs );
			m_board.m_count = fill_board_window( m_runs, m_window.m_first, m_board.m_rows.data( ),
			                                     m_board.m_rows.size( ) );
			format_board_head( m_runs.size( ), m_board.m_head, sizeof( m_board.m_head ) );
			show_more( );

			if( !first )
				continue;

			if( loaded ) {
				m_board.m_note[ 0 ] = '\0';

				if( result.m_status == speedrun::status_t::stale ) {
					char ago[ 32 ]{ };
					display::format_ago( static_cast< std::int64_t >( std::time( nullptr ) ) - result.m_fetched_at, ago,
					                     sizeof( ago ) );
					std::snprintf( m_board.m_note, sizeof( m_board.m_note ), "Offline \xC2\xB7 last loaded %s", ago );
				}
			}
			else {
				m_board.m_head[ 0 ] = '\0';
				copy_text( m_board.m_note, result.m_status == speedrun::status_t::offline
				                               ? "speedrun.com couldn't be reached"
				                               : "speedrun.com's answer couldn't be read" );
			}
		}

		return changed;
	}

	const speedrun::run_t* FullgameScreen::row_run( std::int32_t row ) const noexcept {
		return row >= 0 && static_cast< std::size_t >( row ) < m_runs.size( )
		           ? &m_runs[ static_cast< std::size_t >( row ) ]
		           : nullptr;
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

		return m_sources.m_actions.m_open_url( m_sources.m_actions.m_context, run->m_videos.front( ).c_str( ) );
	}

	bool FullgameScreen::open_run( std::int32_t row ) {
		const speedrun::run_t* run = row_run( row );
		if( !run || run->m_weblink.empty( ) || !m_sources.m_actions.m_open_url )
			return false;

		return m_sources.m_actions.m_open_url( m_sources.m_actions.m_context, run->m_weblink.c_str( ) );
	}

	bool FullgameScreen::practise_run( std::int32_t row ) {
		return m_board.m_can_practise_run && start_fetch( row, after_fetch_t::practise );
	}

	bool FullgameScreen::practise_partner( ) {
		const fullgame_actions_t& actions = m_sources.m_actions;
		return m_board.m_can_practise_partner && actions.m_practise_partner( actions.m_context );
	}

	// the run's demos on a thread of their own; poll_fetch picks up the
	// result on the game thread.
	bool FullgameScreen::start_fetch( std::int32_t row, after_fetch_t after ) {
		const speedrun::run_t* run = row_run( row );
		if( !run )
			return false;

		if( m_fetching ) {
			notice( "A run's demos are downloading already" );
			return false;
		}

		const board_row_t shown = board_row( *run, row );
		if( shown.m_demos != static_cast< std::int32_t >( demo_links_t::downloadable ) ) {
			notice( shown.m_demos_note );
			return false;
		}

		// a thread a cancelled download left is done with by now, or ends soon.
		if( m_fetch.joinable( ) )
			m_fetch.join( );

		m_fetch_run      = *run;
		m_fetch_root     = m_sources.m_game_root ? m_sources.m_game_root( ) : std::string{ };
		m_fetch_category = &current( );
		m_fetch_result   = { };
		m_after          = after;
		m_fetch_done.store( false );
		m_fetch_cancel.store( false );
		m_fetch_bytes.store( 0 );
		m_fetch_total.store( 0 );
		m_shown_percent            = -1;
		m_fetching                 = true;
		m_board.m_downloading      = true;
		m_board.m_download_percent = 0;
		copy_text( m_board.m_download, "Downloading the run's demos" );

		m_fetch = std::thread( [ this ] {
			run_demos::options_t options{ };
			options.m_user_data         = m_user_data.c_str( );
			options.m_user_agent        = m_user_agent.c_str( );
			options.m_transport         = m_demo_transport;
			options.m_transport_context = m_demo_transport_context;
			options.m_cancel            = &m_fetch_cancel;
			options.m_progress          = []( void* context, std::uint64_t received, std::uint64_t total ) {
                auto* screen = static_cast< FullgameScreen* >( context );
                screen->m_fetch_bytes.store( received, std::memory_order_relaxed );
                screen->m_fetch_total.store( total, std::memory_order_relaxed );

                return !screen->m_fetch_cancel.load( std::memory_order_relaxed );
			};

			options.m_progress_context = this;
			run_demos::fetch( m_fetch_run, options, m_fetch_result );

			// what Watch plays, and where the run starts and ends in it.
			if( m_after == after_fetch_t::watch && !m_fetch_cancel.load( std::memory_order_relaxed ) ) {
				// the board's time, in ticks, ends the run where the board does.
				const double board_ticks = static_cast< double >( m_fetch_run.m_time_ms ) / 1000.0 /
				                           default_interval_per_tick;
				m_fetch_paths  = watch_paths( m_fetch_result.m_demos );
				m_fetch_bounds = watch_bounds(
				    *m_fetch_category, m_fetch_paths, m_fetch_root,
				    m_fetch_run.m_time_ms > 0 ? static_cast< std::int32_t >( std::llround( board_ticks ) ) : no_time );
			}

			m_fetch_done.store( true, std::memory_order_release );
		} );
		publish( );

		return true;
	}

	// the download's progress while it runs, its result once it is done.
	// the text changes only with the percent shown.
	bool FullgameScreen::poll_fetch( ) {
		if( !m_fetching )
			return false;

		if( m_fetch_done.load( std::memory_order_acquire ) ) {
			finish_fetch( );
			return true;
		}

		const std::uint64_t total = m_fetch_total.load( std::memory_order_relaxed );
		const std::uint64_t bytes = m_fetch_bytes.load( std::memory_order_relaxed );
		const std::int32_t  percent =
            total > 0 ? static_cast< std::int32_t >( ( bytes < total ? bytes : total ) * 100 / total ) : 0;
		if( percent == m_shown_percent )
			return false;

		m_shown_percent            = percent;
		m_board.m_download_percent = percent;

		if( total > 0 )
			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "Downloading the run's demos \xC2\xB7 %d%%", static_cast< int >( percent ) );

		return true;
	}

	void FullgameScreen::finish_fetch( ) {
		if( m_fetch.joinable( ) )
			m_fetch.join( );

		m_fetching              = false;
		m_board.m_downloading   = false;
		m_board.m_download[ 0 ] = '\0';

		const run_demos::result_t& result = m_fetch_result;
		if( m_fetch_cancel.load( std::memory_order_relaxed ) || result.m_status == run_demos::status_t::cancelled )
			return;

		if( result.m_demos.empty( ) ) {
			const char* reason = result.m_problems.empty( ) ? "the links held no demos"
			                                                : result.m_problems.front( ).m_reason.c_str( );
			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "The run's demos couldn't be downloaded: %s", reason );
			notice( m_board.m_download );

			return;
		}

		if( result.m_status == run_demos::status_t::partial )
			std::snprintf( m_board.m_download, sizeof( m_board.m_download ),
			               "%u demos; some of the run's links couldn't be fetched",
			               static_cast< unsigned >( result.m_demos.size( ) ) );

		const fullgame_actions_t& actions = m_sources.m_actions;

		if( m_after == after_fetch_t::practise ) {
			// the partner set takes every demo: both robots where the run has them.
			std::vector< std::string > paths;

			for( const run_demos::demo_t& demo : result.m_demos )
				paths.push_back( demo.m_path );

			if( !actions.m_practise_run ||
			    !actions.m_practise_run( actions.m_context, m_fetch_run.m_id.c_str( ), paths ) )
				notice( "The recorded partner couldn't start with this run" );

			return;
		}

		// the row of the run, for its title; the board may have reloaded.
		std::string title = m_fetch_run.m_id;

		for( std::size_t row = 0; row < m_runs.size( ); ++row ) {
			if( m_runs[ row ].m_id == m_fetch_run.m_id )
				title = run_title( board_row( m_runs[ row ], static_cast< std::int32_t >( row ) ) );
		}

		if( !watch_list( m_fetch_paths, title.c_str( ), m_fetch_bounds ) )
			notice( "The run's demos couldn't play" );
	}

	bool FullgameScreen::watch_list( const std::vector< std::string >& paths, const char* title,
	                                 const watch_bounds_t& bounds ) {
		if( !m_watch.play_list( paths, title ) )
			return false;

		if( m_sources.m_timer )
			m_sources.m_timer->watch( &watched_run, this, bounds );

		return true;
	}

	void FullgameScreen::cancel_download( ) {
		if( !m_fetching )
			return;

		m_fetch_cancel.store( true, std::memory_order_relaxed );
		copy_text( m_board.m_download, "Stopping the download\xE2\x80\xA6" );
		publish( );
	}

	// waits for the download's thread: only when the screen goes away.
	void FullgameScreen::stop_fetch( ) {
		m_fetch_cancel.store( true, std::memory_order_relaxed );

		if( m_fetch.joinable( ) )
			m_fetch.join( );

		m_fetching            = false;
		m_board.m_downloading = false;
	}

	bool FullgameScreen::play_watched( void* context, const char* path, const char* title ) {
		const fullgame_actions_t& actions = static_cast< FullgameScreen* >( context )->m_sources.m_actions;
		return actions.m_play_demo && actions.m_play_demo( actions.m_context, path, title );
	}

	std::uint32_t FullgameScreen::watch_ends( void* context ) {
		const fullgame_actions_t& actions = static_cast< FullgameScreen* >( context )->m_sources.m_actions;
		return actions.m_demo_ends ? actions.m_demo_ends( actions.m_context ) : 0;
	}

	std::int32_t FullgameScreen::watched_tick( void* context ) {
		const fullgame_actions_t& actions = static_cast< FullgameScreen* >( context )->m_sources.m_actions;
		return actions.m_demo_tick ? actions.m_demo_tick( actions.m_context ) : 0;
	}

	bool FullgameScreen::watched_run( void* context, watched_t& run ) {
		const boards::DemoWatch& watch = static_cast< FullgameScreen* >( context )->m_watch;
		run                            = { watch.list_index( ), watched_tick( context ) };

		return watch.waiting( ) && watch.list_size( ) > 0;
	}

	// back from the run's demos: the screen, on the board it played from.
	void FullgameScreen::watch_back( void* context ) {
		auto* screen = static_cast< FullgameScreen* >( context );
		if( screen->open( ) )
			screen->show_board( true );
	}
}
