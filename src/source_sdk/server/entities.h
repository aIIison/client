#pragma once

#include "entity_field.h"
#include "function.h"
#include "game_modules.h"
#include "game_state.h"
#include "interface.h"
#include "linux_build.h"
#include "server/user_command.h"
#include "server/variant.h"
#include "tier1/utl_containers.h"
#include "virtual.h"

#include <cstdint>

namespace p2sr::sdk {

	struct datamap_t;
	struct CServerNetworkProperty;

	// m_fFlags bits (const.h).
	inline constexpr std::uint32_t FL_ONGROUND{ 1u << 0 };
	inline constexpr std::uint32_t FL_DUCKING{ 1u << 1 };
	inline constexpr std::uint32_t FL_FROZEN{ 1u << 5 };

	// m_lifeState values (const.h).
	inline constexpr std::uint8_t LIFE_ALIVE{ 0 };
	inline constexpr std::uint8_t LIFE_DYING{ 1 };
	inline constexpr std::uint8_t LIFE_DEAD{ 2 };
	inline constexpr std::uint8_t LIFE_RESPAWNABLE{ 3 };

	// m_takedamage values (shareddefs.h).
	inline constexpr std::uint8_t DAMAGE_NO{ 0 };
	inline constexpr std::uint8_t DAMAGE_YES{ 2 };

	// spawn flags: a logic_relay that goes once it fired, and one that fires again before its outputs are done
	// (logicrelay.cpp), and a trigger the players set off (triggers.h).
	inline constexpr std::uint32_t SF_REMOVE_ON_FIRE{ 0x001 };
	inline constexpr std::uint32_t SF_ALLOW_FAST_RETRIGGER{ 0x002 };
	inline constexpr std::uint32_t SF_TRIGGER_ALLOW_CLIENTS{ 0x01 };

	// a MoveType_t (const.h).
	inline constexpr std::int64_t MOVETYPE_NOCLIP{ 8 };

	// a server entity. GCC lays the class out differently and an update moves its fields, so each is looked up once, by
	// name, in the data map the server keeps for saving (docs/re/entity_fields.md). the accessors have the fields'
	// names, add only the offset, and may be used only for a field that was found.
	class CBaseEntity : public Interface {
	public:
		using VirtualDtor::Virtual;

		union {
			Virtual< CServerNetworkProperty*( ), 4 > GetNetworkable;

			Virtual< const datamap_t*( ), 11 > GetDataDescMap;

			// works out when the entity is sent to a client, and returns its edict's flags.
			Virtual< int( ), 21 > UpdateTransmitState;

			Virtual< void( ), 51 > Think;

			// a null pointer leaves that part as it is.
			Virtual< void( const vector_t* origin, const vector_t* angles, const vector_t* velocity, bool slow_high_accuracy ), 113 > Teleport;
		};

		// an input for the entity, from the map, a script or another entity. every class shares it
		// (docs/re/engine_events.md).
		static inline Method< bool( CBaseEntity* entity, const char* input, CBaseEntity* activator, CBaseEntity* caller, variant_t value, int output ) > AcceptInput{
		    server,
		    "55 8B EC A1 ? ? ? ? | 81 EC 44",
		    "55 57 56 53 81 EC 4C 01 00 00 | A1 ? ? ? ? 8B BC",
		};

		// they place an entity without what a teleport does besides (docs/re/map_triggers.md, "Placing a player").
		static inline Method< void( CBaseEntity* entity, const vector_t& origin ) > SetAbsOrigin{
		    server,
		    "55 8B EC 83 EC 3C 56 57 8B F1 E8 ? ? ? ? 8B",
		    "55 57 56 53 83 EC 78 8B 9C 24 ? ? ? ? 8B B4 24 ? ? ? ? 53 E8 ? ? ? ? F3",
		};
		static inline Method< void( CBaseEntity* entity, const vector_t& velocity ) > SetAbsVelocity{
		    server,
		    "55 8B EC 83 EC 18 56 57 8B 7D ? F3",
		    "57 56 53 83 EC 30 8B 5C 24 ? 8B 74 24 ? F3",
		};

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
			entity_field_t< std::int32_t >  m_iHealth;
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

