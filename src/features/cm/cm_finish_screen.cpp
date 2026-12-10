#include "cm_finish_screen.h"

#include "screen_input.h"
#include "screen_shared.h"
#include "text.h"

#include <cstddef>
#include <cstdio>

namespace p2sr::cm {
	namespace {
		constexpr std::int32_t action_count = static_cast< std::int32_t >( finish_action_t::count );
	}

	CmFinishScreen::~CmFinishScreen( ) {
		remove( );
	}

	bool CmFinishScreen::install( const sources_t& sources ) {
		if( !sources.m_ui )
			return false;

		remove( );
		m_sources = sources;
		Ui& ui    = *m_sources.m_ui;
		m_model   = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		finish_view_t& view  = m_view;
		bool           bound = ui.bind_integer( m_model, "focus", &m_focus ) && ui.bind_toggle( m_model, "can_next", &m_can_next ) &&
		             ui.bind_toggle( m_model, "can_watch", &m_can_watch ) &&
		             ui.bind_toggle( m_model, "has_eyebrow", &m_has_eyebrow ) && ui.bind_toggle( m_model, "has_fix", &m_has_fix ) &&
		             ui.bind_toggle( m_model, "has_submit", &m_has_submit );
		const auto text = [ & ]( const char* name, char* buffer, std::size_t size ) {
			bound = bound && ui.bind_text( m_model, name, buffer, size );
		};
		const auto toggle = [ & ]( const char* name, bool* value ) {
			bound = bound && ui.bind_toggle( m_model, name, value );
		};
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
		text( "submit", view.m_submit, sizeof( view.m_submit ) );
		text( "next_label", view.m_next_label, sizeof( view.m_next_label ) );
		text( "partner_wait", view.m_partner_wait, sizeof( view.m_partner_wait ) );
		toggle( "has_delta", &view.m_has_delta );
		toggle( "behind", &view.m_behind );
		toggle( "board_known", &view.m_board_known );
		toggle( "has_wr_gap", &view.m_has_wr_gap );
		toggle( "wr_behind", &view.m_wr_behind );
		toggle( "new_pb", &view.m_new_pb );
		toggle( "saved", &view.m_saved );
		toggle( "boards_problem", &view.m_boards_problem );
		toggle( "submit_problem", &view.m_submit_problem );
		toggle( "coop_guest", &view.m_coop_guest );
		toggle( "partner_waited", &view.m_partner_waited );
		const ui_field_t split_fields[]{
		    { "name", ui_value_t::text, offsetof( finish_split_t, m_name ), sizeof( finish_split_t::m_name ) },
		    { "time", ui_value_t::text, offsetof( finish_split_t, m_time ), sizeof( finish_split_t::m_time ) },
		    { "save", ui_value_t::text, offsetof( finish_split_t, m_save ), sizeof( finish_split_t::m_save ) },
		    { "gold", ui_value_t::toggle, offsetof( finish_split_t, m_gold ), 0 },
		};
		bound = bound && ui.bind_list( m_model, "splits", split_fields, sizeof( split_fields ) / sizeof( split_fields[ 0 ] ), view.m_splits, sizeof( finish_split_t ), &view.m_split_count );

		const auto event = [ & ]( const char* name, ui_event_fn_t callback ) {
			bound = bound && ui.bind_event( m_model, name, callback, this );
		};
		event( "focus", []( void* context, const char* const* arguments, std::size_t count ) {
			std::int32_t action{ };
			if( argument_number( arguments, count, action ) )
				static_cast< CmFinishScreen* >( context )->set_focus( action );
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
		case finish_action_t::back:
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

		// a finish means no demo this panel played is still on.
		m_watch_list = chamber_list_t::browser;
		// a coop guest's host picks the next chamber; either player
		// restarts, the guest as its Restart key does (#993).
		m_view        = view;
		m_has_eyebrow = view.m_eyebrow[ 0 ] != '\0';
		m_has_fix     = view.m_fix[ 0 ] != '\0';
		m_has_submit  = view.m_submit[ 0 ] != '\0';
		m_can_next    = view.m_next >= 0 && !view.m_coop_guest;
		m_can_watch   = can_watch;
		m_focus       = static_cast< std::int32_t >( finish_action_t::restart );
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

	void CmFinishScreen::set_submit( const char* text, bool problem ) {
		copy_text( m_view.m_submit, text ? text : "" );
		m_view.m_submit_problem = problem;
		m_has_submit            = m_view.m_submit[ 0 ] != '\0';
		publish( );
	}

	void CmFinishScreen::publish( ) {
		if( m_sources.m_ui && m_model != invalid_model )
			m_sources.m_ui->dirty_all( m_model );
	}

	void CmFinishScreen::notice( const char* text ) {
		if( m_sources.m_ui )
			m_sources.m_ui->toast( text, toast_t::info );
	}

	void CmFinishScreen::set_focus( std::int32_t focus ) {
		if( focus < 0 || focus >= action_count || !can( static_cast< finish_action_t >( focus ) ) || focus == m_focus )
			return;

		m_focus = focus;
		publish( );
	}

	// the buttons left to right; the ones that can't act are skipped.
	void CmFinishScreen::move_focus( std::int32_t step ) {
		for( std::int32_t focus = m_focus + step; focus >= 0 && focus < action_count; focus += step ) {
			if( can( static_cast< finish_action_t >( focus ) ) ) {
				set_focus( focus );
				return;
			}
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
		case ui_key::b:
			activate( finish_action_t::back );
			break;
		case ui_key::w:
			activate( finish_action_t::watch );
			break;
		case ui_key::left:
		case ui_key::up:
			move_focus( -1 );
			break;
		case ui_key::right:
		case ui_key::down:
		case ui_key::tab:
			move_focus( 1 );
			break;
		case ui_key::enter:
		case ui_key::numpad_enter:
			activate( static_cast< finish_action_t >( m_focus ) );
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
		case finish_action_t::back:
			leave( list_after_leave );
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

	// Next chamber, Back and Watch demo leave the map first; the chamber
	// starts, the chamber list opens or the demo plays once the game is at its menu.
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

	// after Next chamber or Back: a frame after the game reached its menu,
	// where the main menu opens on that first frame, the chamber starts or
	// the chamber list opens; opened before it, the list would end up under it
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
		} else if( actions.m_chamber_list ) {
			const std::int32_t index = screen->m_view.m_index;
			const char*        map   = index >= 0 && static_cast< std::size_t >( index ) < cm_map_count ? cm_maps[ index ].m_file : nullptr;
			actions.m_chamber_list( actions.m_context, screen->m_chamber_list, map );
		}
	}
}
