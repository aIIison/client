#pragma once

namespace p2sr {

	// in place of the slot of an OS that doesn't have the function: Virtual< void( ), 50, windows_only >, and
	// Virtual< void( ), linux_only, 21 >.
	inline constexpr int windows_only{ -1 };
	inline constexpr int linux_only{ -1 };

}
