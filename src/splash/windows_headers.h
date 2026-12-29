#pragma once

// Windows' headers for the film's own program. it needs Windows 10, unlike the rest of the client: on an older one it
// doesn't start, and the start goes on without the film.
#undef _WIN32_WINNT
#undef WINVER
#define _WIN32_WINNT 0x0A00

#include <Windows.h>

#include <wrl/client.h>

namespace p2sr::splash {
	template < typename interface_t >
	using com_ptr = Microsoft::WRL::ComPtr< interface_t >;
}
