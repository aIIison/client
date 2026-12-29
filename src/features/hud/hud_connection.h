#pragma once

#include "bridge/coop_logic.h"
#include "hud_readouts.h"

#include <cstdint>

// the coop connection element: the link to the partner as the engine's own net channel measures it
// (EngineBridge::coop_connection), so a player can tell lag from a misplay. nothing is sent to the partner to measure
// it. pure functions on plain data, so the tests feed it connections.
namespace p2sr::hud {
	// how often the element reads the channel while it shows: the engine's
	// numbers are averages already, and a number that changed every frame
	// couldn't be read.
	inline constexpr double connection_sample_seconds{ 0.5 };

	// at or past any of these, as shown, the connection warns.
	inline constexpr std::int32_t ping_warning_ms{ 150 };
	inline constexpr std::int32_t loss_warning_percent{ 2 };
	inline constexpr std::int32_t choke_warning_percent{ 10 };

	// once it warned, it keeps warning this long after the last bad reading,
	// so a connection on the edge doesn't flicker between the two.
	inline constexpr double connection_warning_hold_seconds{ 3.0 };

	// how often an online session asks for the game's own connection warning, and how long the HUD stays clear of it
	// after the last answer that it shows: the engine's lines stay for a second after nothing sends them any more.
	inline constexpr double warning_check_seconds{ 0.25 };
	inline constexpr double warning_hold_seconds{ 1.5 };

	// what the element shows: one row, which the HUD's model binds as a list.
	struct connection_view_t {
		char           m_status[ 24 ]{ };  // "Good", "Lagging", "Split screen", "No partner" or the editor's "Coop only"
		readout_axis_t m_ping{ };          // whole milliseconds; the em dash without a channel
		readout_axis_t m_loss{ };          // whole percent
		readout_axis_t m_choke{ };         // whole percent
		bool           m_warning{ };       // the status warns
		bool           m_ping_high{ };     // the value is at or past its warning
		bool           m_loss_high{ };
		bool           m_choke_high{ };
	};

	// a connection's numbers as the element shows them, rounded: ping in
	// milliseconds, loss and choke in percent.
	struct connection_reading_t {
		std::int32_t m_ping;
		std::int32_t m_loss;
		std::int32_t m_choke;
	};

	connection_reading_t read_connection( const coop_connection_t& connection ) noexcept;

	// the element's view, read now and then, and its warning's hold.
	class ConnectionMonitor {
	public:
		// the next reading is due at now (seconds on any steady clock).
		bool due( double now ) const noexcept {
			return now >= m_next;
		}

		// the view from a reading at now; the next is due a
		// connection_sample_seconds later. true when anything shown changed;
		// with force (the element came on) everything reads again.
		bool show( const coop_connection_t& connection, double now, bool force ) noexcept;

		// forgets the readings and the warning: the element starts afresh.
		void clear( ) noexcept;

		// the status shown in place of the reading's: the layout editor's
		// "Coop only" over its sample outside coop.
		void set_status( const char* text ) noexcept;

		const connection_view_t& view( ) const noexcept {
			return m_view;
		}

		// the view to narrow its widths in (Hud::settle_widths).
		connection_view_t& view( ) noexcept {
			return m_view;
		}

	private:
		connection_view_t m_view{ };
		coop_link_t       m_link{ coop_link_t::none };
		bool              m_read{ };  // m_link is the last reading's
		double            m_next{ };
		double            m_warn_until{ -1.0 };
	};
}
