#include "workshop_finish.h"

#include "callback.h"
#include "challenge_mode/cm_bind.h"
#include "demos/demo_rows.h"
#include "menus/screen_shared.h"
#include "screen_input.h"
#include "text.h"
#include "ui_bind.h"
#include "workshop_screen.h"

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

	FinishScreen::FinishScreen( ) : Screen{ screen_id } {
		needs< WorkshopScreen >( );
	}

	FinishScreen::~FinishScreen( ) {
		remove( );
	}

	bool FinishScreen::install( const finish_actions_t& actions ) {
		remove( );
		m_actions = actions;

		Screen::install( );
		return installed( );
	}

	void FinishScreen::bind_values( model_binder_t& bind ) {
		cm::bind_result( bind, m_view );
		bind.value( "name", m_view.m_name );
		bind.value( "can_go_on", m_view.m_can_go_on );
		bind.value( "has_next", m_view.m_has_next );
		bind.value( "next_note", m_view.m_next_note );

		bind.event< &FinishScreen::key >( "key" );
		bind.event< &FinishScreen::restart >( "restart" );
		bind.event< &FinishScreen::next >( "next" );
		bind.event< &FinishScreen::back >( "back" );
		bind.event< &FinishScreen::keep_playing >( "close" );
	}

	void FinishScreen::remove( ) {
		Screen::remove( );

		m_actions = { };
		m_pause   = { };
	}

	bool FinishScreen::open( const result_t& result ) {
		if( !installed( ) )
			return false;

		// what it says, and whether there is a map to go on to.
		build_finish( result, m_view );
		copy_text( m_view.m_name, m_actions.m_names.shown( result.m_map ) );
		read_next( );
		publish( );

		return Screen::open( );
	}

	// what the map does after its end, such as leaving, waits behind it.
	void FinishScreen::prepare( bool ) {
		m_pause.hold( m_actions );
	}

	void FinishScreen::read_next( ) {
		next_map_t next{ };

		if( m_actions.m_read_next )
			m_actions.m_read_next( m_actions.m_context, next );

		m_view.m_has_next = next.m_here;
		copy_text( m_view.m_next_note, next.m_note );
	}

	void FinishScreen::next_changed( ) {
		if( !showing( ) )
			return;

		read_next( );
		publish( );
	}

	void FinishScreen::keep_playing( ) {
		if( m_view.m_can_go_on )
			close( );
	}

	void FinishScreen::closing( ) {
		m_pause.let_go( );
	}

	void FinishScreen::notice( const char* text ) {
		ui( ).toast( text, toast_t::info );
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
			keep_playing( );
			break;
		default:
			break;
		}
	}

	void FinishScreen::restart( ) {
		// over a black picture it stays with its pause until the map goes: the pre-run check may hold the restart, and be
		// cancelled.
		if( m_view.m_can_go_on )
			close( );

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
		close( );
	}

	void FinishScreen::frame( const frame_event_t& event ) {
		// the map ended or loads, and its pause with it.
		if( !map_started( event ) ) {
			m_pause.forget( );
			close( );

			return;
		}

		// the game runs again without it: there is nothing to say any more, except over a black picture.
		if( m_pause.ended( ) )
			keep_playing( );
	}
}
