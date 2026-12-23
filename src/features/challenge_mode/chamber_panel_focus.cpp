#include "chamber_panel.h"

#include "screen_input.h"

#include <algorithm>
#include <iterator>

// the chamber panel's keyboard: its keys, and the focus that walks the board's
// rows, their buttons and the run settings.
namespace p2sr::cm {
	namespace {
		// a row's buttons left to right: a single runner's Compare, Watch and
		// Video; each of a coop run's players' Watch, Video and Practice with
		// this partner, then the run's one Compare.
		constexpr board_button_t single_order[]{ board_button_t::compare, board_button_t::watch,
		                                         board_button_t::video };
		constexpr board_button_t coop_order[]{ board_button_t::watch,         board_button_t::video,
		                                       board_button_t::practice,      board_button_t::watch_partner,
		                                       board_button_t::video_partner, board_button_t::practice_partner,
		                                       board_button_t::compare };

		// the stop after at, of count; -1 leaves the panel. at -1 comes in from outside.
		std::int32_t next_stop( std::int32_t at, std::int32_t count, std::int32_t step, bool leave ) noexcept {
			if( at < 0 )
				return step > 0 ? 0 : count - 1;

			const std::int32_t next = at + step;
			if( next >= 0 && next < count )
				return next;

			return leave ? -1 : at;
		}
	}

	// true when the key was the panel's.
	bool ChamberPanel::key( std::int32_t key, bool shift ) {
		// the focused control's keys first.
		if( m_focus != static_cast< std::int32_t >( panel_focus_t::none ) && focus_key( key ) )
			return true;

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

			cancel_download( );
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

	bool ChamberPanel::focus_key( std::int32_t key ) {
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
			return false;
		}
	}

	// after the board changed: a focused place it no longer has goes to its last.
	void ChamberPanel::keep_focus( ) {
		if( m_focus < first_row )
			return;

		if( m_panel.m_total == 0 ) {
			m_focus = static_cast< std::int32_t >( panel_focus_t::none );
			return;
		}

		m_focus = std::min( m_focus, first_row + m_panel.m_total - 1 );

		if( const boards::board_row_t* row = bound_row( m_focus - first_row ) )
			focus_button( *row );
	}

	// the button in the same place stays if the row has it, else its first.
	void ChamberPanel::focus_button( const boards::board_row_t& row ) {
		if( !offers_button( row, static_cast< board_button_t >( m_board_button ) ) )
			m_board_button = std::max( 0, next_button( row, -1, 1 ) );
	}

	void ChamberPanel::set_focus( std::int32_t focus ) {
		if( focus == m_focus )
			return;

		m_focus = focus;
		publish( );
	}

	std::size_t ChamberPanel::setting_stops( std::array< std::int32_t, 4 >& stops ) const {
		std::size_t count{ };

		// only what can change.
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

		const std::int32_t count = rows + setting_count;
		if( count == 0 )
			return;

		// which stop has the focus?
		const bool   on_row = m_focus >= first_row && m_focus - first_row < places;
		std::int32_t at     = -1;

		if( on_row )
			at = leave ? 0 : m_focus - first_row;

		for( std::int32_t stop = 0; at < 0 && stop < setting_count; ++stop ) {
			if( settings[ static_cast< std::size_t >( stop ) ] == m_focus )
				at = rows + stop;
		}

		// which one is next? past either end the arrows stay.
		const std::int32_t next = next_stop( at, count, step, leave );
		if( at >= 0 && next == at )
			return;

		if( next < 0 )
			m_focus = static_cast< std::int32_t >( panel_focus_t::none );
		else if( next >= rows )
			m_focus = settings[ static_cast< std::size_t >( next - rows ) ];
		else {
			// the board entered from outside it: the place the list last
			// scrolled to (the player's, the top, or the row focused last).
			const std::int32_t place = leave || !on_row ? std::clamp( m_window.m_jump, 0, places - 1 ) : next;
			jump_to( place, true );

			if( const boards::board_row_t* row = bound_row( place ) ) {
				// a board entered anew starts at the row's first button.
				if( !on_row )
					m_board_button = std::max( 0, next_button( *row, -1, 1 ) );
				else
					focus_button( *row );
			}

			m_focus = first_row + place;
		}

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
			if( row && offers_button( *row, static_cast< board_button_t >( m_board_button ) ) )
				press( *row, static_cast< board_button_t >( m_board_button ) );

			break;
		}
		default:
			break;
		}
	}

	bool ChamberPanel::offers_button( const boards::board_row_t& row, board_button_t button ) const noexcept {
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

		// where is the button now?
		std::int32_t at = -1;

		for( std::int32_t place = 0; place < count; ++place ) {
			if( static_cast< std::int32_t >( order[ place ] ) == button )
				at = place;
		}

		// the next one the row has. from before the first (-1), forward starts at the first.
		std::int32_t place = at + step;

		if( at < 0 && step < 0 )
			place = count - 1;

		for( ; place >= 0 && place < count; place += step ) {
			if( offers_button( row, order[ place ] ) )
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
}
