#include "practice_screen.h"

#include "display_format.h"
#include "screen_input.h"
#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr::practice {
	namespace {
		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( map_row_t, m_index ), 0 },
		    { "number", ui_value_t::text, offsetof( map_row_t, m_number ), sizeof( map_row_t::m_number ) },
		    { "name", ui_value_t::text, offsetof( map_row_t, m_name ), sizeof( map_row_t::m_name ) },
		    { "file", ui_value_t::text, offsetof( map_row_t, m_file ), sizeof( map_row_t::m_file ) },
		};

		const ui_field_t tab_fields[]{
		    { "index", ui_value_t::integer, offsetof( cm::chapter_tab_t, m_index ), 0 },
		    { "label", ui_value_t::text, offsetof( cm::chapter_tab_t, m_label ), sizeof( cm::chapter_tab_t::m_label ) },
		};
	}

	std::size_t build_rows( std::size_t chapter, map_row_t* rows, std::size_t capacity ) noexcept {
		const cm_map_t* maps = game_maps( );
		std::size_t     count{ };
		for( std::size_t index = 0; index < game_map_count && count < capacity; ++index ) {
			if( !cm::in_chapter( maps[ index ], chapter ) )
				continue;

			map_row_t& row = rows[ count++ ];
			row.m_index    = static_cast< std::int32_t >( index );
			display::format_chamber_number( count, row.m_number, sizeof( row.m_number ) );
			copy_text( row.m_name, maps[ index ].m_name );
			copy_text( row.m_file, maps[ index ].m_file );
		}

		return count;
	}

	bool find_map( const char* map, std::size_t& chapter, std::int32_t& index ) noexcept {
		const cm_map_t* maps = game_maps( );
		for( std::size_t entry = 0; map && entry < game_map_count; ++entry ) {
			if( std::strcmp( maps[ entry ].m_file, map ) != 0 )
				continue;

			for( std::size_t candidate = 0; candidate < cm::chapter_count; ++candidate ) {
				if( cm::in_chapter( maps[ entry ], candidate ) ) {
					chapter = candidate;
					index   = static_cast< std::int32_t >( entry );
					return true;
				}
			}
		}

		return false;
	}

	PracticeScreen::~PracticeScreen( ) {
		remove( );
	}

	bool PracticeScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		cm::build_tabs( m_tabs );
		m_single_player_count = 0;
		for( const cm_chapter_t& chapter : cm_chapters )
			m_single_player_count += chapter.m_mode == cm_mode_t::single_player ? 1 : 0;
		m_coop_count = cm::chapter_count - m_single_player_count;

		if( Config* config = m_sources.m_config ) {
			m_last_map = config->find( last_map_setting );
			if( m_last_map == invalid_setting )
				m_last_map = config->add( { last_map_setting, "client", "Menu", "Last practice map", "The map the Practice screen started last; it opens there.",
				                            setting_type_t::text, 0.0, 0.0, 0.0, "" } );
			m_challenge_setting = config->find( challenge_setting );
			if( m_challenge_setting == invalid_setting )
				m_challenge_setting = config->add( { challenge_setting, "client", "Menu", "Practice in challenge mode",
				                                     "The Practice screen's Challenge mode switch: maps start in challenge mode while it is on.", setting_type_t::toggle, 0.0,
				                                     0.0, 0.0, nullptr } );
			m_challenge = m_challenge_setting != invalid_setting && config->toggle( m_challenge_setting );
		}

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( m_model, name, buffer, size );
		};
		bool bound = m_badge.bind( ui, m_model ) && m_backdrop.bind( ui, m_model ) && text( "subtitle", m_subtitle, sizeof( m_subtitle ) ) &&
		             text( "name", m_name, sizeof( m_name ) ) && text( "file", m_file, sizeof( m_file ) ) && text( "where", m_where, sizeof( m_where ) ) &&
		             ui.bind_integer( m_model, "chapter", &m_chapter_value ) && ui.bind_integer( m_model, "selected", &m_selected ) &&
		             ui.bind_integer( m_model, "partner", &m_partner ) && ui.bind_toggle( m_model, "challenge", &m_challenge ) &&
		             ui.bind_list( m_model, "rows", row_fields, sizeof( row_fields ) / sizeof( row_fields[ 0 ] ), m_rows.data( ), sizeof( map_row_t ), &m_row_count ) &&
		             ui.bind_list( m_model, "sp_chapters", tab_fields, 2, m_tabs.data( ), sizeof( cm::chapter_tab_t ), &m_single_player_count ) &&
		             ui.bind_list( m_model, "coop_chapters", tab_fields, 2, m_tabs.data( ) + m_single_player_count, sizeof( cm::chapter_tab_t ), &m_coop_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "chapter", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t chapter{ };
			if( argument_number( arguments, count, chapter ) && chapter >= 0 )
				static_cast< PracticeScreen* >( context )->select_chapter( static_cast< std::size_t >( chapter ) );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< PracticeScreen* >( context )->select_map( index );
		} );
		event( "start", []( void* context, const char* const*, std::size_t ) {
			static_cast< PracticeScreen* >( context )->start( );
		} );
		event( "start_partner", []( void* context, const char* const*, std::size_t ) {
			static_cast< PracticeScreen* >( context )->start_partner( );
		} );
		event( "toggle_challenge", []( void* context, const char* const*, std::size_t ) {
			auto* screen = static_cast< PracticeScreen* >( context );
			screen->set_challenge( !screen->challenge( ) );
		} );
		event( "back", []( void* context, const char* const*, std::size_t ) {
			static_cast< PracticeScreen* >( context )->close( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< PracticeScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;

		return bound;
	}

	void PracticeScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_sources   = { };
	}

	bool PracticeScreen::open( ) {
		if( !m_installed || !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		// the last map started here, so the screen opens where the player was.
		std::size_t  chapter{ };
		std::int32_t index{ };
		if( m_sources.m_config && m_last_map != invalid_setting && find_map( m_sources.m_config->text( m_last_map ), chapter, index ) ) {
			m_chapter  = chapter;
			m_selected = index;
		}
		build( );
		if( m_open )
			return true;

		// a map that starts closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	void PracticeScreen::close( ) {
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;
	}

	void PracticeScreen::set_badge( const char* text, bool legal ) {
		if( m_badge.set( text, legal ) )
			publish( );
	}

	// the chapter's rows, and the selection's card; the selection stays when
	// it is in the chapter, else the first map.
	void PracticeScreen::build( ) {
		m_chapter_value = static_cast< std::int32_t >( m_chapter );
		m_row_count     = build_rows( m_chapter, m_rows.data( ), m_rows.size( ) );
		cm::format_subtitle( m_chapter, nullptr, 0, m_subtitle, sizeof( m_subtitle ) );

		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;
		if( row == m_row_count ) {
			row        = 0;
			m_selected = m_row_count > 0 ? m_rows[ 0 ].m_index : -1;
		}

		m_name[ 0 ] = m_file[ 0 ] = m_where[ 0 ] = '\0';
		if( m_selected >= 0 ) {
			const cm_map_t& map = game_maps( )[ m_selected ];
			copy_text( m_name, map.m_name );
			copy_text( m_file, map.m_file );
			std::snprintf( m_where, sizeof( m_where ), "Map %s \xC2\xB7 %s %u", m_rows[ row ].m_number, map.m_mode == cm_mode_t::coop ? "Coop course" : "Chapter",
			               static_cast< unsigned >( map.m_chapter ) );
		}
		m_backdrop.select( m_selected >= 0 ? game_maps( )[ m_selected ].m_file : nullptr );
		const practice_actions_t& actions = m_sources.m_actions;
		m_partner                         = m_selected >= 0 && game_maps( )[ m_selected ].m_mode == cm_mode_t::coop && actions.m_start_partner && actions.m_partner_offered &&
                            actions.m_partner_offered( actions.m_context )
		                                        ? 1
		                                        : 0;
		publish( );
	}

	void PracticeScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void PracticeScreen::select_chapter( std::size_t chapter ) {
		if( chapter >= cm::chapter_count || chapter == m_chapter )
			return;

		m_chapter = chapter;
		build( );
	}

	void PracticeScreen::select_map( std::int32_t index ) {
		if( index < 0 || static_cast< std::size_t >( index ) >= game_map_count || index == m_selected )
			return;

		m_selected = index;
		build( );
	}

	bool PracticeScreen::start( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 )
			return false;

		const char* map = game_maps( )[ m_selected ].m_file;
		if( !actions.m_start || !actions.m_start( actions.m_context, map, m_challenge ) ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The map couldn't start", toast_t::info );
			return false;
		}

		if( m_sources.m_config && m_last_map != invalid_setting ) {
			m_sources.m_config->set_text( m_last_map, map );
			m_sources.m_config->save( );
		}

		return true;
	}

	void PracticeScreen::set_challenge( bool challenge ) {
		if( challenge == m_challenge )
			return;
		m_challenge = challenge;
		if( m_sources.m_config && m_challenge_setting != invalid_setting ) {
			m_sources.m_config->set_toggle( m_challenge_setting, challenge );
			m_sources.m_config->save( );
		}
		publish( );
	}

	bool PracticeScreen::start_partner( ) {
		const practice_actions_t& actions = m_sources.m_actions;
		if( m_partner == 0 || m_selected < 0 )
			return false;

		const char* map = game_maps( )[ m_selected ].m_file;
		if( !actions.m_start_partner( actions.m_context, map ) ) {
			if( m_sources.m_ui )
				m_sources.m_ui->toast( "The map couldn't start with a recorded partner", toast_t::info );
			return false;
		}

		if( m_sources.m_config && m_last_map != invalid_setting ) {
			m_sources.m_config->set_text( m_last_map, map );
			m_sources.m_config->save( );
		}
		return true;
	}

	bool PracticeScreen::start_map( const char* map, bool partner ) {
		std::size_t  chapter{ };
		std::int32_t index{ };
		if( !find_map( map, chapter, index ) )
			return false;

		m_chapter  = chapter;
		m_selected = index;
		build( );
		return partner ? start_partner( ) : start( );
	}

	void PracticeScreen::key( std::int32_t key ) {
		std::size_t row = 0;
		while( row < m_row_count && m_rows[ row ].m_index != m_selected )
			++row;

		switch( key ) {
		case ui_key::up:
			if( row > 0 && row < m_row_count )
				select_map( m_rows[ row - 1 ].m_index );
			break;
		case ui_key::down:
			if( row + 1 < m_row_count )
				select_map( m_rows[ row + 1 ].m_index );
			break;
		case ui_key::left:
			if( m_chapter > 0 )
				select_chapter( m_chapter - 1 );
			break;
		case ui_key::right:
			select_chapter( m_chapter + 1 );
			break;
		case ui_key::enter:
			start( );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	// only while open: a map that runs or the switch going off closes it, and
	// a quick run of selections shows its last map's picture once it settles.
	void PracticeScreen::on_frame( void* context, const frame_event_t& event ) {
		auto* screen = static_cast< PracticeScreen* >( context );
		if( !screen->m_enabled.load( std::memory_order_relaxed ) || map_started( event ) )
			screen->close( );
		else if( screen->m_backdrop.tick( event.m_frame_time ) )
			screen->publish( );
	}
}
