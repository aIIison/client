#include "partner_sync_hud.h"

#include "display_format.h"
#include "text.h"

namespace p2sr::hud {
	PartnerSyncHud::~PartnerSyncHud( ) {
		remove( );
	}

	bool PartnerSyncHud::install( Ui& ui, Events& events, HudRegistry& registry ) {
		remove( );
		m_ui    = &ui;
		m_model = ui.create_model( model_name );
		if( m_model == invalid_model )
			return false;

		const struct {
			const char* m_name;
			char*       m_text;
			std::size_t m_size;
		} texts[]{
		    { "waiting", m_waiting, sizeof( m_waiting ) },
		    { "waited_for", m_waited_for, sizeof( m_waited_for ) },
		    { "waited", m_waited, sizeof( m_waited ) },
		    { "missed_for", m_missed_for, sizeof( m_missed_for ) },
		};
		const struct {
			const char* m_name;
			bool*       m_value;
		} toggles[]{
		    { "orange", &m_orange },
		    { "has_waiting", &m_has_waiting },
		    { "stands", &m_stands },
		    { "has_waited", &m_has_waited },
		    { "has_missed", &m_has_missed },
		    { "has_caught_up", &m_has_caught_up },
		};
		bool bound = true;
		for( const auto& text : texts )
			bound = bound && ui.bind_text( m_model, text.m_name, text.m_text, text.m_size );
		for( const auto& toggle : toggles )
			bound = bound && ui.bind_toggle( m_model, toggle.m_name, toggle.m_value );

		// the top of the screen, under where the performance overlay sits; practice only, where the partner plays.
		const hud_element_t element{ element_id, document, "Recorded partner", 0.0f, 0.12f, true, anchor_t::top, 0, nullptr, 0, nullptr, nullptr, { }, true };
		if( !bound || !registry.add( element ) ) {
			remove( );
			return false;
		}
		m_registry = &registry;
		m_registry->hold( element_id, true );

		if( !events.add_listener< frame_event_t >(
		        []( void* context, const frame_event_t& event ) {
			        static_cast< PartnerSyncHud* >( context )->tick( event.m_frame_time );
		        },
		        this ) ) {
			remove( );
			return false;
		}
		m_events = &events;
		return true;
	}

	void PartnerSyncHud::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );
		if( m_registry )
			m_registry->remove_element( element_id );
		if( m_ui && m_model != invalid_model )
			m_ui->destroy_model( m_model );
		m_events      = nullptr;
		m_registry    = nullptr;
		m_model       = invalid_model;
		m_ui          = nullptr;
		m_has_waiting = m_has_waited = m_has_missed = m_has_caught_up = false;
	}

	void PartnerSyncHud::show( const partner_sync::event_t& event ) {
		using partner_sync::kind_t;
		partner_sync::record( m_log, event );
		if( !m_ui || !m_registry )
			return;

		switch( event.m_kind ) {
		case kind_t::level:
			m_orange      = event.m_orange;
			m_has_waiting = m_has_waited = m_has_missed = m_has_caught_up = false;
			break;
		case kind_t::rewind:
			m_has_waiting = m_has_waited = m_has_missed = m_has_caught_up = false;
			break;
		case kind_t::waiting:
			m_has_waiting = event.m_index >= 0;
			m_stands      = event.m_stand || event.m_fell;
			if( m_has_waiting )
				copy_text( m_waiting, event.m_fell    ? partner_sync::fell_for( event.m_wait )
				                      : event.m_stand ? partner_sync::stands_for( event.m_wait )
				                                      : partner_sync::waits_for( event.m_wait ) );
			break;
		case kind_t::waited:
			m_has_waiting = false;
			if( event.m_ticks < partner_sync::min_wait_ticks )
				break;
			copy_text( m_waited_for, partner_sync::waited_for( event.m_wait ) );
			display::format_time( event.m_ticks, m_waited, sizeof( m_waited ) );
			m_has_waited   = true;
			m_waited_until = m_clock + show_seconds;
			break;
		case kind_t::missed:
			copy_text( m_missed_for, partner_sync::waits_for( event.m_wait ) );
			m_has_missed   = true;
			m_missed_until = m_clock + show_seconds;
			break;
		case kind_t::caught_up:
			m_has_waiting     = false;
			m_has_caught_up   = true;
			m_caught_up_until = m_clock + show_seconds;
			break;
		}
		m_ui->dirty_all( m_model );
		held( );
	}

	void PartnerSyncHud::tick( double seconds ) {
		if( !m_has_waited && !m_has_missed && !m_has_caught_up )
			return;
		m_clock += seconds;
		const bool waited = m_has_waited && m_clock < m_waited_until, missed = m_has_missed && m_clock < m_missed_until,
		           caught_up = m_has_caught_up && m_clock < m_caught_up_until;
		if( waited == m_has_waited && missed == m_has_missed && caught_up == m_has_caught_up )
			return;
		m_has_waited    = waited;
		m_has_missed    = missed;
		m_has_caught_up = caught_up;
		if( m_ui )
			m_ui->dirty_all( m_model );
		held( );
	}

	// the card fades out once no row shows; the texts stay as it goes.
	void PartnerSyncHud::held( ) {
		if( m_registry )
			m_registry->hold( element_id, !m_has_waiting && !m_has_waited && !m_has_missed && !m_has_caught_up );
	}
}
