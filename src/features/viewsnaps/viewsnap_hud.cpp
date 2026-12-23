#include "viewsnap_hud.h"

#include "display_format.h"
#include "text.h"

namespace p2sr::viewsnaps {
	ViewsnapHud::~ViewsnapHud( ) {
		remove( );
	}

	bool ViewsnapHud::install( Ui& ui, hud::HudRegistry& registry ) {
		remove( );
		m_ui = &ui;

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const struct {
			const char* m_name;
			char*       m_text;
			std::size_t m_size;
		} texts[]{
		    { "title", m_title, sizeof( m_title ) }, { "count", m_count, sizeof( m_count ) },
		    { "label", m_label, sizeof( m_label ) }, { "move", m_move, sizeof( m_move ) },
		    { "aim", m_aim, sizeof( m_aim ) },       { "lock", m_lock, sizeof( m_lock ) },
		    { "note", m_note, sizeof( m_note ) },
		};

		const struct {
			const char* m_name;
			bool*       m_value;
		} toggles[]{ { "has_count", &m_has_count },
		             { "has_move", &m_has_move },
		             { "has_aim", &m_has_aim },
		             { "has_lock", &m_has_lock },
		             { "has_note", &m_has_note } };
		bool bound = true;

		for( const auto& text : texts )
			bound = bound && ui.bind_text( m_model, text.m_name, text.m_text, text.m_size );

		for( const auto& toggle : toggles )
			bound = bound && ui.bind_toggle( m_model, toggle.m_name, toggle.m_value );

		// the bottom left corner, in from the edges as the status chips are from theirs; a player who moved it keeps
		// their place.
		const hud::hud_element_t element{ element_id,     document, "Viewsnap hint",           hud::margin_x,
		                                  -hud::margin_y, true,     hud::anchor_t::bottom_left };
		if( !bound || !registry.add( element ) ) {
			remove( );
			return false;
		}

		m_registry = &registry;
		m_registry->hold( element_id, true );

		return true;
	}

	void ViewsnapHud::remove( ) {
		if( m_registry )
			m_registry->remove_element( element_id );

		if( m_ui && m_model != invalid_model )
			m_ui->destroy_model( m_model );

		m_registry = nullptr;
		m_model    = invalid_model;
		m_ui       = nullptr;
	}

	void ViewsnapHud::show( const hint_view_t& view ) {
		if( !m_ui || !m_registry )
			return;

		// the texts stay while the card, or a row, fades out.
		if( view.m_shown ) {
			const auto row = [ & ]( const std::string& from, char* text, std::size_t size, bool& has ) {
				has = !from.empty( );
				if( has )
					copy_text( text, size, from );
			};

			copy_text( m_title, view.m_title.c_str( ) );
			m_has_count = view.m_step > 0 && view.m_steps > 0;
			if( m_has_count )
				display::format_count( view.m_step, view.m_steps, m_count, sizeof( m_count ) );

			copy_text( m_label, view.m_label.c_str( ) );
			row( view.m_move, m_move, sizeof( m_move ), m_has_move );
			row( view.m_aim, m_aim, sizeof( m_aim ), m_has_aim );
			row( view.m_lock, m_lock, sizeof( m_lock ), m_has_lock );
			row( view.m_note, m_note, sizeof( m_note ), m_has_note );
			m_ui->dirty_all( m_model );
		}

		m_registry->hold( element_id, !view.m_shown );
	}
}
