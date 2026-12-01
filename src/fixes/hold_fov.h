#pragma once

#include "address.h"
#include "fixes_signatures.h"
#include "hook.h"
#include "portal2_context.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr {

	// the call hold_fov skips and what replaces it (docs/re/fov.md): the
	// call is fov_write's bytes from fov_write_call to its end, all fixed;
	// fov_write_skip has as many bytes. false when they don't fit.
	bool fov_write_patch( const game::fixes_signatures_t& signatures, std::vector< std::uint8_t >& original, std::vector< std::uint8_t >& skip );

	// the call hold_fov skips in one copy of the split-screen layout
	// update, whose code starts at function: fov_write found exactly once in
	// the copy's first fov_search_length bytes, through the same ConVarRef
	// that fov_cvar_ref constructs there with the name "cl_fov". null when
	// any of it doesn't hold. fov_cvar_ref may match other ConVarRefs too;
	// exactly one match must be named "cl_fov". [image_begin, image_end) is the module the
	// copy and the name must lie in.
	Address fov_write_call( Address function, Address image_begin, Address image_end, const game::fixes_signatures_t& signatures ) noexcept;

	// hold_fov (#210): the FOV the player sets (cl_fov, the Video page's
	// Field of view) holds through every load. the client's split-screen
	// layout update (vgui_int.cpp) runs whenever the local player entity is
	// created or removed (every map load, save load, restart and respawn) and
	// sets cl_fov to the split-screen config's FOV, which is a fixed 90
	// outside split screen. while the row is on, that one SetValue is
	// skipped in each copy of the update (two inlined copies on Windows, one
	// function on Linux); everything else in it
	// (cl_viewmodelfov, fov_desired, the panel layout) runs as before. no
	// polling and no per-frame cost: off, the game's bytes are back.
	class HoldFov {
	public:
		static constexpr std::size_t copy_count{ 2 };

		HoldFov( ) = default;
		~HoldFov( );
		HoldFov( const HoldFov& )            = delete;
		HoldFov& operator=( const HoldFov& ) = delete;

		// finds every call site; patches nothing until set_enabled( true ).
		// false when a copy doesn't match (the row stays off).
		bool install( const portal2_modules_t& modules );
		void remove( );

		// on patches every call site, off puts the game's bytes back. all or
		// none: a site that refuses leaves the others unpatched too.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return m_count > 0;
		}

		bool enabled( ) const noexcept {
			for( std::size_t index = 0; index < m_count; ++index ) {
				if( !m_patches[ index ].installed( ) )
					return false;
			}
			return m_count > 0;
		}

	private:
		std::array< Address, copy_count > m_sites{ };
		std::size_t                       m_count{ };  // copies found: 0 until install
		std::vector< std::uint8_t >       m_original;
		std::vector< std::uint8_t >       m_skip;
		BytePatch                         m_patches[ copy_count ];
	};

}
