#pragma once

#include "abi.h"
#include "detour.h"
#include "game_state.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// FL_EDICT_FULL in an edict's m_fStateFlags: the edict belongs to a whole
	// server entity, not only a networkable.
	inline constexpr std::uint32_t edict_full_flag{ 1u << 2 };

	// the entity classes that are big to send but seldom change: dynamic
	// props, the physics shadows of their bones, and the portal bumpers.
	inline constexpr const char* heavy_entity_classes[]{
	    "prop_dynamic",
	    "phys_bone_follower",
	    "func_portal_bumper",
	};

	// whether an entity is always sent: a whole server entity (edict_flags
	// holds FL_EDICT_FULL) of one of heavy_entity_classes. Pure, for the tests.
	bool heavy_entity( std::uint32_t edict_flags, const char* class_name ) noexcept;

	// whether heavy entities skip the PVS test: the row is on and this game
	// hosts coop, so its player is blue (Atlas; the coop host always is). off
	// in single player and as orange, the guest, whose game runs no server.
	// Pure, for the tests.
	bool heavy_entities_active( bool enabled, coop_role_t role ) noexcept;

	// send_heavy_entities (#547, docs/re/server_fixes.md): the server sends a
	// heavy entity to every client all the time, instead of only while it is
	// in the client's PVS. otherwise a coop partner who turns a corner gets
	// many of them at once, and the burst is the lag spike SourceAutoRecord's
	// sar_always_transmit_heavy_ents fixes. not a choice: always on, but only
	// while this game hosts coop as blue (heavy_entities_active). the
	// server's PVS test is detoured: while active it answers yes for a heavy
	// entity, and asks the game for every other; otherwise it only forwards.
	// only the host's server changes, and only what it sends, never what
	// happens. everything on the server's thread (the game thread).
	class HeavyEntities {
	public:
		HeavyEntities( ) = default;
		~HeavyEntities( );
		HeavyEntities( const HeavyEntities& )            = delete;
		HeavyEntities& operator=( const HeavyEntities& ) = delete;

		// detours CServerNetworkProperty::IsInPVS in the server; false,
		// changing nothing, when the signature isn't on this OS or doesn't
		// match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// our side of the session, each frame.
		void set_role( coop_role_t role ) noexcept {
			m_role.store( role, std::memory_order_relaxed );
		}

		bool active( ) const noexcept {
			return heavy_entities_active( m_enabled.load( std::memory_order_relaxed ), m_role.load( std::memory_order_relaxed ) );
		}

		bool installed( ) const noexcept {
			return m_in_pvs.installed( );
		}

		// heavy entities sent outside a client's PVS so far.
		std::uint64_t sent_count( ) const noexcept {
			return m_sent.load( std::memory_order_relaxed );
		}

	private:
		// IsInPVS( const CCheckTransmitInfo* ).
		using in_pvs_fn_t = bool( P2SR_THISCALL* )( void* property, const void* info );

		static bool P2SR_THISCALL_HOOK IsInPVS( void* property P2SR_EDX, const void* info );

		static HeavyEntities* m_instance;
		// a detour's trampoline outlives a remove( ) that another tool's
		// later patch keeps in place.
		static std::atomic< in_pvs_fn_t > m_original;

		// the property's server entity is heavy; reads only, on the server.
		bool heavy( const void* property ) const noexcept;

		Detour                       m_in_pvs;
		std::atomic_bool             m_enabled{ };
		std::atomic< coop_role_t >   m_role{ coop_role_t::none };
		std::atomic< std::uint64_t > m_sent{ };
		std::ptrdiff_t               m_edict_offset{ };
		std::ptrdiff_t               m_class_name_offset{ };
		std::size_t                  m_base_entity_slot{ };
	};

}
