#include "cm_screen.h"

#include "boards/boards.h"
#include "client.h"
#include "cm_bind.h"
#include "find_or_add.h"
#include "menus/menu_screen.h"
#include "practice/practice_screen.h"
#include "screen_input.h"
#include "text.h"

#include <cstring>

// the challenge mode browser: opening it, its chamber table and its keys.
// cm_screen_play.cpp has what its buttons start.
namespace p2sr::cm {
	CmScreen::CmScreen( ) : Screen{ screen_id } {
		needs< menu::MenuScreen >( );
		after< boards::Boards >( );
	}

	CmScreen::~CmScreen( ) {
		remove( );
	}

	void CmScreen::install( ) {
		// the chapter pills, in two groups.
		build_tabs( m_tabs );
		m_single_player_count = 0;

		for( const cm_chapter_t& chapter : cm_chapters )
			m_single_player_count += chapter.m_mode == cm_mode_t::single_player ? 1 : 0;

		m_coop_count = chapter_count - m_single_player_count;

		m_browsed = find_or_add( config( ), { browsed_setting, "client", "Menu", "Last browsed chamber",
		                                      "The chamber the challenge mode browser showed last; it opens there.",
		                                      setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );

		// the mode picks which session the panel shows.
		listen< &CmScreen::on_mode_changed >( );

		Screen::install( );
	}

	void CmScreen::bind_values( model_binder_t& bind ) {
		bind_badge( bind );
		bind.also( m_backdrop.bind( ui( ), model( ) ) );

		// the list and its search.
		bind.value( "subtitle", m_subtitle );
		bind.value( "search", m_search );
		bind.value( "chapter", m_chapter_value );
		bind.value( "waiting", m_waiting );
		bind.value( "selected", m_selected );
		bind.value( "sum", m_summary.m_sum );
		bind.value( "completed", m_summary.m_completed );
		bind.list( "rows", chamber_row_fields, m_rows.data( ), m_row_count );
		bind.list( "sp_chapters", chapter_tab_fields, m_tabs.data( ), m_single_player_count );
		bind.list( "coop_chapters", chapter_tab_fields, m_tabs.data( ) + m_single_player_count, m_coop_count );

		// the selected chamber's panel, and what only the browser shows with it.
		bind.also( m_panel.bind( client( ), model( ) ) );
		bind.value( "needs_partner", m_needs_partner );

		bind_events( bind );
	}

	void CmScreen::bind_events( model_binder_t& bind ) {
		bind.event< &CmScreen::chapter_event >( "chapter" );
		bind.event< &CmScreen::select_chamber >( "pick" );
		bind.event< &CmScreen::search >( "search" );
		bind.event< &CmScreen::focus_search >( "searching" );
		bind.event< &CmScreen::play >( "play" );
		bind.event< &CmScreen::practice >( "practice" );
		bind.event< &CmScreen::watch >( "watch" );
		bind.event< &CmScreen::close >( "back" );
		bind.event< &CmScreen::key >( "key" );
	}

	void CmScreen::chapter_event( std::int32_t chapter ) {
		if( chapter >= 0 )
			select_chapter( static_cast< std::size_t >( chapter ) );
	}

	void CmScreen::focus_search( bool focused ) {
		m_searching = focused;
	}

	void CmScreen::remove( ) {
		Screen::remove( );

		m_panel.unbind( );
		m_built = false;
	}

	bool CmScreen::open( ) {
		if( showing( ) )
			refresh( );

		return Screen::open( );
	}

	void CmScreen::prepare( bool again ) {
		if( !again )
			select_start( );

		m_waiting = true;
		refresh( );
	}

	// where the player was: the chamber it showed last, else the one Continue offers.
	void CmScreen::select_start( ) {
		const char* chamber = config( ).text( m_browsed );

		if( !find_cm_map( chamber ) )
			chamber = config( ).text( config( ).find( menu::MenuScreen::last_chamber_setting ) );

		if( find_cm_map( chamber ) && !m_search[ 0 ] ) {
			m_chapter  = chapter_of( chamber );
			m_selected = map_index( chamber );
		}
	}

	void CmScreen::closing( ) {
		remember_browsed( );
		m_panel.close( );
		hold( false );
		m_searching = false;
	}

	// the boards' answers wait while it lists times, but not under the Practice screen.
	void CmScreen::hold( bool hold ) {
		const bool practice_over = get< practice::PracticeScreen >( ).showing( );

		get< boards::Boards >( ).hold( hold && !practice_over );
	}

	// once the listed chambers' first answers are in, the times show together
	// and later answers wait for the next chapter.
	void CmScreen::wait_for_boards( ) {
		const boards::Boards& boards = get< boards::Boards >( );

		for( std::size_t row = 0; row < m_row_count; ++row ) {
			if( boards.pending( cm_maps[ m_rows[ row ].m_index ].m_file ) )
				return;
		}

		m_waiting = false;
		hold( true );
	}

	// the chapters beside the one shown, so switching to one shows its times
	// at once: one chamber at a time, the next when the boards answered, so
	// a chapter the player picks meanwhile is never far back in the queue.
	void CmScreen::ask_ahead( ) {
		if( m_search[ 0 ] )
			return;

		boards::Boards& boards = get< boards::Boards >( );

		for( std::size_t index = 0; index < cm_map_count; ++index ) {
			const cm_map_t& map    = cm_maps[ index ];
			const bool      before = m_chapter > 0 && in_chapter( map, m_chapter - 1 );
			const bool      after  = m_chapter + 1 < chapter_count && in_chapter( map, m_chapter + 1 );
			if( !before && !after )
				continue;

			board_entry_t entry{ };
			boards.lookup( map.m_file, entry );

			// still out: the next one is asked for once it is in.
			if( boards.pending( map.m_file ) )
				return;
		}
	}

	bool CmScreen::list_changed( ) const noexcept {
		return m_chapter != m_built_chapter || std::strcmp( m_search, m_built_search ) != 0;
	}

	void CmScreen::refresh( ) {
		// other chambers: what waited is let in, and theirs are waited for.
		if( showing( ) && list_changed( ) ) {
			m_waiting = true;
			hold( false );
		}

		// the table only when what it shows changed.
		const std::uint32_t revision       = store( ).revision( );
		const std::uint32_t board_revision = boards_revision( client( ) );
		const bool          answers        = revision != m_built_revision || board_revision != m_built_board_revision;

		if( !m_built || answers || list_changed( ) ) {
			m_built_revision       = revision;
			m_built_board_revision = board_revision;
			m_built_chapter        = m_chapter;
			copy_text( m_built_search, m_search );
			m_built = true;

			build_table( );
		}

		// the times show once they are all in; then the chapters beside it are asked for.
		if( m_waiting )
			wait_for_boards( );

		if( !m_waiting )
			ask_ahead( );

		// the panel and its toggles, always.
		build_detail( );
		m_panel.read_settings( );
		publish( );
	}

	void CmScreen::build_table( ) {
		m_chapter_value = static_cast< std::int32_t >( m_chapter );

		m_row_count = build_rows( store( ), m_chapter, m_search, &get< boards::Boards >( ), m_rows.data( ), m_rows.size( ) );
		build_summary( store( ), m_chapter, m_summary );

		// the list's head: the chapter's name, or how many a search found.
		if( m_search[ 0 ] || m_chapter >= chapter_count )
			format_subtitle( m_chapter, m_search, m_row_count, m_subtitle, sizeof( m_subtitle ) );
		else
			copy_text( m_subtitle, cm_chapters[ m_chapter ].m_name );

		// the selection stays when it is still listed, else the first row.
		for( std::size_t row = 0; row < m_row_count; ++row ) {
			if( m_rows[ row ].m_index == m_selected )
				return;
		}

		m_selected = m_row_count > 0 ? m_rows[ 0 ].m_index : -1;
	}

	void CmScreen::build_detail( ) {
		m_panel.select( m_selected );
		m_needs_partner = m_selected >= 0 && partner_missing( cm_maps[ m_selected ] );
		m_backdrop.select( m_selected >= 0 ? cm_maps[ m_selected ].m_file : nullptr );
	}

	void CmScreen::notice( const char* text ) {
		ui( ).toast( text, toast_t::info );
	}

	void CmScreen::select_chapter( std::size_t chapter ) {
		if( chapter >= chapter_count )
			return;

		// a chapter shows its own chambers, so a search ends.
		m_chapter     = chapter;
		m_search[ 0 ] = '\0';
		refresh( );
	}

	void CmScreen::select_chamber( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= cm_map_count || index == m_selected )
			return;

		m_selected = index;
		build_detail( );
		publish( );
	}

