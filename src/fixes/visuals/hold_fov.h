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

	// the cvars the client's split-screen layout update writes, which a HoldFov keeps from being put back
	// on every load (docs/re/fov.md).
	enum class held_cvar_t : std::uint8_t {
		fov,            // cl_fov
		viewmodel_fov,  // cl_viewmodelfov, the portal gun's
	};

	// one of those writes, as the signatures describe it. all null when the OS has none.
	struct cvar_write_t {
		const char* m_name;

		// where each copy of the update builds a ConVarRef for the cvar, and where that code has the cvar's name and
		// the ref. other cvars' refs match too, so the name has to be right.
		const char*    m_cvar_ref;
		std::ptrdiff_t m_xref_name;
		std::ptrdiff_t m_xref_ref;

		// the SetValue( float ) through that ref: where the ref is, and the call, which lasts to the signature's end.
		const char*    m_write;
		std::ptrdiff_t m_xref_write_ref;
		std::ptrdiff_t m_call;

		// what replaces the call.
		const char* m_skip;
	};

	// the write of one cvar, from the signatures.
	cvar_write_t held_write( const game::fixes_signatures_t& signatures, held_cvar_t cvar ) noexcept;

	// the bytes of the call a HoldFov skips, and what replaces them, as many. false when they don't fit or
	// one of them is open.
	bool cvar_write_patch( const cvar_write_t& write, std::vector< std::uint8_t >& original,
	                       std::vector< std::uint8_t >& skip );

	// the call to skip in one copy of the layout update, which starts at function: m_write, found exactly
	// once in the copy's first search_length bytes, through the one ConVarRef built there with the name
	// m_name. null when any of it doesn't hold. the copy and the name must lie in the module, [image_begin,
	// image_end).
	Address cvar_write_call( Address function, Address image_begin, Address image_end, std::ptrdiff_t search_length,
	                         const cvar_write_t& write ) noexcept;

	// hold_fov and hold_viewmodel_fov: the field of view the player sets, for the game or the portal gun,
	// holds through every load. the client's split-screen layout update runs on every load, restart and
	// respawn and sets both to fixed values, 90 and 50 outside split screen. while the row is on, that one
	// SetValue is skipped in each copy of the update (two on Windows, one on Linux). off, the game's bytes
	// are back, and nothing ever runs per frame.
	class HoldFov {
	public:
		static constexpr std::size_t copy_count{ 2 };

		HoldFov( ) = default;
		~HoldFov( );
		HoldFov( const HoldFov& )            = delete;
		HoldFov& operator=( const HoldFov& ) = delete;

		// finds the cvar's write in every copy, but patches nothing until set_enabled( true ). false when a
		// copy doesn't match.
		bool install( const portal2_modules_t& modules, held_cvar_t cvar );
		void remove( );

		// on patches every copy, off puts the game's bytes back. all or none: when one refuses, the others
		// stay unpatched.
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
		// puts the game's bytes back in every copy.
		void unpatch( );

		std::array< Address, copy_count > m_sites{ };
		std::size_t                       m_count{ };  // copies found: 0 until install
		std::vector< std::uint8_t >       m_original;
		std::vector< std::uint8_t >       m_skip;
		BytePatch                         m_patches[ copy_count ];
	};

}
