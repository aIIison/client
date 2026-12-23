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

	// the cvars the client's split-screen layout update writes, which a
	// HoldFov keeps from being put back on every load (docs/re/fov.md).
	enum class held_cvar_t : std::uint8_t {
		fov,            // cl_fov
		viewmodel_fov,  // cl_viewmodelfov, the portal gun's
	};

	// one of those writes as the signatures describe it: in each copy of the
	// update, cvar_ref is a lazy ConVarRef construction (name and ref
	// operands at the xrefs; the one named m_name counts) and write the
	// SetValue( float ) call through that ref (operand at m_xref_write_ref,
	// the call from m_call to the signature's end). m_skip replaces that
	// call. null fields when the OS has none.
	struct cvar_write_t {
		const char*    m_name;
		const char*    m_cvar_ref;
		std::ptrdiff_t m_xref_name;
		std::ptrdiff_t m_xref_ref;
		const char*    m_write;
		std::ptrdiff_t m_xref_write_ref;
		std::ptrdiff_t m_call;
		const char*    m_skip;
	};

	// the write of one cvar, from the signatures.
	cvar_write_t held_write( const game::fixes_signatures_t& signatures, held_cvar_t cvar ) noexcept;

	// the call a HoldFov skips and what replaces it: the call is write's
	// bytes from m_call to its end, all fixed; m_skip has as many bytes.
	// false when they don't fit.
	bool cvar_write_patch( const cvar_write_t& write, std::vector< std::uint8_t >& original,
	                       std::vector< std::uint8_t >& skip );

	// the call a HoldFov skips in one copy of the split-screen layout
	// update, whose code starts at function: m_write found exactly once in
	// the copy's first search_length bytes, through the same ConVarRef that
	// m_cvar_ref constructs there with the name m_name. m_cvar_ref may match
	// other ConVarRefs too; exactly one match must carry the name. null when
	// any of it doesn't hold. [image_begin, image_end) is the module the copy
	// and the name must lie in.
	Address cvar_write_call( Address function, Address image_begin, Address image_end, std::ptrdiff_t search_length,
	                         const cvar_write_t& write ) noexcept;

	// hold_fov and hold_viewmodel_fov: the FOV the player sets
	// (cl_fov, the Video page's Field of view; cl_viewmodelfov, its Portal
	// gun field of view) holds through every load. the client's split-screen
	// layout update (vgui_int.cpp) runs whenever the local player entity is
	// created or removed (every map load, save load, restart and respawn) and
	// sets both to the split-screen config's values, a fixed 90 and 50
	// outside split screen. while the row is on, that one SetValue is
	// skipped in each copy of the update (two inlined copies on Windows, one
	// function on Linux); everything else in it (the other cvar, fov_desired,
	// the panel layout) runs as before. no polling and no per-frame cost:
	// off, the game's bytes are back.
	class HoldFov {
	public:
		static constexpr std::size_t copy_count{ 2 };

		HoldFov( ) = default;
		~HoldFov( );
		HoldFov( const HoldFov& )            = delete;
		HoldFov& operator=( const HoldFov& ) = delete;

		// finds every call site of cvar's write; patches nothing until
		// set_enabled( true ). false when a copy doesn't match (the row
		// stays off).
		bool install( const portal2_modules_t& modules, held_cvar_t cvar );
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
