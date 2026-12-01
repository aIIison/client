#include "cm_screen.h"

#include "menu/menu_screen.h"
#include "screen_input.h"
#include "text.h"
#include "timer/timer.h"

#include <cstdio>
#include <cstring>

namespace p2sr::cm {
	namespace {
		// each toggle's row and its name for "isn't available yet".
		struct toggle_info_t {
			feature_t   m_feature;
			const char* m_name;
		};

		constexpr toggle_info_t toggles[]{
		    { feature_t::pb_ghost, "PB ghost" },
		    { feature_t::auto_restart, "Auto-restart" },
		    { feature_t::auto_demos, "Record demo" },
		};
		static_assert( sizeof( toggles ) / sizeof( toggles[ 0 ] ) == static_cast< std::size_t >( toggle_t::count ), "one row per toggle" );

		const ui_field_t row_fields[]{
		    { "index", ui_value_t::integer, offsetof( chamber_row_t, m_index ), 0 },
		    { "number", ui_value_t::text, offsetof( chamber_row_t, m_number ), sizeof( chamber_row_t::m_number ) },
		    { "name", ui_value_t::text, offsetof( chamber_row_t, m_name ), sizeof( chamber_row_t::m_name ) },
		    { "pb", ui_value_t::text, offsetof( chamber_row_t, m_pb ), sizeof( chamber_row_t::m_pb ) },
		    { "world_record", ui_value_t::text, offsetof( chamber_row_t, m_world_record ), sizeof( chamber_row_t::m_world_record ) },
		    { "gap", ui_value_t::text, offsetof( chamber_row_t, m_gap ), sizeof( chamber_row_t::m_gap ) },
		    { "has_pb", ui_value_t::toggle, offsetof( chamber_row_t, m_has_pb ), 0 },
		    { "has_gap", ui_value_t::toggle, offsetof( chamber_row_t, m_has_gap ), 0 },
		    { "gap_behind", ui_value_t::toggle, offsetof( chamber_row_t, m_gap_behind ), 0 },
		    { "attempts", ui_value_t::integer, offsetof( chamber_row_t, m_attempts ), 0 },
		};

		const ui_field_t tab_fields[]{
		    { "index", ui_value_t::integer, offsetof( chapter_tab_t, m_index ), 0 },
		    { "label", ui_value_t::text, offsetof( chapter_tab_t, m_label ), sizeof( chapter_tab_t::m_label ) },
		};

		const ui_field_t bar_fields[]{
		    { "height", ui_value_t::integer, offsetof( bar_t, m_height ), 0 },
		    { "pb", ui_value_t::toggle, offsetof( bar_t, m_pb ), 0 },
		};

