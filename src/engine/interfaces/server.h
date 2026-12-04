#pragma once

#include "engine_signatures.h"
#include "interface.h"
#include "math_types.h"
#include "tier1.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	struct edict_t;

	// the server's CGlobalVars, as the public Alien Swarm SDK lays it out
	// (globalvars_base.h, edict.h). Portal 2 reads tickcount at 0x18 and
	// pEdicts at 0x58 itself, which pins the layout (docs/re/engine_events.md).
	struct server_globals_t {
		float        m_real_time;
		std::int32_t m_frame_count;
		float        m_absolute_frame_time;
		float        m_cur_time;
		float        m_frame_time;
		std::int32_t m_max_clients;
		std::int32_t m_tick_count;
		float        m_interval_per_tick;
		float        m_interpolation_amount;
		std::int32_t m_sim_ticks_this_frame;
		std::int32_t m_network_protocol;
		void*        m_save_data;
		bool         m_client;
		std::int32_t m_timestamp_networking_base;
		std::int32_t m_timestamp_randomize_window;
		const char*  m_map_name;
		std::int32_t m_map_version;
		const char*  m_start_spot;
		std::int32_t m_load_type;
		bool         m_map_load_failed;
		bool         m_deathmatch;
		bool         m_coop;
		bool         m_teamplay;
		std::int32_t m_max_entities;
		std::int32_t m_server_count;
		edict_t*     m_edicts;
	};

	// the client's CGlobalVarsBase is the first part of the same layout.
	using client_globals_t = server_globals_t;

	static_assert( offsetof( server_globals_t, m_tick_count ) == 0x18, "CGlobalVarsBase ABI changed" );
	static_assert( offsetof( server_globals_t, m_map_name ) == 0x3c, "CGlobalVars ABI changed" );
	static_assert( offsetof( server_globals_t, m_edicts ) == 0x58, "CGlobalVars ABI changed" );

	// CUserCmd, the public SDK's layout (usercmd.h). Portal 2's
	// CPlayerInfo::GetLastUserCommand copies these fields from the same
	// offsets (docs/re/engine_events.md), and the server's ProcessUsercmds
	// steps its commands by 0x60 bytes (docs/re/input_hud.md).
	struct CUserCmd {
		void*         m_vmt;
		std::int32_t  command_number;
		std::int32_t  tick_count;
		vec3_t        viewangles;
		float         forwardmove;
		float         sidemove;
		float         upmove;
		std::uint32_t buttons;
		std::uint8_t  m_unknown_28[ 0x38 ];
	};

	static_assert( offsetof( CUserCmd, command_number ) == 0x04, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, viewangles ) == 0x0c, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, forwardmove ) == 0x18, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, buttons ) == 0x24, "CUserCmd ABI changed" );
	static_assert( sizeof( CUserCmd ) == 0x60, "CUserCmd ABI changed" );

	// one packet of commands waiting for the player's PhysicsSimulate (the
	// public SDK's player.h; docs/re/coop_spawn.md).
	struct CCommandContext {
		utl_vector_t< CUserCmd > cmds;
		std::int32_t             numcmds;
		std::int32_t             totalcmds;
		std::int32_t             dropped_packets;
		bool                     paused;
	};

	static_assert( offsetof( CCommandContext, numcmds ) == 0x14, "CCommandContext ABI changed" );
	static_assert( offsetof( CCommandContext, dropped_packets ) == 0x1c, "CCommandContext ABI changed" );
	static_assert( sizeof( CCommandContext ) == 0x24, "CCommandContext ABI changed" );

	// a server entity. GCC lays the class out differently, so every field and
	// slot is in engine_signatures_t; the accessors have the fields' names.
	class CBaseEntity : public Interface {
	public:
		const char* m_iClassname( ) noexcept {
			return field< const char* >( game::portal2_engine_signatures( ).entity_class_name );
		}

		std::uint32_t m_fFlags( ) noexcept {
			return field< std::uint32_t >( game::portal2_engine_signatures( ).entity_flags );
		}

		std::uint8_t m_lifeState( ) noexcept {
			return field< std::uint8_t >( game::portal2_engine_signatures( ).player_life_state );
		}

		std::int32_t& m_nNextThinkTick( ) noexcept {
			return field< std::int32_t >( game::portal2_engine_signatures( ).entity_next_think );
		}

		void Think( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).base_entity_think_slot );
		}
	};

	class CBaseCombatWeapon final : public CBaseEntity {
	public:
		// gives the owner's view model this weapon's model.
		void SetViewModel( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).weapon_set_view_model_slot );
		}
	};

	class CBasePlayer final : public CBaseEntity {
	public:
		std::uint32_t m_hActiveWeapon( ) noexcept {
			return field< std::uint32_t >( game::portal2_engine_signatures( ).player_active_weapon );
		}

		// the first view model's handle.
		std::uint32_t m_hViewModel( ) noexcept {
			return field< std::uint32_t >( game::portal2_engine_signatures( ).player_view_model );
		}

		std::int32_t& m_nTickBase( ) noexcept {
			return field< std::int32_t >( game::portal2_engine_signatures( ).player_tick_base );
		}

		bool& m_bGamePaused( ) noexcept {
			return field< bool >( game::portal2_engine_signatures( ).player_game_paused );
		}

		const utl_vector_t< CCommandContext >& m_CommandContext( ) noexcept {
			return field< utl_vector_t< CCommandContext > >( game::portal2_engine_signatures( ).player_command_context );
		}
	};

	class IServerUnknown final : public Interface {
	public:
		CBaseEntity* GetBaseEntity( ) {
			return call_virtual< CBaseEntity* >( this, game::portal2_engine_signatures( ).server_unknown_get_base_entity_slot );
		}
	};

	// edict_t: the public SDK's CBaseEdict (edict.h).
	struct edict_t {
		std::uint32_t   m_fStateFlags;
		std::int32_t    m_NetworkSerialNumber;
		void*           m_pNetworkable;
		IServerUnknown* m_pUnk;
	};

	static_assert( offsetof( edict_t, m_pUnk ) == 0x0c, "edict_t ABI changed" );
	static_assert( sizeof( edict_t ) == 0x10, "edict_t ABI changed" );

	// m_fStateFlags bits (edict.h): the edict is free, or it belongs to a whole
	// server entity and not only a networkable.
	inline constexpr std::uint32_t edict_free_flag{ 1u << 1 };
	inline constexpr std::uint32_t edict_full_flag{ 1u << 2 };

	// the entity in one edict: null for an index out of range, a free edict
	// or one without an entity. only while the server runs.
	inline CBaseEntity* edict_entity( const server_globals_t& globals, std::int32_t index ) noexcept {
		if( !globals.m_edicts || index < 0 || index >= globals.m_max_entities )
			return nullptr;

		const edict_t& edict = globals.m_edicts[ index ];
		return edict.m_fStateFlags & edict_free_flag || !edict.m_pUnk ? nullptr : edict.m_pUnk->GetBaseEntity( );
	}

	// what the server networks of an entity; only its edict (m_pPev).
	struct CServerNetworkProperty {
		std::uint8_t m_unknown_00[ 0xc ];
		edict_t*     m_pPev;
	};

	static_assert( offsetof( CServerNetworkProperty, m_pPev ) == 0x0c, "CServerNetworkProperty ABI changed" );

	// the server's entity list (the public SDK's entitylist_base.h;
	// docs/re/server_fixes.md): an entity handle is a slot in its low 16 bits
	// and that slot's serial number above them.
	inline constexpr std::int32_t  entity_slot_count{ 0x2000 };
	inline constexpr std::uint32_t entity_handle_slot_mask{ 0xffff };
	inline constexpr std::uint32_t invalid_entity_handle{ 0xffffffffu };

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
		CEntInfo m_EntPtrArray[ entity_slot_count ];

		// the entity behind a handle; null for a stale or no handle.
		CBaseEntity* LookupEntity( std::uint32_t handle ) const noexcept {
			const std::uint32_t slot = handle & entity_handle_slot_mask;
			if( handle == invalid_entity_handle || slot >= entity_slot_count )
				return nullptr;

			const CEntInfo& info = m_EntPtrArray[ slot ];
			return static_cast< std::uint32_t >( info.m_SerialNumber ) == handle >> 16 ? info.m_pEntity : nullptr;
		}
	};

	static_assert( offsetof( CEntInfo, m_SerialNumber ) == 0x04, "CEntInfo ABI changed" );
	static_assert( sizeof( CEntInfo ) == 0x18, "CEntInfo ABI changed" );
	static_assert( offsetof( CBaseEntityList, m_EntPtrArray ) == 0x04, "CBaseEntityList ABI changed" );

	// m_fFlags bits (const.h).
	inline constexpr std::uint32_t entity_flag_on_ground{ 1u << 0 };
	inline constexpr std::uint32_t entity_flag_ducking{ 1u << 1 };

	// ServerGameDLL005: the server's per-tick entry point.
	class IServerGameDLL final : public Interface {
	public:
		static constexpr const char* version{ "ServerGameDLL005" };
		static constexpr std::size_t game_frame_slot{ 4 };

		void** GameFrameSlot( ) noexcept {
			return method_slot( game_frame_slot );
		}
	};

	// PlayerInfoManager002: hands out the server's global variables.
	class IPlayerInfoManager final : public Interface {
	public:
		static constexpr const char* version{ "PlayerInfoManager002" };
		static constexpr std::size_t get_global_vars_slot{ 1 };

		server_globals_t* GetGlobalVars( ) {
			return call_virtual< server_globals_t* >( this, get_global_vars_slot );
		}
	};

	// the public SDK's fieldtype_t values a variant_t can carry (datamap.h).
	enum class field_type_t : std::int32_t {
		void_type      = 0,
		float_type     = 1,
		string_type    = 2,
		vector_type    = 3,
		integer_type   = 5,
		boolean_type   = 6,
		short_type     = 7,
		character_type = 8,
		color32_type   = 9,
		ehandle_type   = 13,
		position_type  = 15,
		time_type      = 16,
		tick_type      = 17,
	};

	// variant_t, the value an entity input carries: a 12-byte union, an
	// entity handle and the field type (the public SDK's variant_t.h).
	struct variant_t {
		union {
			bool         m_bool;
			const char*  m_string;
			std::int32_t m_integer;
			float        m_float;
			float        m_vector[ 3 ];
			std::uint8_t m_color[ 4 ];
		};
		std::uint32_t m_entity;
		field_type_t  m_type;
	};

	static_assert( sizeof( variant_t ) == 20, "variant_t ABI changed" );

}
