#include "viewsnap_hud.h"

#include "text.h"

#include <cstdio>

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
		const bool bound = ui.bind_text( m_model, "route", m_route, sizeof( m_route ) ) && ui.bind_text( m_model, "hint", m_hint, sizeof( m_hint ) ) &&
		                   ui.bind_text( m_model, "note", m_note, sizeof( m_note ) ) && ui.bind_text( m_model, "landed", m_landed, sizeof( m_landed ) ) &&
		                   ui.bind_text( m_model, "axis_x", m_axis_x, sizeof( m_axis_x ) ) && ui.bind_text( m_model, "axis_y", m_axis_y, sizeof( m_axis_y ) ) &&
		                   ui.bind_toggle( m_model, "has_note", &m_has_note ) && ui.bind_toggle( m_model, "has_landed", &m_has_landed ) &&
		                   ui.bind_toggle( m_model, "bar_x", &m_bar_x ) && ui.bind_toggle( m_model, "bar_y", &m_bar_y ) && ui.bind_decimal( m_model, "fill_x", &m_fill_x ) &&
		                   ui.bind_decimal( m_model, "fill_y", &m_fill_y );
		// the bottom left, above the Inputs element's place; a player who moved it keeps their place.
		const hud::hud_element_t element{ element_id, document, "Viewsnap hint", 0.025f, -0.24f, true, hud::anchor_t::bottom_left };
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

		// the texts stay while it, or their line, fades out.
		if( view.m_shown ) {
			copy_text( m_route, view.m_route.c_str( ) );
			if( view.m_step.empty( ) )
				copy_text( m_hint, view.m_hint.c_str( ) );
			else
				std::snprintf( m_hint, sizeof( m_hint ), "%s \xC2\xB7 %s", view.m_step.c_str( ), view.m_hint.c_str( ) );
			m_has_note   = !view.m_note.empty( );
			m_has_landed = !view.m_landed.empty( );
			m_bar_x      = !view.m_axis_x.empty( );
			m_bar_y      = !view.m_axis_y.empty( );
			if( m_has_note )
				copy_text( m_note, view.m_note.c_str( ) );
			if( m_has_landed )
				copy_text( m_landed, view.m_landed.c_str( ) );
			if( m_bar_x )
				copy_text( m_axis_x, view.m_axis_x.c_str( ) );
			if( m_bar_y )
				copy_text( m_axis_y, view.m_axis_y.c_str( ) );
			m_ui->dirty_all( m_model );
		}
		m_registry->hold( element_id, !view.m_shown );
	}

	void ViewsnapHud::meter( const snap_meter_t& meter ) {
		if( !m_ui || m_model == invalid_model )
			return;

		m_fill_x = meter.m_x * 100.0f;
		m_fill_y = meter.m_y * 100.0f;
		m_ui->dirty( m_model, "fill_x" );
		m_ui->dirty( m_model, "fill_y" );
	}
}
