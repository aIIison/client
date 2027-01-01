#include "viewsnap_hud.h"

#include "display_format.h"
#include "text.h"

namespace p2sr::viewsnaps {
	namespace {
		// a row shows while it has a text; without one the old text stays while the row fades out.
		template < std::size_t size >
		void show_row( const std::string& from, char ( &text )[ size ], bool& shown ) {
			shown = !from.empty( );

			if( shown )
				copy_text( text, from );
		}

		// what the HUD editor shows while no snap is armed.
		hint_view_t sample_hint( ) {
			hint_view_t view;
			view.m_shown = true;
			view.m_title = "Snap";
			view.m_step  = 1;
			view.m_steps = 2;
			view.m_label = "Move";
			view.m_move  = "1 up 1 right";
			view.m_lock  = "Yaw locked";

			return view;
		}
	}

	ViewsnapHud::ViewsnapHud( ) : HudElement{ "viewsnap", "Viewsnap hint" } {
		// at the left, right above the layout editor's bar.
		place( hud::anchor_t::bottom_left, hud::margin_x, -0.113f );

		value( "title", m_title );
		value( "count", m_count );
		value( "label", m_label );
		value( "move", m_move );
		value( "key", m_key );
		value( "aim", m_aim );
		value( "lock", m_lock );
		value( "note", m_note );

		value( "has_count", m_has_count );
		value( "has_move", m_has_move );
		value( "has_key", m_has_key );
		value( "has_aim", m_has_aim );
		value( "has_lock", m_has_lock );
		value( "has_note", m_has_note );
	}

	void ViewsnapHud::show( const hint_view_t& view ) {
		m_has_hint = view.m_shown;

		if( m_has_hint )
			write( view );
	}

	void ViewsnapHud::update( const hud::hud_frame_t& frame ) {
		if( frame.m_editing && fresh( ) && !m_has_hint )
			write( sample_hint( ) );
	}

	void ViewsnapHud::write( const hint_view_t& view ) {
		// the title, and "2 of 3" while a snap is armed.
		copy_text( m_title, view.m_title );
		m_has_count = view.m_step > 0 && view.m_steps > 0;

		if( m_has_count )
			display::format_part( view.m_step, view.m_steps, m_count, sizeof( m_count ) );

		// a row for each instruction. the first one's label stays with its old text too.
		show_row( view.m_move, m_move, m_has_move );
		if( m_has_move )
			copy_text( m_label, view.m_label );

		show_row( view.m_key, m_key, m_has_key );
		show_row( view.m_aim, m_aim, m_has_aim );

		// "Yaw locked": the row is called Lock already.
		show_row( view.m_lock.substr( 0, view.m_lock.find( ' ' ) ), m_lock, m_has_lock );
		show_row( view.m_note, m_note, m_has_note );
	}
}
