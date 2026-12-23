#pragma once

#include "address.h"
#include "held_buttons.h"
#include "savestates/kept_memory.h"

#include <array>
#include <cstddef>

namespace p2sr {

	struct portal2_modules_t;

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
		class ICvar;
		class IInputSystem;
	}

	// the kbutton_t a "+name" or "-name" command's callback hands KeyDown or
	// KeyUp, and that function: its first push imm32 followed at once by a
	// direct call, in the first length bytes of its code (docs/re/savestates.md,
	// "Held keys"). false when there is none.
	struct button_call_t {
		Address m_button;
		Address m_function;
	};

	inline constexpr std::size_t button_scan_bytes{ 48 };
	bool                         find_button_call( Address code, std::size_t length, button_call_t& out ) noexcept;

	// the player's held input that a savestate load leaves as it is:
	// the input system's held-button bits, the engine's key table (which key
	// is down and which handler took its press) and the client's kbutton_t of
	// each held button. So a key held through a load stays held, a key held at
	// the save but not now stays up, and every release later ends what its
	// press started.
	class HeldInput {
	public:
		// finds it all; false, keeping nothing, when a part isn't there in
		// this game (problem says which).
		bool find( const portal2_modules_t& modules, const game::engine_signatures_t& signatures, sdk::ICvar* cvar,
		           sdk::IInputSystem* input_system, const char*& problem );

		const savestates::kept_span_t* spans( ) const noexcept {
			return m_spans.data( );
		}

		std::size_t span_count( ) const noexcept {
			return m_count;
		}

		// held_buttons[ index ]'s kbutton_t is kept; a load lets go of the
		// others as before.
		bool kept( std::size_t index ) const noexcept {
			return index < held_button_count && m_kept[ index ];
		}

	private:
		bool add( const savestates::kept_span_t& span ) noexcept;
		bool find_buttons( const portal2_modules_t& modules, const game::engine_signatures_t& signatures,
		                   sdk::ICvar* cvar );

		std::array< savestates::kept_span_t, held_button_count + 4 > m_spans{ };
		std::size_t                                                  m_count{ };
		std::array< bool, held_button_count >                        m_kept{ };
	};

}