		std::uint32_t& m_fFlags( ) noexcept {
			return m_fields.m_fFlags.of( this );
		}

		std::uint8_t m_lifeState( ) const noexcept {
			return m_fields.m_lifeState.of( this );
		}

		std::uint8_t& m_takedamage( ) noexcept {
			return m_fields.m_takedamage.of( this );
		}

		std::int32_t m_iHealth( ) const noexcept {
			return m_fields.m_iHealth.of( this );
		}

		float& m_flGravity( ) noexcept {
			return m_fields.m_flGravity.of( this );
		}

		std::int32_t& m_nNextThinkTick( ) noexcept {
			return m_fields.m_nNextThinkTick.of( this );
		}

	private:
		static inline fields_t m_fields;
		static inline bool     m_looked{ };
	};
	static_assert( sizeof( CBaseEntity ) == 1, "nothing may stand before a Virtual" );

	// what a weapon has besides, in a class of its own: a Virtual stands at the start of its object.
	class CBaseCombatWeapon : public Interface {
	public:
		using VirtualDtor::Virtual;

		union {
			// gives the owner's view model this weapon's model (docs/re/viewmodel.md).
			Virtual< void( ), 255 > SetViewModel;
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
		static inline fields_t m_fields;
		static inline bool     m_looked{ };
	};

	// the funnel a player is in: the count of the player's beams follows its handle (docs/re/map_triggers.md).
	struct tractor_beam_t {
		std::uint32_t m_handle;
		std::int32_t  m_count;
	};
	static_assert( sizeof( tractor_beam_t ) == 8, "tractor_beam_t ABI changed" );

	class CBasePlayer final : public CBaseEntity {
	public:
		// makes the view model with this number unless the player has it (docs/re/viewmodel.md). 1 is the server's
		// entity list.
		static inline Method< void( CBasePlayer* player, std::int32_t index ) > CreateViewModel{
		    server,
		    "55 8B EC 53 8B 5D 08 57 8B F9 8B 84 9F ? ? ? ? 83 F8 FF 74 ? 8B 15 [1: ? ? ? ?]",
		    "56 8B 35 [1: ? ? ? ?] 53 8B 4C 24 0C 8B 5C 24 10 8B 84",
		};

		// each batch of commands a player sends comes here before the server runs them. every player class shares it
		// (docs/re/input_hud.md).
		static inline Method< void( CBasePlayer* player, CUserCmd* commands, int count, int total, int dropped, bool paused ) > ProcessUsercmds{
		    server,
		    "55 8B EC 83 EC 10 | 53 56 8B D9 8B 83",
		    "55 57 56 53 83 EC 38 | 8B 44 24 60 8B 74 24 4C 89 44 24 14 88 44 24 1B 56 E8 ? ? ? ? 8B 6C 24 5C 83 C4 10 89 C3 8B 7C 24 44 83 ED 01 78 ? 90 83 EC 04 83 ED 01 57 83 C7 60",
		};

		// adds each frame's time to the seconds the level has taken so far, a float: 1 is its offset in the player
		// (docs/re/engine_events.md).
		static constexpr Signature UpdateSecondsTaken{
		    server,
		    "0C 56 8B F1 F3 0F 10 8E [1: ? ? ? ?] F3",
		    "0F 10 50 0C F3 0F 10 8B [1: ? ? ? ?]",
		};

		struct fields_t {
			entity_field_t< std::uint32_t >  m_hActiveWeapon;
			entity_field_t< std::uint32_t >  m_hViewModel;
			entity_field_t< std::uint32_t >  m_hViewEntity;
			entity_field_t< std::int32_t >   iNumPortalsPlaced;
			entity_field_t< tractor_beam_t > m_hTractorBeam;
			entity_field_t< std::int32_t >   m_InAirState;
			entity_field_t< bool >           m_bDucking;
			entity_field_t< bool >           m_bDucked;
			entity_field_t< std::int32_t >   m_nDuckTimeMsecs;

