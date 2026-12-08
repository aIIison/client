#include "chamber_panel.h"

#include "cm_maps.h"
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
		    { feature_t::pb_ghost, "Ghost" },
		    { feature_t::auto_restart, "Auto-restart" },
		    { feature_t::auto_demos, "Record demo" },
		};
		static_assert( sizeof( toggles ) / sizeof( toggles[ 0 ] ) == static_cast< std::size_t >( toggle_t::count ), "one row per toggle" );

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
		    { "coop", ui_value_t::toggle, offsetof( boards::board_row_t, m_coop ), 0 },
		    { "roles", ui_value_t::toggle, offsetof( boards::board_row_t, m_roles ), 0 },
		    { "runner", ui_value_t::text, offsetof( boards::board_row_t, m_runners[ 0 ] ), sizeof( boards::board_row_t::m_runners[ 0 ] ) },
		    { "partner", ui_value_t::text, offsetof( boards::board_row_t, m_runners[ 1 ] ), sizeof( boards::board_row_t::m_runners[ 1 ] ) },
		    { "has_demo", ui_value_t::toggle, offsetof( boards::board_row_t, m_has_demo[ 0 ] ), 0 },
		    { "partner_has_demo", ui_value_t::toggle, offsetof( boards::board_row_t, m_has_demo[ 1 ] ), 0 },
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

	bool ChamberPanel::bind( const sources_t& sources, ui_model_t model ) {
		if( !sources.m_ui || model == invalid_model )
			return false;

		unbind( );
		m_sources     = sources;
		m_model       = model;
		m_has_board   = m_sources.m_actions.m_board_panel != nullptr;
		m_can_compare = m_sources.m_actions.m_compare_run != nullptr;

		Ui&        ui   = *m_sources.m_ui;
		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( model, name, buffer, size );
		};
		const auto toggle = [ & ]( const char* name, bool* value ) {
			return ui.bind_toggle( model, name, value );
		};

		// the numbers, the runs tab and the toggles.
		detail_t& detail = m_detail;
		bool      bound  = text( "eyebrow", detail.m_eyebrow, sizeof( detail.m_eyebrow ) ) && text( "name", detail.m_name, sizeof( detail.m_name ) ) &&
		             text( "pb", detail.m_pb, sizeof( detail.m_pb ) ) && toggle( "has_pb", &detail.m_has_pb ) &&
		             text( "world_record", detail.m_world_record, sizeof( detail.m_world_record ) ) && text( "gap", detail.m_gap, sizeof( detail.m_gap ) ) &&
		             toggle( "has_gap", &detail.m_has_gap ) && toggle( "gap_behind", &detail.m_gap_behind ) && text( "rank", detail.m_rank, sizeof( detail.m_rank ) ) &&
		             text( "median", detail.m_median, sizeof( detail.m_median ) ) && text( "session", detail.m_session, sizeof( detail.m_session ) ) &&
		             ui.bind_list( model, "bars", bar_fields, field_count( bar_fields ), detail.m_bars.data( ), sizeof( bar_t ), &detail.m_bar_count ) &&
		             ui.bind_list( model, "resets", reset_fields, field_count( reset_fields ), detail.m_resets.data( ), sizeof( hud::reset_row_t ), &detail.m_reset_count ) &&
		             toggle( "ghost", &m_toggles[ 0 ] ) && toggle( "auto_restart", &m_toggles[ 1 ] ) && toggle( "record_demo", &m_toggles[ 2 ] ) &&
		             toggle( "ghost_available", &m_toggles_available[ 0 ] ) && toggle( "auto_restart_available", &m_toggles_available[ 1 ] ) &&
		             toggle( "record_demo_available", &m_toggles_available[ 2 ] );

		// where the PB comes from, and the PB history.
		bound = bound && text( "pb_note", detail.m_pb_note, sizeof( detail.m_pb_note ) ) &&
		        ui.bind_list( model, "pb_history", history_fields, field_count( history_fields ), detail.m_history.data( ), sizeof( history_row_t ), &detail.m_history_count );

		// the stats tab (#614).
		bound = bound && m_stats.bind( { m_sources.m_ui, m_sources.m_store }, model );

		// the board tab.
		boards::board_panel_t& panel = m_panel;
		bound                        = bound && toggle( "has_board", &m_has_board ) && ui.bind_integer( model, "panel_tab", &m_tab ) && ui.bind_integer( model, "panel_waiting", &m_waiting ) &&
		        ui.bind_list( model, "board_rows", board_fields, field_count( board_fields ), panel.m_rows.data( ), sizeof( boards::board_row_t ), &panel.m_count ) &&
		        text( "board_rank", panel.m_rank, sizeof( panel.m_rank ) ) && text( "board_note", panel.m_note, sizeof( panel.m_note ) ) && toggle( "board_loading", &panel.m_loading ) &&
		        toggle( "downloading", &panel.m_downloading ) && ui.bind_integer( model, "download_percent", &panel.m_download_percent ) &&
		        text( "download", panel.m_download, sizeof( panel.m_download ) ) && toggle( "can_compare", &m_can_compare ) && toggle( "can_practice", &m_can_practice ) &&
		        toggle( "comparing", &panel.m_comparing ) &&
		        text( "compare_line", panel.m_compare, sizeof( panel.m_compare ) ) && text( "compare_note", panel.m_compare_note, sizeof( panel.m_compare_note ) );

		// Compare against: the timer's setting, picked from a dropdown as in Settings.
		Dropdown::source_t dropdown{ };
		dropdown.m_fill = []( void* context, std::int32_t, Dropdown& list ) {
			const auto*           panel = static_cast< ChamberPanel* >( context );
			setting_id_t          setting{ };
			const setting_info_t* info = panel->comparison_setting( setting );
			if( !info )
				return false;

			const std::size_t count   = offered( *info );
			const std::size_t current = current_entry( *panel->m_sources.m_config, setting, *info );
			for( std::size_t index = 0; index < count; ++index )
				list.add( info->m_choices[ index ].m_label, index == current );
			return count > 0;
		};
		dropdown.m_pick = []( void* context, std::int32_t, std::size_t index ) {
			static_cast< ChamberPanel* >( context )->choose_comparison( index );
		};
		dropdown.m_step = []( void* context, std::int32_t, std::int32_t direction ) {
			auto*                 panel = static_cast< ChamberPanel* >( context );
			setting_id_t          setting{ };
			const setting_info_t* info  = panel->comparison_setting( setting );
			const std::size_t     count = info ? offered( *info ) : 0;
			if( count == 0 )
				return;

			// from a value outside the list, Left goes to the last entry and Right to the first.
			const std::size_t current = current_entry( *panel->m_sources.m_config, setting, *info );
			const std::size_t next    = current == count ? ( direction < 0 ? count - 1 : 0 ) : ( current + count + ( direction < 0 ? count - 1 : 1 ) ) % count;
			panel->choose_comparison( next );
		};
		dropdown.m_context = this;
		bound              = bound && ui.bind_list( model, "compare_rows", choice_fields, field_count( choice_fields ), &m_compare, sizeof( choice_row_t ), &m_compare_count ) &&
		        m_dropdown.bind( ui, model, dropdown );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( model, name, callback, this );
		};
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t which{ };
			if( argument_number( arguments, count, which ) && which >= 0 && which < static_cast< std::int32_t >( toggle_t::count ) )
				static_cast< ChamberPanel* >( context )->toggle( static_cast< toggle_t >( which ) );
		} );
		event( "board_tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t board{ };
			if( argument_number( arguments, count, board ) )
				static_cast< ChamberPanel* >( context )->show_board( board != 0 );
		} );
		event( "history_tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t history{ };
			if( argument_number( arguments, count, history ) )
				static_cast< ChamberPanel* >( context )->show_history( history != 0 );
		} );
		event( "stats_tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t stats{ };
			if( argument_number( arguments, count, stats ) )
				static_cast< ChamberPanel* >( context )->show_stats( stats != 0 );
		} );
		event( "watch_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< ChamberPanel* >( context )->watch_run( row, runner );
		} );
		event( "watch_video", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< ChamberPanel* >( context )->watch_video( row );
		} );
		event( "compare_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< ChamberPanel* >( context )->compare_run( row );
		} );
		event( "practice_partner", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< ChamberPanel* >( context )->practice_partner( row );
		} );
		event( "cancel_download", []( void* context, const char* const*, std::size_t ) {
			const cm_actions_t& actions = static_cast< ChamberPanel* >( context )->m_sources.m_actions;
			if( actions.m_cancel_download )
				actions.m_cancel_download( actions.m_context );
		} );

		return bound;
	}

	void ChamberPanel::unbind( ) {
		m_dropdown.close( );
		m_sources = { };
		m_model   = invalid_model;
		m_index   = -1;
		m_tab     = static_cast< std::int32_t >( panel_tab_t::runs );
		m_detail  = { };
		m_panel   = { };
		m_stats.unbind( );
	}

	void ChamberPanel::select( std::int32_t index ) {
		m_index = index >= 0 && static_cast< std::size_t >( index ) < cm_map_count ? index : -1;
		build( );
	}

	void ChamberPanel::build( ) {
		m_built_board_revision = board_revision( );
		if( m_sources.m_store )
			cm::build_detail( *m_sources.m_store, m_sources.m_attempts, m_practice, m_index, board( ), m_detail );
		else
			m_detail = { };
		const cm_actions_t& actions = m_sources.m_actions;
		const char*         map     = m_index >= 0 && actions.m_board_pending ? cm_maps[ m_index ].m_file : nullptr;
		m_waiting                   = !map ? 0 : actions.m_board_pending( actions.m_context, map, false ) ? 2
		                                     : actions.m_board_pending( actions.m_context, map, true )    ? 1
		                                                                                                  : 0;
		build_board( );
		build_stats( );
	}

	// the board is asked for only while its tab shows.
	void ChamberPanel::build_board( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( !board_shown( ) || !actions.m_board_panel || m_index < 0 ) {
			m_panel = { };
			return;
		}

		actions.m_board_panel( actions.m_context, cm_maps[ m_index ].m_file, m_panel );
		m_can_practice = actions.m_practice_partner && actions.m_partner_offered && actions.m_partner_offered( actions.m_context );
	}

	// the stats are read only while their tab shows.
	void ChamberPanel::build_stats( ) {
		if( stats_shown( ) )
			m_stats.show( m_index >= 0 ? cm_maps[ m_index ].m_file : nullptr, timer::cm_category );
	}

	bool ChamberPanel::update( ) {
		if( board_revision( ) == m_built_board_revision )
			return false;

		build( );
		return true;
	}

	std::uint32_t ChamberPanel::board_revision( ) const {
		const cm_actions_t& actions = m_sources.m_actions;
		return actions.m_board_revision ? actions.m_board_revision( actions.m_context ) : 0;
	}

	void ChamberPanel::read_settings( ) {
		read_toggles( );
		read_comparison( );
	}

	void ChamberPanel::read_toggles( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		for( std::size_t index = 0; index < m_toggles.size( ); ++index ) {
			bool available{ };
			m_toggles[ index ]           = actions.m_feature && actions.m_feature( actions.m_context, toggles[ index ].m_feature, available ) != 0;
			m_toggles_available[ index ] = available;
		}
	}

	const setting_info_t* ChamberPanel::comparison_setting( setting_id_t& setting ) const {
		const Config* config       = m_sources.m_config;
		setting                    = config ? config->find( timer::compare_setting ) : invalid_setting;
		const setting_info_t* info = setting != invalid_setting ? config->info( setting ) : nullptr;

		return info && info->m_type == setting_type_t::choice ? info : nullptr;
	}

	void ChamberPanel::read_comparison( ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );
		m_compare_count            = info ? 1 : 0;
		if( !info )
			return;

		const std::size_t current = current_entry( *m_sources.m_config, setting, *info );
		m_compare.m_id            = static_cast< std::int32_t >( setting );
		copy_text( m_compare.m_value, current < offered( *info ) ? info->m_choices[ current ].m_label : m_sources.m_config->text( setting ) );
	}

	bool ChamberPanel::choose_comparison( std::size_t index ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );
		if( !info || index >= offered( *info ) || !m_sources.m_config->set_text( setting, info->m_choices[ index ].m_id ) )
			return false;

		m_sources.m_config->save( );
		read_comparison( );
		build_board( );
		publish( );
		return true;
	}

	void ChamberPanel::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void ChamberPanel::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	bool ChamberPanel::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::b:
			show_board( !board_shown( ) );
			return true;
		case ui_key::g:
			toggle( toggle_t::pb_ghost );
			return true;
		case ui_key::escape:
			if( !m_panel.m_downloading || !m_sources.m_actions.m_cancel_download )
				return false;

			m_sources.m_actions.m_cancel_download( m_sources.m_actions.m_context );
			return true;
		default:
			return false;
		}
	}

	void ChamberPanel::close( ) {
		m_dropdown.close( );
	}

	// the tabs are one choice; leaving one goes back to the runs.
	void ChamberPanel::show_tab( panel_tab_t tab ) {
		const auto value = static_cast< std::int32_t >( tab );
		if( value == m_tab || ( tab == panel_tab_t::board && !m_has_board ) )
			return;

		m_tab = value;
		build_board( );
		build_stats( );
		publish( );
	}

	void ChamberPanel::show_board( bool board ) {
		show_tab( board ? panel_tab_t::board : panel_tab_t::runs );
	}

	void ChamberPanel::show_history( bool history ) {
		if( history || history_shown( ) )
			show_tab( history ? panel_tab_t::history : panel_tab_t::runs );
	}

	void ChamberPanel::show_stats( bool stats ) {
		if( stats || stats_shown( ) )
			show_tab( stats ? panel_tab_t::stats : panel_tab_t::runs );
	}

	bool ChamberPanel::watch_run( std::int32_t row, std::int32_t runner ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_index < 0 || !actions.m_watch_run )
			return false;

		const bool started = actions.m_watch_run( actions.m_context, cm_maps[ m_index ].m_file, row, runner );
		if( !started )
			notice( m_panel.m_downloading ? "Another demo is still downloading" : "This run has no demo to watch" );
		build_board( );
		publish( );
		return started;
	}

	// the run becomes what the timer compares against; the panel's line
	// says whose it is and how far its splits got.
	bool ChamberPanel::compare_run( std::int32_t row ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_index < 0 || !actions.m_compare_run )
			return false;

		const bool chosen = actions.m_compare_run( actions.m_context, cm_maps[ m_index ].m_file, row );
		if( !chosen )
			notice( "That run can't be compared against" );
		read_comparison( );
		build_board( );
		publish( );
		return chosen;
	}

	// the run is the one the partner plays, and the chamber starts with it.
	bool ChamberPanel::practice_partner( std::int32_t row ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_index < 0 || !m_can_practice )
			return false;

		const bool started = actions.m_practice_partner( actions.m_context, cm_maps[ m_index ].m_file, row );
		if( !started )
			notice( "The chamber couldn't start with this partner" );
		read_comparison( );
		build_board( );
		publish( );
		return started;
	}

	bool ChamberPanel::watch_video( std::int32_t row ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_index < 0 || !actions.m_watch_video )
			return false;

		if( !actions.m_watch_video( actions.m_context, cm_maps[ m_index ].m_file, row ) ) {
			notice( "The video couldn't be opened" );
			return false;
		}

		notice( "The video opens in your browser" );
		return true;
	}

	void ChamberPanel::toggle( toggle_t which ) {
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
}
