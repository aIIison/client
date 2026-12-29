#pragma once

#include "function.h"
#include "game_modules.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace p2sr::sdk {

	class CBaseEntity;
	class IHandleEntity;

	// the server's entity list (the public SDK's entitylist_base.h; docs/re/server_fixes.md). an entity handle
	// is a slot in its low 16 bits, and that slot's serial number above them.
	inline constexpr std::int32_t  NUM_ENT_ENTRIES{ 0x2000 };
	inline constexpr std::uint32_t ENT_ENTRY_MASK{ 0xffff };
	inline constexpr std::uint32_t INVALID_EHANDLE_INDEX{ 0xffffffffu };

	// what a serial number wraps at.
	inline constexpr std::int32_t SERIAL_MASK{ 0x7fff };

	// a handle as a networked value: an index of MAX_EDICT_BITS (server/edict.h), then a few bits of the serial
	// number. and the one of no entity (const.h).
	inline constexpr std::size_t   NUM_NETWORKED_EHANDLE_SERIAL_NUMBER_BITS{ 10 };
	inline constexpr std::size_t   NUM_NETWORKED_EHANDLE_BITS{ 21 };
	inline constexpr std::uint32_t INVALID_NETWORKED_EHANDLE_VALUE{ ( 1u << NUM_NETWORKED_EHANDLE_BITS ) - 1 };

	struct CEntInfo {
		CBaseEntity* m_pEntity;
		std::int32_t m_SerialNumber;
		CEntInfo*    m_pPrev;
		CEntInfo*    m_pNext;
		const char*  m_iName;
		const char*  m_iClassName;
	};

	struct CBaseEntityList {
		void*    m_vmt;
		CEntInfo m_EntPtrArray[ NUM_ENT_ENTRIES ];

		// the entity behind a handle; null for a stale or no handle.
		CBaseEntity* LookupEntity( std::uint32_t handle ) const noexcept {
			const std::uint32_t slot = handle & ENT_ENTRY_MASK;
			if( handle == INVALID_EHANDLE_INDEX || slot >= NUM_ENT_ENTRIES )
				return nullptr;

			const CEntInfo& info = m_EntPtrArray[ slot ];

			return static_cast< std::uint32_t >( info.m_SerialNumber ) == handle >> 16 ? info.m_pEntity : nullptr;
		}
	};

	static_assert( offsetof( CEntInfo, m_SerialNumber ) == 0x04, "CEntInfo ABI changed" );
	static_assert( sizeof( CEntInfo ) == 0x18, "CEntInfo ABI changed" );
	static_assert( offsetof( CBaseEntityList, m_EntPtrArray ) == 0x04, "CBaseEntityList ABI changed" );

	// an entity handle as an argument. its own copy constructor decides how it is passed: MSVC puts it in the
	// argument's place like a plain number, GCC passes a hidden pointer to a copy the caller made.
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

	// the server's list itself.
	struct CGlobalEntityList : CBaseEntityList {
		// the list calls it just before a removal adds one to the slot's serial. it is in no other class's table.
		static inline Function< void( CGlobalEntityList* list, IHandleEntity* entity, CBaseHandle handle ) > OnRemoveEntity{
		    server,
		    "55 8B EC 56 8B F1 8B 4D 08 8B 01 8B 50 14",
		    "53 83 EC 08 8B 44 24 14 8B 5C 24 10 8B 10 8B 52 18",
		};
	};

}
