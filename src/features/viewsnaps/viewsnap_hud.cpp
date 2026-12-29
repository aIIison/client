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

		// at the left, right above the layout editor's bar; a player who moved it keeps their place.
		hud::hud_element_t element{ element_id, document, "Viewsnap hint", hud::margin_x,
		                            -0.113f, true, hud::anchor_t::bottom_left };
		element.m_show_sample    = member_callback< &ViewsnapHud::show_sample >;
		element.m_sample_context = this;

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
		m_live     = false;
		m_sample   = false;
	}

	void ViewsnapHud::show( const hint_view_t& view ) {
		if( !m_ui || !m_registry )
			return;

		m_live = view.m_shown;

		if( m_live )
			write( view );
		else if( m_sample )
			write( sample_hint( ) );

		// with nothing to show the card fades out with the texts it has.
		m_registry->hold( element_id, !m_live && !m_sample );
	}

	void ViewsnapHud::show_sample( bool on ) {
		m_sample = on;

		if( m_live )
			return;

		if( m_sample )
			write( sample_hint( ) );

		m_registry->hold( element_id, !m_sample );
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

		show_row( view.m_aim, m_aim, m_has_aim );

		// "Yaw locked": the row is called Lock already.
		show_row( view.m_lock.substr( 0, view.m_lock.find( ' ' ) ), m_lock, m_has_lock );
		show_row( view.m_note, m_note, m_has_note );

		m_ui->dirty_all( m_model );
	}
}
