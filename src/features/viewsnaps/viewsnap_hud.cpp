#include "viewsnap_hud.h"

#include "display_format.h"
#include "text.h"
#include "ui_bind.h"

namespace p2sr::viewsnaps {
	namespace {
		// a row shows while it has a text; without one the old text stays while the row fades out.
		template < std::size_t size >
		void show_row( const std::string& from, char ( &text )[ size ], bool& shown ) {
			shown = !from.empty( );

			if( shown )
				copy_text( text, from );
		}
	}

	ViewsnapHud::~ViewsnapHud( ) {
		remove( );
	}

	bool ViewsnapHud::install( Ui& ui, hud::HudRegistry& registry ) {
		remove( );
		m_ui = &ui;

		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		// the card's texts, and whether each row shows.
		model_binder_t bind{ ui, m_model };
		bind.value( "title", m_title );
		bind.value( "count", m_count );
		bind.value( "label", m_label );
		bind.value( "move", m_move );
		bind.value( "aim", m_aim );
		bind.value( "lock", m_lock );
		bind.value( "note", m_note );

		bind.value( "has_count", m_has_count );
		bind.value( "has_move", m_has_move );
		bind.value( "has_aim", m_has_aim );
		bind.value( "has_lock", m_has_lock );
		bind.value( "has_note", m_has_note );

		// the bottom left corner, as far in as the status chips; a player who moved it keeps their place.
		const hud::hud_element_t element{ element_id,     document, "Viewsnap hint",           hud::margin_x,
		                                  -hud::margin_y, true,     hud::anchor_t::bottom_left };
		if( !bind.m_bound || !registry.add( element ) ) {
			remove( );
			return false;
		}

		// it stays hidden until there is a hint.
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

		// nothing to show: the card fades out with the texts it has.
		if( !view.m_shown ) {
			m_registry->hold( element_id, true );
			return;
		}

		// the title, and "2 / 3" while a snap is armed.
		copy_text( m_title, view.m_title );
		m_has_count = view.m_step > 0 && view.m_steps > 0;

		if( m_has_count )
			display::format_count( view.m_step, view.m_steps, m_count, sizeof( m_count ) );

		// a row for each instruction.
		copy_text( m_label, view.m_label );
		show_row( view.m_move, m_move, m_has_move );
		show_row( view.m_aim, m_aim, m_has_aim );
		show_row( view.m_lock, m_lock, m_has_lock );
		show_row( view.m_note, m_note, m_has_note );

		m_ui->dirty_all( m_model );
		m_registry->hold( element_id, false );
	}
}
