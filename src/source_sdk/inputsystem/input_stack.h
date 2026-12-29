#pragma once

#include "interface.h"
#include "virtual.h"

namespace p2sr::sdk {

	// InputStackSystemVersion001 (inputsystem): the stack of input contexts. the topmost enabled one sets the cursor's
	// visibility and the mouse capture (docs/re/frontend.md, "The menu cursor"). IAppSystem has no virtual destructor,
	// so the slots are the same on Windows and Linux.
	class IInputStackSystem final : public Interface {
	public:
		static constexpr const char* version{ "InputStackSystemVersion001" };

		union {
			// adds a context: enabled, with the arrow cursor visible and the mouse not captured.
			Virtual< void*( ), 8 > PushInputContext;

			Virtual< void( void* context, bool enabled ), 10 >  EnableInputContext;
			Virtual< void( void* context, bool visible ), 11 >  SetCursorVisible;
			Virtual< void( void* context, bool captured ), 13 > SetMouseCapture;
		};
	};
	static_assert( sizeof( IInputStackSystem ) == 1, "nothing may stand before a Virtual" );

}
