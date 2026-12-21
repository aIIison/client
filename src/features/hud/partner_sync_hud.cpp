#include "partner_sync_hud.h"

#include "display_format.h"
#include "text.h"

#include <cstdio>
#include <cstring>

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
		    { "meeting", m_meeting, sizeof( m_meeting ) },
		    { "delta", m_delta, sizeof( m_delta ) },
		    { "countdown", m_countdown, sizeof( m_countdown ) },
		    { "waiting", m_waiting, sizeof( m_waiting ) },
		    { "waited_for", m_waited_for, sizeof( m_waited_for ) },
		    { "waited", m_waited, sizeof( m_waited ) },
		    { "missed_for", m_missed_for, sizeof( m_missed_for ) },
		};
		const struct {
			const char* m_name;
			bool*       m_value;
		} toggles[]{
		    { "ahead", &m_ahead },
		    { "behind", &m_behind },
		    { "orange", &m_orange },
		    { "has_meeting", &m_has_meeting },
		    { "has_countdown", &m_has_countdown },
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
		m_has_meeting = m_has_countdown = m_has_waiting = m_has_waited = m_has_missed = m_has_caught_up = false;
	}

	void PartnerSyncHud::show( const partner_sync::event_t& event ) {
		using partner_sync::kind_t;
		partner_sync::record( m_log, event );
		if( !m_ui || !m_registry )
			return;

		switch( event.m_kind ) {
		case kind_t::level:
			m_orange      = event.m_orange;
			m_has_meeting = m_has_countdown = m_has_waiting = m_has_waited = m_has_missed = m_has_caught_up = false;
			break;
		case kind_t::rewind:
			m_has_meeting = m_has_countdown = m_has_waiting = m_has_waited = m_has_missed = m_has_caught_up = false;
			break;
		case kind_t::meeting: {
			// without the recording runner's time there is nothing to compare.
			std::int64_t gap{ };
			if( event.m_reference == no_time )
				return;
			copy_text( m_meeting, event.m_name ? event.m_name : "" );
			display::format_gap( event.m_ticks, event.m_reference, m_delta, sizeof( m_delta ), m_behind );
			m_ahead         = timer::delta_centiseconds( event.m_ticks, event.m_reference, gap ) && gap < 0;
			m_has_meeting   = true;
			m_meeting_until = m_clock + show_seconds;
			break;
		}
		case kind_t::arriving: {
			const bool counting = event.m_index >= 0 && event.m_ticks >= 0;
			if( counting ) {
				char time[ sizeof( m_countdown ) ];
				display::format_time( event.m_ticks, time, sizeof( time ) );
				if( m_has_countdown && std::strcmp( time, m_countdown ) == 0 )
					return;
				copy_text( m_countdown, time );
				if( m_has_countdown ) {
					m_ui->dirty( m_model, "countdown" );
					return;
				}
			} else if( !m_has_countdown ) {
				return;
			}
			m_has_countdown = counting;
			break;
		}
		case kind_t::waiting:
			m_has_waiting = event.m_index >= 0;
			m_stands      = event.m_stand;
			if( m_has_waiting )
				copy_text( m_waiting, m_stands ? partner_sync::stands_for( event.m_wait ) : partner_sync::waits_for( event.m_wait ) );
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
			m_has_waiting = m_has_countdown = false;
			m_has_caught_up                 = true;
			m_caught_up_until               = m_clock + show_seconds;
			break;
		}
		m_ui->dirty_all( m_model );
		held( );
	}

	void PartnerSyncHud::tick( double seconds ) {
		if( !m_has_meeting && !m_has_waited && !m_has_missed && !m_has_caught_up )
			return;
		m_clock += seconds;
		const bool meeting = m_has_meeting && m_clock < m_meeting_until, waited = m_has_waited && m_clock < m_waited_until,
		           missed = m_has_missed && m_clock < m_missed_until, caught_up = m_has_caught_up && m_clock < m_caught_up_until;
		if( meeting == m_has_meeting && waited == m_has_waited && missed == m_has_missed && caught_up == m_has_caught_up )
			return;
		m_has_meeting   = meeting;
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
			m_registry->hold( element_id, !m_has_meeting && !m_has_countdown && !m_has_waiting && !m_has_waited && !m_has_missed && !m_has_caught_up );
	}
}
