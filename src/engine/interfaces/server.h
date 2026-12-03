#pragma once

#include "interface.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the server's CGlobalVars, as the public Alien Swarm SDK lays it out
	// (globalvars_base.h, edict.h). Portal 2 reads tickcount at 0x18 and
	// pEdicts at 0x58 itself, which pins the layout (docs/re/engine_events.md).
	struct server_globals_t {
		float         m_real_time;
		std::int32_t  m_frame_count;
		float         m_absolute_frame_time;
		float         m_cur_time;
		float         m_frame_time;
		std::int32_t  m_max_clients;
		std::int32_t  m_tick_count;
		float         m_interval_per_tick;
		float         m_interpolation_amount;
		std::int32_t  m_sim_ticks_this_frame;
		std::int32_t  m_network_protocol;
		void*         m_save_data;
		bool          m_client;
		std::int32_t  m_timestamp_networking_base;
		std::int32_t  m_timestamp_randomize_window;
		const char*   m_map_name;
		std::int32_t  m_map_version;
		const char*   m_start_spot;
		std::int32_t  m_load_type;
		bool          m_map_load_failed;
		bool          m_deathmatch;
		bool          m_coop;
		bool          m_teamplay;
		std::int32_t  m_max_entities;
		std::int32_t  m_server_count;
		std::uint8_t* m_edicts;
	};

	// the client's CGlobalVarsBase is the first part of the same layout.
	using client_globals_t = server_globals_t;

	static_assert( offsetof( server_globals_t, m_tick_count ) == 0x18, "CGlobalVarsBase ABI changed" );
	static_assert( offsetof( server_globals_t, m_map_name ) == 0x3c, "CGlobalVars ABI changed" );
	static_assert( offsetof( server_globals_t, m_edicts ) == 0x58, "CGlobalVars ABI changed" );

	// edict_t: the public SDK's CBaseEdict, 16 bytes in a 32-bit build.
	inline constexpr std::size_t   edict_size{ 16 };
	inline constexpr std::size_t   edict_unknown_offset{ 12 };  // IServerUnknown* m_pUnk
	inline constexpr std::uint32_t edict_free_flag{ 1u << 1 };  // FL_EDICT_FREE in m_fStateFlags

	// IServerUnknown::GetBaseEntity's slot differs between compilers, so it
	// is in engine_signatures_t (server_unknown_get_base_entity_slot).

	// the entity in one edict: null for an index out of range, a free edict
	// or one without an entity. only while the server runs.
	inline void* edict_entity( const server_globals_t& globals, std::int32_t index, std::size_t get_base_entity_slot ) noexcept {
		if( !globals.m_edicts || index < 0 || index >= globals.m_max_entities || !get_base_entity_slot )
			return nullptr;

		const Address edict{ globals.m_edicts + static_cast< std::size_t >( index ) * edict_size };
		if( edict.at< std::uint32_t >( 0 ) & edict_free_flag )
			return nullptr;

		void* unknown = edict.at< void* >( edict_unknown_offset );
		return unknown ? call_virtual< void* >( unknown, get_base_entity_slot ) : nullptr;
	}

	// CUserCmd, the public SDK's layout (usercmd.h): a vtable, then
	// command_number, tick_count, viewangles, forwardmove, sidemove, upmove
	// and buttons. Portal 2's CPlayerInfo::GetLastUserCommand copies these
	// fields from the same offsets (docs/re/engine_events.md).
	inline constexpr std::size_t user_command_number{ 0x04 };
	inline constexpr std::size_t user_command_view_angles{ 0x0c };
	inline constexpr std::size_t user_command_forward_move{ 0x18 };
	inline constexpr std::size_t user_command_side_move{ 0x1c };
	inline constexpr std::size_t user_command_buttons{ 0x24 };
	// one CUserCmd in an array: the server's ProcessUsercmds steps its
	// commands by 0x60 bytes on Windows (docs/re/input_hud.md).
	inline constexpr std::size_t user_command_size{ 0x60 };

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
