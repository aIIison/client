#include "takeover_hud.h"

#include "display_format.h"
#include "text.h"
#include "ui_bind.h"

#include <cstdio>
#include <cstring>

namespace p2sr::takeover {
	TakeoverHud::~TakeoverHud( ) {
		remove( );
	}

	bool TakeoverHud::install( Ui& ui, hud::HudRegistry& registry ) {
		remove( );
		m_ui = &ui;

		m_model = ui.create_model( element_id );
		if( m_model == invalid_model )
			return false;

		model_binder_t bind{ ui, m_model };
		bind.value( "name", m_name );
		bind.value( "time", m_time );
		bind.value( "has_time", m_has_time );
		bind.value( "history", m_history );

		// the line sits below the crosshair.
		hud::hud_element_t line{ };
		line.m_id            = element_id;
		line.m_document      = document;
		line.m_label         = "Takeover";
		line.m_y             = 0.2f;
		line.m_anchor        = hud::anchor_t::center;
		line.m_practice_only = true;

		line.m_show_sample    = member_callback< &TakeoverHud::show_sample >;
		line.m_sample_context = this;

		if( !bind.m_bound || !registry.add( line ) ) {
			remove( );
			return false;
		}

		m_registry = &registry;
		m_registry->hold( element_id, true );

		// the cover is no element to place in the layouts: it fills the screen.
		m_cover_added = ui.add_hud_element( cover_id, cover_document );

		if( !m_cover_added ) {
			remove( );
			return false;
		}

		ui.set_hud_element_visible( cover_id, false );
		return true;
	}

	void TakeoverHud::remove( ) {
		if( m_cover_added )
			m_ui->remove_hud_element( cover_id );

		if( m_registry )
			m_registry->remove_element( element_id );

		if( m_ui && m_model != invalid_model )
			m_ui->destroy_model( m_model );

		m_cover_added = false;
		m_registry    = nullptr;
		m_model       = invalid_model;
		m_ui          = nullptr;
		m_line        = false;
		m_sample      = false;
		m_covered     = false;
	}

	void TakeoverHud::show( const takeover_view_t& view ) {
		if( !m_registry )
			return;

		show_line( view );

		if( view.m_line != m_line ) {
			m_line = view.m_line;
			m_registry->hold( element_id, !m_line && !m_sample );
		}

		if( view.m_covered != m_covered ) {
			m_covered = view.m_covered;
			m_ui->set_hud_element_visible( cover_id, m_covered );
		}
	}

	void TakeoverHud::show_sample( bool on ) {
		m_sample = on;

		if( m_line )
			return;

		if( m_sample ) {
			takeover_view_t example{ };
			example.m_line  = true;
			example.m_name  = "Blue portal 2";
			example.m_ticks = 120;
			show_line( example );
		}

		m_registry->hold( element_id, !m_sample );
	}

	void TakeoverHud::show_line( const takeover_view_t& view ) {
		// the point's name.
		if( view.m_name && std::strcmp( m_name, view.m_name ) != 0 ) {
			copy_text( m_name, view.m_name );
			m_ui->dirty( m_model, "name" );
		}

		// the time left, while it shows.
		if( view.m_line && ( view.m_ticks != m_ticks || !m_line ) ) {
			m_ticks    = view.m_ticks;
			m_has_time = m_ticks != no_time;

			if( m_has_time )
				display::format_time( m_ticks, m_time, sizeof( m_time ) );

			m_ui->dirty( m_model, "time" );
			m_ui->dirty( m_model, "has_time" );
		}

		if( view.m_line )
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

		m_ui->dirty( m_model, "history" );
	}
}
