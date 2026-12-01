#pragma once

#include "address.h"
#include "fixes_signatures.h"
#include "hook.h"
#include "portal2_context.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the `call eax` (FF D0) of the cl_fov SetValue, and what replaces it:
	// `pop eax; nop` drops the float argument the thiscall callee would have
	// popped, so the stack stays as the game left it (docs/re/fov.md).
	inline constexpr std::array< std::uint8_t, 2 > fov_write_original{ 0xff, 0xd0 };
	inline constexpr std::array< std::uint8_t, 2 > fov_write_skip{ 0x58, 0x90 };

	// the `call eax` hold_fov skips in one copy of the split-screen layout
	// update, whose code starts at function: fov_write found exactly once in
	// the copy's first fov_search_length bytes, through the same ConVarRef
	// that fov_cvar_ref constructs there with the name "cl_fov". null when
	// any of it doesn't hold. [image_begin, image_end) is the module the
	// copy and the name must lie in.
	Address fov_write_call( Address function, Address image_begin, Address image_end, const game::fixes_signatures_t& signatures ) noexcept;

	// hold_fov (#210): the FOV the player sets (cl_fov, the Video page's
	// Field of view) holds through every load. the client's split-screen
	// layout update (vgui_int.cpp) runs whenever the local player entity is
	// created or removed (every map load, save load, restart and respawn) and
	// sets cl_fov to the split-screen config's FOV, which is a fixed 90
	// outside split screen. while the row is on, that one SetValue is
	// skipped in both inlined copies of the update; everything else in it
	// (cl_viewmodelfov, fov_desired, the panel layout) runs as before. no
	// polling and no per-frame cost: off, the game's bytes are back.
	class HoldFov {
	public:
		static constexpr std::size_t copy_count{ 2 };

		HoldFov( ) = default;
		~HoldFov( );
		HoldFov( const HoldFov& )            = delete;
		HoldFov& operator=( const HoldFov& ) = delete;

		// finds both call sites; patches nothing until set_enabled( true ).
		// false when either copy doesn't match (the row stays off).
		bool install( const portal2_modules_t& modules );
		void remove( );

		// on patches both call sites, off puts the game's bytes back. both or
		// neither: a site that refuses leaves the other unpatched too.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return m_sites[ 0 ] && m_sites[ 1 ];
		}

		bool enabled( ) const noexcept {
			return m_patches[ 0 ].installed( ) && m_patches[ 1 ].installed( );
		}

	private:
		std::array< Address, copy_count > m_sites{ };
		BytePatch                         m_patches[ copy_count ];
	};

}
