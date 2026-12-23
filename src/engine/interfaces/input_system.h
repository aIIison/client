#pragma once

#include "interface.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// one thing the input system heard (InputEvent_t).
	struct InputEvent_t {
		static constexpr int button_pressed{ 0 };
		static constexpr int button_released{ 1 };
		static constexpr int button_double_clicked{ 2 };

		int m_nType;
		int m_nTick;
		int m_nData;  // the key, by its engine code (ButtonCode_t), for a press or release
		int m_nData2;
		int m_nData3;
	};
	static_assert( sizeof( InputEvent_t ) == 20 );

	// IInputSystem (InputSystemVersion001, inputsystem.dll). the slots are the
	// same on Windows and Linux (docs/re/frontend.md, "Keys let go").
	class IInputSystem final : public Interface {
	public:
		static constexpr const char* version{ "InputSystemVersion001" };
		static constexpr std::size_t poll_input_state_slot{ 12 };
		static constexpr std::size_t event_count_slot{ 19 };
		static constexpr std::size_t event_data_slot{ 20 };
		static constexpr std::size_t reset_input_state_slot{ 28 };

		// Windows (docs/re/raw_mouse.md): the window the input system is
		// attached to, the cursor it shows (null hides it), the window that
		// holds the mouse (null frees it), and the raw mouse sums, which slot
		// 50 hands out and zeroes. raw_mouse hooks 12 and 50 and checks the
		// code of the other three before it reads InputSystemMouse.
		static constexpr std::size_t attached_window_slot{ 41 };
		static constexpr std::size_t set_cursor_icon_slot{ 44 };
		static constexpr std::size_t set_mouse_capture_slot{ 46 };
		static constexpr std::size_t raw_mouse_accumulators_slot{ 50 };

		// what the game's last read of the input brought.
		int GetEventCount( ) {
			return call_virtual< int >( this, event_count_slot );
		}

		const InputEvent_t* GetEventData( ) {
			return call_virtual< const InputEvent_t* >( this, event_data_slot );
		}

		// lets go of every button it holds down, each with a release event
		// for the game's next read (docs/re/savestates.md, "Keys after a load").
		void ResetInputState( ) {
			call_virtual< void >( this, reset_input_state_slot );
		}
	};

	// the mouse's state in CInputSystem on Windows (inputsystem.dll
	// 1f7315aa…, docs/re/raw_mouse.md): slot 41 returns m_hAttachedWnd, the
	// WM_INPUT handler adds each report to m_nRawMouseX and m_nRawMouseY,
	// slot 46 stores m_hCaptureWnd and slot 44 m_hCursor. the Linux object
	// is laid out differently; nothing reads this there.
	struct InputSystemMouse {
		std::uint8_t m_pad0[ 0x990 ];
		void*        m_hAttachedWnd;  // the game's window
		std::uint8_t m_pad1[ 0x3dbc - 0x994 ];
		int          m_nRawMouseX;
		int          m_nRawMouseY;
		void*        m_hCaptureWnd;  // the window holding the mouse, null while it is free
		std::uint8_t m_pad2[ 0x3e60 - 0x3dc8 ];
		void*        m_hCursor;  // the cursor shown, null while it is hidden
	};
	static_assert( offsetof( InputSystemMouse, m_hAttachedWnd ) == 0x990 );
	static_assert( offsetof( InputSystemMouse, m_nRawMouseX ) == 0x3dbc );
	static_assert( offsetof( InputSystemMouse, m_nRawMouseY ) == 0x3dc0 );
	static_assert( offsetof( InputSystemMouse, m_hCaptureWnd ) == 0x3dc4 );
	static_assert( offsetof( InputSystemMouse, m_hCursor ) == 0x3e60 );

}
