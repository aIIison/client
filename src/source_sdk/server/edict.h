#pragma once

#include "interface.h"
#include "server/entities.h"
#include "server/global_vars.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the most networked entities there are, the world among them, and the bits of an index of one (const.h).
	inline constexpr std::size_t MAX_EDICT_BITS{ 11 };
	inline constexpr std::size_t MAX_EDICTS{ 1u << MAX_EDICT_BITS };

	class IServerUnknown final : public Interface {
	public:
		using VirtualDtor::Virtual;

		union {
			Virtual< CBaseEntity*( ), 5 > GetBaseEntity;
		};
	};
	static_assert( sizeof( IServerUnknown ) == 1, "nothing may stand before a Virtual" );

	// edict_t: the public SDK's CBaseEdict (edict.h).
	struct edict_t {
		std::uint32_t   m_fStateFlags;
		std::int32_t    m_NetworkSerialNumber;
		void*           m_pNetworkable;
		IServerUnknown* m_pUnk;
	};

	static_assert( offsetof( edict_t, m_pUnk ) == 0x0c, "edict_t ABI changed" );
	static_assert( sizeof( edict_t ) == 0x10, "edict_t ABI changed" );

	// m_fStateFlags bits (edict.h): the edict is free, or it belongs to a whole server entity and not only a
	// networkable.
	inline constexpr std::uint32_t FL_EDICT_FREE{ 1u << 1 };
	inline constexpr std::uint32_t FL_EDICT_FULL{ 1u << 2 };

	// when it is sent: always, never, or while the client can see it.
	inline constexpr std::uint32_t FL_EDICT_ALWAYS{ 1u << 3 };
	inline constexpr std::uint32_t FL_EDICT_DONTSEND{ 1u << 4 };
	inline constexpr std::uint32_t FL_EDICT_PVSCHECK{ 1u << 5 };

	// the entity in one edict: null for an index out of range, a free edict or one without an entity. only
	// while the server runs.
	inline CBaseEntity* edict_entity( const CGlobalVars& globals, std::int32_t index ) noexcept {
		if( !globals.pEdicts || index < 0 || index >= globals.maxEntities )
			return nullptr;

		const edict_t& edict = globals.pEdicts[ index ];
		if( edict.m_fStateFlags & FL_EDICT_FREE || !edict.m_pUnk )
			return nullptr;

		CBaseEntity* const entity = edict.m_pUnk->GetBaseEntity( );
		if( entity )
			entity->find_fields( );

		return entity;
	}

	// the same for an edict that is a player's.
	inline CBasePlayer* edict_player( const CGlobalVars& globals, std::int32_t index ) noexcept {
		auto* const player = static_cast< CBasePlayer* >( edict_entity( globals, index ) );
		if( player )
			player->find_fields( );

		return player;
	}

}
