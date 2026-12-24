#pragma once

#include "engine_signatures.h"
#include "entity_field.h"
#include "function.h"
#include "game_modules.h"
#include "game_state.h"
#include "interface.h"
#include "math_types.h"
#include "tier1.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace p2sr::sdk {

	class IHandleEntity;
	struct datamap_t;
	struct edict_t;

	// the server's CGlobalVars, as the public Alien Swarm SDK lays it out (globalvars_base.h, edict.h). Portal
	// 2 itself reads tickcount at 0x18 and pEdicts at 0x58, which pins the layout (docs/re/engine_events.md).
	struct CGlobalVars {
		float        realtime;
		std::int32_t framecount;
		float        absoluteframetime;
		float        curtime;
		float        frametime;
		std::int32_t maxClients;
		std::int32_t tickcount;
		float        interval_per_tick;
		float        interpolation_amount;
		std::int32_t simTicksThisFrame;
		std::int32_t network_protocol;
		void*        pSaveData;
		bool         m_bClient;
		std::int32_t nTimestampNetworkingBase;
		std::int32_t nTimestampRandomizeWindow;
		const char*  mapname;
		std::int32_t mapversion;
		const char*  startspot;
		std::int32_t eLoadType;
		bool         bMapLoadFailed;
		bool         deathmatch;
		bool         coop;
		bool         teamplay;
		std::int32_t maxEntities;
		std::int32_t serverCount;
		edict_t*     pEdicts;
	};

	// the client's CGlobalVarsBase is the first part of the same layout.
	using CGlobalVarsBase = CGlobalVars;

	static_assert( offsetof( CGlobalVars, tickcount ) == 0x18, "CGlobalVarsBase ABI changed" );
	static_assert( offsetof( CGlobalVars, mapname ) == 0x3c, "CGlobalVars ABI changed" );
	static_assert( offsetof( CGlobalVars, pEdicts ) == 0x58, "CGlobalVars ABI changed" );

	// CUserCmd, the public SDK's layout (usercmd.h) with Portal 2's own fields after it. how the game's code shows the
	// offsets: docs/re/engine_events.md for the first fields, docs/re/input_hud.md, "Supplying a player's commands",
	// for the rest.
	struct CUserCmd {
		void*         m_vmt;
		std::int32_t  command_number;
		std::int32_t  tick_count;
		vec3_t        viewangles;
		float         forwardmove;
		float         sidemove;
		float         upmove;
		std::uint32_t buttons;
		std::uint8_t  impulse;
		std::int32_t  weaponselect;
		std::int32_t  weaponsubtype;
		std::int32_t  random_seed;
		std::int16_t  mousedx;
		std::int16_t  mousedy;
		bool          hasbeenpredicted;
		std::int16_t  m_used;                       // the entity this command uses, as its client found it; 0 for none
		std::int16_t  m_used_through;               // the prop_portal it is used through; 0 for none
		std::uint8_t  m_unknown_42[ 0x60 - 0x42 ];  // Portal 2's other fields (+0x42 and +0x44), then head tracking
	};

	static_assert( offsetof( CUserCmd, command_number ) == 0x04, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, viewangles ) == 0x0c, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, forwardmove ) == 0x18, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, buttons ) == 0x24, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, impulse ) == 0x28, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, weaponselect ) == 0x2c, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, random_seed ) == 0x34, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, mousedx ) == 0x38, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, hasbeenpredicted ) == 0x3c, "CUserCmd ABI changed" );
	static_assert( offsetof( CUserCmd, m_used ) == 0x3e, "CUserCmd ABI changed" );
	static_assert( sizeof( CUserCmd ) == 0x60, "CUserCmd ABI changed" );

	// one packet of commands waiting for the player's PhysicsSimulate (the public SDK's player.h;
	// docs/re/coop_spawn.md).
	struct CCommandContext {
		CUtlVector< CUserCmd > cmds;
		std::int32_t           numcmds;
		std::int32_t           totalcmds;
		std::int32_t           dropped_packets;
		bool                   paused;
	};

	static_assert( offsetof( CCommandContext, numcmds ) == 0x14, "CCommandContext ABI changed" );
	static_assert( offsetof( CCommandContext, dropped_packets ) == 0x1c, "CCommandContext ABI changed" );
	static_assert( sizeof( CCommandContext ) == 0x24, "CCommandContext ABI changed" );

	// a server entity. GCC lays the class out differently and an update moves its fields, so each is looked up once, by
	// name, in the data map the server keeps for saving (docs/re/entity_fields.md). the accessors have the fields'
	// names, add only the offset, and may be used only for a field that was found.
	class CBaseEntity : public Interface {
	public:
		struct fields_t {
			entity_field_t< const char* >   m_iClassname;
			entity_field_t< const char* >   m_iName;
			entity_field_t< vector_t >      m_vecAbsOrigin;
			entity_field_t< vector_t >      m_vecAbsVelocity;
			entity_field_t< vector_t >      m_angAbsRotation;
			entity_field_t< vector_t >      m_vecMins;
			entity_field_t< vector_t >      m_vecMaxs;
			entity_field_t< vector_t >      m_vecViewOffset;
			entity_field_t< std::uint32_t > m_fFlags;
			entity_field_t< std::uint8_t >  m_lifeState;
			entity_field_t< std::uint8_t >  m_takedamage;
			entity_field_t< float >         m_flGravity;
			entity_field_t< std::int32_t >  m_nNextThinkTick;

			bool names_known( ) const noexcept {
				return m_iClassname.known( ) && m_iName.known( );
			}

			bool place_known( ) const noexcept {
				return m_vecAbsOrigin.known( ) && m_vecAbsVelocity.known( ) && m_angAbsRotation.known( );
			}

			bool box_known( ) const noexcept {
				return m_vecMins.known( ) && m_vecMaxs.known( );
			}

			// what a player's movement is read from.
			bool movement_known( ) const noexcept {
				return place_known( ) && m_fFlags.known( ) && m_lifeState.known( );
			}
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		// edict_entity does this for every entity it gives.
		void find_fields( ) noexcept {
			if( !m_looked )
				find_fields( GetDataDescMap( ) );
		}

		// map is any entity's.
		static void find_fields( const datamap_t* map ) noexcept;

		const char* m_iClassname( ) const noexcept {
			return m_fields.m_iClassname.of( this );
		}

		const char* m_iName( ) const noexcept {
			return m_fields.m_iName.of( this );
		}

		const vector_t& m_vecAbsOrigin( ) const noexcept {
			return m_fields.m_vecAbsOrigin.of( this );
		}

		const vector_t& m_vecAbsVelocity( ) const noexcept {
			return m_fields.m_vecAbsVelocity.of( this );
		}

		const vector_t& m_angAbsRotation( ) const noexcept {
			return m_fields.m_angAbsRotation.of( this );
		}

		// the collision box (m_Collision), in the entity's own axes.
		const vector_t& m_vecMins( ) const noexcept {
			return m_fields.m_vecMins.of( this );
		}

		const vector_t& m_vecMaxs( ) const noexcept {
			return m_fields.m_vecMaxs.of( this );
		}

		const vector_t& m_vecViewOffset( ) const noexcept {
			return m_fields.m_vecViewOffset.of( this );
		}

		std::uint32_t m_fFlags( ) const noexcept {
			return m_fields.m_fFlags.of( this );
		}

		std::uint8_t m_lifeState( ) const noexcept {
			return m_fields.m_lifeState.of( this );
		}

		std::uint8_t& m_takedamage( ) noexcept {
			return m_fields.m_takedamage.of( this );
		}

		float& m_flGravity( ) noexcept {
			return m_fields.m_flGravity.of( this );
		}

		std::int32_t& m_nNextThinkTick( ) noexcept {
			return m_fields.m_nNextThinkTick.of( this );
		}

		// null when its slot isn't known on this OS.
		const datamap_t* GetDataDescMap( ) {
			const std::size_t slot = game::portal2_engine_signatures( ).base_entity_get_data_desc_map_slot;
			return slot ? call_virtual< const datamap_t* >( this, slot ) : nullptr;
		}

		// a null pointer leaves that part as it is.
		void Teleport( const vector_t* origin, const vector_t* angles, const vector_t* velocity,
		               bool slow_high_accuracy ) {
			call_virtual< void, const vector_t*, const vector_t*, const vector_t*, bool >(
			    this, game::portal2_engine_signatures( ).base_entity_teleport_slot, origin, angles, velocity,
			    slow_high_accuracy );
		}

		void Think( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).base_entity_think_slot );
		}

	private:
		inline static fields_t m_fields;
		inline static bool     m_looked{ };
	};

	class CBaseCombatWeapon : public CBaseEntity {
	public:
		// gives the owner's view model this weapon's model.
		void SetViewModel( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).weapon_set_view_model_slot );
		}
	};

	class CWeaponPortalgun final : public CBaseCombatWeapon {
	public:
		struct fields_t {
			entity_field_t< std::uint8_t > m_iPortalLinkageGroupID;
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		void find_fields( ) noexcept {
			if( !m_looked )
				find_fields( GetDataDescMap( ) );
		}

		static void find_fields( const datamap_t* map ) noexcept;

		// the pair of the portals it fires.
		std::uint8_t m_iPortalLinkageGroupID( ) const noexcept {
			return m_fields.m_iPortalLinkageGroupID.of( this );
		}

	private:
		inline static fields_t m_fields;
		inline static bool     m_looked{ };
	};

	// the funnel a player is in: the count of the player's beams follows its handle (docs/re/map_triggers.md).
	struct tractor_beam_t {
		std::uint32_t m_handle;
		std::int32_t  m_count;
	};

	class CBasePlayer final : public CBaseEntity {
	public:
		// makes the view model with this number unless the player has it (docs/re/viewmodel.md). 1 is the offset of the
		// player's view model handles, 2 the server's entity list.
		static inline Function< void( CBasePlayer* player, std::int32_t index ) > CreateViewModel{
		    server,
		    "55 8B EC 53 8B 5D 08 57 8B F9 8B 84 9F [1: ? ? ? ?] 83 F8 FF 74 ? 8B 15 [2: ? ? ? ?] 8B C8 81 E1 FF FF 00 "
		    "00 8D 0C 49 8D 4C CA 04 C1 E8 10 39 41 04 75 ? 83 39 00 75 ? 56 6A 01 6A FF 68",
		    on_linux( "56 8B 35 [2: ? ? ? ?] 53 8B 4C 24 0C 8B 5C 24 10 8B 84 99 [1: ? ? ? ?] 83 F8 FF 74 ? 0F B7 D0 "
		              "C1 E8 10 8D 14 52 8D 14 D6 39 42 08 75 ? 8B 42 04 85 C0 74 ? 5B 5E C3" ) };

		struct fields_t {
			entity_field_t< std::uint32_t >  m_hActiveWeapon;
			entity_field_t< std::uint32_t >  m_hViewModel;
			entity_field_t< std::int32_t >   iNumPortalsPlaced;
			entity_field_t< tractor_beam_t > m_hTractorBeam;
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		// edict_player does this for every player it gives.
		void find_fields( ) noexcept {
			if( !m_looked )
				find_fields( GetDataDescMap( ) );
		}

		static void find_fields( const datamap_t* map ) noexcept;

		std::uint32_t m_hActiveWeapon( ) const noexcept {
			return m_fields.m_hActiveWeapon.of( this );
		}

		// the first view model's handle.
		std::uint32_t m_hViewModel( ) const noexcept {
			return m_fields.m_hViewModel.of( this );
		}

		// the portals placed statistic of this level (m_StatsThisLevel).
		std::int32_t iNumPortalsPlaced( ) const noexcept {
			return m_fields.iNumPortalsPlaced.of( this );
		}

		const tractor_beam_t& m_hTractorBeam( ) const noexcept {
			return m_fields.m_hTractorBeam.of( this );
		}

		// the data map doesn't have the rest, so their offsets are in engine_signatures_t.

		const CUserCmd& m_LastCmd( ) noexcept {
			return field< CUserCmd >( game::portal2_engine_signatures( ).player_last_command );
		}

		std::int32_t& m_nTickBase( ) noexcept {
			return field< std::int32_t >( game::portal2_engine_signatures( ).player_tick_base );
		}

		bool& m_bGamePaused( ) noexcept {
			return field< bool >( game::portal2_engine_signatures( ).player_game_paused );
		}

		const CUtlVector< CCommandContext >& m_CommandContext( ) noexcept {
			return field< CUtlVector< CCommandContext > >( game::portal2_engine_signatures( ).player_command_context );
		}

	private:
		inline static fields_t m_fields;
		inline static bool     m_looked{ };
	};

	class CProp_Portal final : public CBaseEntity {
	public:
		struct fields_t {
			entity_field_t< std::uint8_t > m_iLinkageGroupID;
			entity_field_t< std::uint8_t > m_bIsPortal2;
			entity_field_t< std::uint8_t > m_bActivated;
			entity_field_t< vector_t >     m_vDelayedPosition;

			bool pair_known( ) const noexcept {
				return m_iLinkageGroupID.known( ) && m_bIsPortal2.known( ) && m_bActivated.known( );
			}

			bool placement_known( ) const noexcept {
				return m_bIsPortal2.known( ) && m_vDelayedPosition.known( );
			}
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		void find_fields( ) noexcept {
			if( !m_looked )
				find_fields( GetDataDescMap( ) );
		}

		static void find_fields( const datamap_t* map ) noexcept;

		std::uint8_t m_iLinkageGroupID( ) const noexcept {
			return m_fields.m_iLinkageGroupID.of( this );
		}

		// the second portal of a pair.
		bool m_bIsPortal2( ) const noexcept {
			return m_fields.m_bIsPortal2.of( this ) != 0;
		}

		bool m_bActivated( ) const noexcept {
			return m_fields.m_bActivated.of( this ) != 0;
		}

		// where the placement put the portal.
		const vector_t& m_vDelayedPosition( ) const noexcept {
			return m_fields.m_vDelayedPosition.of( this );
		}

	private:
		inline static fields_t m_fields;
		inline static bool     m_looked{ };
	};

	class IServerUnknown final : public Interface {
	public:
		CBaseEntity* GetBaseEntity( ) {
			return call_virtual< CBaseEntity* >(
			    this, game::portal2_engine_signatures( ).server_unknown_get_base_entity_slot );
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

	// m_fStateFlags bits (edict.h): the edict is free, or it belongs to a whole server entity and not only a
	// networkable.
	inline constexpr std::uint32_t edict_free_flag{ 1u << 1 };
	inline constexpr std::uint32_t edict_full_flag{ 1u << 2 };

	// the entity in one edict: null for an index out of range, a free edict or one without an entity. only
	// while the server runs.
	inline CBaseEntity* edict_entity( const CGlobalVars& globals, std::int32_t index ) noexcept {
		if( !globals.pEdicts || index < 0 || index >= globals.maxEntities )
			return nullptr;

		const edict_t& edict = globals.pEdicts[ index ];
		if( edict.m_fStateFlags & edict_free_flag || !edict.m_pUnk )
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

	// the server's entity list (the public SDK's entitylist_base.h; docs/re/server_fixes.md). an entity handle
	// is a slot in its low 16 bits, and that slot's serial number above them.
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
		static inline Function< void( CGlobalEntityList* list, IHandleEntity* entity, CBaseHandle handle ) >
		    OnRemoveEntity{ server,
		                    "55 8B EC 56 8B F1 8B 4D 08 8B 01 8B 50 14 FF D2 83 78 1C 00 74 ? 83 C8 FF 01 86 ? ? ? ? "
		                    "01 86",
		                    on_linux( "53 83 EC 08 8B 44 24 14 8B 5C 24 10 8B 10 8B 52 18 81 FA ? ? ? ? 75 ? 8B 40 24 "
		                              "85 C0 74 ? 83 AB 1C 00 03 00 01 83 AB 18 00 03 00 01" ) };
	};

	// m_fFlags bits (const.h).
	inline constexpr std::uint32_t entity_flag_on_ground{ 1u << 0 };
	inline constexpr std::uint32_t entity_flag_ducking{ 1u << 1 };

	// MOVETYPE_NOCLIP (const.h).
	inline constexpr std::int64_t move_type_noclip{ 8 };

	// ServerGameDLL005: the server's per-tick entry point.
	class IServerGameDLL final : public Interface {
	public:
		static constexpr const char* version{ "ServerGameDLL005" };
		static constexpr std::size_t level_init_slot{ 2 };
		static constexpr std::size_t game_frame_slot{ 4 };

		// LevelInit( map, entities, old level, landmark, load game, background ): parses the map's entities and
		// runs the game systems' level init (docs/re/engine_events.md).
		void** LevelInitSlot( ) noexcept {
			return method_slot( level_init_slot );
		}

		void** GameFrameSlot( ) noexcept {
			return method_slot( game_frame_slot );
		}
	};

	// PlayerInfoManager002: hands out the server's global variables.
	class IPlayerInfoManager final : public Interface {
	public:
		static constexpr const char* version{ "PlayerInfoManager002" };
		static constexpr std::size_t get_global_vars_slot{ 1 };

		CGlobalVars* GetGlobalVars( ) {
			return call_virtual< CGlobalVars* >( this, get_global_vars_slot );
		}
	};

	// the public SDK's fieldtype_t values a variant_t can carry (datamap.h).
	enum class fieldtype_t : std::int32_t {
		void_type      = 0,
		float_type     = 1,
		string_type    = 2,
		vector_type    = 3,
		integer_type   = 5,
		boolean_type   = 6,
		short_type     = 7,
		character_type = 8,
		color32_type   = 9,
		embedded_type  = 10,
		ehandle_type   = 13,
		position_type  = 15,
		time_type      = 16,
		tick_type      = 17,
	};

	// variant_t, the value an entity input carries: a 12-byte union, an entity handle and the field type (the
	// public SDK's variant_t.h).
	struct variant_t {
		union {
			bool         bVal;
			const char*  iszVal;
			std::int32_t iVal;
			float        flVal;
			float        vecVal[ 3 ];
			std::uint8_t rgbaVal[ 4 ];
		};

		std::uint32_t eVal;
		fieldtype_t   fieldType;
	};

	static_assert( sizeof( variant_t ) == 20, "variant_t ABI changed" );

}
