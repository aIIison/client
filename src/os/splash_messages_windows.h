#pragma once

#include <Windows.h>

// how the game's side (splash_windows.cpp) talks to the startup film's window (src/splash/window_windows.cpp), which
// belongs to another process.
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

	// a property of the window once the film is over: its sound may ring on, and one that has no mark yet plays or is
	// about to.
	inline constexpr const wchar_t* over_mark{ L"P2SRSplashOver" };
}
