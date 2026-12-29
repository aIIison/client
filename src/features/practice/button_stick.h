#pragma once

#include "bridge/bridge_logic.h"
#include "bridge/coop_logic.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// button sticks for a player who practises orange alone. online two of orange's commands can run in one server tick, so
// a hop on a floor button presses and releases it at once, and what the release would close stays open. in split screen
// the shortest hop takes a tick, so its button gets both again, in one tick (docs/re/coop_presses.md, "Button sticks").
namespace p2sr::practice {
	// -- one button --

	enum class on_button_t : std::uint8_t {
		nobody,
		orange,  // and nothing else
		others,  // blue or an object, also with orange beside it
	};

	on_button_t who_is_on( const floor_button_t& button ) noexcept;

	// who was on a floor button in the last two ticks.
	class HopWatch {
	public:
		// who is on it after the next tick. true when that ends a hop: orange was on it for one tick, before and after
		// which nobody was.
		bool hop_ended( on_button_t now ) noexcept;

	private:
		// what was on it before it was watched may have been there for long: no hop.
		on_button_t m_before{ on_button_t::others };
		on_button_t m_last{ on_button_t::others };
	};

	// -- the feature --

	// what it asks of the client, all with m_context.
	struct button_stick_sources_t {
		// its row works in the mode that is on, which Run mode never lets it.
		bool ( *m_active )( void* context );

		// who plays: the other robot's player, the robot a recorded partner plays (0 blue, 1 orange, -1 none), and
		// whether a takeover's run plays the player.
		coop_partner_t ( *m_partner )( void* context );
		std::int32_t ( *m_recorded )( void* context );
		bool ( *m_run_plays )( void* context );

		// the engine bridge's floor_button and tap_floor_button.
		bool ( *m_button )( void* context, std::int32_t index, floor_button_t& button );
		bool ( *m_tap )( void* context, std::int32_t index, std::int32_t player );

		void* m_context;
	};

	class ButtonStick {
	public:
		void install( const button_stick_sources_t& sources ) noexcept {
			m_sources = sources;
		}

		// after each tick the server ran.
		void on_tick( std::int32_t tick );

		// for p2sr_status.
		void status( char* text, std::size_t size ) const;

	private:
		// the player practises orange, with both robots on this computer.
		bool watches( ) const;

		// the level's floor buttons, none of them seen yet.
		void find_buttons( );

		struct button_t {
			std::int32_t m_index;
			HopWatch     m_watch;
		};

		button_stick_sources_t  m_sources{ };
		std::vector< button_t > m_buttons;
		std::int32_t            m_last_tick{ -1 };  // the last one it watched
		std::uint32_t           m_sticks{ };        // since the client started
	};
}
