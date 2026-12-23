#pragma once

#include "interface.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// one thing the input system heard.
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

	// InputSystemVersion001 (inputsystem): the keyboard, the mouse and controllers. the slots are the same on
	// Windows and Linux (docs/re/frontend.md, "Keys let go").
	class IInputSystem final : public Interface {
	public:
		static constexpr const char* version{ "InputSystemVersion001" };
		static constexpr std::size_t poll_input_state_slot{ 12 };
		static constexpr std::size_t event_count_slot{ 19 };
		static constexpr std::size_t event_data_slot{ 20 };
		static constexpr std::size_t reset_input_state_slot{ 28 };
		static constexpr std::size_t button_code_to_string_slot{ 29 };
		static constexpr std::size_t string_to_button_code_slot{ 31 };

		// Windows only (docs/re/raw_mouse.md). raw_mouse hooks raw_mouse_accumulators_slot, and checks the code of
		// the other three before it reads InputSystemMouse.
		static constexpr std::size_t attached_window_slot{ 41 };    // the window the input system is attached to
		static constexpr std::size_t set_cursor_icon_slot{ 44 };    // the cursor it shows; null hides it
		static constexpr std::size_t set_mouse_capture_slot{ 46 };  // the window that holds the mouse; null frees it
		static constexpr std::size_t raw_mouse_accumulators_slot{ 50 };  // hands out the raw mouse sums and zeroes them

		// what the game's last read of the input brought.
		int GetEventCount( ) {
			return call_virtual< int >( this, event_count_slot );
		}

		const InputEvent_t* GetEventData( ) {
			return call_virtual< const InputEvent_t* >( this, event_data_slot );
		}

		// lets go of every button it holds down, each with a release event for the game's next read
		// (docs/re/savestates.md, "Keys after a load").
		void ResetInputState( ) {
			call_virtual< void >( this, reset_input_state_slot );
		}

		// a key's name in the console, and the key a name stands for: the second controller's keys are called as
		// the first one's (docs/re/savestates.md, "The player's options and binds").
		const char* ButtonCodeToString( int code ) {
			return call_virtual< const char* >( this, button_code_to_string_slot, code );
		}

		int StringToButtonCode( const char* name ) {
			return call_virtual< int >( this, string_to_button_code_slot, name );
		}
	};

	// the mouse's state in CInputSystem on Windows (inputsystem.dll 1f7315aa…, docs/re/raw_mouse.md). the Linux
	// object is laid out differently, and nothing reads this there.
	struct InputSystemMouse {
		std::uint8_t m_pad0[ 0x990 ];
		void*        m_hAttachedWnd;  // the game's window, which slot 41 returns
		std::uint8_t m_pad1[ 0x3dbc - 0x994 ];
		int          m_nRawMouseX;  // the sums, to which the WM_INPUT handler adds each report
		int          m_nRawMouseY;
		void*        m_hCaptureWnd;  // the window holding the mouse, null while it is free; slot 46 stores it
		std::uint8_t m_pad2[ 0x3e60 - 0x3dc8 ];
		void*        m_hCursor;  // the cursor shown, null while it is hidden; slot 44 stores it
	};
	static_assert( offsetof( InputSystemMouse, m_hAttachedWnd ) == 0x990 );
	static_assert( offsetof( InputSystemMouse, m_nRawMouseX ) == 0x3dbc );
	static_assert( offsetof( InputSystemMouse, m_nRawMouseY ) == 0x3dc0 );
	static_assert( offsetof( InputSystemMouse, m_hCaptureWnd ) == 0x3dc4 );
	static_assert( offsetof( InputSystemMouse, m_hCursor ) == 0x3e60 );

	// the launcher's SDL manager on Linux (launcher.so 279807f4…, docs/re/raw_mouse.md): the mouse's movement since the
	// game last read it.
	struct CSDLMgr {
		static constexpr std::size_t get_mouse_delta_slot{ 21 };  // hands the sums out, scaled, and zeroes them

		std::uint8_t m_pad0[ 0x24 ];
		int          m_nMouseX;  // the sums, to which the event pump adds each SDL_MOUSEMOTION
		int          m_nMouseY;
	};
	static_assert( offsetof( CSDLMgr, m_nMouseX ) == 0x24 );
	static_assert( offsetof( CSDLMgr, m_nMouseY ) == 0x28 );

}
