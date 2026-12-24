#pragma once

#include "game_state.h"
#include "server/network_property.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// the entity classes that are big to send but seldom change: dynamic props, the physics shadows of their bones,
	// and the portal bumpers.
	inline constexpr const char* heavy_entity_classes[]{
	    "prop_dynamic",
	    "phys_bone_follower",
	    "func_portal_bumper",
	};

	// whether an entity is always sent: a whole server entity (edict_flags holds FL_EDICT_FULL) of one of
	// heavy_entity_classes.
	bool heavy_entity( std::uint32_t edict_flags, const char* class_name ) noexcept;

	// whether heavy entities skip the PVS test: the row is on and this game hosts coop. off in single player and for
	// the guest, whose game runs no server.
	bool heavy_entities_active( bool enabled, coop_role_t role ) noexcept;

	// send_heavy_entities: the server sends a heavy entity to every client all the time (docs/re/server_fixes.md).
	// stock sends it only while in the client's PVS, so a coop partner who turns a corner gets many at once, a lag
	// spike. only what the host sends changes, never what happens. the server's thread.
	class HeavyEntities {
	public:
		HeavyEntities( ) = default;
		~HeavyEntities( );
		HeavyEntities( const HeavyEntities& )            = delete;
		HeavyEntities& operator=( const HeavyEntities& ) = delete;

		// false, changing nothing, when the server's PVS test isn't found.
		bool install( );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// our side of the session, each frame.
		void set_role( coop_role_t role ) noexcept {
			m_role.store( role, std::memory_order_relaxed );
		}

		bool active( ) const noexcept {
			return heavy_entities_active( m_enabled.load( std::memory_order_relaxed ),
			                              m_role.load( std::memory_order_relaxed ) );
		}

		bool installed( ) const noexcept {
			return m_in_pvs.installed( );
		}

		// heavy entities sent outside a client's PVS so far.
		std::uint64_t sent_count( ) const noexcept {
			return m_sent.load( std::memory_order_relaxed );
		}

	private:
		// CServerNetworkProperty::IsInPVS: while active it answers yes for a heavy entity; otherwise the game's own test
		// does.
		static bool on_in_pvs( sdk::CServerNetworkProperty* property, const void* info );

		// the property's server entity is heavy; reads only, on the server.
		bool heavy( const sdk::CServerNetworkProperty& property ) const noexcept;

		static HeavyEntities* m_instance;

		static inline Hook< bool( sdk::CServerNetworkProperty* property, const void* info ) > m_in_pvs;

		std::atomic_bool             m_enabled{ };
		std::atomic< coop_role_t >   m_role{ coop_role_t::none };
		std::atomic< std::uint64_t > m_sent{ };
	};

}
