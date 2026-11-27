#pragma once

#include "portal2_context.h"

#include <cstddef>

namespace p2sr::game {

	// Everything p2sr knows about one supported game: the signature strings
	// and every recovered operand/struct offset. The member initializers below
	// are the base game (Portal 2 build 23973718); a mod profile inherits them
	// and overrides only the fields that differ. Features read the active game
	// through game::active(), so they never know which game is running.
	class profile_t {
	public:
		virtual ~profile_t( ) = default;

		const char* name{ "Portal 2" };

		// client.dll location relative to the game root, used to verify that
		// the loaded copy belongs to this installation.
		const char* client_path{ "portal2\\bin\\client.dll" };

		// shaderapivk.dll stores its D3D9 device in a global; the operand at
		// xref_dxvk_device_global is that global's address.
		const char*    dxvk_device{ "53 8B CE E8 ? ? ? ? 68 ? ? ? ? 8B CE 89 1D ? ? ? ? E8 ? ? ? ? 8B 55 08" };
		std::ptrdiff_t xref_dxvk_device_global{ 17 };
	};

	// the base game; constructed from the default member initializers above.
	class portal2_t : public profile_t {
	public:
		portal2_t( ) = default;
	};

	// public SDK ABI values that never differ between games.
	inline constexpr int frame_stage_net_update_start{ 1 };
	inline constexpr int frame_stage_net_update_end{ 4 };
	inline constexpr int paint_mode_ui_panels{ 1 << 0 };

	// identify the running game from the loaded client module and make it
	// active. returns null when no profile matches.
	const profile_t* detect( const portal2_modules_t& modules ) noexcept;

	// the active game; null before detect succeeds.
	const profile_t* active( ) noexcept;

	// the built-in profiles, for tests and install-time probing.
	const profile_t& portal2( ) noexcept;

}
