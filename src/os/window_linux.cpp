#include "window.h"

namespace p2sr::os {
	// on Linux the game's window is an SDL2 window; routing its events
	// through the UI arrives with the Linux half of task 1.2 (#7). until then
	// the UI draws but takes no input there.
	bool subscribe_window_input( void*, input_fn_t, void* ) noexcept {
		return false;
	}

	void unsubscribe_window_input( ) noexcept {
	}

	bool window_client_size( void*, std::int32_t&, std::int32_t& ) noexcept {
		return false;
	}
}
