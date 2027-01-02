#include "fullgame_screen.h"

#include "boards/playback.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "clock.h"
#include "config.h"
#include "demos/engine_demo_player.h"
#include "display_format.h"
#include "partner_screen/partner_screen.h"
#include "text.h"
#include "version.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

// the Board tab: speedrun.com's runs, and watching one, its demos downloaded first.
namespace p2sr::fullgame {
	namespace {
		// the row's runners and time, which name a watched run on the
		// playback controls: "a & b · 1:02:03.45".
		std::string run_title( const board_row_t& row ) {
			return std::string{ row.m_name } + display::middle_dot + row.m_time;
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

	// -- the board --

	void FullgameScreen::request_board( ) {
		const category_t& category = current( );
		if( m_board_category == category.m_id )
			return;

		// the boards' worker starts the first time.
		if( !m_speedrun.installed( ) ) {
			if( m_board_transport )
				m_speedrun.set_transport( m_board_transport, m_board_transport_context );

			m_speedrun.install( client( ).user_data( ).c_str( ) );
		}

		// a new board: no slot holds a run.
		m_board_category = category.m_id;
		m_runs.clear( );
		m_board.m_count     = 0;
		m_board.m_head[ 0 ] = '\0';

		for( board_row_t& row : m_board.m_rows )
			row.m_run = -1;

		// the list starts at the top.
		m_window.m_first    = 0;
		m_window.m_capacity = static_cast< std::int32_t >( board_window_rows );
		m_window.m_jump     = 0;
		m_window.m_total    = 0;
		++m_window.m_serial;

		m_board_request   = m_speedrun.board( m_board_category.c_str( ) );
		m_board.m_loading = m_board_request != speedrun::invalid_request;
		copy_text( m_board.m_note, m_board.m_loading ? "Loading the board\xE2\x80\xA6" : "The board couldn't load" );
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
		m_board_request   = speedrun::invalid_request;
		m_board.m_loading = false;

		// none when speedrun.com couldn't be asked; the note says why.
		m_runs           = std::move( result.m_runs );
		m_window.m_total = static_cast< std::int32_t >( m_runs.size( ) );
		fill_rows( );
		format_board_head( m_runs.size( ), m_board.m_head, sizeof( m_board.m_head ) );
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

	// -- scrolling --

	void FullgameScreen::fill_rows( ) {
		const char* player = config( ).text( config( ).find( speedrun::name_setting ) );

		m_board.m_count = fill_board_window( m_runs, m_window.m_first, player, m_board.m_rows.data( ),
		                                     m_board.m_rows.size( ) );
	}

	void FullgameScreen::scroll_board( std::int32_t first ) {
		const auto total = static_cast< std::int32_t >( m_runs.size( ) );
		if( total == 0 )
			return;

		// the rows from there on.
		m_window.m_first = std::clamp( first, 0, std::max( 0, total - m_window.m_capacity ) );
		fill_rows( );

		publish_rows( );
	}

	// a scroll changes the rows and the window only: the rest of the screen's model isn't read again.
	void FullgameScreen::publish_rows( ) {
		if( !installed( ) )
			return;

		for( const char* name : { "board_rows", "board_window" } )
			ui( ).dirty( model( ), name );
	}

	// -- a run of the board --

	const speedrun::run_t* FullgameScreen::row_run( std::int32_t row ) const noexcept {
		if( row < 0 || static_cast< std::size_t >( row ) >= m_runs.size( ) )
			return nullptr;

		return &m_runs[ static_cast< std::size_t >( row ) ];
	}

	bool FullgameScreen::practise_partner( ) {
		return m_board.m_can_practise_partner && get< partner_screen::PartnerScreen >( ).open( );
	}

	// -- a run's demos --

	bool FullgameScreen::watch_run( std::int32_t row ) {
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
		m_fetch_run      = *run;
		m_fetch_root     = Client::game_root( );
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
		options.m_user_data         = client( ).user_data( ).c_str( );
		options.m_user_agent        = user_agent( );
		options.m_transport         = m_demo_transport;
		options.m_transport_context = m_demo_transport_context;
		options.m_cancel            = &m_fetch_cancel;
		options.m_progress          = member_callback< &FullgameScreen::fetch_progress >;
		options.m_progress_context  = this;
		run_demos::fetch( m_fetch_run, options, m_fetch_result );

		// what Watch plays, and where the run starts and ends in it.
		if( !m_fetch_cancel.load( std::memory_order_relaxed ) ) {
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

		watch_fetched( );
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

		get< Timer >( ).watch( member_callback< &FullgameScreen::watched_run >, this, bounds );

		return true;
	}

	bool FullgameScreen::play_watched( const char* path, const char* title ) {
		return get< boards::PlaybackControls >( ).play( path, title );
	}

	std::uint32_t FullgameScreen::watch_ends( ) {
		return game( ).demo_ends( );
	}

	bool FullgameScreen::watched_run( watched_t& run ) {
		run.m_demo = m_watch.list_index( );
		run.m_tick = get< demos::EngineStartFix >( ).playback_tick( );

		return m_watch.waiting( ) && m_watch.list_size( ) > 0;
	}

	void FullgameScreen::watch_back( ) {
		// the screen, on the board it played from.
		if( open( ) )
			show_board( true );
	}
}
