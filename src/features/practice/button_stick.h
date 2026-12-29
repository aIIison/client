#pragma once

#include "bridge/bridge_logic.h"
#include "feature.h"

#include <cstdint>
#include <string>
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

	class ButtonStick : public Feature< ButtonStick > {
	public:
		ButtonStick( );

		void        install( ) override;
		std::string status( ) const override;
		void        report( Report& report ) const override;

		// after each tick the server ran.
		void on_tick( const server_tick_event_t& event );

	protected:
		// what it asks of the game; tests answer themselves. whether the player plays orange, with both robots on this
		// computer and no run playing orange for them.
		virtual bool plays_orange( ) const;
		virtual bool read_button( std::int32_t index, floor_button_t& button );
		virtual bool press_and_release( std::int32_t index );

	private:
		// the level's floor buttons, none of them seen yet.
		void find_buttons( );

		struct button_t {
			std::int32_t m_index;
			HopWatch     m_watch;
		};

		std::vector< button_t > m_buttons;
		std::int32_t            m_last_tick{ -1 };  // the last one it watched
		std::uint32_t           m_sticks{ };        // since the client started
	};
}
