#include "cm_screen.h"

#include "cm_bind.h"
#include "menus/menu_screen.h"
#include "screen_input.h"
#include "text.h"

#include <cstring>

namespace p2sr::cm {
	CmScreen::~CmScreen( ) {
		remove( );
	}

	bool CmScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		build_tabs( m_tabs );
		m_single_player_count = 0;
		for( const cm_chapter_t& chapter : cm_chapters )
			m_single_player_count += chapter.m_mode == cm_mode_t::single_player ? 1 : 0;
		m_coop_count = chapter_count - m_single_player_count;
		m_can_watch  = m_sources.m_actions.m_watch != nullptr;
		if( Config* config = m_sources.m_config ) {
			m_browsed = config->find( browsed_setting );
			if( m_browsed == invalid_setting )
				m_browsed =
				    config->add( { browsed_setting, "client", "Menu", "Last browsed chamber",
				                   "The chamber the challenge mode browser showed last; it opens there.",
				                   setting_type_t::text, 0.0, 0.0, 0.0, "", nullptr, 0, setting_store_t::state } );
		}

		// the mode picks which session the panel shows; the frame listener
		// is added only while the browser is open.
		if( Events* events = m_sources.m_events ) {
			if( !events->add_listener< mode_changed_event_t >( &on_mode_changed, this ) )
				return false;
		}

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( "cm" );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		bool bound = m_badge.bind( ui, m_model ) && m_backdrop.bind( ui, m_model ) &&
		             text( "subtitle", m_subtitle, sizeof( m_subtitle ) ) &&
		             text( "search", m_search, sizeof( m_search ) ) &&
		             ui.bind_integer( m_model, "chapter", &m_chapter_value ) &&
		             ui.bind_toggle( m_model, "waiting", &m_waiting ) &&
		             ui.bind_integer( m_model, "selected", &m_selected ) &&
		             text( "sum", m_summary.m_sum, sizeof( m_summary.m_sum ) ) &&
		             text( "completed", m_summary.m_completed, sizeof( m_summary.m_completed ) ) &&
		             ui.bind_list( m_model, "rows", chamber_row_fields, field_count( chamber_row_fields ),
		                           m_rows.data( ), sizeof( chamber_row_t ), &m_row_count ) &&
		             ui.bind_list( m_model, "sp_chapters", chapter_tab_fields, field_count( chapter_tab_fields ),
		                           m_tabs.data( ), sizeof( chapter_tab_t ), &m_single_player_count ) &&
		             ui.bind_list( m_model, "coop_chapters", chapter_tab_fields, field_count( chapter_tab_fields ),
		                           m_tabs.data( ) + m_single_player_count, sizeof( chapter_tab_t ), &m_coop_count );

