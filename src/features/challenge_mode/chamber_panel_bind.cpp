#include "chamber_panel.h"
#include "cm_bind.h"
#include "screen_input.h"

#include <cstddef>

// the chamber panel's part of its screen's data model: the values, lists and
// events its RML uses.
namespace p2sr::cm {
	namespace {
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
	}

	bool ChamberPanel::bind_model( ) {
		model_binder_t bind{ *m_sources.m_ui, m_model, this };
		bind_runs( bind );
		bind.also( m_stats.bind( { m_sources.m_ui, m_sources.m_store }, m_model ) );
		bind_board( bind );
		bind_events( bind );

		return bind.m_bound;
	}

	// the numbers, the runs tab and the toggles.
	void ChamberPanel::bind_runs( model_binder_t& bind ) {
		bind.value( "eyebrow", m_detail.m_eyebrow );
		bind.value( "name", m_detail.m_name );
		bind.value( "pb", m_detail.m_pb );
		bind.value( "has_pb", m_detail.m_has_pb );
		bind.value( "world_record", m_detail.m_world_record );
		bind.value( "gap", m_detail.m_gap );
		bind.value( "has_gap", m_detail.m_has_gap );
		bind.value( "gap_behind", m_detail.m_gap_behind );
		bind.value( "rank", m_detail.m_rank );
		bind.value( "median", m_detail.m_median );
		bind.value( "session", m_detail.m_session );
		bind.list( "bars", bar_fields, m_detail.m_bars.data( ), m_detail.m_bar_count );
		bind.list( "resets", reset_fields, m_detail.m_resets.data( ), m_detail.m_reset_count );

		bind.value( "ghost", m_toggles[ 0 ] );
		bind.value( "auto_restart", m_toggles[ 1 ] );
		bind.value( "record_demo", m_toggles[ 2 ] );
		bind.value( "ghost_available", m_toggles_available[ 0 ] );
		bind.value( "auto_restart_available", m_toggles_available[ 1 ] );
		bind.value( "record_demo_available", m_toggles_available[ 2 ] );

		// where the PB comes from, and the PB history.
		bind.value( "pb_note", m_detail.m_pb_note );
		bind.list( "pb_history", history_fields, m_detail.m_history.data( ), m_detail.m_history_count );
	}

	void ChamberPanel::bind_board( model_binder_t& bind ) {
		bind.value( "has_board", m_has_board );
		bind.value( "panel_tab", m_tab );
		bind.value( "panel_waiting", m_waiting );
		bind.list( "board_rows", board_fields, m_panel.m_rows.data( ), m_panel.m_count );
		bind.value( "board_rank", m_panel.m_rank );
		bind.value( "board_note", m_panel.m_note );
		bind.value( "board_coop", m_board_coop );
		bind.value( "downloading", m_panel.m_downloading );
		bind.value( "download_percent", m_panel.m_download_percent );
		bind.value( "download", m_panel.m_download );
		bind.value( "can_compare", m_can_compare );
		bind.value( "can_practice", m_can_practice );
		bind.value( "comparing", m_panel.m_comparing );
		bind.value( "compare_line", m_panel.m_compare );
		bind.value( "compare_note", m_panel.m_compare_note );

		// the board's row window: the whole board scrolls, a window
		// of it bound at a time, and My PB and WR jump. one row of one list,
		// to spare the model's variables.
		bind.list( "panel_window", window_fields, &m_window, m_window_count );

		// the keyboard's focus.
		bind.value( "panel_focus", m_focus );
		bind.value( "board_button", m_board_button );
	}

	void ChamberPanel::bind_events( model_binder_t& bind ) {
		Dropdown::source_t dropdown{ };
		dropdown.m_context = this;
		dropdown.m_fill    = &fill_comparisons;
		dropdown.m_step    = &step_comparison;
		dropdown.m_pick    = []( void* context, std::int32_t, std::size_t index ) {
            static_cast< ChamberPanel* >( context )->choose_comparison( index );
		};

		bind.list( "compare_rows", choice_fields, &m_compare, m_compare_count );
		bind.also( m_dropdown.bind( *m_sources.m_ui, m_model, dropdown ) );

		bind.event( "compare_with", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t entry{ };
			if( argument_number( arguments, count, entry ) && entry >= 0 )
				static_cast< ChamberPanel* >( context )->choose_comparison( static_cast< std::size_t >( entry ) );
		} );
		bind.event( "toggle", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t which{ };
			if( argument_number( arguments, count, which ) && which >= 0 &&
			    which < static_cast< std::int32_t >( toggle_t::count ) )
				static_cast< ChamberPanel* >( context )->toggle( static_cast< toggle_t >( which ) );
		} );
		bind.event( "board_tab", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t board{ };
			if( argument_number( arguments, count, board ) )
				static_cast< ChamberPanel* >( context )->show_board( board != 0 );
		} );
		bind.event( "watch_run", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< ChamberPanel* >( context )->watch_run( row, runner );
		} );
		bind.event( "watch_video", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< ChamberPanel* >( context )->watch_video( row, runner );
		} );
		bind.event< &ChamberPanel::compare_run >( "compare_run" );
		bind.event( "practice_partner", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t row{ };
			std::int32_t runner{ };
			if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
				static_cast< ChamberPanel* >( context )->practice_partner( row, runner );
		} );
		bind.event( "scroll_panel", []( void* context, const char* const* arguments, std::size_t count ) {
			auto*        panel = static_cast< ChamberPanel* >( context );
			std::int32_t first{ };
			if( argument_number( arguments, count, first ) && first != panel->m_panel.m_first )
				panel->show_window( first );
		} );
		bind.event( "panel_jump_to", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t wr{ };
			if( argument_number( arguments, count, wr ) )
				static_cast< ChamberPanel* >( context )->jump_board( wr != 0 );
		} );
		bind.event( "cancel_download", []( void* context, const char* const*, std::size_t ) {
			const cm_actions_t& actions = static_cast< ChamberPanel* >( context )->m_sources.m_actions;
			if( actions.m_cancel_download )
				actions.m_cancel_download( actions.m_context );
		} );
	}
}
