#include "hud_connection.h"

#include "hud_elements.h"
#include "text.h"

#include <cmath>

namespace p2sr::hud {
	namespace {
		// the coop connection: its numbers, then how they show.
		constexpr option_t connection_table[]{
		    on( "ping", "Ping" ),
		    on( "loss", "Packet loss" ),
		    on( "choke", "Choke" ),
		    readout_title,
		    readout_labels,
		    readout_layout,
		};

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

		// a number read again, its width following: true when it reads differently.
		bool read_number( readout_axis_t& shown, std::int32_t number, bool online, double now, bool force ) noexcept {
			if( !read_axis( shown, static_cast< float >( number ), online, 0, force ) )
				return false;

			fit_axis( shown, now, force );
			return true;
		}
	}

	connection_reading_t read_connection( const coop_connection_t& connection ) noexcept {
		connection_reading_t reading{ };
		reading.m_ping  = rounded( connection.m_latency, 1000.0f );
		reading.m_loss  = rounded( connection.m_loss, 100.0f );
		reading.m_choke = rounded( connection.m_choke, 100.0f );

		return reading;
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

		bool changed = read_number( m_view.m_ping, reading.m_ping, online, now, force );
		changed      = read_number( m_view.m_loss, reading.m_loss, online, now, force ) || changed;
		changed      = read_number( m_view.m_choke, reading.m_choke, online, now, force ) || changed;

		// is one of them bad? then it warns, and for a while after.
		const bool ping  = online && reading.m_ping >= ping_warning_ms;
		const bool loss  = online && reading.m_loss >= loss_warning_percent;
		const bool choke = online && reading.m_choke >= choke_warning_percent;
		if( ping || loss || choke )
			m_warn_until = now + connection_warning_hold_seconds;

		const bool warning = online && now < m_warn_until;

		// the status and the marks, when one of them changed.
		const bool same_status = m_read && connection.m_link == m_link && warning == m_view.m_warning;
		const bool same_marks  = ping == m_view.m_ping_high && loss == m_view.m_loss_high &&
		                        choke == m_view.m_choke_high;
		if( !force && same_status && same_marks )
			return changed;

		m_read              = true;
		m_link              = connection.m_link;
		m_view.m_warning    = warning;
		m_view.m_ping_high  = ping;
		m_view.m_loss_high  = loss;
		m_view.m_choke_high = choke;
		copy_text( m_view.m_status, status_text( connection.m_link, warning ) );

		return true;
	}

	const option_table_t connection_options{ connection_table, std::size( connection_table ) };

	void Hud::bind_connection( model_binder_t& bind ) {
		m_connection.clear( );
		m_connection_live = false;

		// one row: its texts, the numbers' widths, then the marks.
		const ui_field_t fields[]{
		    { "status", ui_value_t::text, offsetof( connection_view_t, m_status ),
		      sizeof( connection_view_t::m_status ) },
		    number_text( "ping", offsetof( connection_view_t, m_ping ) ),
		    number_text( "loss", offsetof( connection_view_t, m_loss ) ),
		    number_text( "choke", offsetof( connection_view_t, m_choke ) ),
		    number_width( "ping_width", offsetof( connection_view_t, m_ping ) ),
		    number_width( "loss_width", offsetof( connection_view_t, m_loss ) ),
		    number_width( "choke_width", offsetof( connection_view_t, m_choke ) ),
		    { "warning", ui_value_t::toggle, offsetof( connection_view_t, m_warning ), 0 },
		    { "ping_high", ui_value_t::toggle, offsetof( connection_view_t, m_ping_high ), 0 },
		    { "loss_high", ui_value_t::toggle, offsetof( connection_view_t, m_loss_high ), 0 },
		    { "choke_high", ui_value_t::toggle, offsetof( connection_view_t, m_choke_high ), 0 },
		};

		bind.list( "connection", fields, &m_connection.view( ), m_connection_rows );
	}

	void Hud::hold_connection( bool held ) {
		if( held == m_connection_held )
			return;

		m_connection_held = held;
		m_registry.hold( connection_id, held );
	}

	void Hud::update_connection( const game_state_t& state ) {
		// outside coop, and in a demo of it, the element is held hidden and nothing is read.
		const bool coop = state.m_coop_role != coop_role_t::none && !state.m_demo_playback && m_sources.m_connection;
		if( !coop )
			hold_connection( true );

		if( !coop || !element_shown( connection_element ) ) {
			m_connection_live = false;
			return;
		}

		// it starts afresh each time it comes on, then reads now and then.
		const bool start = !m_connection_live;
		if( start )
			m_connection.clear( );

		m_connection_live = true;

		if( !start && !m_connection.due( m_clock ) )
			return;

		// split screen has no channel to the partner to report: held
		// hidden there, and shown again once a reading has one.
		const coop_connection_t connection = m_sources.m_connection( m_sources.m_connection_context );
		hold_connection( connection.m_link == coop_link_t::local );

		if( m_connection.show( connection, m_clock, start ) ) {
			push( "connection" );
			m_widths_moved = true;
		}
	}

	void Hud::update_warning( const game_state_t& state ) {
		// only a partner on another machine can go silent.
		const bool online = state.m_coop_role != coop_role_t::none && !state.m_splitscreen;
		if( !online || state.m_demo_playback || !m_sources.m_warning ) {
			end_warning( );
			return;
		}

		if( m_clock < m_warning_check )
			return;

		// does it show?
		m_warning_check = m_clock + warning_check_seconds;
		if( m_sources.m_warning( m_sources.m_warning_context ) )
			m_warning_until = m_clock + warning_hold_seconds;

		m_registry.set_lowered( m_clock < m_warning_until );
	}

	void Hud::end_warning( ) {
		m_warning_until = 0.0;
		m_registry.set_lowered( false );
	}

	// a sample where the element shows no connection of its own.
	// outside coop it shows too, saying it is for coop only, so its frame in
	// the editor isn't empty.
	void Hud::preview_connection( ) {
		if( m_connection_live )
			return;

		m_connection.show( sample_connection, m_clock, true );
		m_connection_sample = m_connection_held;
		if( m_connection_sample )
			m_connection.set_status( "Coop only" );

		push( "connection" );
	}

	// the element reads afresh at the next frame it shows.
	void Hud::end_connection_preview( ) {
		m_connection_live = false;

		if( !m_connection_sample )
			return;

		m_connection_sample = false;
	}
}