		const ui_field_t board_fields[]{
		    { "row", ui_value_t::integer, offsetof( boards::board_row_t, m_row ), 0 },
		    { "rank", ui_value_t::text, offsetof( boards::board_row_t, m_rank ), sizeof( boards::board_row_t::m_rank ) },
		    { "name", ui_value_t::text, offsetof( boards::board_row_t, m_name ), sizeof( boards::board_row_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( boards::board_row_t, m_time ), sizeof( boards::board_row_t::m_time ) },
		    { "you", ui_value_t::toggle, offsetof( boards::board_row_t, m_you ), 0 },
		    { "gap_before", ui_value_t::toggle, offsetof( boards::board_row_t, m_gap_before ), 0 },
		    { "can_watch", ui_value_t::toggle, offsetof( boards::board_row_t, m_can_watch ), 0 },
		    { "has_video", ui_value_t::toggle, offsetof( boards::board_row_t, m_has_video ), 0 },
		    { "compared", ui_value_t::toggle, offsetof( boards::board_row_t, m_compared ), 0 },
		};

		const ui_field_t reset_fields[]{
		    { "name", ui_value_t::text, offsetof( hud::reset_row_t, m_name ), sizeof( hud::reset_row_t::m_name ) },
		    { "count", ui_value_t::integer, offsetof( hud::reset_row_t, m_count ), 0 },
		};

		const ui_field_t history_fields[]{
		    { "time", ui_value_t::text, offsetof( history_row_t, m_time ), sizeof( history_row_t::m_time ) },
		    { "date", ui_value_t::text, offsetof( history_row_t, m_date ), sizeof( history_row_t::m_date ) },
		    { "source", ui_value_t::text, offsetof( history_row_t, m_source ), sizeof( history_row_t::m_source ) },
		};

		const ui_field_t choice_fields[]{
		    { "id", ui_value_t::integer, offsetof( choice_row_t, m_id ), 0 },
		    { "value", ui_value_t::text, offsetof( choice_row_t, m_value ), sizeof( choice_row_t::m_value ) },
		};

		// the entries a choice setting offers now: its list ends early at a null id.
		std::size_t offered( const setting_info_t& info ) noexcept {
			std::size_t count{ };
			while( info.m_choices && count < info.m_choice_count && info.m_choices[ count ].m_id )
				++count;
			return count;
		}

		// the entry the setting holds; count when it holds none of them.
		std::size_t current_entry( const Config& config, setting_id_t setting, const setting_info_t& info ) noexcept {
			const char*       value = config.text( setting );
			const std::size_t count = offered( info );
			for( std::size_t index = 0; index < count; ++index ) {
				if( value && std::strcmp( info.m_choices[ index ].m_id, value ) == 0 )
					return index;
			}
			return count;
		}

		template < std::size_t count >
		constexpr std::size_t field_count( const ui_field_t ( & )[ count ] ) noexcept {
			return count;
		}
	}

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
		m_coop_count  = chapter_count - m_single_player_count;
		m_can_watch   = m_sources.m_actions.m_watch != nullptr;
		m_has_board   = m_sources.m_actions.m_board_panel != nullptr;
		m_can_compare = m_sources.m_actions.m_compare_run != nullptr;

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
		const auto toggle = [ & ]( const char* name, bool* value ) {
			return ui.bind_toggle( m_model, name, value );
		};
		detail_t& detail = m_detail;
		bool      bound  = m_badge.bind( ui, m_model ) && m_backdrop.bind( ui, m_model ) && text( "subtitle", m_subtitle, sizeof( m_subtitle ) ) &&
		             text( "search", m_search, sizeof( m_search ) ) && ui.bind_integer( m_model, "chapter", &m_chapter_value ) &&
		             ui.bind_integer( m_model, "selected", &m_selected ) && text( "sum", m_summary.m_sum, sizeof( m_summary.m_sum ) ) &&
		             text( "completed", m_summary.m_completed, sizeof( m_summary.m_completed ) ) &&
		             ui.bind_list( m_model, "rows", row_fields, field_count( row_fields ), m_rows.data( ), sizeof( chamber_row_t ), &m_row_count ) &&
		             ui.bind_list( m_model, "sp_chapters", tab_fields, field_count( tab_fields ), m_tabs.data( ), sizeof( chapter_tab_t ), &m_single_player_count ) &&
		             ui.bind_list( m_model, "coop_chapters", tab_fields, field_count( tab_fields ), m_tabs.data( ) + m_single_player_count, sizeof( chapter_tab_t ), &m_coop_count );

		// the panel.
		bound = bound && text( "eyebrow", detail.m_eyebrow, sizeof( detail.m_eyebrow ) ) && text( "name", detail.m_name, sizeof( detail.m_name ) ) &&
		        text( "pb", detail.m_pb, sizeof( detail.m_pb ) ) && toggle( "has_pb", &detail.m_has_pb ) && toggle( "needs_partner", &m_needs_partner ) &&
		        text( "world_record", detail.m_world_record, sizeof( detail.m_world_record ) ) && text( "gap", detail.m_gap, sizeof( detail.m_gap ) ) &&
		        toggle( "has_gap", &detail.m_has_gap ) && toggle( "gap_behind", &detail.m_gap_behind ) && text( "rank", detail.m_rank, sizeof( detail.m_rank ) ) &&
		        text( "median", detail.m_median, sizeof( detail.m_median ) ) && text( "session", detail.m_session, sizeof( detail.m_session ) ) &&
		        ui.bind_list( m_model, "bars", bar_fields, field_count( bar_fields ), detail.m_bars.data( ), sizeof( bar_t ), &detail.m_bar_count ) &&
		        ui.bind_list( m_model, "resets", reset_fields, field_count( reset_fields ), detail.m_resets.data( ), sizeof( hud::reset_row_t ), &detail.m_reset_count ) &&
		        toggle( "ghost", &m_toggles[ 0 ] ) && toggle( "auto_restart", &m_toggles[ 1 ] ) && toggle( "record_demo", &m_toggles[ 2 ] ) &&
		        toggle( "ghost_available", &m_toggles_available[ 0 ] ) && toggle( "auto_restart_available", &m_toggles_available[ 1 ] ) &&
		        toggle( "record_demo_available", &m_toggles_available[ 2 ] ) && toggle( "can_watch", &m_can_watch );