		// the selected chamber's panel, and what only the browser shows with it.
		ChamberPanel::sources_t panel{ };
		panel.m_ui       = &ui;
		panel.m_store    = m_sources.m_store;
		panel.m_config   = m_sources.m_config;
		panel.m_attempts = m_sources.m_attempts;
		panel.m_actions  = m_sources.m_actions;
		bound            = bound && m_panel.bind( panel, m_model ) &&
		        ui.bind_toggle( m_model, "needs_partner", &m_needs_partner ) &&
		        ui.bind_toggle( m_model, "can_watch", &m_can_watch );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "chapter", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t chapter{ };
			if( argument_number( arguments, count, chapter ) && chapter >= 0 )
				static_cast< CmScreen* >( context )->select_chapter( static_cast< std::size_t >( chapter ) );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< CmScreen* >( context )->select_chamber( index );
		} );
		event( "search", []( void* context, const char* const* arguments, std::size_t count ) {
			static_cast< CmScreen* >( context )->search( count > 0 ? arguments[ 0 ] : "" );
		} );
		event( "searching", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t focused{ };
			static_cast< CmScreen* >( context )->m_searching = argument_number( arguments, count, focused ) &&
			                                                   focused != 0;
		} );
		event( "play",
		       []( void* context, const char* const*, std::size_t ) { static_cast< CmScreen* >( context )->play( ); } );
		event( "practice", []( void* context, const char* const*, std::size_t ) {
			static_cast< CmScreen* >( context )->practice( );
		} );
		event( "watch", []( void* context, const char* const*, std::size_t ) {
			static_cast< CmScreen* >( context )->watch( );
		} );
		event( "back", []( void* context, const char* const*, std::size_t ) {
			static_cast< CmScreen* >( context )->close( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			std::int32_t shift{ };
			argument_number( arguments, count, shift, 1 );
			if( argument_number( arguments, count, key ) )
				static_cast< CmScreen* >( context )->key( key, shift != 0 );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
	}

	void CmScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_panel.unbind( );
		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_built     = false;
		m_searching = false;
		m_sources   = { };
	}

	bool CmScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;
		if( m_open ) {
			refresh( );
			return true;
		}

		// the chamber it showed last, else the one Continue offers, so the
		// browser opens where the player was.
		const Config*      config  = m_sources.m_config;
		const setting_id_t last    = config ? config->find( menu::MenuScreen::last_chamber_setting ) : invalid_setting;
		const char*        browsed = config && m_browsed != invalid_setting ? config->text( m_browsed ) : nullptr;
		const char*        chamber = browsed && find_cm_map( browsed ) ? browsed
		                             : last != invalid_setting         ? config->text( last )
		                                                               : nullptr;
		if( chamber && find_cm_map( chamber ) && !m_search[ 0 ] ) {
			m_chapter  = chapter_of( chamber );
			m_selected = map_index( chamber );
		}

		m_waiting = true;
		refresh( );
		// the store and the game are watched only while it is open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	void CmScreen::close( ) {
		if( m_open )
			remember_browsed( );
		m_panel.close( );
		hold( false );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open      = false;
		m_searching = false;
	}

	void CmScreen::set_badge( const run_mode::badge_t& badge ) {
		if( m_badge.set( badge ) )
			publish( );
	}

	void CmScreen::hold( bool hold ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( actions.m_board_hold )
			actions.m_board_hold( actions.m_context, hold );
	}

	// once the listed chambers' first answers are in, the times show together
	// and later answers wait for the next chapter.
	void CmScreen::wait_for_boards( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		for( std::size_t row = 0; actions.m_board_pending && row < m_row_count; ++row ) {
			if( actions.m_board_pending( actions.m_context, cm_maps[ m_rows[ row ].m_index ].m_file, false ) )
				return;
		}

		m_waiting = false;
		hold( true );
	}

	// the chapters beside the one shown, so switching to one shows its times
	// at once: one chamber at a time, the next when the boards answered, so
	// a chapter the player picks meanwhile is never far back in the queue.
	void CmScreen::ask_ahead( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( !actions.m_board || !actions.m_board_pending || m_search[ 0 ] )
			return;

		for( std::size_t index = 0; index < cm_map_count; ++index ) {
			const cm_map_t& map = cm_maps[ index ];
			if( !( m_chapter > 0 && in_chapter( map, m_chapter - 1 ) ) &&
			    !( m_chapter + 1 < chapter_count && in_chapter( map, m_chapter + 1 ) ) )
				continue;

			board_entry_t entry{ };
			actions.m_board( actions.m_context, map.m_file, entry );
			if( actions.m_board_pending( actions.m_context, map.m_file, false ) )
				return;
		}
	}

	void CmScreen::refresh( ) {
		// other chambers: what waited is let in, and theirs are waited for.
		if( m_open && ( m_chapter != m_built_chapter || std::strcmp( m_search, m_built_search ) != 0 ) ) {
			m_waiting = true;
			hold( false );
		}

		const std::uint32_t revision       = m_sources.m_store ? m_sources.m_store->revision( ) : 0;
		const std::uint32_t board_revision = m_panel.board_revision( );
		if( !m_built || revision != m_built_revision || board_revision != m_built_board_revision ||
		    m_chapter != m_built_chapter || std::strcmp( m_search, m_built_search ) != 0 ) {
			m_built_revision       = revision;
			m_built_board_revision = board_revision;
			m_built_chapter        = m_chapter;
			copy_text( m_built_search, m_search );
			m_built = true;
			build_table( );
		}
		if( m_waiting )
			wait_for_boards( );
		if( !m_waiting )
			ask_ahead( );
		build_detail( );
		m_panel.read_settings( );
		publish( );
	}

	void CmScreen::build_table( ) {
		++m_builds;
		m_chapter_value = static_cast< std::int32_t >( m_chapter );
		if( m_sources.m_store ) {
			m_row_count = build_rows( *m_sources.m_store, m_chapter, m_search, board( ), m_rows.data( ),
			                          m_rows.size( ) );
			cm::build_summary( *m_sources.m_store, m_chapter, m_summary );
		} else {
			m_row_count = 0;
			m_summary   = { };
		}
		format_subtitle( m_chapter, m_search, m_row_count, m_subtitle, sizeof( m_subtitle ) );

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

	// a coop chamber never starts in single player: without a partner Play
	// and Practice open the coop lobby on it, or say why they can't.
	bool CmScreen::partner_missing( const cm_map_t& map ) const {
		const cm_actions_t& actions = m_sources.m_actions;
		return map.m_mode == cm_mode_t::coop && ( !actions.m_partner || !actions.m_partner( actions.m_context ) );
	}

	// the lobby starts the chamber once a partner is in and ready; the map
	// itself never starts from here.
	bool CmScreen::open_lobby( const cm_map_t& map, bool practice ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( !actions.m_coop_lobby || !actions.m_coop_lobby( actions.m_context, map.m_file, practice ) ) {
			notice( lobby_unavailable_text );
			return false;
		}

		remember( map.m_file );
		return true;
	}

	void CmScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void CmScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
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
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;
		if( row == m_row_count )
			return;

		const std::int32_t next = static_cast< std::int32_t >( row ) + step;
		if( next >= 0 && static_cast< std::size_t >( next ) < m_row_count )
			select_chamber( m_rows[ static_cast< std::size_t >( next ) ].m_index );
	}

	void CmScreen::key( std::int32_t key, bool shift ) {
		// typing in the search: only the list's keys and Escape.
		if( m_searching ) {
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

	// Continue offers the chamber next; the menu also remembers it when it loads.
	void CmScreen::remember( const char* map ) {
		Config*            config = m_sources.m_config;
		const setting_id_t last   = config ? config->find( menu::MenuScreen::last_chamber_setting ) : invalid_setting;
		if( last == invalid_setting )
			return;

		config->set_text( last, map );
		if( m_browsed != invalid_setting )
			config->set_text( m_browsed, map );
	}

	// the selected chamber, as the browser closes: saved only when it changed.
	void CmScreen::remember_browsed( ) {
		Config* config = m_sources.m_config;
		if( !config || m_browsed == invalid_setting || m_selected < 0 )
			return;

		const char* kept = config->text( m_browsed );
		if( kept && std::strcmp( kept, cm_maps[ m_selected ].m_file ) == 0 )
			return;

		config->set_text( m_browsed, cm_maps[ m_selected ].m_file );
	}

	bool CmScreen::play( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_selected >= 0 && actions.m_run_mode )
			actions.m_run_mode( actions.m_context );

		return start_selected( );
	}

	bool CmScreen::start_selected( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 )
			return false;

		const cm_map_t& map = cm_maps[ m_selected ];
		if( partner_missing( map ) )
			return open_lobby( map, false );
		if( !actions.m_play || !actions.m_play( actions.m_context, map.m_file ) ) {
			notice( "The chamber couldn't start" );
			return false;
		}

		remember( map.m_file );
		return true;
	}

	bool CmScreen::practice( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 )
			return false;

		const cm_map_t& map = cm_maps[ m_selected ];
		if( partner_missing( map ) )
			return open_lobby( map, true );
		if( !actions.m_practice || !actions.m_practice( actions.m_context, map.m_file ) ) {
			notice( "The chamber couldn't start in practice mode" );
			return false;
		}

		remember( map.m_file );
		return true;
	}

	bool CmScreen::watch( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 || !actions.m_watch )
			return false;

		if( !actions.m_watch( actions.m_context, cm_maps[ m_selected ].m_file ) ) {
			notice( "No PB demo to watch for this chamber" );
			return false;
		}

		return true;
	}

	bool CmScreen::play_map( const char* map ) {
		const std::int32_t index = map_index( map );
		if( index < 0 )
			return false;

		m_chapter     = chapter_of( map );
		m_search[ 0 ] = '\0';
		m_selected    = index;
		refresh( );

		return start_selected( );
	}

	void CmScreen::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* screen = static_cast< CmScreen* >( context );
		screen->m_panel.set_practice( event.m_mode == run_mode_t::practice );
		if( screen->m_open ) {
			screen->build_detail( );
			screen->publish( );
		}
	}

	// only while open: a map that runs (Play started it) or the switch going
	// off closes the browser, and a store that caught up rebuilds it.
	void CmScreen::on_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< CmScreen* >( context );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || map_started( event ) ) {
			screen->close( );
			return;
		}

		const bool store_changed = screen->m_sources.m_store &&
		                           screen->m_sources.m_store->revision( ) != screen->m_built_revision;
		if( store_changed || screen->m_panel.board_revision( ) != screen->m_built_board_revision )
			screen->refresh( );
		// a quick run of selections shows its last chamber's picture once it
		// settles; the board's pictures arrive a few a frame.
		screen->m_panel.tick( event.m_frame_time );
		if( screen->m_backdrop.tick( event.m_frame_time ) )
			screen->publish( );
	}
}