			bool crouch_known( ) const noexcept {
				return m_bDucking.known( ) && m_bDucked.known( ) && m_nDuckTimeMsecs.known( );
			}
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

		// the camera the player looks through, or the empty handle.
		std::uint32_t m_hViewEntity( ) const noexcept {
			return m_fields.m_hViewEntity.of( this );
		}

		// the portals placed statistic of this level (m_StatsThisLevel).
		std::int32_t iNumPortalsPlaced( ) const noexcept {
			return m_fields.iNumPortalsPlaced.of( this );
		}

		const tractor_beam_t& m_hTractorBeam( ) const noexcept {
			return m_fields.m_hTractorBeam.of( this );
		}

		// how the player left the ground (server/portal_player.h, air_jumped).
		std::int32_t& m_InAirState( ) noexcept {
			return m_fields.m_InAirState.of( this );
		}

		// on the way into a crouch or out of one, and crouched. the time counts down to the end of that way.
		bool& m_bDucking( ) noexcept {
			return m_fields.m_bDucking.of( this );
		}

		bool& m_bDucked( ) noexcept {
			return m_fields.m_bDucked.of( this );
		}

		std::int32_t& m_nDuckTimeMsecs( ) noexcept {
			return m_fields.m_nDuckTimeMsecs.of( this );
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
		static inline fields_t m_fields;
		static inline bool     m_looked{ };
	};

	// a portal's opening, in units. the names are ours.
	inline constexpr float portal_width{ 64.0f };
	inline constexpr float portal_height{ 112.0f };

	class CProp_Portal final : public CBaseEntity {
	public:
		// puts the portal where its shot landed. when that worked, it counts as one its owner placed
		// (docs/re/engine_events.md). the name is ours.
		static inline Method< void( CProp_Portal* portal ) > PlaceAfterShot{
		    server,
		    "55 8B EC 83 EC 0C 53 | 56 57 8B F1 8D 45 F4",
		    "55 57 56 53 83 EC 34 | 8B 5C 24 48 8D 6C",
		};

		struct fields_t {
			entity_field_t< std::uint8_t >  m_iLinkageGroupID;
			entity_field_t< std::uint8_t >  m_bIsPortal2;
			entity_field_t< std::uint8_t >  m_bActivated;
			entity_field_t< vector_t >      m_vDelayedPosition;
			entity_field_t< std::uint32_t > m_hFiredByPlayer;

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

		// the handle of the player whose shot it is.
		std::uint32_t m_hFiredByPlayer( ) const noexcept {
			return m_fields.m_hFiredByPlayer.of( this );
		}

	private:
		static inline fields_t m_fields;
		static inline bool     m_looked{ };
	};

	class CBaseTrigger final : public CBaseEntity {
	public:
		struct fields_t {
			entity_field_t< CUtlVector< std::uint32_t > > m_hTouchingEntities;
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		void find_fields( ) noexcept {
			if( !m_looked )
				find_fields( GetDataDescMap( ) );
		}

		static void find_fields( const datamap_t* map ) noexcept;

		// the handles of the entities in it that its filter lets through.
		const CUtlVector< std::uint32_t >& m_hTouchingEntities( ) const noexcept {
			return m_fields.m_hTouchingEntities.of( this );
		}

	private:
		static inline fields_t m_fields;
		static inline bool     m_looked{ };
	};

	class CPropFloorButton final : public CBaseEntity {
	public:
		struct fields_t {
			entity_field_t< std::uint32_t > m_hButtonTrigger;
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		void find_fields( ) noexcept {
			if( !m_looked )
				find_fields( GetDataDescMap( ) );
		}

		static void find_fields( const datamap_t* map ) noexcept;

		// the CBaseTrigger over its plate: it is down while something is in there (docs/re/coop_presses.md).
		std::uint32_t m_hButtonTrigger( ) const noexcept {
			return m_fields.m_hButtonTrigger.of( this );
		}

	private:
		static inline fields_t m_fields;
		static inline bool     m_looked{ };
	};

}
