#pragma once

#include "abi.h"
#include "console_commands.h"
#include "hook.h"
#include "portal2_context.h"
#include "sdk.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace p2sr {

	// the server's entity list (docs/re/server_fixes.md): 8192 slots
	// (NUM_ENT_ENTRIES), a handle holds its slot in the low 16 bits, and a
	// slot's serial number counts its removals in 15 bits.
	inline constexpr std::int32_t  entity_slot_count{ 0x2000 };
	inline constexpr std::uint32_t entity_handle_slot_mask{ 0xffff };
	inline constexpr std::int32_t  entity_serial_mask{ 0x7fff };

	// the serial at which a handle to the slot's entity is misread: entity
	// handle misinterpretation (EHM).
	inline constexpr std::int32_t ehm_serial{ 0x4000 };

	// a CBaseHandle argument, shaped like the game's: one 32-bit value and a
	// user-written copy constructor. that constructor decides how the class
	// is passed, so each compiler passes this one as it passes the game's:
	// MSVC in the argument's stack slot, as a plain 32-bit value; GCC (the
	// Itanium C++ ABI, a class that isn't trivially copyable) as a hidden
	// pointer to a copy the caller made (docs/re/server_fixes.md).
	struct entity_handle_t {
		std::uint32_t m_value{ };

		explicit entity_handle_t( std::uint32_t value ) noexcept
		    : m_value( value ) {
		}
		entity_handle_t( const entity_handle_t& other ) noexcept
		    : m_value( other.m_value ) {
		}
		entity_handle_t& operator=( const entity_handle_t& ) = delete;
	};

	static_assert( sizeof( entity_handle_t ) == 4 && !std::is_trivially_copy_constructible_v< entity_handle_t >,
	               "entity_handle_t is passed as the game passes CBaseHandle" );

	// the serial to store in a slot just before the game's removal adds one
	// to it (and masks it): custom_serial's predecessor when a custom serial
	// is asked for, so the slot ends at custom_serial; else, with prevent,
	// one more when the removal would reach ehm_serial, so the slot skips
	// it; else the serial as it is. Pure, for the tests.
	std::int32_t serial_before_removal( std::int32_t serial, bool prevent, bool custom, std::int32_t custom_serial ) noexcept;

	// a strict whole number in [minimum, maximum], for the command's
	// arguments. Pure, for the tests.
	bool parse_bounded( const char* text, std::int32_t minimum, std::int32_t maximum, std::int32_t& value ) noexcept;

	// prevent_ehm and custom_ehm (#547, docs/re/server_fixes.md), both in the
	// server's entity list, whose OnRemoveEntity runs just before a removal
	// adds one to the slot's serial number. the vtable slot is replaced:
	// - prevent_ehm: a slot whose serial would reach 16384 skips to 16385,
	//   so EHM can't happen (SourceAutoRecord's sar_prevent_ehm);
	// - custom_ehm, a practice tool: p2sr_slot_serial <slot> <serial> (the
	//   Set slot serial key's command) asks that the slot's serial become
	//   serial the next time its entity is removed, so the entity after it
	//   has that serial and EHM can be set up on purpose (SAR's
	//   sar_ent_slot_serial). switching the row off, as run mode does,
	//   drops every request.
	// off, the replacement only forwards. only the host's server changes.
	// everything on the server's thread (the game thread).
	class EntitySerials {
	public:
		// requests waiting for their slot's removal at once.
		static constexpr std::size_t max_requests{ 16 };

		EntitySerials( ) = default;
		~EntitySerials( );
		EntitySerials( const EntitySerials& )            = delete;
		EntitySerials& operator=( const EntitySerials& ) = delete;

		// replaces CGlobalEntityList::OnRemoveEntity in its vtable and adds
		// p2sr_slot_serial; false, changing nothing, when the signature isn't
		// on this OS or doesn't match.
		bool install( const portal2_modules_t& modules, ConsoleCommandRegistry& commands );
		void remove( );

		void set_prevent( bool enabled ) noexcept {
			m_prevent.store( enabled, std::memory_order_relaxed );
		}

		// off drops every request.
		void set_custom( bool enabled ) noexcept;

		bool installed( ) const noexcept {
			return m_on_remove.installed( );
		}

		// serials kept off 16384, and custom serials set, so far.
		std::uint32_t prevented_count( ) const noexcept {
			return m_prevented;
		}

		std::uint32_t custom_count( ) const noexcept {
			return m_customized;
		}

		// asks for slot's serial to become serial at its next removal, in
		// place of an earlier request for the slot. false when custom_ehm is
		// off or max_requests wait already.
		bool request( std::int32_t slot, std::int32_t serial ) noexcept;

	private:
		// OnRemoveEntity( IHandleEntity*, CBaseHandle ).
		using on_remove_fn_t = void( P2SR_THISCALL* )( void* list, void* entity, entity_handle_t handle );

		struct request_t {
			std::int32_t m_slot{ -1 };
			std::int32_t m_serial{ };
		};

		static void P2SR_THISCALL_HOOK OnRemoveEntity( void* list P2SR_EDX, void* entity, entity_handle_t handle );
		static void P2SR_CDECL         SlotSerialCommand( const sdk::CCommand& command );

		static EntitySerials* m_instance;

		// the slot's serial, before the game's removal adds one.
		void removing( std::uint8_t* list, std::int32_t slot ) noexcept;
		void slot_serial_command( const sdk::CCommand& command );

		VmtHook                               m_on_remove;
		std::atomic_bool                      m_prevent{ };
		std::atomic_bool                      m_custom{ };
		std::array< request_t, max_requests > m_requests{ };
		std::size_t                           m_request_count{ };
		std::uint32_t                         m_prevented{ };
		std::uint32_t                         m_customized{ };
		std::ptrdiff_t                        m_infos{ };
		std::ptrdiff_t                        m_info_size{ };
		std::ptrdiff_t                        m_info_serial{ };
	};

}
