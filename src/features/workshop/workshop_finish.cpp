#include "workshop_finish.h"

#include "callback.h"
#include "challenge_mode/cm_bind.h"
#include "demos/demo_rows.h"
#include "menus/screen_shared.h"
#include "screen_input.h"
#include "text.h"
#include "ui_bind.h"

// the panel at a workshop map's end: what it says, and what its buttons and keys do.
namespace p2sr::workshop {
	void build_finish( const result_t& result, finish_view_t& view ) {
		view             = { };
		view.m_can_go_on = result.m_can_go_on;
		copy_text( view.m_name, demos::map_display_name( result.m_map ) );

		// why doesn't it count? the save comes after what a player can turn off.
		const char* why = cm::not_counted_reason( false, result.m_not_legal );
		const char* fix = cm::not_counted_fix( false, result.m_not_legal );

		if( !why && result.m_from_save ) {
			why = "the map was loaded from a save";
			fix = "Restart to time the whole map";
		}

		cm::build_result( result.m_ticks, result.m_previous_pb, result.m_saved, why, fix, view );
	}

	FinishScreen::~FinishScreen( ) {
		remove( );
	}

	bool FinishScreen::install( Ui* ui, Events* events, const finish_actions_t& actions ) {
		if( !ui )
			return false;

		remove( );
		m_ui      = ui;
		m_events  = events;
		m_actions = actions;

		// the screen and its data model.
		m_model = ui->create_model( model_name );
		if( m_model == invalid_model )
			return false;

		m_installed = bind_model( ) && ui->add_screen( screen_id, document );
		return m_installed;
	}

	bool FinishScreen::bind_model( ) {
		model_binder_t bind{ *m_ui, m_model, this };
		cm::bind_result( bind, m_view );
		bind.value( "name", m_view.m_name );
		bind.value( "can_go_on", m_view.m_can_go_on );
		bind.value( "has_next", m_view.m_has_next );
		bind.value( "next_note", m_view.m_next_note );

		bind.event< &FinishScreen::key >( "key" );
		bind.event< &FinishScreen::restart >( "restart" );
		bind.event< &FinishScreen::next >( "next" );
		bind.event< &FinishScreen::back >( "back" );
		bind.event< &FinishScreen::close >( "close" );

		return bind.m_bound;
	}

	void FinishScreen::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );

		if( m_ui && m_model != invalid_model ) {
			m_ui->close( screen_id );
			m_ui->destroy_model( m_model );
		}

		m_ui        = nullptr;
		m_events    = nullptr;
		m_actions   = { };
		m_model     = invalid_model;
		m_installed = false;
		m_open      = false;
		m_pause     = { };
	}

	bool FinishScreen::open( const result_t& result ) {
		if( !m_installed )
			return false;

		// what it says, and whether there is a map to go on to.
		build_finish( result, m_view );
		copy_text( m_view.m_name, m_actions.m_names.shown( result.m_map ) );
		read_next( );
		m_ui->dirty_all( m_model );

		if( m_open )
			return true;

		// the map ending or loading closes it, so it watches frames only while open.
		m_open = show_screen( *m_ui, m_events, screen_id, member_callback< &FinishScreen::on_frame >, this );
		if( !m_open )
			return false;

		// what the map does after its end, such as leaving, waits behind it.
		m_pause.hold( m_actions );
		return true;
	}

	void FinishScreen::read_next( ) {
		next_map_t next{ };

		if( m_actions.m_read_next )
			m_actions.m_read_next( m_actions.m_context, next );

		m_view.m_has_next = next.m_here;
		copy_text( m_view.m_next_note, next.m_note );
	}

	void FinishScreen::next_changed( ) {
		if( !m_open )
			return;

		read_next( );
		m_ui->dirty_all( m_model );
	}

	void FinishScreen::close( ) {
		if( m_view.m_can_go_on )
			hide( );
	}

	void FinishScreen::hide( ) {
		hide_screen( m_open ? m_ui : nullptr, m_events, screen_id, member_callback< &FinishScreen::on_frame >, this );
		m_open = false;

		m_pause.let_go( );
	}

	void FinishScreen::notice( const char* text ) {
		if( m_ui )
			m_ui->toast( text, toast_t::info );
	}

	// -- what it does --

	void FinishScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::r:
		case ui_key::enter:
		case ui_key::numpad_enter:
			restart( );
			break;
		case ui_key::n:
			next( );
			break;
		case ui_key::b:
			back( );
			break;
		case ui_key::escape:
			close( );
			break;
		default:
			break;
		}
	}

	void FinishScreen::restart( ) {
		// over a black picture it stays with its pause until the map goes: the pre-run check may hold the restart, and be
		// cancelled.
		if( m_view.m_can_go_on )
			hide( );

		if( !m_actions.m_restart || !m_actions.m_restart( m_actions.m_context ) )
			notice( "The map couldn't restart" );
	}

	void FinishScreen::next( ) {
		if( !m_view.m_has_next ) {
			notice( m_view.m_next_note[ 0 ] ? m_view.m_next_note : "There is no next map" );
			return;
		}

		// it stays with its pause until the map goes: the pre-run check may hold the start, and be cancelled.
		if( !m_actions.m_next || !m_actions.m_next( m_actions.m_context ) )
			notice( "The next map couldn't start" );
	}

	void FinishScreen::back( ) {
		// it stays: behind it there may be nothing but a black picture.
		if( !m_actions.m_leave || !m_actions.m_leave( m_actions.m_context ) ) {
			notice( "Couldn't leave the map" );
			return;
		}

		// the pause ends with the map, and the game's UI it raised is the menu's own.
		m_pause.forget( );
		hide( );
	}

	// only while open.
	void FinishScreen::on_frame( const frame_event_t& event ) {
		// the map ended or loads, and its pause with it.
		if( !map_started( event ) ) {
			m_pause.forget( );
			hide( );

			return;
		}

		// the game runs again without it: there is nothing to say any more, except over a black picture.
		if( m_pause.ended( ) )
			close( );
	}
}
