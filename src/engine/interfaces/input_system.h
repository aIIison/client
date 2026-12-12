#pragma once

#include "interface.h"

namespace p2sr::sdk {

	// one thing the input system heard (InputEvent_t).
	struct InputEvent {
		static constexpr int button_pressed{ 0 };
		static constexpr int button_released{ 1 };
		static constexpr int button_double_clicked{ 2 };

		int m_nType;
		int m_nTick;
		int m_nData;  // the key, by its engine code (ButtonCode_t), for a press or release
		int m_nData2;
		int m_nData3;
	};
	static_assert( sizeof( InputEvent ) == 20 );

	// IInputSystem (InputSystemVersion001, inputsystem.dll). the slots are the
	// same on Windows and Linux (docs/re/frontend.md, "Keys let go").
	class IInputSystem final : public Interface {
	public:
		static constexpr const char* version{ "InputSystemVersion001" };
		static constexpr std::size_t poll_input_state_slot{ 12 };
		static constexpr std::size_t event_count_slot{ 19 };
		static constexpr std::size_t event_data_slot{ 20 };
		static constexpr std::size_t reset_input_state_slot{ 28 };

		// what the game's last read of the input brought.
		int GetEventCount( ) {
			return call_virtual< int >( this, event_count_slot );
		}

		const InputEvent* GetEventData( ) {
			return call_virtual< const InputEvent* >( this, event_data_slot );
		}

		// lets go of every button it holds down, each with a release event
		// for the game's next read (docs/re/savestates.md, "Keys after a load").
		void ResetInputState( ) {
			call_virtual< void >( this, reset_input_state_slot );
		}
	};

}
