#pragma once

#include "address.h"
#include "client/split_screen.h"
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

	// the write of one cvar in the client of this OS, or of the other one for the tests.
	const sdk::cvar_write_t& held_write( held_cvar_t cvar, bool linux_client = os::linux_build ) noexcept;

	// what replaces the call of such a write. it is as long, and leaves the stack as the call would.
	std::vector< std::uint8_t > skipped_call( bool linux_client = os::linux_build );

	// the bytes of the call a CvarHold skips. false when skip isn't as long, or one of them is open.
	bool cvar_write_patch( const sdk::cvar_write_t& write, const std::vector< std::uint8_t >& skip,
	                       std::vector< std::uint8_t >& original );

	// the call to skip in one copy of the layout update, which starts at function: m_write, found exactly once in the
	// copy's first m_search_length bytes, through the one ConVarRef built there with the name m_name. null when any of
	// it doesn't hold. the copy and the name must lie in the module, [image_begin, image_end).
	Address cvar_write_call( Address function, Address image_begin, Address image_end,
	                         const sdk::cvar_write_t& write ) noexcept;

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

		// the same with the call of each copy found already.
		bool install( const std::vector< Address >& sites, held_cvar_t cvar );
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

		// the state of its row: wanted while the row is on, idle its word while it isn't.
		void report( Report& report, const char* name, bool wanted, const char* idle ) const;

	private:
		// puts the game's bytes back in every copy.
		void unpatch( );

		std::array< Address, copy_count > m_sites{ };
		std::size_t                       m_count{ };  // copies found: 0 until install
		std::vector< std::uint8_t >       m_original;
		std::vector< std::uint8_t >       m_skip;
		BytePatch                         m_patches[ copy_count ];
		bool                              m_lost{ };  // another tool changed a copy after us
	};

	// hold_fov: the field of view the player sets holds through every load. the client's split-screen layout sets it to
	// a fixed value on every load and respawn; while the row is on, that is skipped.
	class HoldFov : public Feature< HoldFov > {
	public:
		HoldFov( );

		void install( ) override;
		void remove( ) override;
		void set_enabled( bool on ) override;
		void report( Report& report ) const override;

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
		void report( Report& report ) const override;

	private:
		CvarHold m_hold;
	};

}
