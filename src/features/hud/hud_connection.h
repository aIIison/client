#pragma once

#include "bridge/coop_logic.h"
#include "hud_element.h"

#include <cstdint>

// the coop connection element: the link to the partner as the engine's own net channel measures it
// (EngineBridge::coop_connection), so a player can tell lag from a misplay. nothing is sent to the partner to measure
// it. what it shows of a connection is worked out on plain data, so the tests feed it connections.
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

	// what the element shows.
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

		// the view from a reading at now; the next is due a connection_sample_seconds later.
		void show( const coop_connection_t& connection, double now ) noexcept;

		// forgets the warning, and the next reading is due at once: the element starts afresh.
		void clear( ) noexcept {
			m_next       = 0.0;
			m_warn_until = -1.0;
		}

		connection_view_t& view( ) noexcept {
			return m_view;
		}

	private:
		connection_view_t m_view{ };
		double            m_next{ };
		double            m_warn_until{ -1.0 };
	};

	class ConnectionElement : public HudElement< ConnectionElement > {
	public:
		ConnectionElement( );

		const connection_view_t& view( ) noexcept {
			return m_monitor.view( );
		}

	protected:
		// the link to the partner now, read every connection_sample_seconds while the element shows.
		virtual coop_connection_t connection( ) const;

	private:
		// outside coop, in a demo of it and in split screen there is no channel to a partner.
		bool held( const hud_frame_t& frame ) const override;
		void comes_on( ) override;
		void update( const hud_frame_t& frame ) override;

		ConnectionMonitor m_monitor;
		bool              m_sample{ };  // the editor's
	};
}
