#include "hud_connection.h"

#include "bridge/engine_bridge.h"
#include "text.h"

#include <cmath>

namespace p2sr::hud {
	namespace {
		// what the editor shows without a connection: a good one.
		constexpr coop_connection_t sample_connection{ coop_link_t::online, 0.042f, 0.0f, 0.0f };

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
		connection_reading_t reading{ };
		reading.m_ping  = rounded( connection.m_latency, 1000.0f );
		reading.m_loss  = rounded( connection.m_loss, 100.0f );
		reading.m_choke = rounded( connection.m_choke, 100.0f );

		return reading;
	}

	void ConnectionMonitor::show( const coop_connection_t& connection, double now ) noexcept {
		m_next = now + connection_sample_seconds;

		// numbers only from a channel to the partner; the em dash without one.
		const bool                 online  = connection.m_link == coop_link_t::online;
		const connection_reading_t reading = read_connection( connection );

		read_axis( m_view.m_ping, static_cast< float >( reading.m_ping ), online, 0 );
		read_axis( m_view.m_loss, static_cast< float >( reading.m_loss ), online, 0 );
		read_axis( m_view.m_choke, static_cast< float >( reading.m_choke ), online, 0 );

		// is one of them bad? then it warns, and for a while after.
		m_view.m_ping_high  = online && reading.m_ping >= ping_warning_ms;
		m_view.m_loss_high  = online && reading.m_loss >= loss_warning_percent;
		m_view.m_choke_high = online && reading.m_choke >= choke_warning_percent;

		if( m_view.m_ping_high || m_view.m_loss_high || m_view.m_choke_high )
			m_warn_until = now + connection_warning_hold_seconds;

		m_view.m_warning = online && now < m_warn_until;
		copy_text( m_view.m_status, status_text( connection.m_link, m_view.m_warning ) );
	}

	ConnectionElement::ConnectionElement( ) : HudElement{ "coop_connection", "Coop connection" } {
		// under the status chips.
		place( anchor_t::top_right, -margin_x, 0.088f );

		option( on( "ping", "Ping" ) );
		option( on( "loss", "Packet loss" ) );
		option( on( "choke", "Choke" ) );
		option( title_option );
		option( labels_option );
		option( layout_option );

		connection_view_t& view = m_monitor.view( );
		value( "status", view.m_status );
		value( "warning", view.m_warning );
		number( "ping", view.m_ping.m_text );
		number( "loss", view.m_loss.m_text );
		number( "choke", view.m_choke.m_text );
		value( "ping_high", view.m_ping_high );
		value( "loss_high", view.m_loss_high );
		value( "choke_high", view.m_choke_high );
	}

	coop_connection_t ConnectionElement::connection( ) const {
		return game( ).coop_connection( );
	}

	bool ConnectionElement::held( const hud_frame_t& frame ) const {
		const game_state_t& state = frame.m_state;

		return state.m_coop_role == coop_role_t::none || state.m_splitscreen || state.m_demo_playback;
	}

	void ConnectionElement::comes_on( ) {
		m_monitor.clear( );
	}

	void ConnectionElement::update( const hud_frame_t& frame ) {
		// the editor shows it without a partner too, which it says.
		const bool sample = held( frame );
		if( sample != m_sample )
			m_monitor.clear( );

		m_sample = sample;
		if( !m_monitor.due( frame.m_clock ) )
			return;

		m_monitor.show( sample ? sample_connection : connection( ), frame.m_clock );

		if( sample )
			copy_text( m_monitor.view( ).m_status, "Coop only" );
	}
}
