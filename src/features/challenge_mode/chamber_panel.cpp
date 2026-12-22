#include "chamber_panel.h"

#include "cm_bind.h"
#include "cm_maps.h"
#include "elements/row_window.h"
#include "screen_input.h"
#include "text.h"
#include "run/timer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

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
		static_assert( sizeof( toggles ) / sizeof( toggles[ 0 ] ) == static_cast< std::size_t >( toggle_t::count ),
		               "one row per toggle" );

		const ui_field_t board_fields[]{
		    { "row", ui_value_t::integer, offsetof( boards::board_row_t, m_entry ), 0 },
		    { "rank", ui_value_t::text, offsetof( boards::board_row_t, m_rank ),
		      sizeof( boards::board_row_t::m_rank ) },
		    { "name", ui_value_t::text, offsetof( boards::board_row_t, m_name ),
		      sizeof( boards::board_row_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( boards::board_row_t, m_time ),
		      sizeof( boards::board_row_t::m_time ) },
		    { "you", ui_value_t::toggle, offsetof( boards::board_row_t, m_you ), 0 },
		    { "coop", ui_value_t::toggle, offsetof( boards::board_row_t, m_coop ), 0 },
		    { "roles", ui_value_t::toggle, offsetof( boards::board_row_t, m_roles ), 0 },
		    { "runner", ui_value_t::text, offsetof( boards::board_row_t, m_runners[ 0 ] ),
		      sizeof( boards::board_row_t::m_runners[ 0 ] ) },
		    { "partner", ui_value_t::text, offsetof( boards::board_row_t, m_runners[ 1 ] ),
		      sizeof( boards::board_row_t::m_runners[ 1 ] ) },
		    { "runner_friend", ui_value_t::toggle, offsetof( boards::board_row_t, m_friends[ 0 ] ), 0 },
		    { "partner_friend", ui_value_t::toggle, offsetof( boards::board_row_t, m_friends[ 1 ] ), 0 },
		    { "avatar", ui_value_t::text, offsetof( boards::board_row_t, m_avatars[ 0 ] ),
		      sizeof( boards::board_row_t::m_avatars[ 0 ] ) },
		    { "partner_avatar", ui_value_t::text, offsetof( boards::board_row_t, m_avatars[ 1 ] ),
		      sizeof( boards::board_row_t::m_avatars[ 1 ] ) },
		    { "has_demo", ui_value_t::toggle, offsetof( boards::board_row_t, m_has_demo[ 0 ] ), 0 },
		    { "partner_has_demo", ui_value_t::toggle, offsetof( boards::board_row_t, m_has_demo[ 1 ] ), 0 },
		    { "has_video", ui_value_t::toggle, offsetof( boards::board_row_t, m_has_video[ 0 ] ), 0 },
		    { "partner_has_video", ui_value_t::toggle, offsetof( boards::board_row_t, m_has_video[ 1 ] ), 0 },
		    { "compared", ui_value_t::toggle, offsetof( boards::board_row_t, m_compared ), 0 },
		};

		const ui_field_t window_fields[]{
		    { "first", ui_value_t::integer, offsetof( board_window_t, m_first ), 0 },
		    { "total", ui_value_t::integer, offsetof( board_window_t, m_total ), 0 },
		    { "capacity", ui_value_t::integer, offsetof( board_window_t, m_capacity ), 0 },
		    { "jump", ui_value_t::integer, offsetof( board_window_t, m_jump ), 0 },
		    { "serial", ui_value_t::integer, offsetof( board_window_t, m_serial ), 0 },
		    { "nearest", ui_value_t::toggle, offsetof( board_window_t, m_nearest ), 0 },
		    { "has_pb", ui_value_t::toggle, offsetof( board_window_t, m_has_pb ), 0 },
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

		// the focus on the board's first row; the others follow it.
		constexpr auto first_row = static_cast< std::int32_t >( panel_focus_t::board_row );

		// a board row's buttons left to right: a single runner's Compare,
		// Watch and Video; each of a coop run's players' Watch, Video and
		// Practice with this partner, then the run's one Compare.
		constexpr board_button_t single_order[]{ board_button_t::compare, board_button_t::watch,
		                                         board_button_t::video };
		constexpr board_button_t coop_order[]{ board_button_t::watch,         board_button_t::video,
		                                       board_button_t::practice,      board_button_t::watch_partner,
		                                       board_button_t::video_partner, board_button_t::practice_partner,
		                                       board_button_t::compare };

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
	}

	bool ChamberPanel::bind( const sources_t& sources, ui_model_t model ) {
		if( !sources.m_ui || model == invalid_model )
			return false;

		unbind( );
		m_sources   = sources;
		m_model     = model;
		m_has_board = m_sources.m_actions.m_board_panel != nullptr;
		if( Config* config = m_sources.m_config ) {
			m_tab_setting = config->find( board_tab_setting );
			if( m_tab_setting == invalid_setting )
				m_tab_setting = config->add( { board_tab_setting, "client", "Menu", "Chamber panel on the board",
				                               "The chamber panel opens on its Board tab while on, else on Your runs.",
				                               setting_type_t::toggle, 0.0, 0.0, 1.0, nullptr, nullptr, 0,
				                               setting_store_t::state } );
			if( m_has_board && m_tab_setting != invalid_setting && config->toggle( m_tab_setting ) )
				m_tab = static_cast< std::int32_t >( panel_tab_t::board );
		}
		m_avatars.set_source( m_sources.m_actions.m_avatar, m_sources.m_actions.m_context );
		m_can_compare = m_sources.m_actions.m_compare_run != nullptr;

		Ui&        ui   = *m_sources.m_ui;
		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			return ui.bind_text( model, name, buffer, size );
		};
		const auto toggle = [ & ]( const char* name, bool* value ) { return ui.bind_toggle( model, name, value ); };

		// the numbers, the runs tab and the toggles.
		detail_t& detail = m_detail;
		bool      bound  = text( "eyebrow", detail.m_eyebrow, sizeof( detail.m_eyebrow ) ) &&
		             text( "name", detail.m_name, sizeof( detail.m_name ) ) &&
		             text( "pb", detail.m_pb, sizeof( detail.m_pb ) ) && toggle( "has_pb", &detail.m_has_pb ) &&
		             text( "world_record", detail.m_world_record, sizeof( detail.m_world_record ) ) &&
		             text( "gap", detail.m_gap, sizeof( detail.m_gap ) ) && toggle( "has_gap", &detail.m_has_gap ) &&
		             toggle( "gap_behind", &detail.m_gap_behind ) &&
		             text( "rank", detail.m_rank, sizeof( detail.m_rank ) ) &&
		             text( "median", detail.m_median, sizeof( detail.m_median ) ) &&
		             text( "session", detail.m_session, sizeof( detail.m_session ) ) &&
		             ui.bind_list( model, "bars", bar_fields, field_count( bar_fields ), detail.m_bars.data( ),
		                           sizeof( bar_t ), &detail.m_bar_count ) &&
		             ui.bind_list( model, "resets", reset_fields, field_count( reset_fields ), detail.m_resets.data( ),
		                           sizeof( hud::reset_row_t ), &detail.m_reset_count ) &&
		             toggle( "ghost", &m_toggles[ 0 ] ) && toggle( "auto_restart", &m_toggles[ 1 ] ) &&
		             toggle( "record_demo", &m_toggles[ 2 ] ) &&
		             toggle( "ghost_available", &m_toggles_available[ 0 ] ) &&
		             toggle( "auto_restart_available", &m_toggles_available[ 1 ] ) &&
		             toggle( "record_demo_available", &m_toggles_available[ 2 ] );

		// where the PB comes from, and the PB history.
		bound = bound && text( "pb_note", detail.m_pb_note, sizeof( detail.m_pb_note ) ) &&
		        ui.bind_list( model, "pb_history", history_fields, field_count( history_fields ),
		                      detail.m_history.data( ), sizeof( history_row_t ), &detail.m_history_count );

		// the stats tab.
		bound = bound && m_stats.bind( { m_sources.m_ui, m_sources.m_store }, model );

		// the board tab.
		boards::board_panel_t& panel = m_panel;
		bound = bound && toggle( "has_board", &m_has_board ) && ui.bind_integer( model, "panel_tab", &m_tab ) &&
		        ui.bind_integer( model, "panel_waiting", &m_waiting ) &&
		        ui.bind_list( model, "board_rows", board_fields, field_count( board_fields ), panel.m_rows.data( ),
		                      sizeof( boards::board_row_t ), &panel.m_count ) &&
		        text( "board_rank", panel.m_rank, sizeof( panel.m_rank ) ) &&
		        text( "board_note", panel.m_note, sizeof( panel.m_note ) ) && toggle( "board_coop", &m_board_coop ) &&
		        toggle( "downloading", &panel.m_downloading ) &&
		        ui.bind_integer( model, "download_percent", &panel.m_download_percent ) &&
		        text( "download", panel.m_download, sizeof( panel.m_download ) ) &&
		        toggle( "can_compare", &m_can_compare ) && toggle( "can_practice", &m_can_practice ) &&
		        toggle( "comparing", &panel.m_comparing ) &&
		        text( "compare_line", panel.m_compare, sizeof( panel.m_compare ) ) &&
		        text( "compare_note", panel.m_compare_note, sizeof( panel.m_compare_note ) );

		// the board's row window: the whole board scrolls, a window
		// of it bound at a time, and My PB and WR jump. one row of one list,
		// to spare the model's variables.
		bound = bound && ui.bind_list( model, "panel_window", window_fields, field_count( window_fields ), &m_window,
		                               sizeof( board_window_t ), &m_window_count );

		// the keyboard's focus.
		bound = bound && ui.bind_integer( model, "panel_focus", &m_focus ) &&
		        ui.bind_integer( model, "board_button", &m_board_button );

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
			const std::size_t next    = current == count ? ( direction < 0 ? count - 1 : 0 )
			                                             : ( current + count + ( direction < 0 ? count - 1 : 1 ) ) % count;
			panel->choose_comparison( next );
		};
		dropdown.m_context = this;
		bound              = bound &&
		        ui.bind_list( model, "compare_rows", choice_fields, field_count( choice_fields ), &m_compare,
		                      sizeof( choice_row_t ), &m_compare_count ) &&
		        m_dropdown.bind( ui, model, dropdown );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( model, name, callback, this );
		};
		event( "compare_with", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t entry{ };
			if( argument_number( arguments, count, entry ) && entry >= 0 )
				static_cast< ChamberPanel* >( context )->choose_comparison( static_cast< std::size_t >( entry ) );
		} );
		event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t which{ };
			if( argument_number( arguments, count, which ) && which >= 0 &&
			    which < static_cast< std::int32_t >( toggle_t::count ) )
				static_cast< ChamberPanel* >( context )->toggle( static_cast< toggle_t >( which ) );
		} );
		event( "board_tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t board{ };
			if( argument_number( arguments, count, board ) )
				static_cast< ChamberPanel* >( context )->show_board( board != 0 );
		} );
		event( "watch_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< ChamberPanel* >( context )->watch_run( row, runner );
		} );
		event( "watch_video", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< ChamberPanel* >( context )->watch_video( row, runner );
		} );
		event( "compare_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< ChamberPanel* >( context )->compare_run( row );
		} );
		event( "practice_partner", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< ChamberPanel* >( context )->practice_partner( row, runner );
		} );
		event( "scroll_panel", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        panel = static_cast< ChamberPanel* >( context );
			std::int32_t first{ };
			if( argument_number( arguments, count, first ) && first != panel->m_panel.m_first )
				panel->show_window( first );
		} );
		event( "panel_jump_to", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t wr{ };
			if( argument_number( arguments, count, wr ) )
				static_cast< ChamberPanel* >( context )->jump_board( wr != 0 );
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
		m_sources       = { };
		m_model         = invalid_model;
		m_index         = -1;
		m_tab           = static_cast< std::int32_t >( panel_tab_t::runs );
		m_tab_setting   = invalid_setting;
		m_focus         = static_cast< std::int32_t >( panel_focus_t::none );
		m_detail        = { };
		m_panel         = { };
		m_window        = { };
		m_fresh         = true;
		m_practice_demo = 0;
		m_avatars.release( );
		m_avatars.set_source( nullptr, nullptr );
		m_stats.unbind( );
	}

	void ChamberPanel::select( std::int32_t index ) {
		const std::int32_t chamber = index >= 0 && static_cast< std::size_t >( index ) < cm_map_count ? index : -1;
		// another chamber's board has other rows: a row's focus goes back to
		// the list, and the board opens anew.
		if( chamber != m_index ) {
			if( m_focus >= first_row )
				m_focus = static_cast< std::int32_t >( panel_focus_t::none );
			m_fresh         = true;
			m_practice_demo = 0;
		}
		m_index = chamber;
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
		m_waiting                   = !map                                                       ? 0
		                              : actions.m_board_pending( actions.m_context, map, false ) ? 2
		                              : actions.m_board_pending( actions.m_context, map, true )  ? 1
		                                                                                         : 0;
		build_board( );
		build_stats( );
	}

	// the board is asked for only while its tab shows: the window of it
	// the list binds, kept as the boards answer again.
	void ChamberPanel::build_board( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( !board_shown( ) || !actions.m_board_panel || m_index < 0 ) {
			m_panel      = { };
			m_board_coop = false;
			m_fresh      = true;
			show_window_values( );
			m_avatars.release( );
			if( m_focus >= first_row )
				m_focus = static_cast< std::int32_t >( panel_focus_t::none );
			return;
		}

		// a board opened anew starts around the player's place, else at the
		// top, once the boards know it.
		if( m_fresh )
			read_friends( );
		fill_board( m_fresh ? 0 : m_panel.m_first );
		if( m_fresh && m_panel.m_total > 0 ) {
			m_fresh = false;
			jump_to( m_panel.m_own >= 0 ? m_panel.m_own : 0, false );
		}
		m_can_practice = actions.m_practice_partner && actions.m_partner_ready && actions.m_partner_offered &&
		                 actions.m_partner_offered( actions.m_context );
		m_board_coop = m_panel.m_count > 0 && m_panel.m_rows[ 0 ].m_coop;

		// a focused place the board no longer has goes to its last, and its
		// button to one the row has.
		if( m_focus >= first_row ) {
			if( m_panel.m_total == 0 ) {
				m_focus = static_cast< std::int32_t >( panel_focus_t::none );
				return;
			}
			m_focus                        = std::min( m_focus, first_row + m_panel.m_total - 1 );
			const boards::board_row_t* row = bound_row( m_focus - first_row );
			if( row && !has_button( *row, static_cast< board_button_t >( m_board_button ) ) )
				m_board_button = std::max( 0, next_button( *row, -1, 1 ) );
		}
	}

	// the board's places from first on, their friends' badges and pictures.
	void ChamberPanel::fill_board( std::int32_t first ) {
		const cm_actions_t& actions = m_sources.m_actions;
		m_panel.m_first             = first;
		actions.m_board_panel( actions.m_context, cm_maps[ m_index ].m_file, m_panel );
		show_window_values( );
		mark_friends( );
		// the pictures of the bound rows, which reach past the view on both
		// sides, are asked for over the next frames; the rest are kept.
		request_row_avatars( m_avatars, m_panel.m_rows.data( ), m_panel.m_count );
		show_avatars( );
	}

	// the row window bound from first on, as the list scrolled.
	void ChamberPanel::show_window( std::int32_t first ) {
		if( !board_shown( ) || m_index < 0 || !m_sources.m_actions.m_board_panel )
			return;

		fill_board( first );
		publish_rows( );
	}

	// the list scrolls to the place (centred, or just into view when
	// nearest), and binds the window around it first when it is outside.
	void ChamberPanel::jump_to( std::int32_t place, bool nearest ) {
		if( place < 0 || place >= m_panel.m_total )
			return;

		m_window.m_jump    = place;
		m_window.m_nearest = nearest;
		++m_window.m_serial;
		if( nearest && bound_row( place ) )
			return;

		const std::int32_t first = row_window_around( m_panel.m_total,
		                                              static_cast< std::int32_t >( boards::max_window_rows ), place );
		if( first != m_panel.m_first )
			fill_board( first );
	}

	void ChamberPanel::jump_board( bool wr ) {
		if( !board_shown( ) || ( wr ? m_panel.m_total == 0 : m_panel.m_own < 0 ) )
			return;

		jump_to( wr ? 0 : m_panel.m_own, false );
		publish( );
	}

	// the row window's values, from the panel the boards filled.
	void ChamberPanel::show_window_values( ) noexcept {
		m_window.m_first    = m_panel.m_first;
		m_window.m_total    = m_panel.m_total;
		m_window.m_capacity = static_cast< std::int32_t >( boards::max_window_rows );
		m_window.m_has_pb   = m_panel.m_own >= 0;
	}

	const boards::board_row_t* ChamberPanel::bound_row( std::int32_t place ) const noexcept {
		const std::int32_t at = place - m_panel.m_first;
		return at >= 0 && static_cast< std::size_t >( at ) < m_panel.m_count
		           ? &m_panel.m_rows[ row_window_slot( place, static_cast< std::int32_t >( boards::max_window_rows ) ) ]
		           : nullptr;
	}

	// the stats are read only while the runs show.
	void ChamberPanel::build_stats( ) {
		if( !board_shown( ) )
			m_stats.show( m_index >= 0 ? cm_maps[ m_index ].m_file : nullptr, timer::cm_category );
	}

	bool ChamberPanel::update( ) {
		if( board_revision( ) == m_built_board_revision )
			return false;

		build( );
		if( m_practice_demo > 0 )
			start_practice( m_practice_demo );
		return true;
	}

	// the player's Steam friends, sorted, read as the board opens.
	void ChamberPanel::read_friends( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		m_friends.clear( );
		if( actions.m_friend_ids && actions.m_friend_ids( actions.m_context, m_friends ) )
			std::sort( m_friends.begin( ), m_friends.end( ) );
		else
			m_friends.clear( );
	}

	// the rows' runners who are Steam friends get their badge.
	void ChamberPanel::mark_friends( ) {
		for( std::size_t row = 0; row < m_panel.m_count; ++row ) {
			for( std::size_t runner = 0; runner < 2; ++runner ) {
				const std::uint64_t id                    = m_panel.m_rows[ row ].m_ids[ runner ];
				m_panel.m_rows[ row ].m_friends[ runner ] = id != 0 && std::binary_search( m_friends.begin( ),
				                                                                           m_friends.end( ), id );
			}
		}
	}

	// the pictures that arrived show with the next rows the list binds, or
	// once it settles: one update of the rows, never one a frame.
	void ChamberPanel::tick( float seconds ) {
		m_avatars.tick( seconds );
		if( !m_avatars.take_arrivals( ) )
			return;

		show_avatars( );
		publish_rows( );
	}

	void ChamberPanel::show_avatars( ) {
		show_row_avatars( m_avatars, m_panel.m_rows.data( ), m_panel.m_count );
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
			m_toggles[ index ] = actions.m_feature &&
			                     actions.m_feature( actions.m_context, toggles[ index ].m_feature, available ) != 0;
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
		m_compare.m_entry         = current < offered( *info ) ? static_cast< std::int32_t >( current ) : -1;
		copy_text( m_compare.m_value, current < offered( *info ) ? info->m_choices[ current ].m_label
		                                                         : m_sources.m_config->text( setting ) );
	}

	bool ChamberPanel::choose_comparison( std::size_t index ) {
		setting_id_t          setting{ };
		const setting_info_t* info = comparison_setting( setting );
		if( !info || index >= offered( *info ) ||
		    !m_sources.m_config->set_text( setting, info->m_choices[ index ].m_id ) )
			return false;

		read_comparison( );
		build_board( );
		publish( );
		return true;
	}

	void ChamberPanel::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	// a scroll or an arrived picture changes the board's rows and window
	// only: the rest of the screen's model isn't read again.
	void ChamberPanel::publish_rows( ) {
		if( !m_sources.m_ui || m_model == invalid_model )
			return;

		m_sources.m_ui->dirty( m_model, "board_rows" );
		m_sources.m_ui->dirty( m_model, "panel_window" );
	}

	void ChamberPanel::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	bool ChamberPanel::flip_comparison( ) {
		const auto personal_best = static_cast< std::int32_t >( timer::comparison_t::personal_best );
		const auto world_record  = static_cast< std::int32_t >( timer::comparison_t::world_record );
		return m_compare_count > 0 && choose_comparison( static_cast< std::size_t >(
		                                  m_compare.m_entry == personal_best ? world_record : personal_best ) );
	}

	bool ChamberPanel::key( std::int32_t key, bool shift ) {
		// the focused control's keys first.
		if( m_focus != static_cast< std::int32_t >( panel_focus_t::none ) ) {
			switch( key ) {
			case ui_key::up:
				move_focus( -1, false );
				return true;
			case ui_key::down:
				move_focus( 1, false );
				return true;
			case ui_key::left:
				change_focus( -1 );
				return true;
			case ui_key::right:
				change_focus( 1 );
				return true;
			case ui_key::enter:
			case ui_key::numpad_enter:
			case ui_key::space:
				act_on_focus( );
				return true;
			case ui_key::escape:
				set_focus( static_cast< std::int32_t >( panel_focus_t::none ) );
				return true;
			default:
				break;
			}
		}

		switch( key ) {
		case ui_key::tab:
			move_focus( shift ? -1 : 1, true );
			return true;
		case ui_key::b:
			show_board( !board_shown( ) );
			return true;
		case ui_key::g:
			toggle( toggle_t::pb_ghost );
			return true;
		case ui_key::c:
			flip_comparison( );
			return true;
		case ui_key::escape:
			if( !m_panel.m_downloading || !m_sources.m_actions.m_cancel_download )
				return false;

			m_sources.m_actions.m_cancel_download( m_sources.m_actions.m_context );
			return true;
		default:
			break;
		}

		// 1 and 2: the tabs, in their order.
		const char digit = ui_key::character( key );
		if( digit >= '1' && digit <= '2' ) {
			show_tab( static_cast< panel_tab_t >( digit - '1' ) );
			return true;
		}

		return false;
	}

	void ChamberPanel::set_focus( std::int32_t focus ) {
		if( focus == m_focus )
			return;

		m_focus = focus;
		publish( );
	}

	std::size_t ChamberPanel::setting_stops( std::array< std::int32_t, 4 >& stops ) const {
		std::size_t count{ };
		if( m_compare_count > 0 )
			stops[ count++ ] = static_cast< std::int32_t >( panel_focus_t::compare );
		for( std::size_t which = 0; which < m_toggles_available.size( ); ++which ) {
			if( m_toggles_available[ which ] )
				stops[ count++ ] = static_cast< std::int32_t >( panel_focus_t::ghost ) +
				                   static_cast< std::int32_t >( which );
		}

		return count;
	}

	void ChamberPanel::move_focus( std::int32_t step, bool leave ) {
		// the stops: the board's places, then the run settings. Tab (leave)
		// takes the whole board as one stop, so it reaches the settings at
		// once however long the board is.
		std::array< std::int32_t, 4 > settings{ };
		const auto                    setting_count = static_cast< std::int32_t >( setting_stops( settings ) );
		const std::int32_t            places        = board_shown( ) ? m_panel.m_total : 0;
		const std::int32_t            rows          = leave ? std::min( places, 1 ) : places;
		const std::int32_t            count         = rows + setting_count;
		if( count == 0 )
			return;

		const bool   on_row = m_focus >= first_row && m_focus - first_row < places;
		std::int32_t at     = on_row ? ( leave ? 0 : m_focus - first_row ) : -1;
		for( std::int32_t stop = 0; at < 0 && stop < setting_count; ++stop ) {
			if( settings[ static_cast< std::size_t >( stop ) ] == m_focus )
				at = rows + stop;
		}
		std::int32_t next = at < 0 ? ( step > 0 ? 0 : count - 1 ) : at + step;
		if( next < 0 || next >= count ) {
			if( !leave )
				return;
			next = -1;
		}

		// the board entered from outside it: the place the list last
		// scrolled to (the player's, the top, or the row focused last).
		std::int32_t place = -1;
		if( next >= 0 && next < rows )
			place = leave || !on_row ? std::clamp( m_window.m_jump, 0, places - 1 ) : next;
		const std::int32_t focus = next < 0     ? static_cast< std::int32_t >( panel_focus_t::none )
		                           : place >= 0 ? first_row + place
		                                        : settings[ static_cast< std::size_t >( next - rows ) ];
		// on a row, the list scrolls it into view, and the button in the same
		// place stays if the row has it, else its first.
		if( place >= 0 ) {
			jump_to( place, true );
			const boards::board_row_t* row = bound_row( place );
			if( row && ( !on_row || !has_button( *row, static_cast< board_button_t >( m_board_button ) ) ) )
				m_board_button = std::max( 0, next_button( *row, -1, 1 ) );
		}
		m_focus = focus;
		publish( );
	}

	// the focused row, bound again when the list scrolled it away; null
	// when the focus isn't on a row.
	const boards::board_row_t* ChamberPanel::focused_row( ) {
		if( m_focus < first_row )
			return nullptr;
		if( !bound_row( m_focus - first_row ) )
			jump_to( m_focus - first_row, true );

		return bound_row( m_focus - first_row );
	}

	void ChamberPanel::change_focus( std::int32_t direction ) {
		const auto focus = static_cast< panel_focus_t >( std::min( m_focus, first_row ) );
		switch( focus ) {
		case panel_focus_t::compare:
			m_dropdown.key( m_compare.m_id, direction < 0 ? ui_key::left : ui_key::right );
			break;
		case panel_focus_t::ghost:
		case panel_focus_t::auto_restart:
		case panel_focus_t::record_demo: {
			// Left switches off and Right on, as in Settings.
			const auto which = static_cast< toggle_t >( m_focus - static_cast< std::int32_t >( panel_focus_t::ghost ) );
			if( toggle_value( which ) != ( direction > 0 ) )
				toggle( which );
			break;
		}
		case panel_focus_t::board_row: {
			const boards::board_row_t* row    = focused_row( );
			const std::int32_t         button = row ? next_button( *row, m_board_button, direction ) : -1;
			if( button >= 0 && button != m_board_button ) {
				m_board_button = button;
				publish( );
			}
			break;
		}
		default:
			break;
		}
	}

	void ChamberPanel::act_on_focus( ) {
		const auto focus = static_cast< panel_focus_t >( std::min( m_focus, first_row ) );
		switch( focus ) {
		case panel_focus_t::compare:
			m_dropdown.open( m_compare.m_id );
			break;
		case panel_focus_t::ghost:
		case panel_focus_t::auto_restart:
		case panel_focus_t::record_demo:
			toggle( static_cast< toggle_t >( m_focus - static_cast< std::int32_t >( panel_focus_t::ghost ) ) );
			break;
		case panel_focus_t::board_row: {
			const boards::board_row_t* row = focused_row( );
			if( row && has_button( *row, static_cast< board_button_t >( m_board_button ) ) )
				press( *row, static_cast< board_button_t >( m_board_button ) );
			break;
		}
		default:
			break;
		}
	}

	bool ChamberPanel::has_button( const boards::board_row_t& row, board_button_t button ) const noexcept {
		switch( button ) {
		case board_button_t::compare:
			return m_can_compare;
		case board_button_t::watch:
			return row.m_has_demo[ 0 ];
		case board_button_t::watch_partner:
			return row.m_coop && row.m_has_demo[ 1 ];
		case board_button_t::video:
			return row.m_has_video[ 0 ];
		case board_button_t::video_partner:
			return row.m_coop && row.m_has_video[ 1 ];
		case board_button_t::practice:
			return row.m_coop && m_can_practice && row.m_has_demo[ 0 ];
		case board_button_t::practice_partner:
			return row.m_coop && m_can_practice && row.m_has_demo[ 1 ];
		default:
			return false;
		}
	}

	std::int32_t ChamberPanel::next_button( const boards::board_row_t& row, std::int32_t button,
	                                        std::int32_t step ) const noexcept {
		const board_button_t* order = row.m_coop ? coop_order : single_order;
		const auto            count = static_cast< std::int32_t >( row.m_coop ? std::size( coop_order )
		                                                                      : std::size( single_order ) );
		std::int32_t          at    = -1;
		for( std::int32_t place = 0; place < count; ++place ) {
			if( static_cast< std::int32_t >( order[ place ] ) == button )
				at = place;
		}
		// from before the first (-1), forward starts at the first.
		for( std::int32_t place = at < 0 && step < 0 ? count - 1 : at + step; place >= 0 && place < count;
		     place += step ) {
			if( has_button( row, order[ place ] ) )
				return static_cast< std::int32_t >( order[ place ] );
		}

		return -1;
	}

	// the row's place is read first, as the action rebuilds the board it came from.
	void ChamberPanel::press( const boards::board_row_t& row, board_button_t button ) {
		const std::int32_t place = row.m_entry;
		switch( button ) {
		case board_button_t::compare:
			compare_run( place );
			break;
		case board_button_t::watch:
			watch_run( place, 0 );
			break;
		case board_button_t::watch_partner:
			watch_run( place, 1 );
			break;
		case board_button_t::video:
			watch_video( place, 0 );
			break;
		case board_button_t::video_partner:
			watch_video( place, 1 );
			break;
		case board_button_t::practice:
			practice_partner( place, 0 );
			break;
		case board_button_t::practice_partner:
			practice_partner( place, 1 );
			break;
		default:
			break;
		}
	}

	void ChamberPanel::close( ) {
		m_dropdown.close( );
		// the rows let go of the pictures before they are freed: the screen
		// is still drawn while it fades out.
		if( m_avatars.ready( ) > 0 ) {
			for( std::size_t row = 0; row < m_panel.m_count; ++row )
				m_panel.m_rows[ row ].m_avatars[ 0 ][ 0 ] = m_panel.m_rows[ row ].m_avatars[ 1 ][ 0 ] = '\0';
			publish( );
		}
		m_avatars.release( );
	}

	// the tabs are one choice; leaving the board goes back to the runs.
	void ChamberPanel::show_tab( panel_tab_t tab ) {
		const auto value = static_cast< std::int32_t >( tab );
		if( value == m_tab || ( tab == panel_tab_t::board && !m_has_board ) )
			return;

		m_tab = value;
		if( m_sources.m_config && m_tab_setting != invalid_setting )
			m_sources.m_config->set_toggle( m_tab_setting, tab == panel_tab_t::board );
		build_board( );
		build_stats( );
		publish( );
	}

	void ChamberPanel::show_board( bool board ) {
		show_tab( board ? panel_tab_t::board : panel_tab_t::runs );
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

	// the run is the one the partner plays, with this runner as the
	// partner, and the chamber starts with it.
	bool ChamberPanel::practice_partner( std::int32_t row, std::int32_t runner ) {
		const boards::board_row_t* bound = bound_row( row );
		if( !bound || runner < 0 || runner > 1 || !bound->m_coop ) {
			notice( "The chamber couldn't start with this partner" );
			return false;
		}

		m_practice_demo = 0;
		return start_practice( bound->m_demos[ runner ] );
	}

	// an older run doesn't say which robot each player was: practice waits
	// for their demo to say (update asks again as the boards answer).
	bool ChamberPanel::start_practice( std::int64_t demo ) {
		const cm_actions_t& actions = m_sources.m_actions;
		const bool          waited  = m_practice_demo == demo;
		m_practice_demo             = 0;
		if( m_index < 0 || !m_can_practice || !actions.m_partner_ready || demo <= 0 )
			return false;

		const char* map = cm_maps[ m_index ].m_file;
		switch( actions.m_partner_ready( actions.m_context, map, demo ) ) {
		case partner_ready_t::ready:
			break;
		case partner_ready_t::waiting:
			m_practice_demo = demo;
			if( !waited )
				notice( "Reading this player's demo to see which robot they were" );
			return false;
		default:
			notice( "Couldn't tell which robot this player was" );
			return false;
		}

		const bool started = actions.m_practice_partner( actions.m_context, map, demo );
		if( !started )
			notice( "The chamber couldn't start with this partner" );
		read_comparison( );
		build_board( );
		publish( );
		return started;
	}

	bool ChamberPanel::watch_video( std::int32_t row, std::int32_t runner ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( m_index < 0 || !actions.m_watch_video )
			return false;

		if( !actions.m_watch_video( actions.m_context, cm_maps[ m_index ].m_file, row, runner ) ) {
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
		if( !actions.m_set_feature ||
		    !actions.m_set_feature( actions.m_context, toggles[ index ].m_feature, m_toggles[ index ] ? 0 : 1 ) ) {
			char text[ 64 ];
			std::snprintf( text, sizeof( text ), "%s isn't available yet", toggles[ index ].m_name );
			notice( text );
		}
		read_toggles( );
		publish( );
	}
}
