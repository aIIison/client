#pragma once

#include <string>

namespace p2sr {
	class Client;
	class Report;

	// what the game's renderer finds as it starts: the client's DXVK, and its Vulkan layer around the driver. both go in
	// before the engine loads, or not at all; p2sr_status says why one didn't.
	void install_renderer_libraries( Client& client );

	// what DXVK was told at the start about the shaders it makes while loading: whether it lets go of them again, and so
	// makes some twice (docs/performance.md, "Hitches in a run"). it is what was asked for, not what DXVK then did.
	struct shader_request_t {
		// client_default, own_config (the player had a DXVK_CONFIG) or failed (it couldn't be set).
		const char* m_from{ "unknown" };

		// dxvk.trackPipelineLifetime: on, off or auto. unset: their DXVK_CONFIG doesn't name it. unclear: it does, but in
		// a way that says nothing certain.
		const char* m_track_lifetime{ "unknown" };

		void report( Report& report ) const noexcept;
	};

	// what a DXVK_CONFIG asks for. nothing else in it is kept.
	shader_request_t shader_request_in( const std::string& config );

	// this start's.
	const shader_request_t& shader_request( ) noexcept;
}
