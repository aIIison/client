#pragma once

#include "engine/trace.h"
#include "feature.h"
#include "server/entity_list.h"
#include "typed_hook.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {
	namespace sdk {
		class CCommand;
	}

	// a slot of the server's entity list counts its removals in a serial number. at this one a handle to the slot's
	// entity is misread: entity handle misinterpretation (EHM; docs/re/server_fixes.md).
	inline constexpr std::int32_t ehm_serial{ 0x4000 };

	// the serial to store in a slot just before the game's removal adds one to it. with a custom serial,
	// the one before it, so the slot ends there. with prevent, one more when the removal would reach
	// ehm_serial, so the slot skips it. else the serial as it is.
	std::int32_t serial_before_removal( std::int32_t serial, bool prevent, bool custom,
	                                    std::int32_t custom_serial ) noexcept;

	// a whole number from 0 to maximum, for p2sr_slot_serial's arguments: digits only, at most nine, which always fit.
	bool parse_bounded( const char* text, std::int32_t maximum, std::int32_t& value ) noexcept;

	// what prevent_ehm and custom_ehm do to the serials (docs/re/server_fixes.md): the server's entity list calls
	// OnRemoveEntity just before a removal adds one to the slot's serial, so its vtable slot is replaced. game thread
	// only.
	class EntitySerials {
	public:
		// how many requests can wait at once.
		static constexpr std::size_t max_requests{ 16 };

		EntitySerials( ) = default;
		~EntitySerials( );
		EntitySerials( const EntitySerials& )            = delete;
		EntitySerials& operator=( const EntitySerials& ) = delete;

		// replaces the vtable slot. false, changing nothing, when the signature doesn't match.
		bool install( );
		void remove( );

		void set_prevent( bool enabled ) noexcept {
			m_prevent.store( enabled, std::memory_order_relaxed );
		}

		// off, as in run mode, drops every request.
		void set_custom( bool enabled ) noexcept;

		bool custom( ) const noexcept {
			return m_custom.load( std::memory_order_relaxed );
		}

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

		// told of each serial that was asked for, as its slot gets it.
		using applied_fn_t = void ( * )( void* context, std::int32_t slot, std::int32_t serial );
		void set_applied_listener( applied_fn_t listener, void* context ) noexcept {
			m_applied         = listener;
			m_applied_context = context;
		}

		// asks for the slot's serial after its next removal, in place of an earlier request for it. false
		// when custom_ehm is off or max_requests wait already.
		bool request( std::int32_t slot, std::int32_t serial ) noexcept;

		// sets the slot's serial, before the game's removal adds one.
		void removing( sdk::CBaseEntityList& list, std::int32_t slot ) noexcept;

	private:
		struct request_t {
			std::int32_t m_slot{ -1 };
			std::int32_t m_serial{ };
		};

		static void OnRemoveEntity( sdk::CGlobalEntityList* list, sdk::IHandleEntity* entity, sdk::CBaseHandle handle );

		static EntitySerials*                                                                        m_instance;
		static inline Hook< void( sdk::CGlobalEntityList*, sdk::IHandleEntity*, sdk::CBaseHandle ) > m_OnRemoveEntity;

		std::atomic_bool                      m_prevent{ };
		std::atomic_bool                      m_custom{ };
		std::array< request_t, max_requests > m_requests{ };
		std::size_t                           m_request_count{ };
		std::uint32_t                         m_prevented{ };
		std::uint32_t                         m_customized{ };
		applied_fn_t                          m_applied{ };
		void*                                 m_applied_context{ };
	};

	// prevent_ehm: the serials skip 16384, so EHM can't happen. it owns what both rows use.
	class PreventEhm : public Feature< PreventEhm > {
	public:
		PreventEhm( );

		void install( ) override;
		void remove( ) override;
		void set_enabled( bool on ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;

		EntitySerials& serials( ) noexcept {
			return m_serials;
		}

	private:
		EntitySerials m_serials;
	};

	// custom_ehm, a practice tool: sets the serial p2sr_slot_serial asked for.
	class CustomEhm : public Feature< CustomEhm > {
	public:
		CustomEhm( );

		void install( ) override;
		void set_enabled( bool on ) override;

		std::string detail( ) const override;
		void        report( Report& report ) const override;

	private:
		// p2sr_slot_serial <slot> <serial>, which the Set slot serial key runs (practice/practice_actions.cpp).
		static void slot_serial_command( const sdk::CCommand& command );
	};

}
