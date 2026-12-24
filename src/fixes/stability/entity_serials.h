#pragma once

#include "abi.h"
#include "console_commands.h"
#include "engine/trace.h"
#include "sdk.h"
#include "server/entity_list.h"
#include "typed_hook.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// a slot of the server's entity list counts its removals in a 15-bit serial number
	// (docs/re/server_fixes.md).
	inline constexpr std::int32_t entity_serial_mask{ 0x7fff };

	// at this serial a handle to the slot's entity is misread: entity handle misinterpretation (EHM).
	inline constexpr std::int32_t ehm_serial{ 0x4000 };

	// the serial to store in a slot just before the game's removal adds one to it. with a custom serial,
	// the one before it, so the slot ends there. with prevent, one more when the removal would reach
	// ehm_serial, so the slot skips it. else the serial as it is.
	std::int32_t serial_before_removal( std::int32_t serial, bool prevent, bool custom,
	                                    std::int32_t custom_serial ) noexcept;

	// a whole number from 0 to maximum, for the command's arguments: digits only, and at most nine, which always fit.
	bool parse_bounded( const char* text, std::int32_t maximum, std::int32_t& value ) noexcept;

	// prevent_ehm and custom_ehm (docs/re/server_fixes.md): the server's entity list calls OnRemoveEntity just before a
	// removal adds one to the slot's serial, so its vtable slot is replaced. prevent_ehm skips 16384, so EHM can't
	// happen; custom_ehm, a practice tool, sets the serial p2sr_slot_serial asked for. game thread only.
	class EntitySerials {
	public:
		// how many requests can wait at once.
		static constexpr std::size_t max_requests{ 16 };

		EntitySerials( ) = default;
		~EntitySerials( );
		EntitySerials( const EntitySerials& )            = delete;
		EntitySerials& operator=( const EntitySerials& ) = delete;

		// replaces the vtable slot and adds p2sr_slot_serial. false, changing nothing, when the signature doesn't
		// match.
		bool install( ConsoleCommandRegistry& commands );
		void remove( );

		void set_prevent( bool enabled ) noexcept {
			m_prevent.store( enabled, std::memory_order_relaxed );
		}

		// off, as in run mode, drops every request.
		void set_custom( bool enabled ) noexcept;

		bool installed( ) const noexcept {
			return m_OnRemoveEntity.installed( );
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
		struct request_t {
			std::int32_t m_slot{ -1 };
			std::int32_t m_serial{ };
		};

		static void OnRemoveEntity( sdk::CGlobalEntityList* list, sdk::IHandleEntity* entity, sdk::CBaseHandle handle );
		static void P2SR_CDECL SlotSerialCommand( const sdk::CCommand& command );

		static EntitySerials*                                                                        m_instance;
		static inline Hook< void( sdk::CGlobalEntityList*, sdk::IHandleEntity*, sdk::CBaseHandle ) > m_OnRemoveEntity;

		// sets the slot's serial, before the game's removal adds one.
		void removing( sdk::CBaseEntityList& list, std::int32_t slot ) noexcept;
		void slot_serial_command( const sdk::CCommand& command );

		std::atomic_bool                      m_prevent{ };
		std::atomic_bool                      m_custom{ };
		std::array< request_t, max_requests > m_requests{ };
		std::size_t                           m_request_count{ };
		std::uint32_t                         m_prevented{ };
		std::uint32_t                         m_customized{ };
	};

}
