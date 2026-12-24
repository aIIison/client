#pragma once

#include "entity_field.h"
#include "function.h"
#include "game_modules.h"
#include "game_state.h"
#include "interface.h"
#include "linux_build.h"
#include "server/user_command.h"
#include "server/variant.h"
#include "tier1.h"
#include "virtual.h"

#include <cstdint>

namespace p2sr::sdk {

	struct datamap_t;

	// m_fFlags bits (const.h).
	inline constexpr std::uint32_t entity_flag_on_ground{ 1u << 0 };
	inline constexpr std::uint32_t entity_flag_ducking{ 1u << 1 };

	// MOVETYPE_NOCLIP (const.h).
	inline constexpr std::int64_t move_type_noclip{ 8 };

	// a server entity. GCC lays the class out differently and an update moves its fields, so each is looked up once, by
	// name, in the data map the server keeps for saving (docs/re/entity_fields.md). the accessors have the fields'
	// names, add only the offset, and may be used only for a field that was found.
	class CBaseEntity : public Interface {
	public:
		union {
			Virtual< const datamap_t*( ), 11, on_linux( 12 ) > GetDataDescMap;

			Virtual< void( ), 51, on_linux( 52 ) > Think;

			// a null pointer leaves that part as it is.
			Virtual< void( const vector_t* origin, const vector_t* angles, const vector_t* velocity,
			               bool slow_high_accuracy ),
			         113, on_linux( 114 ) >
			    Teleport;
		};

		// an input for the entity, from the map, a script or another entity. every class shares it
		// (docs/re/engine_events.md).
		static inline Function< bool( CBaseEntity* entity, const char* input, CBaseEntity* activator,
		                              CBaseEntity* caller, variant_t value, int output ) >
		    AcceptInput{ server, "55 8B EC A1 ? ? ? ? | 81 EC 44 01 00 00 83 78 30 00 53 8B 5D 10 56 57 8B F1 0F 84",
		                 on_linux( "55 57 56 53 81 EC 4C 01 00 00 | A1 ? ? ? ? 8B BC 24 64 01 00 00 8B 40 30 85 C0 0F "
		                           "84" ) };

		// they place an entity without what a teleport does besides (docs/re/map_triggers.md, "Placing a player").
		static inline Function< void( CBaseEntity* entity, const vector_t& origin ) > SetAbsOrigin{
		    server, "55 8B EC 83 EC 3C 56 57 8B F1 E8 ? ? ? ? 8B 7D",
		    on_linux( "55 57 56 53 83 EC 78 8B 9C 24 ? ? ? ? 8B B4 24 ? ? ? ? 53 E8 ? ? ? ? F3 0F 10 06" ) };
		static inline Function< void( CBaseEntity* entity, const vector_t& velocity ) > SetAbsVelocity{
		    server, "55 8B EC 83 EC 18 56 57 8B 7D ? F3 0F 10 07",
		    on_linux( "57 56 53 83 EC 30 8B 5C 24 ? 8B 74 24 ? F3 0F 10 06" ) };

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

	private:
		inline static fields_t m_fields;
		inline static bool     m_looked{ };
	};
	static_assert( sizeof( CBaseEntity ) == 1, "nothing may stand before a Virtual" );

	// what a weapon has besides, in a class of its own: a Virtual stands at the start of its object.
	class CBaseCombatWeapon {
	public:
		union {
			// gives the owner's view model this weapon's model (docs/re/viewmodel.md).
			Virtual< void( ), 255, on_linux( 256 ) > SetViewModel;
		};
	};
	static_assert( sizeof( CBaseCombatWeapon ) == 1, "nothing may stand before a Virtual" );

	class CWeaponPortalgun final : public CBaseEntity {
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

		// each batch of commands a player sends comes here before the server runs them. every player class shares it
		// (docs/re/input_hud.md).
		static inline Function< void( CBasePlayer* player, CUserCmd* commands, int count, int total, int dropped,
		                              bool paused ) >
		    ProcessUsercmds{ server,
		                     "55 8B EC 83 EC 10 | 53 56 8B D9 8B 83 ? ? ? ? 57 50 8D 8B ? ? ? ? E8 ? ? ? ? 8B 93 ? ? ? "
		                     "? 8D 0C C0 8B 45 10 8D 34 8A 8D 48 FF",
		                     on_linux( "55 57 56 53 83 EC 38 | 8B 44 24 60 8B 74 24 4C 89 44 24 14 88 44 24 1B 56 E8 ? "
		                               "? ? ? 8B 6C 24 5C 83 C4 10 89 C3 8B 7C 24 44 83 ED 01 78 ? 90 83 EC 04 83 ED "
		                               "01 57 83 C7 60" ) };

		// adds each frame's time to the seconds the level has taken so far, a float: 1 is its offset in the player
		// (docs/re/engine_events.md).
		static constexpr Signature UpdateSecondsTaken{
		    server, "55 8B EC 83 EC 54 A1 ? ? ? ? F3 0F 10 40 0C 56 8B F1 F3 0F 10 8E [1: ? ? ? ?] F3 0F 5C 86",
		    on_linux( "55 57 56 53 83 EC 6C A1 ? ? ? ? 8B 9C 24 80 00 00 00 F3 0F 10 50 0C F3 0F 10 8B [1: ? ? ? ?] 0F "
		              "28 C2 F3 0F 58 C1 F3 0F 5C 83" ) };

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

		// the data map doesn't have the rest (docs/re/engine_events.md, docs/re/coop_spawn.md).

		const CUserCmd& m_LastCmd( ) noexcept {
			return field< CUserCmd >( os::linux_build ? 0xe24 : 0xe0c );
		}

		std::int32_t& m_nTickBase( ) noexcept {
			return field< std::int32_t >( os::linux_build ? 0xee8 : 0xed0 );
		}

		bool& m_bGamePaused( ) noexcept {
			return field< bool >( os::linux_build ? 0xeec : 0xed4 );
		}

		const CUtlVector< CCommandContext >& m_CommandContext( ) noexcept {
			return field< CUtlVector< CCommandContext > >( os::linux_build ? 0xc58 : 0xc40 );
		}

	private:
		inline static fields_t m_fields;
		inline static bool     m_looked{ };
	};

	class CProp_Portal final : public CBaseEntity {
	public:
		// puts the portal where its shot landed. when that worked, it counts as one its owner placed
		// (docs/re/engine_events.md). the name is ours.
		static inline Function< void( CProp_Portal* portal ) > PlaceAfterShot{
		    server,
		    "55 8B EC 83 EC 0C 53 | 56 57 8B F1 8D 45 F4 50 8D 9E 3C 05 00 00 53 E8 ? ? ? ? 8B 86 48 05 00 00 83 C4 08 "
		    "83 F8 04",
		    on_linux(
		        "55 57 56 53 83 EC 34 | 8B 5C 24 48 8D 6C 24 1C 8D 83 54 05 00 00 89 44 24 08 55 50 E8 ? ? ? ? 8B "
		        "83 60 05 00 00 83 C4 10 8D 48 F8 83 F9 01" ) };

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

}
