#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "interface.h"
#include "linux_build.h"
#include "signature.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// what an InputEvent_t is.
	enum InputEventType_t : int {
		IE_ButtonPressed       = 0,
		IE_ButtonReleased      = 1,
		IE_ButtonDoubleClicked = 2,
	};

	// one thing the input system heard.
	struct InputEvent_t {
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

			// waits for input, at most that long (docs/re/fixes.md). on Linux the launcher's SDL manager does.
			Virtual< void( int max_sleep_ms ), 33 > SleepUntilInput;

			// Windows only (docs/re/raw_mouse.md): the window it is attached to, the cursor it shows (null hides it),
			// the window that holds the mouse (null frees it), and the raw mouse sums, which it hands out and zeroes.
			Virtual< void*( ), 41, windows_only >               GetAttachedWindow;
			Virtual< void( void* cursor ), 44, windows_only >   SetCursorIcon;
			Virtual< void( void* window ), 46, windows_only >   SetMouseCapture;
			Virtual< void( int* x, int* y ), 50, windows_only > GetRawMouseAccumulators;
		};

		// the first of its held_button_bits_t.
		std::uint8_t* held_button_bits( ) noexcept {
			return &field< std::uint8_t >( os::linux_build ? 0x9a0 : 0x99c );
		}
	};
	static_assert( sizeof( IInputSystem ) == 1, "nothing may stand before a Virtual" );

	// which buttons CInputSystem holds down, a bit for each, in both of its input states (docs/re/savestates.md, "Held
	// keys"). the code reads them at exactly these offsets, so it is checked before anything uses them.
	struct held_button_bits_t {
		static constexpr Signature code{
		    input_system, "0F B6 93 9A 09 00 00 8B 8B 64 36 00 00 69 D2 60 16 00 00 8D 84 1A 9C 09 00 00",
		    on_linux( "0F B6 BE 9E 09 00 00 89 7C 24 0C EB ? 8D B6 00 00 00 00 83 C3 01 81 FB A2 02 00 00 74 ? 69 54 "
		              "24 0C 60 16 00 00 89 D8 89 D9 C1 F8 05 BF 01 00 00 00 D3 E7 8D 84 82 A0 09 00 00" ) };

		static constexpr std::size_t size{ 0x58 };
		static constexpr std::size_t state_size{ 0x1660 };  // from one state's to the other's
		static constexpr std::size_t states{ 2 };
	};

	// XInputGetState, which answers 0 for a controller that is there. the input system looks it up once, in
	// XInput1_3.dll, and keeps this pointer to it (docs/re/fixes.md). Windows only.
	using XInputGetState_t = WinApi< std::uint32_t( std::uint32_t slot, void* state ) >;
	inline Global< function_pointer_t< XInputGetState_t > > XInputGetState{ input_system, "0C 51 53 FF 15 [? ? ? ?]",
	                                                                        on_linux( nullptr ) };

	// the mouse's state in CInputSystem on Windows (inputsystem.dll 1f7315aa…, docs/re/raw_mouse.md). the Linux
	// object is laid out differently, and nothing reads this there.
	struct InputSystemMouse {
		// how the four methods for the mouse start: with the offsets of the fields below, so they are checked before
		// anything reads those.
		static constexpr const char* get_attached_window_code{ "8B 81 90 09 00 00 C3" };
		static constexpr const char* set_cursor_icon_code{ "55 8B EC 8B 45 08 50 89 81 60 3E 00 00 FF 15" };
		static constexpr const char* set_mouse_capture_code{ "55 8B EC 56 8B 75 08 57 8B F9 39 B7 C4 3D 00 00" };
		static constexpr const char* get_raw_mouse_accumulators_code{
		    "55 8B EC 8B 81 BC 3D 00 00 8B 55 08 89 02 8B 81 C0 3D 00 00" };

		std::uint8_t m_pad0[ 0x990 ];
		void*        m_hAttachedWnd;  // the game's window
		std::uint8_t m_pad1[ 0x3dbc - 0x994 ];
		int          m_nRawMouseX;  // the sums, to which the WM_INPUT handler adds each report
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
