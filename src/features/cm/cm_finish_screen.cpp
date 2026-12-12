#include "cm_finish_screen.h"

#include "cm_bind.h"
#include "display_format.h"
#include "screen_input.h"
#include "screen_shared.h"
#include "text.h"
#include "timer/timer.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace p2sr::cm {
	namespace {
		constexpr std::int32_t action_count = static_cast< std::int32_t >( finish_action_t::count );
		constexpr std::int32_t column_count = static_cast< std::int32_t >( finish_column_t::count );
		constexpr std::int32_t tab_count    = static_cast< std::int32_t >( finish_board_tab_t::count );

		const ui_field_t spark_fields[]{
		    { "height", ui_value_t::integer, offsetof( finish_bar_t, m_height ), 0 },
		    { "pb", ui_value_t::toggle, offsetof( finish_bar_t, m_pb ), 0 },
		    { "time", ui_value_t::text, offsetof( finish_bar_t, m_time ), sizeof( finish_bar_t::m_time ) },
		};

		const ui_field_t board_fields[]{
		    { "row", ui_value_t::integer, offsetof( finish_board_row_t, m_row ), 0 },
		    { "rank", ui_value_t::text, offsetof( finish_board_row_t, m_rank ), sizeof( finish_board_row_t::m_rank ) },
		    { "name", ui_value_t::text, offsetof( finish_board_row_t, m_name ), sizeof( finish_board_row_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( finish_board_row_t, m_time ), sizeof( finish_board_row_t::m_time ) },
		    { "you", ui_value_t::toggle, offsetof( finish_board_row_t, m_you ), 0 },
		    { "run", ui_value_t::toggle, offsetof( finish_board_row_t, m_run ), 0 },
		    { "gap_before", ui_value_t::toggle, offsetof( finish_board_row_t, m_gap_before ), 0 },
		    { "has_demo", ui_value_t::toggle, offsetof( finish_board_row_t, m_has_demo ), 0 },
		    { "coop", ui_value_t::toggle, offsetof( finish_board_row_t, m_coop ), 0 },
		    { "roles", ui_value_t::toggle, offsetof( finish_board_row_t, m_roles ), 0 },
		    { "runner", ui_value_t::text, offsetof( finish_board_row_t, m_runners[ 0 ] ), sizeof( finish_board_row_t::m_runners[ 0 ] ) },
		    { "partner", ui_value_t::text, offsetof( finish_board_row_t, m_runners[ 1 ] ), sizeof( finish_board_row_t::m_runners[ 1 ] ) },
		    { "avatar", ui_value_t::text, offsetof( finish_board_row_t, m_avatars[ 0 ] ), sizeof( finish_board_row_t::m_avatars[ 0 ] ) },
		    { "partner_avatar", ui_value_t::text, offsetof( finish_board_row_t, m_avatars[ 1 ] ), sizeof( finish_board_row_t::m_avatars[ 1 ] ) },
		    { "runner_has_demo", ui_value_t::toggle, offsetof( finish_board_row_t, m_has_runner_demo[ 0 ] ), 0 },
		    { "partner_has_demo", ui_value_t::toggle, offsetof( finish_board_row_t, m_has_runner_demo[ 1 ] ), 0 },
		};
	}

	CmFinishScreen::~CmFinishScreen( ) {
		remove( );
	}

	bool CmFinishScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		build_tabs( m_tabs );
		for( const cm_chapter_t& chapter : cm_chapters )
			m_single_player_count += chapter.m_mode == cm_mode_t::single_player ? 1 : 0;
		m_coop_count = chapter_count - m_single_player_count;

		Ui& ui  = *m_sources.m_ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		finish_view_t& view  = m_view;
		bool           bound = ui.bind_toggle( m_model, "can_next", &m_can_next ) && ui.bind_toggle( m_model, "can_watch", &m_can_watch ) &&
		             ui.bind_toggle( m_model, "has_eyebrow", &m_has_eyebrow ) && ui.bind_toggle( m_model, "has_fix", &m_has_fix ) &&
		             ui.bind_integer( m_model, "column", &m_column ) && ui.bind_integer( m_model, "chapter", &m_chapter ) &&
		             ui.bind_integer( m_model, "cursor", &m_cursor ) && ui.bind_integer( m_model, "current", &m_current ) &&
		             ui.bind_integer( m_model, "board_tab", &m_board_tab ) && ui.bind_integer( m_model, "board_cursor", &m_board_cursor ) &&
		             ui.bind_toggle( m_model, "has_board", &m_has_board ) && ui.bind_toggle( m_model, "has_spark", &m_has_spark ) &&
		             ui.bind_list( m_model, "levels", chamber_row_fields, field_count( chamber_row_fields ), m_levels.data( ), sizeof( chamber_row_t ), &m_level_count ) &&
		             ui.bind_list( m_model, "sp_chapters", chapter_tab_fields, field_count( chapter_tab_fields ), m_tabs.data( ), sizeof( chapter_tab_t ), &m_single_player_count ) &&
		             ui.bind_list( m_model, "coop_chapters", chapter_tab_fields, field_count( chapter_tab_fields ), m_tabs.data( ) + m_single_player_count, sizeof( chapter_tab_t ), &m_coop_count ) &&
		             ui.bind_list( m_model, "board_rows", board_fields, field_count( board_fields ), m_board_rows.data( ), sizeof( finish_board_row_t ), &m_board_count ) &&
		             ui.bind_list( m_model, "bars", spark_fields, field_count( spark_fields ), m_spark.data( ), sizeof( finish_bar_t ), &m_spark_count );
		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			bound = bound && ui.bind_text( m_model, name, buffer, size );
		};
		const auto toggle = [ & ]( const char* name, bool* value ) {
			bound = bound && ui.bind_toggle( m_model, name, value );
		};
		text( "board_head", m_board_head, sizeof( m_board_head ) );
		text( "board_note", m_board_note, sizeof( m_board_note ) );
		text( "spark_note", m_spark_note, sizeof( m_spark_note ) );
		text( "eyebrow", view.m_eyebrow, sizeof( view.m_eyebrow ) );
		text( "name", view.m_name, sizeof( view.m_name ) );
		text( "time", view.m_time, sizeof( view.m_time ) );
		text( "delta", view.m_delta, sizeof( view.m_delta ) );
		text( "pb_label", view.m_pb_label, sizeof( view.m_pb_label ) );
		text( "pb", view.m_pb, sizeof( view.m_pb ) );
		text( "golds", view.m_golds, sizeof( view.m_golds ) );
		text( "sum_of_best", view.m_sum_of_best, sizeof( view.m_sum_of_best ) );
		text( "rank", view.m_rank, sizeof( view.m_rank ) );
		text( "world_record", view.m_world_record, sizeof( view.m_world_record ) );
		text( "wr_gap", view.m_wr_gap, sizeof( view.m_wr_gap ) );
		text( "status", view.m_status, sizeof( view.m_status ) );
		text( "fix", view.m_fix, sizeof( view.m_fix ) );
		text( "boards", view.m_boards, sizeof( view.m_boards ) );
		text( "next_label", view.m_next_label, sizeof( view.m_next_label ) );
		text( "partner_wait", view.m_partner_wait, sizeof( view.m_partner_wait ) );
		toggle( "has_delta", &view.m_has_delta );
		toggle( "behind", &view.m_behind );
		toggle( "has_wr_gap", &view.m_has_wr_gap );
		toggle( "wr_behind", &view.m_wr_behind );
		toggle( "board_known", &view.m_board_known );
		toggle( "new_pb", &view.m_new_pb );
		toggle( "saved", &view.m_saved );
		toggle( "boards_problem", &view.m_boards_problem );
		toggle( "coop_guest", &view.m_coop_guest );
		toggle( "partner_waited", &view.m_partner_waited );
		const ui_field_t split_fields[]{
		    { "name", ui_value_t::text, offsetof( finish_split_t, m_name ), sizeof( finish_split_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( finish_split_t, m_time ), sizeof( finish_split_t::m_time ) },
		    { "save", ui_value_t::text, offsetof( finish_split_t, m_save ), sizeof( finish_split_t::m_save ) },
		    { "gold_time", ui_value_t::text, offsetof( finish_split_t, m_gold_time ), sizeof( finish_split_t::m_gold_time ) },
		    { "gold", ui_value_t::toggle, offsetof( finish_split_t, m_gold ), 0 },
		};
		bound = bound && ui.bind_list( m_model, "splits", split_fields, sizeof( split_fields ) / sizeof( split_fields[ 0 ] ), view.m_splits, sizeof( finish_split_t ), &view.m_split_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "column", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t column{ };
			if( argument_number( arguments, count, column ) )
				static_cast< CmFinishScreen* >( context )->set_column( column );
		} );
		event( "chapter", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t chapter{ };
			if( argument_number( arguments, count, chapter ) )
				static_cast< CmFinishScreen* >( context )->select_chapter( chapter );
		} );
		event( "pick", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			if( argument_number( arguments, count, index ) )
				static_cast< CmFinishScreen* >( context )->pick_level( index );
		} );
		event( "load", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t index{ };
			auto*        screen = static_cast< CmFinishScreen* >( context );
			if( argument_number( arguments, count, index ) ) {
				screen->pick_level( index );
				screen->act_on_column( );
			}
		} );
		event( "tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t tab{ };
			if( argument_number( arguments, count, tab ) )
				static_cast< CmFinishScreen* >( context )->set_board_tab( tab );
		} );
		event( "pick_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			if( argument_number( arguments, count, row ) )
				static_cast< CmFinishScreen* >( context )->pick_board( row );
		} );
		// watch_board(row) plays the row's demo; a coop row's players pass
		// their own runner, watch_board(row, runner).
		event( "watch_board", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ -1 };
			auto*        screen = static_cast< CmFinishScreen* >( context );
			if( argument_number( arguments, count, row ) ) {
				argument_number( arguments, count, runner, 1 );
				screen->pick_board( row );
				screen->act_on_column( runner );
			}
		} );
		event( "select", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t action{ };
			if( argument_number( arguments, count, action ) && action >= 0 && action < action_count )
				static_cast< CmFinishScreen* >( context )->activate( static_cast< finish_action_t >( action ) );
		} );
		event( "key", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t key{ };
			if( argument_number( arguments, count, key ) )
				static_cast< CmFinishScreen* >( context )->key( key );
		} );

		bound       = bound && ui.add_screen( screen_id, document );
		m_installed = bound;
		return bound;
	}

	void CmFinishScreen::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->close( screen_id );
			m_sources.m_ui->destroy_model( m_model );
		}
		m_avatars.release( );
		m_avatars.set_source( nullptr, nullptr );
		m_model     = invalid_model;
		m_open      = false;
		m_installed = false;
		m_holding   = false;
		m_leaving   = false;
		m_sources   = { };
	}

	bool CmFinishScreen::can( finish_action_t action ) const noexcept {
		switch( action ) {
		case finish_action_t::next:
			return m_can_next;
		// either coop player restarts (#993).
		case finish_action_t::restart:
		case finish_action_t::menu:
			return true;
		case finish_action_t::watch:
			return m_can_watch;
		default:
			return false;
		}
	}

	bool CmFinishScreen::open( const finish_view_t& view, bool can_watch ) {
		if( !m_installed )
			return false;

		// a finish means no demo this screen played is still on.
		m_watch_list = chamber_list_t::browser;
		// a coop guest's host picks the next chamber; either player
		// restarts, the guest as its Restart key does (#993).
		m_view        = view;
		m_has_eyebrow = view.m_eyebrow[ 0 ] != '\0';
		m_has_fix     = view.m_fix[ 0 ] != '\0';
		m_can_next    = view.m_next >= 0 && !view.m_coop_guest;
		m_can_watch   = can_watch;

		// the level select opens at the chamber just run; Enter restarts it.
		m_current = view.m_index;
		m_cursor  = view.m_index;
		m_chapter = view.m_index >= 0 ? static_cast< std::int32_t >( chapter_of( cm_maps[ view.m_index ].m_file ) ) : 0;
		m_column  = static_cast< std::int32_t >( finish_column_t::summary );
		build_levels( );
		build_board( );
		m_built_revision = 0;
		publish( );
		if( m_open )
			return true;

		// the map ending or loading closes it, so it watches frames only while open.
		m_open = show_screen( *m_sources.m_ui, m_sources.m_events, screen_id, &on_frame, this );
		if( !m_open )
			return false;

		// the game pauses behind it, as behind the stock scoreboard.
		const finish_actions_t& actions = m_sources.m_actions;
		m_holding                       = actions.m_pause && actions.m_pause( actions.m_context );
		m_pause_seen                    = false;
		return true;
	}

	// closed by the player or an action: the game runs again.
	void CmFinishScreen::close( ) {
		// the rows let go of the pictures before they are freed: the screen
		// is still drawn while it fades out.
		if( m_avatars.ready( ) > 0 ) {
			for( std::size_t row = 0; row < m_board_count; ++row )
				m_board_rows[ row ].m_avatars[ 0 ][ 0 ] = m_board_rows[ row ].m_avatars[ 1 ][ 0 ] = '\0';
			publish( );
		}
		m_avatars.release( );
		hide_screen( m_installed && m_open ? m_sources.m_ui : nullptr, m_sources.m_events, screen_id, &on_frame, this );
		m_open = false;
		resume( );
	}

	void CmFinishScreen::resume( ) {
		if( !m_holding )
			return;

		m_holding                       = false;
		const finish_actions_t& actions = m_sources.m_actions;
		if( actions.m_resume )
			actions.m_resume( actions.m_context );
	}

	void CmFinishScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void CmFinishScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	// the chapter's chambers with their times, the cursor kept where it is
	// listed, else on the chamber just run, else the first.
	void CmFinishScreen::build_levels( ) {
		m_levels.fill( { } );
		m_level_count = m_sources.m_store ? build_rows( *m_sources.m_store, static_cast< std::size_t >( m_chapter ), nullptr, board( ), m_levels.data( ), m_levels.size( ) ) : 0;
		for( std::size_t row = 0; row < m_level_count; ++row ) {
			if( m_levels[ row ].m_index == m_cursor )
				return;
		}

		m_cursor = -1;
		for( std::size_t row = 0; row < m_level_count; ++row ) {
			if( m_levels[ row ].m_index == m_current )
				m_cursor = m_current;
		}
		if( m_cursor < 0 && m_level_count > 0 )
			m_cursor = m_levels[ 0 ].m_index;
	}

	// the board of the chamber just run, in the view that is shown. its
	// rows tell the run's place, which the summary's rank then shows.
	void CmFinishScreen::build_board( ) {
		const cm_actions_t& browser = m_sources.m_browser;
		m_panel                     = { };
		m_board_head[ 0 ]           = '\0';
		m_board_note[ 0 ]           = '\0';
		m_run_rank                  = 0;
		m_board_count               = 0;
		m_spark_count               = 0;
		m_spark_note[ 0 ]           = '\0';
		m_has_spark                 = false;
		m_has_board                 = false;
		if( m_view.m_index < 0 ) {
			copy_text( m_board_note, "This chamber isn't on the boards" );
			return;
		}

		const cm_map_t& map = cm_maps[ m_view.m_index ];
		build_spark( map );
		if( !browser.m_board_panel ) {
			copy_text( m_board_note, "The boards are off" );
			return;
		}

		browser.m_board_panel( browser.m_context, map.m_file, m_panel );
		copy_text( m_board_head, m_panel.m_rank );

		// Steam is asked for the runners' pictures now, once each (the panel's
		// rows cover Top and Around me).
		m_avatars.set_source( browser.m_avatar, browser.m_context );
		m_own_id = browser.m_own_id ? browser.m_own_id( browser.m_context ) : 0;
		request_row_avatars( m_avatars, m_panel.m_rows.data( ), m_panel.m_count, m_own_id );

		// the run's place, whichever view shows.
		finish_board_row_t around[ max_finish_board_rows ];
		build_around_rows( m_panel, m_view.m_ticks, m_view.m_new_pb, around, max_finish_board_rows, m_run_rank );
		if( m_run_rank > 0 && m_view.m_saved && m_view.m_new_pb )
			display::format_rank( m_run_rank, m_view.m_rank, sizeof( m_view.m_rank ) );

		m_board_tab = static_cast< std::int32_t >( finish_board_tab_t::around );
		fill_board_rows( );
		if( m_panel.m_count == 0 )
			copy_text( m_board_note, m_panel.m_loading ? "Loading the board" : m_panel.m_note[ 0 ] ? m_panel.m_note
			                                                                                       : "The board has no runs for this chamber yet" );
		else
			copy_text( m_board_note, m_panel.m_note );
	}

	// the rows' pictures; this run's row shows the player's own.
	void CmFinishScreen::show_own_avatar( ) {
		for( std::size_t row = 0; row < m_board_count; ++row ) {
			if( m_board_rows[ row ].m_run )
				m_board_rows[ row ].m_ids[ 0 ] = m_own_id;
		}
		show_row_avatars( m_avatars, m_board_rows.data( ), m_board_count );
	}

	// the shown view's rows, with the cursor on this run (Around me) or the
	// player's own place.
	void CmFinishScreen::fill_board_rows( ) {
		if( m_board_tab == static_cast< std::int32_t >( finish_board_tab_t::top ) )
			m_board_count = build_top_rows( m_panel, m_board_rows.data( ), m_board_rows.size( ) );
		else {
			std::int32_t rank{ };
			m_board_count = build_around_rows( m_panel, m_view.m_ticks, m_view.m_new_pb, m_board_rows.data( ), m_board_rows.size( ), rank );
		}
		show_own_avatar( );
		m_has_board = m_board_count > 0;
		reset_board_cursor( );
	}

	void CmFinishScreen::reset_board_cursor( ) {
		m_board_cursor = 0;
		for( std::size_t row = 0; row < m_board_count; ++row ) {
			if( m_board_rows[ row ].m_you ) {
				m_board_cursor = static_cast< std::int32_t >( row );
				return;
			}
		}
	}

	// the sparkline: the chamber's PB history, local and board PBs merged.
	void CmFinishScreen::build_spark( const cm_map_t& map ) {
		if( !m_sources.m_store )
			return;

		std::array< pb_t, max_history_sources >        local{ };
		std::array< pb_record_t, max_history_sources > from_board{ };
		std::array< pb_record_t, max_pb_bars + 1 >     merged{ };
		const board_source_t                           source      = board( );
		const std::size_t                              local_count = m_sources.m_store->pb_history( map.m_file, timer::cm_category, local.data( ), local.size( ) );
		const std::size_t                              board_count = source.m_history ? source.m_history( source.m_context, map.m_file, from_board.data( ), from_board.size( ) ) : 0;
		std::size_t                                    records     = merge_history( local.data( ), local_count, from_board.data( ), board_count, merged.data( ) + 1, merged.size( ) - 1 );
		// a new PB is the newest, whether or not the store has it yet.
		if( m_view.m_new_pb && ( records == 0 || merged[ 1 ].m_ticks != m_view.m_ticks ) ) {
			merged[ 0 ] = { m_view.m_ticks, 0, false, true };
			++records;
		} else {
			std::copy( merged.begin( ) + 1, merged.begin( ) + 1 + static_cast< std::ptrdiff_t >( records ), merged.begin( ) );
		}
		m_spark_count = build_pb_bars( merged.data( ), records, m_spark.data( ), m_spark.size( ) );
		m_has_spark   = m_spark_count > 1;
		if( !m_has_spark )
			return;

		std::snprintf( m_spark_note, sizeof( m_spark_note ), "%u PBs \xC2\xB7 %s to %s", static_cast< unsigned >( m_spark_count ), m_spark[ 0 ].m_time, m_spark[ m_spark_count - 1 ].m_time );
	}

	void CmFinishScreen::set_column( std::int32_t column ) {
		if( column < 0 || column >= column_count || column == m_column )
			return;

		m_column = column;
		publish( );
	}

	void CmFinishScreen::move_column( std::int32_t step ) {
		set_column( std::clamp( m_column + step, 0, column_count - 1 ) );
	}

	void CmFinishScreen::select_chapter( std::int32_t chapter ) {
		if( chapter < 0 || static_cast< std::size_t >( chapter ) >= chapter_count || chapter == m_chapter )
			return;

		m_chapter = chapter;
		m_cursor  = -1;
		build_levels( );
		publish( );
	}

	void CmFinishScreen::pick_level( std::int32_t index ) {
		for( std::size_t row = 0; row < m_level_count; ++row ) {
			if( m_levels[ row ].m_index == index && index != m_cursor ) {
				m_cursor = index;
				m_column = static_cast< std::int32_t >( finish_column_t::levels );
				publish( );
				return;
			}
		}
		if( index == m_cursor )
			set_column( static_cast< std::int32_t >( finish_column_t::levels ) );
	}

	void CmFinishScreen::set_board_tab( std::int32_t tab ) {
		if( tab < 0 || tab >= tab_count || tab == m_board_tab )
			return;

		m_board_tab = tab;
		fill_board_rows( );
		publish( );
	}

	void CmFinishScreen::pick_board( std::int32_t row ) {
		if( row < 0 || static_cast< std::size_t >( row ) >= m_board_count )
			return;

		m_board_cursor = row;
		m_column       = static_cast< std::int32_t >( finish_column_t::board );
		publish( );
	}

	// Up and Down within the focused column; the summary has nothing to move.
	void CmFinishScreen::step( std::int32_t step ) {
		if( m_column == static_cast< std::int32_t >( finish_column_t::levels ) ) {
			for( std::size_t row = 0; row < m_level_count; ++row ) {
				const std::size_t next = row + static_cast< std::size_t >( step );
				if( m_levels[ row ].m_index == m_cursor && next < m_level_count ) {
					m_cursor = m_levels[ next ].m_index;
					publish( );
					return;
				}
			}
		} else if( m_column == static_cast< std::int32_t >( finish_column_t::board ) ) {
			const std::int32_t next = m_board_cursor + step;
			if( next >= 0 && static_cast< std::size_t >( next ) < m_board_count ) {
				m_board_cursor = next;
				publish( );
			}
		}
	}

	// Enter: the focused column's default, which for the summary is Restart.
	void CmFinishScreen::act_on_column( std::int32_t runner ) {
		switch( static_cast< finish_column_t >( m_column ) ) {
		case finish_column_t::levels:
			if( m_cursor == m_current )
				activate( finish_action_t::restart );
			else if( m_cursor < 0 || m_view.m_coop_guest )
				notice( m_view.m_coop_guest ? "Your host picks the next chamber" : "No chamber is picked" );
			else
				leave( m_cursor );
			break;
		case finish_column_t::board: {
			if( m_board_cursor < 0 || static_cast< std::size_t >( m_board_cursor ) >= m_board_count )
				break;

			const finish_board_row_t& row = m_board_rows[ static_cast< std::size_t >( m_board_cursor ) ];
			if( row.m_run )
				activate( finish_action_t::watch );
			else if( !row.m_has_demo || !m_sources.m_browser.m_watch_run )
				notice( "This run has no demo to watch" );
			else {
				const bool own = runner >= 0 && runner < 2 && row.m_coop && row.m_has_runner_demo[ runner ];
				m_watch_row    = row.m_row;
				m_watch_runner = own ? runner : row.m_runner;
				leave( board_watch_after_leave );
			}
			break;
		}
		default:
			activate( finish_action_t::restart );
			break;
		}
	}

	void CmFinishScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::r:
			activate( finish_action_t::restart );
			break;
		case ui_key::n:
			activate( finish_action_t::next );
			break;
		case ui_key::m:
			activate( finish_action_t::menu );
			break;
		case ui_key::w:
			activate( finish_action_t::watch );
			break;
		case ui_key::left:
			move_column( -1 );
			break;
		case ui_key::right:
			move_column( 1 );
			break;
		case ui_key::up:
			step( -1 );
			break;
		case ui_key::down:
			step( 1 );
			break;
		case ui_key::page_up:
			select_chapter( m_chapter - 1 );
			break;
		case ui_key::page_down:
			select_chapter( m_chapter + 1 );
			break;
		case ui_key::tab:
			set_board_tab( ( m_board_tab + 1 ) % tab_count );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			act_on_column( );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	void CmFinishScreen::activate( finish_action_t action ) {
		const finish_actions_t& actions = m_sources.m_actions;
		void* const             context = actions.m_context;
		switch( action ) {
		case finish_action_t::restart:
			close( );
			if( !actions.m_restart || !actions.m_restart( context ) )
				notice( "The chamber couldn't restart" );
			break;
		case finish_action_t::next:
			if( !m_can_next ) {
				notice( m_view.m_coop_guest ? "Your host picks the next chamber" : "This is the last chamber" );
				break;
			}
			leave( m_view.m_next );
			break;
		case finish_action_t::menu:
			leave( menu_after_leave );
			break;
		case finish_action_t::watch:
			if( !m_can_watch ) {
				notice( "This attempt's demo wasn't recorded" );
				break;
			}
			// played over the map, the demo stops at once: the chamber's
			// game session closes as the demo starts, and that ends the
			// demo too (#426). from the menu it plays, as from the browser.
			leave( watch_after_leave );
			break;
		default:
			break;
		}
	}

	// a chamber, Main menu and Watch leave the map first; the chamber starts
	// or the demo plays once the game is at its menu.
	void CmFinishScreen::leave( std::int32_t next ) {
		const finish_actions_t& actions = m_sources.m_actions;
		// the pause ends with the map, and the GameUI it raised is the
		// menu's own, as when the stock scoreboard's buttons leave it.
		const bool held = m_holding;
		m_holding       = false;
		close( );
		if( !actions.m_leave || !actions.m_leave( actions.m_context ) ) {
			if( held && actions.m_resume )
				actions.m_resume( actions.m_context );
			notice( "Couldn't leave the chamber" );
			return;
		}
		m_after_leave = next;
		if( m_sources.m_events && !m_leaving ) {
			m_leaving = true;
			m_at_menu = false;
			m_left    = false;
			m_sources.m_events->add_listener< frame_event_t >( &on_leaving, this );
		}
	}

	// the boards' answers and the store's changes show in the columns once.
	void CmFinishScreen::refresh_boards( ) {
		const cm_actions_t& browser  = m_sources.m_browser;
		const std::uint32_t revision = ( browser.m_board_revision ? browser.m_board_revision( browser.m_context ) : 0 ) + ( m_sources.m_store ? m_sources.m_store->revision( ) : 0 );
		if( revision == m_built_revision )
			return;

		const bool first = m_built_revision == 0;
		m_built_revision = revision;
		if( first )
			return;

		const std::int32_t tab = m_board_tab;
		build_levels( );
		build_board( );
		m_board_tab = tab;
		fill_board_rows( );
		publish( );
	}

	// only while open: the map ending or loading closes it, and so does its
	// pause ending without it (a second Esc the engine took): either way
	// there is nothing left to unpause.
	void CmFinishScreen::on_frame( void* context, const frame_event_t& event ) {
		auto*                   screen  = static_cast< CmFinishScreen* >( context );
		const finish_actions_t& actions = screen->m_sources.m_actions;
		if( !map_started( event ) ) {
			screen->m_holding = false;
			screen->close( );
			return;
		}
		screen->refresh_boards( );
		if( screen->m_avatars.tick( event.m_frame_time ) ) {
			screen->show_own_avatar( );
			screen->publish( );
		}
		if( !screen->m_holding || !actions.m_paused )
			return;

		const bool paused = actions.m_paused( actions.m_context );
		if( paused )
			screen->m_pause_seen = true;
		else if( screen->m_pause_seen ) {
			screen->m_holding = false;
			screen->close( );
		}
	}

	// after a chamber, Main menu or Watch: a frame after the game reached its
	// menu, where the main menu opens on that first frame, the chamber starts
	// or the demo plays; started before it, they would end up under it
	// (#277). a new map instead ends the wait.
	void CmFinishScreen::on_leaving( void* context, const frame_event_t& event ) {
		auto*      screen  = static_cast< CmFinishScreen* >( context );
		const bool in_map  = map_started( event );
		const bool at_menu = !event.m_state->m_loading && event.m_state->m_map[ 0 ] == '\0';
		const bool ready   = at_menu && screen->m_at_menu;
		const bool new_map = in_map && screen->m_left;
		screen->m_at_menu  = at_menu;
		screen->m_left     = screen->m_left || !in_map;
		if( !ready && !new_map )
			return;

		screen->m_leaving = false;
		screen->m_sources.m_events->remove_listener< frame_event_t >( &on_leaving, context );
		const finish_actions_t& actions = screen->m_sources.m_actions;
		if( !ready )
			return;
		const std::int32_t next = screen->m_after_leave;
		if( next >= 0 && static_cast< std::size_t >( next ) < cm_map_count ) {
			if( !actions.m_next || !actions.m_next( actions.m_context, cm_maps[ next ].m_file ) )
				screen->notice( "The next chamber couldn't start" );
		} else if( next == watch_after_leave ) {
			char title[ 128 ];
			std::snprintf( title, sizeof( title ), "%s \xC2\xB7 this run \xC2\xB7 %s", screen->m_view.m_name, screen->m_view.m_time );
			if( actions.m_watch && actions.m_watch( actions.m_context, title ) )
				screen->m_watch_list = screen->m_chamber_list;
			else
				screen->notice( "The demo couldn't play" );
		} else if( next == board_watch_after_leave ) {
			const cm_actions_t& browser = screen->m_sources.m_browser;
			const std::int32_t  index   = screen->m_view.m_index;
			if( browser.m_watch_run && index >= 0 && browser.m_watch_run( browser.m_context, cm_maps[ index ].m_file, screen->m_watch_row, screen->m_watch_runner ) )
				screen->m_watch_list = screen->m_chamber_list;
			else
				screen->notice( "The demo couldn't play" );
		}
	}
}
