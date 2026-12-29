#pragma once

#include "address.h"
#include "feature.h"
#include "hook.h"
#include "linux_build.h"
#include "module.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr {

	// the cvars the client's split-screen layout update writes, which a CvarHold keeps from being put
	// back on every load (docs/re/fov.md).
	enum class held_cvar_t : std::uint8_t {
		fov,            // cl_fov
		viewmodel_fov,  // cl_viewmodelfov, the portal gun's
	};

	// one of those writes, as the client's code has it.
	struct cvar_write_t {
		const char* m_name;

		// where each copy of the update builds a ConVarRef for the cvar, on first use: 1 is the cvar's name, 2 the ref.
		// other cvars' refs match too, so the name has to be right.
		const char* m_cvar_ref;

		// the SetValue( float ) through that ref: 1 is the ref, 2 the call.
		const char* m_write;

		// how far into each copy all of it is.
		std::size_t m_search_length;
	};

	// the write of one cvar in the client of this OS, or of the other one for the tests.
	cvar_write_t held_write( held_cvar_t cvar, bool linux_client = os::linux_build ) noexcept;

	// what replaces the call of such a write. it is as long, and leaves the stack as the call would.
	std::vector< std::uint8_t > skipped_call( bool linux_client = os::linux_build );

	// the bytes of the call a CvarHold skips. false when skip isn't as long, or one of them is open.
	bool cvar_write_patch( const cvar_write_t& write, const std::vector< std::uint8_t >& skip,
	                       std::vector< std::uint8_t >& original );

	// the call to skip in one copy of the layout update, which starts at function: m_write, found exactly once in the
	// copy's first m_search_length bytes, through the one ConVarRef built there with the name m_name. null when any of
	// it doesn't hold. the copy and the name must lie in the module, [image_begin, image_end).
	Address cvar_write_call( Address function, Address image_begin, Address image_end,
	                         const cvar_write_t& write ) noexcept;

	// skips one of those writes in each copy of the update (two on Windows, one on Linux).
	class CvarHold {
	public:
		static constexpr std::size_t copy_count{ 2 };

		CvarHold( ) = default;
		~CvarHold( );
		CvarHold( const CvarHold& )            = delete;
		CvarHold& operator=( const CvarHold& ) = delete;

		// finds the cvar's write in every copy, but patches nothing until set_enabled( true ). false when a
		// copy doesn't match.
		bool install( const Module& client, held_cvar_t cvar );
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

	// hold_fov: the field of view the player sets holds through every load. the client's split-screen layout sets it to
	// a fixed value on every load and respawn; while the row is on, that is skipped.
	class HoldFov : public Feature< HoldFov > {
	public:
		HoldFov( );

		void install( ) override;
		void remove( ) override;
		void set_enabled( bool on ) override;

	private:
		CvarHold m_hold;
	};

	// hold_viewmodel_fov: the same for the portal gun's.
	class HoldViewmodelFov : public Feature< HoldViewmodelFov > {
	public:
		HoldViewmodelFov( );

		void install( ) override;
		void remove( ) override;
		void set_enabled( bool on ) override;

	private:
		CvarHold m_hold;
	};

}