	void CmScreen::search( const char* text ) {
		copy_text( m_search, text ? text : "" );
		refresh( );
	}

	void CmScreen::move_selection( std::int32_t step ) {
		// where is it in the list?
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;

		if( row == m_row_count )
			return;

		const std::int32_t next = static_cast< std::int32_t >( row ) + step;
		if( next >= 0 && static_cast< std::size_t >( next ) < m_row_count )
			select_chamber( m_rows[ static_cast< std::size_t >( next ) ].m_index );
	}

	// typing in the search: only the list's keys and Escape.
	void CmScreen::search_key( std::int32_t key ) {
		switch( key ) {
		case ui_key::up:
			move_selection( -1 );
			break;
		case ui_key::down:
			move_selection( 1 );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			play( );
			break;
		case ui_key::escape:
			if( !m_panel.key( key ) )
				close( );

			break;
		default:
			break;
		}
	}

	void CmScreen::key( std::int32_t key, bool shift ) {
		if( m_searching ) {
			search_key( key );
			return;
		}

		if( m_panel.key( key, shift ) )
			return;

		switch( key ) {
		case ui_key::up:
			move_selection( -1 );
			break;
		case ui_key::down:
			move_selection( 1 );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			play( );
			break;
		case ui_key::p:
			practice( );
			break;
		case ui_key::c:
			m_badge.open_check( );
			break;
		case ui_key::w:
			watch( );
			break;
		case ui_key::escape:
			close( );
			break;
		case ui_key::left:
			if( m_chapter > 0 )
				select_chapter( m_chapter - 1 );

			break;
		case ui_key::right:
			select_chapter( m_chapter + 1 );
			break;
		default:
			break;
		}
	}

	// the selected chamber, as the browser closes: saved only when it changed.
	void CmScreen::remember_browsed( ) {
		if( m_selected < 0 )
			return;

		const char* map = cm_maps[ m_selected ].m_file;
		if( std::strcmp( config( ).text( m_browsed ), map ) != 0 )
			config( ).set_text( m_browsed, map );
	}

	void CmScreen::on_mode_changed( const mode_changed_event_t& event ) {
		m_panel.set_practice( event.m_mode == run_mode_t::practice );

		if( showing( ) ) {
			build_detail( );
			publish( );
		}
	}

	// a map that runs (Play started it) closes the browser, and a store that caught up rebuilds it.
	void CmScreen::frame( const frame_event_t& event ) {
		if( map_started( event ) ) {
			close( );
			return;
		}

		if( store( ).revision( ) != m_built_revision || boards_revision( client( ) ) != m_built_board_revision )
			refresh( );

		// a quick run of selections shows its last chamber's picture once it
		// settles; the board's pictures arrive a few a frame.
		m_panel.tick( event.m_frame_time );

		if( m_backdrop.tick( event.m_frame_time ) )
			publish( );
	}
}
