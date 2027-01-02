#include "pause_screen.h"

#include "boards/boards.h"
#include "client.h"
#include "cm_maps.h"
#include "screen_input.h"

#include <cstddef>

// the pause menu's Select chamber: the session's chapters, their chambers and loading one.
namespace p2sr::pause {
	namespace {
		// the session's chapters are the single player ones or the coop courses.
		cm_mode_t select_mode( chamber_select_t select ) noexcept {
			return select == chamber_select_t::coop_host ? cm_mode_t::coop : cm_mode_t::single_player;
		}
	}

	void PauseScreen::open_picker( ) {
		// the session's chapters.
		const cm_mode_t mode = select_mode( m_view.m_select );
		cm::build_tabs( m_tabs );
		m_tab_count = 0;

		for( std::size_t chapter = 0; chapter < cm::chapter_count; ++chapter ) {
			if( cm_chapters[ chapter ].m_mode == mode )
				m_tabs[ m_tab_count++ ] = m_tabs[ chapter ];
		}

		// it opens on the chamber the player is in, or the first chapter outside one.
		const char* map        = m_sources.m_state ? m_sources.m_state->m_map : "";
		const bool  in_chamber = chamber_fits( m_view.m_select, map );
		m_picked               = in_chamber ? cm::map_index( map ) : -1;
		m_picking              = true;
		m_panel.read_settings( );
		show_chapter( in_chamber ? static_cast< std::int32_t >( cm::chapter_of( map ) ) : m_tabs[ 0 ].m_index );
	}

	void PauseScreen::close_picker( ) {
		if( !m_picking )
			return;

		m_panel.close( );
		m_picking = false;
		m_focus   = static_cast< std::int32_t >( entry_t::select_chamber );
		publish( );
	}

	bool PauseScreen::show_chapter( std::int32_t chapter ) {
		// is it one of the session's chapters?
		bool known{ };

		for( std::size_t tab = 0; tab < m_tab_count; ++tab )
			known = known || m_tabs[ tab ].m_index == chapter;

		if( !picking( ) || !known || !m_sources.m_store )
			return false;

		// its chambers, with the boards' answers so far.
		const auto index       = static_cast< std::size_t >( chapter );
		m_chapter              = chapter;
		auto& boards           = get< boards::Boards >( );
		m_row_count            = cm::build_rows( *m_sources.m_store, index, "", &boards, m_rows.data( ), m_rows.size( ) );
		m_built_board_revision = cm::boards_revision( client( ) );
		copy_text( m_chapter_title, cm_chapters[ index ].m_name );

		// the pick stays when the chapter holds it, else it moves to the first chamber.
		bool kept{ };

		for( std::size_t row = 0; row < m_row_count; ++row )
			kept = kept || m_rows[ row ].m_index == m_picked;

		if( !kept )
			m_picked = m_row_count ? m_rows[ 0 ].m_index : -1;

		m_panel.select( m_picked );
		publish( );

		return true;
	}

	bool PauseScreen::pick_chamber( std::int32_t index ) {
		if( !picking( ) )
			return false;

		for( std::size_t row = 0; row < m_row_count; ++row ) {
			if( m_rows[ row ].m_index != index )
				continue;

			m_picked = index;
			m_panel.select( index );
			publish( );

			return true;
		}

		return false;
	}

	void PauseScreen::step_chamber( std::int32_t step ) {
		for( std::size_t row = 0; row < m_row_count; ++row ) {
			if( m_rows[ row ].m_index != m_picked )
				continue;

			// at either end the pick stays.
			const auto next = static_cast< std::int32_t >( row ) + step;
			if( next >= 0 && next < static_cast< std::int32_t >( m_row_count ) )
				pick_chamber( m_rows[ next ].m_index );

			return;
		}
	}

	void PauseScreen::step_chapter( std::int32_t step ) {
		for( std::size_t tab = 0; tab < m_tab_count; ++tab ) {
			if( m_tabs[ tab ].m_index != m_chapter )
				continue;

			// at either end the chapter stays.
			const auto next = static_cast< std::int32_t >( tab ) + step;
			if( next >= 0 && next < static_cast< std::int32_t >( m_tab_count ) )
				show_chapter( m_tabs[ next ].m_index );

			return;
		}
	}

	void PauseScreen::load_chamber( ) {
		if( !picking( ) || m_picked < 0 || m_picked >= static_cast< std::int32_t >( cm_map_count ) )
			return;

		const char* map = cm_maps[ m_picked ].m_file;
		if( !m_view.m_can_select || !chamber_fits( m_view.m_select, map ) ) {
			notice( "That chamber can't load in this session" );
			return;
		}

		// the menu closes first, as for Restart: the client resumes and loads.
		close( );
		const pause_actions_t& actions = m_sources.m_actions;
		if( !actions.m_load_chamber || !actions.m_load_chamber( actions.m_context, map ) )
			notice( "The chamber couldn't load" );
	}

	void PauseScreen::picker_key( std::int32_t key ) {
		switch( key ) {
		case ui_key::up:
			step_chamber( -1 );
			break;
		case ui_key::down:
			step_chamber( 1 );
			break;
		case ui_key::left:
			step_chapter( -1 );
			break;
		case ui_key::right:
			step_chapter( 1 );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			load_chamber( );
			break;
		case ui_key::escape:
			close_picker( );
			break;
		default:
			break;
		}
	}
}
