#include "viewsnap_hud.h"

#include "text.h"

namespace p2sr::viewsnaps {
	ViewsnapHud::~ViewsnapHud( ) {
		remove( );
	}

	bool ViewsnapHud::install( Ui& ui, hud::HudRegistry& registry ) {
		remove( );
		m_ui    = &ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		copy_text( m_route, "Viewsnap" );
		copy_text( m_hint, "1 up 1 right" );
		const bool bound = ui.bind_text( m_model, "route", m_route, sizeof( m_route ) ) && ui.bind_text( m_model, "step", m_step, sizeof( m_step ) ) &&
		                   ui.bind_text( m_model, "hint", m_hint, sizeof( m_hint ) );
		// under the crosshair, where the eye is while lining up the snap.
		const hud::hud_element_t element{ element_id, document, "Viewsnap hint", 0.0f, 0.12f, true, hud::anchor_t::center };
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

		// the texts stay while it fades out.
		if( view.m_shown ) {
			copy_text( m_route, view.m_route.c_str( ) );
			copy_text( m_step, view.m_step.c_str( ) );
			copy_text( m_hint, view.m_hint.c_str( ) );
			m_ui->dirty_all( m_model );
		}
		m_registry->hold( element_id, !view.m_shown );
	}
}
