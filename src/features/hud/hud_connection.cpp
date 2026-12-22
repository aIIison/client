#include "hud_connection.h"

#include "text.h"

#include <cmath>
#include <utility>

namespace p2sr::hud {
	namespace {
		std::int32_t rounded( float value, float scale ) noexcept {
			return static_cast< std::int32_t >( std::lround( static_cast< double >( value ) * scale ) );
		}

		// the status as a link reads: a channel's, warning or not, or what
		// stands in for one.
		const char* status_text( coop_link_t link, bool warning ) noexcept {
			switch( link ) {
			case coop_link_t::online:
				return warning ? "Lagging" : "Good";
			case coop_link_t::local:
				return "Split screen";
			case coop_link_t::waiting:
				return "No partner";
			default:
				return "";
			}
		}
	}

	connection_reading_t read_connection( const coop_connection_t& connection ) noexcept {
		return { rounded( connection.m_latency, 1000.0f ), rounded( connection.m_loss, 100.0f ),
		         rounded( connection.m_choke, 100.0f ) };
	}

	void ConnectionMonitor::clear( ) noexcept {
		*this = ConnectionMonitor{ };
	}

	void ConnectionMonitor::set_status( const char* text ) noexcept {
		copy_text( m_view.m_status, text );
	}

	bool ConnectionMonitor::show( const coop_connection_t& connection, double now, bool force ) noexcept {
		m_next = now + connection_sample_seconds;

		// numbers only from a channel to the partner; the em dash without one.
		const bool                 online  = connection.m_link == coop_link_t::online;
		const connection_reading_t reading = read_connection( connection );
		const bool                 ping    = online && reading.m_ping >= ping_warning_ms;
		const bool                 loss    = online && reading.m_loss >= loss_warning_percent;
		const bool                 choke   = online && reading.m_choke >= choke_warning_percent;
		if( ping || loss || choke )
			m_warn_until = now + connection_warning_hold_seconds;
		const bool warning = online && now < m_warn_until;

		bool changed = false;
		for( const auto& [ value, number ] :
		     { std::pair{ &m_view.m_ping, reading.m_ping }, std::pair{ &m_view.m_loss, reading.m_loss },
		       std::pair{ &m_view.m_choke, reading.m_choke } } ) {
			if( read_axis( *value, static_cast< float >( number ), online, 0, force ) ) {
				changed = true;
				fit_axis( *value, now, force );  // its width follows
			}
		}
		if( force || !m_read || connection.m_link != m_link || warning != m_view.m_warning ||
		    ping != m_view.m_ping_high || loss != m_view.m_loss_high || choke != m_view.m_choke_high ) {
			changed             = true;
			m_read              = true;
			m_link              = connection.m_link;
			m_view.m_warning    = warning;
			m_view.m_ping_high  = ping;
			m_view.m_loss_high  = loss;
			m_view.m_choke_high = choke;
			copy_text( m_view.m_status, status_text( connection.m_link, warning ) );
		}

		return changed;
	}
}
