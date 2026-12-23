#pragma once

#include "abi.h"
#include "console_commands.h"
#include "hook.h"
#include "interfaces/server.h"
#include "portal2_context.h"
#include "sdk.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace p2sr {

	// a slot of the server's entity list counts its removals in a 15-bit serial number
	// (docs/re/server_fixes.md).
	inline constexpr std::int32_t entity_serial_mask{ 0x7fff };

	// at this serial a handle to the slot's entity is misread: entity handle misinterpretation (EHM).
	inline constexpr std::int32_t ehm_serial{ 0x4000 };

	// a CBaseHandle argument, shaped like the game's: one 32-bit value and a copy constructor of its own.
	// that constructor decides how the class is passed (docs/re/server_fixes.md): MSVC puts it in the
	// argument's stack slot like a plain value, GCC passes a hidden pointer to a copy the caller made.
	struct CBaseHandle {
		std::uint32_t m_Index{ };

		explicit CBaseHandle( std::uint32_t value ) noexcept : m_Index( value ) {
		}

		CBaseHandle( const CBaseHandle& other ) noexcept : m_Index( other.m_Index ) {
		}

		CBaseHandle& operator=( const CBaseHandle& ) = delete;
	};

	static_assert( sizeof( CBaseHandle ) == 4 && !std::is_trivially_copy_constructible_v< CBaseHandle >,
	               "CBaseHandle is passed as the game passes CBaseHandle" );

	// the serial to store in a slot just before the game's removal adds one to it. with a custom serial,
	// the one before it, so the slot ends there. with prevent, one more when the removal would reach
	// ehm_serial, so the slot skips it. else the serial as it is.
	std::int32_t serial_before_removal( std::int32_t serial, bool prevent, bool custom,
	                                    std::int32_t custom_serial ) noexcept;

	// a whole number from 0 to maximum, for the command's arguments: digits only, and at most nine, which always fit.
	bool parse_bounded( const char* text, std::int32_t maximum, std::int32_t& value ) noexcept;

	// prevent_ehm and custom_ehm (docs/re/server_fixes.md). OnRemoveEntity of the server's entity list runs
	// just before a removal adds one to the slot's serial, so its vtable slot is replaced. prevent_ehm
	// makes the serial skip 16384, so EHM can't happen. custom_ehm, a practice tool, gives a slot the
	// serial that p2sr_slot_serial asked for. only the host's server changes. off, the replacement only
	// passes on. game thread only.
	class EntitySerials {
	public:
		// how many requests can wait at once.
		static constexpr std::size_t max_requests{ 16 };

		EntitySerials( ) = default;
		~EntitySerials( );
		EntitySerials( const EntitySerials& )            = delete;
		EntitySerials& operator=( const EntitySerials& ) = delete;

		// replaces the vtable slot and adds p2sr_slot_serial. false, changing nothing, when the signature
		// isn't on this OS or doesn't match.
		bool install( const portal2_modules_t& modules, ConsoleCommandRegistry& commands );
		void remove( );

		void set_prevent( bool enabled ) noexcept {
			m_prevent.store( enabled, std::memory_order_relaxed );
		}

		// off, as in run mode, drops every request.
		void set_custom( bool enabled ) noexcept;

		bool installed( ) const noexcept {
			return m_on_remove.installed( );
		}

		// how many serials were kept off 16384 so far, and how many custom ones were set.
		std::uint32_t prevented_count( ) const noexcept {
			return m_prevented;
		}

		std::uint32_t custom_count( ) const noexcept {
			return m_customized;
		}

		// asks for the slot's serial after its next removal, in place of an earlier request for it. false
		// when custom_ehm is off or max_requests wait already.
		bool request( std::int32_t slot, std::int32_t serial ) noexcept;

	private:
		// OnRemoveEntity( IHandleEntity*, CBaseHandle ).
		using on_remove_fn_t = void( P2SR_THISCALL* )( sdk::CBaseEntityList* list, void* entity, CBaseHandle handle );

		struct request_t {
			std::int32_t m_slot{ -1 };
			std::int32_t m_serial{ };
		};

		static void P2SR_THISCALL_HOOK OnRemoveEntity( sdk::CBaseEntityList* list P2SR_EDX, void* entity,
		                                               CBaseHandle handle );
		static void P2SR_CDECL         SlotSerialCommand( const sdk::CCommand& command );

		static EntitySerials* m_instance;

		// sets the slot's serial, before the game's removal adds one.
		void removing( sdk::CBaseEntityList& list, std::int32_t slot ) noexcept;
		void slot_serial_command( const sdk::CCommand& command );

		VmtHook                               m_on_remove;
		std::atomic_bool                      m_prevent{ };
		std::atomic_bool                      m_custom{ };
		std::array< request_t, max_requests > m_requests{ };
		std::size_t                           m_request_count{ };
		std::uint32_t                         m_prevented{ };
		std::uint32_t                         m_customized{ };
	};

}
