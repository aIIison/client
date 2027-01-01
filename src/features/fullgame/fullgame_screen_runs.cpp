#include "fullgame_screen.h"

#include "screen_input.h"

// the Full game screen's list of the player's own finished runs, and the question before one is deleted.
namespace p2sr::fullgame {
	namespace {
		const ui_field_t run_fields[]{
		    { "index", ui_value_t::integer, offsetof( run_row_t, m_index ), 0 },
		    { "time", ui_value_t::text, offsetof( run_row_t, m_time ), sizeof( run_row_t::m_time ) },
		    { "date", ui_value_t::text, offsetof( run_row_t, m_date ), sizeof( run_row_t::m_date ) },
		    { "pb", ui_value_t::toggle, offsetof( run_row_t, m_pb ), 0 },
		    { "reconnected", ui_value_t::toggle, offsetof( run_row_t, m_reconnected ), 0 },
		    { "gone", ui_value_t::toggle, offsetof( run_row_t, m_gone ), 0 },
		};

		// the nearest row from start on, going up or down, whose run is still there; -1 for none.
		std::int32_t next_row( const run_rows_t& rows, std::int32_t start, std::int32_t step ) noexcept {
			const auto count = static_cast< std::int32_t >( rows.m_count );

			for( std::int32_t row = start; row >= 0 && row < count; row += step )
				if( !rows.m_rows[ static_cast< std::size_t >( row ) ].m_gone )
					return row;

			return -1;
		}

		// the row of a run that is still there; -1 for none.
		std::int32_t row_of( const run_rows_t& rows, std::int64_t id ) noexcept {
			for( std::size_t row = 0; row < rows.m_count; ++row )
				if( rows.m_rows[ row ].m_id == id && !rows.m_rows[ row ].m_gone )
					return static_cast< std::int32_t >( row );

			return -1;
		}
	}

	void FullgameScreen::bind_runs( model_binder_t& bind ) {
		bind.list( "runs", run_fields, m_run_rows.m_rows.data( ), m_run_rows.m_count );
		bind.value( "run_count", m_run_rows.m_left );
		bind.value( "run_selected", m_run_selected );
		bind.value( "run_asks", m_run_asks );

		bind.event< &FullgameScreen::select_run >( "select_run" );
		bind.event< &FullgameScreen::ask_delete >( "ask_delete" );
		bind.event< &FullgameScreen::delete_asked >( "delete" );
		bind.event< &FullgameScreen::keep_asked >( "cancel" );
	}

	void FullgameScreen::refresh_runs( const char* map, const char* category ) {
		// another category: none of its runs is selected.
		if( m_run_rows.m_category != category )
			m_run_selected = -1;

		const std::int32_t selected = m_run_selected;
		const std::int64_t id       = selected_id( );
		show_runs( *m_sources.m_store, map, category, m_run_rows );

		// the selected run keeps the selection, in whatever row it is now. a deleted one leaves it to the run below, else
		// to the one above.
		m_run_selected  = row_of( m_run_rows, id );
		const bool gone = m_run_selected < 0;

		if( gone )
			m_run_selected = next_row( m_run_rows, selected, 1 );

		if( m_run_selected < 0 )
			m_run_selected = next_row( m_run_rows, selected, -1 );

		// the question goes with the run it asks about.
		if( gone || m_board_shown )
			m_run_asks = false;
	}

	std::int64_t FullgameScreen::selected_id( ) const noexcept {
		return m_run_selected < 0 ? 0 : m_run_rows.m_rows[ static_cast< std::size_t >( m_run_selected ) ].m_id;
	}

	void FullgameScreen::select_run( std::int32_t row ) {
		if( row < 0 || row == m_run_selected || next_row( m_run_rows, row, 1 ) != row )
			return;

		m_run_selected = row;
		m_run_asks     = false;
		publish( );
	}

	void FullgameScreen::step_run( std::int32_t step ) {
		// the first step goes to the fastest run.
		const std::int32_t start = m_run_selected < 0 ? 0 : m_run_selected + step;
		select_run( next_row( m_run_rows, start, m_run_selected < 0 ? 1 : step ) );
	}

	// -- deleting one --

	void FullgameScreen::ask_delete( std::int32_t row ) {
		select_run( row );

		m_run_asks = row >= 0 && row == m_run_selected;
		publish( );
	}

	void FullgameScreen::delete_asked( ) {
		if( !m_run_asks || !m_sources.m_store )
			return;

		// the row folds away once the store wrote it (on_frame).
		m_sources.m_store->forget_run( selected_id( ) );
		keep_asked( );
	}

	void FullgameScreen::keep_asked( ) {
		if( !m_run_asks )
			return;

		m_run_asks = false;
		publish( );
	}

	bool FullgameScreen::run_key( std::int32_t key ) {
		if( m_board_shown )
			return false;

		switch( key ) {
		case ui_key::page_up:
			step_run( -1 );
			return true;
		case ui_key::page_down:
			step_run( 1 );
			return true;

		// it asks first; the second press confirms.
		case ui_key::del:
			if( m_run_asks )
				delete_asked( );
			else
				ask_delete( m_run_selected );

			return true;
		case ui_key::escape:
			if( !m_run_asks )
				return false;

			keep_asked( );
			return true;

		// the question stands where the buttons are, so their keys wait for its answer.
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::p:
		case ui_key::c:
			return m_run_asks;
		default:
			return false;
		}
	}
}
