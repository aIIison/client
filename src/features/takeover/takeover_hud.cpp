#include "takeover_hud.h"

#include "display_format.h"
#include "text.h"

#include <cstdio>

namespace p2sr::takeover {
	namespace {
		constexpr const char* cover_document{ "screens/hud/takeover_cover.rml" };
	}

	TakeoverHud::TakeoverHud( ) : HudElement{ "takeover", "Takeover" } {
		// below the crosshair.
		place( hud::anchor_t::center, 0.0f, 0.2f );
		practice_only( );

		value( "name", m_name );
		value( "time", m_time );
		value( "has_time", m_has_time );
		value( "history", m_history );
	}

	// the cover is no element to place in the layouts: it fills the screen.
	bool TakeoverHud::join( Ui& ui, hud::Hud& hud ) {
		if( !HudElement::join( ui, hud ) )
			return false;

		m_cover_added = ui.add_hud_element( cover_id, cover_document );

		if( m_cover_added )
			ui.set_hud_element_visible( cover_id, false );

		return m_cover_added;
	}

	void TakeoverHud::remove( ) {
		if( m_cover_added )
			ui( ).remove_hud_element( cover_id );

		m_cover_added = false;
		m_covered     = false;
		m_line        = false;

		HudElement::remove( );
	}

	void TakeoverHud::show( const takeover_view_t& view ) {
		if( !m_cover_added )
			return;

		show_line( view );
		m_line = view.m_line;

		if( view.m_covered != m_covered ) {
			m_covered = view.m_covered;
			ui( ).set_hud_element_visible( cover_id, m_covered );
		}
	}

	// what the editor shows while no run plays.
	void TakeoverHud::update( const hud::hud_frame_t& frame ) {
		if( !frame.m_editing || !fresh( ) || m_line )
			return;

		takeover_view_t example{ };
		example.m_line  = true;
		example.m_name  = "Blue portal 2";
		example.m_ticks = 120;
		show_line( example );
	}

	void TakeoverHud::show_line( const takeover_view_t& view ) {
		if( view.m_name )
			copy_text( m_name, view.m_name );

		if( !view.m_line )
			return;

		// the time left, while it shows.
		if( view.m_ticks != m_ticks || !m_line ) {
			m_ticks    = view.m_ticks;
			m_has_time = m_ticks != no_time;

			if( m_has_time )
				display::format_time( m_ticks, m_time, sizeof( m_time ) );
		}

		show_tries( view );
	}

	void TakeoverHud::show_tries( const takeover_view_t& view ) {
		if( view.m_tries == m_tries && view.m_best_gap == m_best_gap )
			return;

		m_tries    = view.m_tries;
		m_best_gap = view.m_best_gap;

		// the try to come, and the best of those that finished.
		char best[ 16 ];
		bool behind{ };

		if( m_tries == 0 )
			copy_text( m_history, "" );
		else if( m_best_gap == no_time )
			std::snprintf( m_history, sizeof( m_history ), "Try %d", m_tries + 1 );
		else {
			display::format_gap( m_best_gap, 0, best, sizeof( best ), behind );
			std::snprintf( m_history, sizeof( m_history ), "Try %d, best %s", m_tries + 1, best );
		}
	}
}