		// where the PB comes from, and the PB history.
		bound = bound && text( "pb_note", detail.m_pb_note, sizeof( detail.m_pb_note ) ) &&
		        ui.bind_list( m_model, "pb_history", history_fields, field_count( history_fields ), detail.m_history.data( ), sizeof( history_row_t ), &detail.m_history_count );

		// the board tab.
		boards::board_panel_t& panel = m_panel;
		bound                        = bound && toggle( "has_board", &m_has_board ) && toggle( "board_tab", &m_board_tab ) && toggle( "history_tab", &m_history_tab ) &&
		        ui.bind_list( m_model, "board_rows", board_fields, field_count( board_fields ), panel.m_rows.data( ), sizeof( boards::board_row_t ), &panel.m_count ) &&
		        text( "board_rank", panel.m_rank, sizeof( panel.m_rank ) ) && text( "board_note", panel.m_note, sizeof( panel.m_note ) ) && toggle( "board_loading", &panel.m_loading ) &&
		        toggle( "downloading", &panel.m_downloading ) && ui.bind_integer( m_model, "download_percent", &panel.m_download_percent ) &&
		        text( "download", panel.m_download, sizeof( panel.m_download ) ) && toggle( "can_compare", &m_can_compare ) && toggle( "comparing", &panel.m_comparing ) &&
		        text( "compare_line", panel.m_compare, sizeof( panel.m_compare ) ) && text( "compare_note", panel.m_compare_note, sizeof( panel.m_compare_note ) );

