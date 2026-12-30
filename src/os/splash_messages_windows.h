#pragma once

#include <Windows.h>

#include <cstddef>

// how the game's side (splash_windows.cpp) talks to the startup film's window (src/splash/window_windows.cpp), which
// belongs to another process. an update may start a newer game under the film of the version before, so no message may
// change what it means.
namespace p2sr::os::splash_message {
	inline constexpr const wchar_t* window_class{ L"P2SRSplash" };

	// the game's process, in wparam: the film follows its window, and ends when it ends.
	inline constexpr UINT game{ WM_APP + 1 };

	// answers 1 once the film covers everything below it.
	inline constexpr UINT covers{ WM_APP + 2 };

	// what the film covers is nearly ready: the film may begin to leave.
	inline constexpr UINT nearly{ WM_APP + 3 };

	// what the film covers is ready. answers the milliseconds until it can be seen, at least 1.
	inline constexpr UINT ready{ WM_APP + 4 };

	// ends the film at once: something below it needs the player.
	inline constexpr UINT close{ WM_APP + 5 };

	// answers which choice the player took of the question it asks, counted from 1; 0 before that.
	inline constexpr UINT choice{ WM_APP + 6 };

	// what WM_COPYDATA has: a line of text low on the film, in UTF-8. an empty one takes it away.
	inline constexpr ULONG_PTR   text{ 1 };
	inline constexpr std::size_t most_text{ 200 };

	// a property of the window once the film is over: its sound may ring on, and one that has no mark yet plays or is
	// about to.
	inline constexpr const wchar_t* over_mark{ L"P2SRSplashOver" };
}
