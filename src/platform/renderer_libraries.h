#pragma once

namespace p2sr {
	class Client;

	// what the game's renderer finds as it starts: the client's DXVK, and its Vulkan layer around the driver. both go in
	// before the engine loads, or not at all; p2sr_status says why one didn't.
	void install_renderer_libraries( Client& client );
}
