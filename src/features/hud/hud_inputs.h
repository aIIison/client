#pragma once

#include "hud_element.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the keys and mouse buttons the player holds.
namespace p2sr::hud {
	// how long a press stays lit at least, by default:
	// a press in one user command (a scroll-wheel jump) lasts one tick,
	// about 15 ms, too short to see.
	inline constexpr std::int32_t default_input_hold_ms{ 100 };

	// one key. a key is lit while the game's commands hold it and until hold seconds after a
	// press began, so every press shows for at least that long and a longer one exactly as long as it is held. hold 0
	// shows the commands as they are.
	struct key_hold_t {
		bool   m_seen;   // the commands held the key at the last update
		double m_until;  // the press started at the last rising edge stays lit until this time
	};

	bool hold_key( key_hold_t& key, bool seen, double now, double hold ) noexcept;

	// the keys: forward, left, back, right, jump, duck, primary, secondary, use.
	inline constexpr std::size_t key_count{ 9 };
	inline constexpr std::size_t key_jump{ 4 };
	inline constexpr std::size_t key_use{ 8 };

	// every command's buttons since the last frame count, so a press between two frames shows too.
	bool pressed( const player_state_t& player, std::size_t key ) noexcept;

	class InputsElement : public HudElement< InputsElement > {
	public:
		InputsElement( );

		bool join( Ui& ui, Hud& hud ) override;

		// as last shown, for the tests.
		bool key( std::size_t index ) const noexcept {
			return m_keys[ index ];
		}

	private:
		void comes_on( ) override {
			m_holds = { };
		}

		void update( const hud_frame_t& frame ) override;

		std::array< bool, key_count >       m_keys{ };
		std::array< key_hold_t, key_count > m_holds{ };
		std::int32_t                        m_hold_ms{ };  // its option
	};
}
