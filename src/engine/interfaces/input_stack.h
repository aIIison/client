#pragma once

#include "interface.h"

namespace p2sr::sdk {

	// IInputStackSystem (InputStackSystemVersion001, inputsystem.dll) keeps the stack of input
	// contexts. the topmost enabled one sets the cursor's visibility and the mouse capture. the
	// slots are the same on Windows and Linux: IAppSystem has no virtual destructor, so GCC adds
	// none (docs/re/frontend.md, "The menu cursor"). slots 9, 12, 14 and 15 (pop, cursor icon,
	// cursor position) aren't used yet.
	class IInputStackSystem final : public Interface {
	public:
		static constexpr const char* version{ "InputStackSystemVersion001" };
		static constexpr std::size_t push_slot{ 8 };
		static constexpr std::size_t enable_slot{ 10 };
		static constexpr std::size_t set_cursor_visible_slot{ 11 };
		static constexpr std::size_t set_mouse_capture_slot{ 13 };

		// a new context, enabled, with the arrow cursor, visible and not captured.
		void* PushInputContext( ) {
			return call_virtual< void* >( this, push_slot );
		}

		void EnableInputContext( void* context, bool enabled ) {
			call_virtual< void, void*, bool >( this, enable_slot, context, enabled );
		}

		void SetCursorVisible( void* context, bool visible ) {
			call_virtual< void, void*, bool >( this, set_cursor_visible_slot, context, visible );
		}

		void SetMouseCapture( void* context, bool captured ) {
			call_virtual< void, void*, bool >( this, set_mouse_capture_slot, context, captured );
		}
	};

}
