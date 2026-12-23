#include "callback.h"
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
		// the chamber's times.
		bind.value( "eyebrow", m_detail.m_eyebrow );
		bind.value( "name", m_detail.m_name );
		bind.value( "pb", m_detail.m_pb );
		bind.value( "has_pb", m_detail.m_has_pb );
		bind.value( "world_record", m_detail.m_world_record );
		bind.value( "gap", m_detail.m_gap );
		bind.value( "has_gap", m_detail.m_has_gap );
		bind.value( "gap_behind", m_detail.m_gap_behind );
		bind.value( "rank", m_detail.m_rank );

		// the runs tab's attempts.
		bind.value( "median", m_detail.m_median );
		bind.value( "session", m_detail.m_session );
		bind.list( "bars", bar_fields, m_detail.m_bars.data( ), m_detail.m_bar_count );
		bind.list( "resets", reset_fields, m_detail.m_resets.data( ), m_detail.m_reset_count );

		// the toggles.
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
		// the board and its rows.
		bind.value( "has_board", m_has_board );
		bind.value( "panel_tab", m_tab );
		bind.value( "panel_waiting", m_waiting );
		bind.list( "board_rows", board_fields, m_panel.m_rows.data( ), m_panel.m_count );
		bind.value( "board_rank", m_panel.m_rank );
		bind.value( "board_note", m_panel.m_note );
		bind.value( "board_coop", m_board_coop );

		// a demo on its way.
		bind.value( "downloading", m_panel.m_downloading );
		bind.value( "download_percent", m_panel.m_download_percent );
		bind.value( "download", m_panel.m_download );

		// what a row offers, and the run compared against.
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
		// Compare against.
		Dropdown::source_t dropdown{ };
		dropdown.m_context = this;
		dropdown.m_fill    = member_callback< &ChamberPanel::fill_comparisons >;
		dropdown.m_step    = member_callback< &ChamberPanel::step_comparison >;
		dropdown.m_pick    = member_callback< &ChamberPanel::pick_comparison >;

		bind.list( "compare_rows", choice_fields, &m_compare, m_compare_count );
		bind.also( m_dropdown.bind( *m_sources.m_ui, m_model, dropdown ) );
		bind.event< &ChamberPanel::compare_with >( "compare_with" );

		// the toggles and the tabs.
		bind.event< &ChamberPanel::toggle_event >( "toggle" );
		bind.event< &ChamberPanel::board_tab_event >( "board_tab" );

		// a board row's buttons.
		bind.event( "watch_run", member_callback< &ChamberPanel::watch_run_event > );
		bind.event( "watch_video", member_callback< &ChamberPanel::watch_video_event > );
		bind.event< &ChamberPanel::compare_run >( "compare_run" );
		bind.event( "practice_partner", member_callback< &ChamberPanel::practice_partner_event > );
		bind.event< &ChamberPanel::cancel_download >( "cancel_download" );

		// the board's scrolling.
		bind.event< &ChamberPanel::scroll_panel >( "scroll_panel" );
		bind.event< &ChamberPanel::panel_jump_to >( "panel_jump_to" );
	}

	void ChamberPanel::compare_with( std::int32_t entry ) {
		if( entry >= 0 )
			choose_comparison( static_cast< std::size_t >( entry ) );
	}

	void ChamberPanel::toggle_event( std::int32_t which ) {
		if( which >= 0 && which < static_cast< std::int32_t >( toggle_t::count ) )
			toggle( static_cast< toggle_t >( which ) );
	}

	void ChamberPanel::board_tab_event( std::int32_t board ) {
		show_board( board != 0 );
	}

	void ChamberPanel::scroll_panel( std::int32_t first ) {
		if( first != m_panel.m_first )
			show_window( first );
	}

	void ChamberPanel::panel_jump_to( std::int32_t wr ) {
		jump_board( wr != 0 );
	}

	void ChamberPanel::cancel_download( ) {
		const cm_actions_t& actions = m_sources.m_actions;
		if( actions.m_cancel_download )
			actions.m_cancel_download( actions.m_context );
	}

	// watch_run(row, runner), and the same for the two below.
	void ChamberPanel::watch_run_event( const char* const* arguments, std::size_t count ) {
		std::int32_t row{ };
		std::int32_t runner{ };
		if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
			watch_run( row, runner );
	}

	void ChamberPanel::watch_video_event( const char* const* arguments, std::size_t count ) {
		std::int32_t row{ };
		std::int32_t runner{ };
		if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
			watch_video( row, runner );
	}

	void ChamberPanel::practice_partner_event( const char* const* arguments, std::size_t count ) {
		std::int32_t row{ };
		std::int32_t runner{ };
		if( argument_number( arguments, count, row ) && argument_number( arguments, count, runner, 1 ) )
			practice_partner( row, runner );
	}
}