		// Compare against: the timer's setting, picked from a dropdown as in Settings.
		Dropdown::source_t dropdown{ };
		dropdown.m_fill = []( void* context, std::int32_t, Dropdown& list ) {
			const auto*           screen = static_cast< CmScreen* >( context );
			setting_id_t          setting{ };
			const setting_info_t* info = screen->comparison_setting( setting );
			if( !info )
				return false;

			const std::size_t count   = offered( *info );
			const std::size_t current = current_entry( *screen->m_sources.m_config, setting, *info );
			for( std::size_t index = 0; index < count; ++index )
				list.add( info->m_choices[ index ].m_label, index == current );
			return count > 0;
		};
		dropdown.m_pick = []( void* context, std::int32_t, std::size_t index ) {
			static_cast< CmScreen* >( context )->choose_comparison( index );
		};
		dropdown.m_step = []( void* context, std::int32_t, std::int32_t direction ) {
			auto*                 screen = static_cast< CmScreen* >( context );
			setting_id_t          setting{ };
			const setting_info_t* info  = screen->comparison_setting( setting );
			const std::size_t     count = info ? offered( *info ) : 0;
			if( count == 0 )
				return;

			// from a value outside the list, Left goes to the last entry and Right to the first.
			const std::size_t current = current_entry( *screen->m_sources.m_config, setting, *info );
			const std::size_t next    = current == count ? ( direction < 0 ? count - 1 : 0 ) : ( current + count + ( direction < 0 ? count - 1 : 1 ) ) % count;
			screen->choose_comparison( next );
		};
		dropdown.m_context = this;
		bound              = bound && ui.bind_list( m_model, "compare_rows", choice_fields, field_count( choice_fields ), &m_compare, sizeof( choice_row_t ), &m_compare_count ) &&
		        m_dropdown.bind( ui, m_model, dropdown );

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
			static_cast< CmScreen* >( context )->m_searching = argument_number( arguments, count, focused ) && focused != 0;
		} );
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t which{ };
			if( argument_number( arguments, count, which ) && which >= 0 && which < static_cast< std::int32_t >( toggle_t::count ) )
				static_cast< CmScreen* >( context )->toggle( static_cast< toggle_t >( which ) );
		} );
		event( "play", []( void* context, const char* const*, std::size_t ) {
			static_cast< CmScreen* >( context )->play( );
		} );
		event( "practice", []( void* context, const char* const*, std::size_t ) {
			static_cast< CmScreen* >( context )->practice( );
		} );
		event( "watch", []( void* context, const char* const*, std::size_t ) {
			static_cast< CmScreen* >( context )->watch( );
		} );
		event( "board_tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t board{ };
			if( argument_number( arguments, count, board ) )
				static_cast< CmScreen* >( context )->show_board( board != 0 );
		} );
		event( "history_tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t history{ };
			if( argument_number( arguments, count, history ) )
				static_cast< CmScreen* >( context )->show_history( history != 0 );
		} );
		event( "watch_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< CmScreen* >( context )->watch_run( row );
		} );
		event( "watch_video", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< CmScreen* >( context )->watch_video( row );
		} );
		event( "compare_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< CmScreen* >( context )->compare_run( row );
		} );
		event( "cancel_download", []( void* context, const char* const*, std::size_t ) {
			const cm_actions_t& actions = static_cast< CmScreen* >( context )->m_sources.m_actions;
			if( actions.m_cancel_download )
				actions.m_cancel_download( actions.m_context );
		} );
		event( "back", []( void* context, const char* const*, std::size_t ) {
			static_cast< CmScreen* >( context )->close( );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< CmScreen* >( context )->key( key );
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

		// the chamber Continue offers, so the browser opens where the player was.
		const Config*      config = m_sources.m_config;
		const setting_id_t last   = config ? config->find( menu::MenuScreen::last_chamber_setting ) : invalid_setting;
		if( last != invalid_setting && find_cm_map( config->text( last ) ) && !m_search[ 0 ] ) {
			m_chapter  = chapter_of( config->text( last ) );
			m_selected = map_index( config->text( last ) );
		}

		refresh( );
		// the store and the game are watched only while it is open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );

		return m_open;
	}

	void CmScreen::close( ) {
		m_dropdown.close( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open      = false;
		m_searching = false;
	}

	void CmScreen::set_badge( const char* text, bool legal ) {
		if( m_badge.set( text, legal ) )
			publish( );
	}

	void CmScreen::refresh( ) {
		const std::uint32_t revision       = m_sources.m_store ? m_sources.m_store->revision( ) : 0;
		const std::uint32_t board_revision = this->board_revision( );
		if( !m_built || revision != m_built_revision || board_revision != m_built_board_revision || m_chapter != m_built_chapter || std::strcmp( m_search, m_built_search ) != 0 ) {
			m_built_revision       = revision;
			m_built_board_revision = board_revision;
			m_built_chapter        = m_chapter;
			copy_text( m_built_search, m_search );
			m_built = true;
			build_table( );
		}
		build_detail( );
		read_toggles( );
		read_comparison( );
		publish( );
	}

	void CmScreen::build_table( ) {
		++m_builds;
		m_chapter_value = static_cast< std::int32_t >( m_chapter );
		if( m_sources.m_store ) {
			m_row_count = build_rows( *m_sources.m_store, m_chapter, m_search, board( ), m_rows.data( ), m_rows.size( ) );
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
		if( m_sources.m_store )
			cm::build_detail( *m_sources.m_store, m_sources.m_attempts, m_practice_mode, m_selected, board( ), m_detail );
		else
			m_detail = { };
		m_needs_partner = m_selected >= 0 && partner_missing( cm_maps[ m_selected ] );
		m_backdrop.select( m_selected >= 0 ? cm_maps[ m_selected ].m_file : nullptr );
		build_panel( );
	}

	// a coop chamber never starts in single player: without a partner Play
	// and Practice open the coop lobby (#143) on it, or say why they can't.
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

	// the board is asked for only while its tab shows.
	void CmScreen::build_panel( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( !m_board_tab || !actions.m_board_panel || m_selected < 0 ) {
			m_panel = { };
			return;
		}

		actions.m_board_panel( actions.m_context, cm_maps[ m_selected ].m_file, m_panel );
	}

	std::uint32_t CmScreen::board_revision( ) const {
		const cm_actions_t& actions = m_sources.m_actions;
		return actions.m_board_revision ? actions.m_board_revision( actions.m_context ) : 0;
	}

	void CmScreen::read_toggles( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		for( std::size_t index = 0; index < m_toggles.size( ); ++index ) {
			bool available{ };
			m_toggles[ index ]           = actions.m_feature && actions.m_feature( actions.m_context, toggles[ index ].m_feature, available ) != 0;
			m_toggles_available[ index ] = available;
		}
	}

	const setting_info_t* CmScreen::comparison_setting( setting_id_t& setting ) const {
		const Config* config       = m_sources.m_config;
		setting                    = config ? config->find( timer::compare_setting ) : invalid_setting;
		const setting_info_t* info = setting != invalid_setting ? config->info( setting ) : nullptr;

		return info && info->m_type == setting_type_t::choice ? info : nullptr;
	}

	void CmScreen::read_comparison( ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );
		m_compare_count            = info ? 1 : 0;
		if( !info )
			return;

		const std::size_t current = current_entry( *m_sources.m_config, setting, *info );
		m_compare.m_id            = static_cast< std::int32_t >( setting );
		copy_text( m_compare.m_value, current < offered( *info ) ? info->m_choices[ current ].m_label : m_sources.m_config->text( setting ) );
	}

	bool CmScreen::choose_comparison( std::size_t index ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );
		if( !info || index >= offered( *info ) || !m_sources.m_config->set_text( setting, info->m_choices[ index ].m_id ) )
			return false;

		m_sources.m_config->save( );
		read_comparison( );
		build_panel( );
		publish( );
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

	void CmScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::up:
			move_selection( -1 );
			break;
		case ui_key::down:
			move_selection( 1 );
			break;
		case ui_key::enter:
			play( );
			break;
		case ui_key::escape:
			if( m_panel.m_downloading && m_sources.m_actions.m_cancel_download )
				m_sources.m_actions.m_cancel_download( m_sources.m_actions.m_context );
			else
				close( );
			break;
		case ui_key::b:
			if( !m_searching )
				show_board( !m_board_tab );
			break;
		case ui_key::left:
			if( !m_searching && m_chapter > 0 )
				select_chapter( m_chapter - 1 );
			break;
		case ui_key::right:
			if( !m_searching )
				select_chapter( m_chapter + 1 );
			break;
		case ui_key::g:
			if( !m_searching )
				toggle( toggle_t::pb_ghost );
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
		config->save( );
	}

	bool CmScreen::play( ) {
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

	// the tabs are one choice: the board or the PB history, else the runs.
	void CmScreen::show_board( bool board ) {
		if( ( board == m_board_tab && !m_history_tab ) || ( board && !m_has_board ) )
			return;

		m_board_tab   = board;
		m_history_tab = false;
		build_panel( );
		publish( );
	}

	void CmScreen::show_history( bool history ) {
		if( history == m_history_tab )
			return;

		m_history_tab = history;
		m_board_tab   = m_board_tab && !history;
		build_panel( );
		publish( );
	}

	bool CmScreen::watch_run( std::int32_t row ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 || !actions.m_watch_run )
			return false;

		const bool started = actions.m_watch_run( actions.m_context, cm_maps[ m_selected ].m_file, row );
		if( !started )
			notice( m_panel.m_downloading ? "A demo is downloading already" : "This run has no demo to watch" );
		build_panel( );
		publish( );
		return started;
	}

	// the run becomes what the timer compares against; the panel's line
	// says whose it is and how far its splits got.
	bool CmScreen::compare_run( std::int32_t row ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 || !actions.m_compare_run )
			return false;

		const bool chosen = actions.m_compare_run( actions.m_context, cm_maps[ m_selected ].m_file, row );
		if( !chosen )
			notice( "That run can't be compared against" );
		read_comparison( );
		build_panel( );
		publish( );
		return chosen;
	}

	bool CmScreen::watch_video( std::int32_t row ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_selected < 0 || !actions.m_watch_video )
			return false;

		if( !actions.m_watch_video( actions.m_context, cm_maps[ m_selected ].m_file, row ) ) {
			notice( "The video couldn't be opened" );
			return false;
		}

		notice( "The video opens in your browser" );
		return true;
	}

	void CmScreen::toggle( toggle_t which ) {
		const auto          index   = static_cast< std::size_t >( which );
		const cm_actions_t& actions = m_sources.m_actions;
		if( index >= m_toggles.size( ) )
			return;

		read_toggles( );
		if( !actions.m_set_feature || !actions.m_set_feature( actions.m_context, toggles[ index ].m_feature, m_toggles[ index ] ? 0 : 1 ) ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "%s isn't available yet", toggles[ index ].m_name );
			notice( text );
		}
		read_toggles( );
		publish( );
	}

	bool CmScreen::play_map( const char* map ) {
		const std::int32_t index = map_index( map );
		if( index < 0 )
			return false;

		m_chapter     = chapter_of( map );
		m_search[ 0 ] = '\0';
		m_selected    = index;
		refresh( );

		return play( );
	}

	void CmScreen::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* screen            = static_cast< CmScreen* >( context );
		screen->m_practice_mode = event.m_mode == run_mode_t::practice;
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

		const bool store_changed = screen->m_sources.m_store && screen->m_sources.m_store->revision( ) != screen->m_built_revision;
		if( store_changed || screen->board_revision( ) != screen->m_built_board_revision )
			screen->refresh( );
		// a quick run of selections shows its last chamber's picture once it settles.
		if( screen->m_backdrop.tick( event.m_frame_time ) )
			screen->publish( );
	}
}
