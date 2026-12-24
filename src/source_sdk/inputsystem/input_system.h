#pragma once

#include "interface.h"
#include "virtual.h"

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

		union {
			// reads the devices, and what that brought.
			Virtual< void( ), 12 >                PollInputState;
			Virtual< int( ), 19 >                 GetEventCount;
			Virtual< const InputEvent_t*( ), 20 > GetEventData;

			// lets go of every button it holds down, each with a release event for the game's next read
			// (docs/re/savestates.md, "Keys after a load").
			Virtual< void( ), 28 > ResetInputState;

			// a key's name in the console, and the key a name stands for: the second controller's keys are called as
			// the first one's (docs/re/savestates.md, "The player's options and binds").
			Virtual< const char*( int code ), 29 > ButtonCodeToString;
			Virtual< int( const char* name ), 31 > StringToButtonCode;
		};

		// Windows only (docs/re/raw_mouse.md). raw_mouse hooks raw_mouse_accumulators_slot, and checks the code of
		// the other three before it reads InputSystemMouse.
		static constexpr std::size_t attached_window_slot{ 41 };    // the window the input system is attached to
		static constexpr std::size_t set_cursor_icon_slot{ 44 };    // the cursor it shows; null hides it
		static constexpr std::size_t set_mouse_capture_slot{ 46 };  // the window that holds the mouse; null frees it
		static constexpr std::size_t raw_mouse_accumulators_slot{ 50 };  // hands out the raw mouse sums and zeroes them
	};
	static_assert( sizeof( IInputSystem ) == 1, "nothing may stand before a Virtual" );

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

}
