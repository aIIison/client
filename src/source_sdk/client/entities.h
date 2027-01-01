#pragma once

#include "client/alpha_property.h"
#include "client/input.h"
#include "client/recv_tables.h"
#include "client/renderable.h"
#include "entity_field.h"
#include "function.h"
#include "game_modules.h"
#include "game_state.h"
#include "interface.h"
#include "signature.h"
#include "tier1/utl_containers.h"
#include "virtual.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the client's entities, under the SDK's names. as on the server (server/entities.h), each class looks its fields
	// up once, by name, here in the networked variables the client receives (docs/re/entity_fields.md). an accessor
	// adds only the offset, and may be used only for a field that was found.

	// a networked class by its network name in the client's list of them; null when it isn't there.
	const ClientClass* find_client_class( const ClientClass* classes, const char* name ) noexcept;

	// the offset of the networked field called path in table, when it has that type; -1 when there is none. "a.b" is a
	// field of an embedded table. a table's own fields come before those of the tables in it.
	std::ptrdiff_t recv_prop_offset( const RecvTable* table, const char* path, SendPropType type ) noexcept;

	// looks up every class's fields. classes is the client's list; without one no field is known.
	void find_client_fields( const ClientClass* classes ) noexcept;

	// m_iTeamNum of coop's two robots. the names are ours.
	inline constexpr std::int32_t coop_team_first{ 2 };
	inline constexpr std::int32_t coop_team_second{ 3 };

	class C_BaseEntity : public Interface {
	public:
		using VirtualDtor::Virtual;

		union {
			Virtual< IClientAlphaProperty*( ), 9 > GetClientAlphaProperty;
		};

		// the part the client draws it through.
		IClientRenderable& renderable( ) noexcept {
			return field< IClientRenderable >( 4 );
		}

		using colour_t = std::array< std::uint8_t, 4 >;

		struct fields_t {
			entity_field_t< std::int32_t > m_iTeamNum;
			entity_field_t< colour_t >     m_clrRender;
			entity_field_t< std::uint8_t > m_nRenderMode;
			entity_field_t< std::uint8_t > m_nRenderFX;

			// how the server says it is drawn.
			bool render_known( ) const noexcept {
				return m_clrRender.known( ) && m_nRenderMode.known( ) && m_nRenderFX.known( );
			}
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		static void find_fields( const ClientClass* classes ) noexcept;

		std::int32_t m_iTeamNum( ) const noexcept {
			return m_fields.m_iTeamNum.of( this );
		}

		// red, green, blue and alpha.
		colour_t& m_clrRender( ) noexcept {
			return m_fields.m_clrRender.of( this );
		}

		std::uint8_t m_nRenderMode( ) const noexcept {
			return m_fields.m_nRenderMode.of( this );
		}

		std::uint8_t m_nRenderFX( ) const noexcept {
			return m_fields.m_nRenderFX.of( this );
		}

		// where the player's ragdoll copy takes the player's place and starts its animation: these two, and the three
		// of C_BaseAnimating (docs/re/ghost.md).
		static inline Method< void( C_BaseEntity* entity, const vector_t& origin ) > SetAbsOrigin{
		    client,
		    "[E8 ? ? ? ?] 8B 07 8B 50 08 8B CF FF D2 50 8B CE [1: E8 ? ? ? ?] 8D 86 ? ? ? ? 50 8B CE E8 ? ? ? ? 68 ? ? ? ? 8B CE [2: E8 ? ? ? ?] 83 F8 FF 75 02 33 C0 50 8B CE [3: E8 ? ? ? ?] 0F 57 C0 51 8B CE F3 0F 11 04 24 [4: E8 ? ? ? ?]",
		    "[E8 ? ? ? ?] 8B 03 83 C4 10 8B 80 ? ? ? ? 3D ? ? ? ? 0F 85 ? ? ? ? 83 EC 0C 53 E8 ? ? ? ? 83 C4 10 89 C2 B8 ? ? ? ? 84 D2 75 07 89 D8 E8 ? ? ? ? 83 EC 08 50 56 [1: E8 ? ? ? ?] 59 8D 86 ? ? ? ? 5D 50 56 E8 ? ? ? ? 58 5A 68 ? ? ? ? 56 [2: E8 ? ? ? ?] 59 BA 00 00 00 00 5D 83 F8 FF 0F 44 C2 50 56 [3: E8 ? ? ? ?] 58 5A 6A 00 56 [4: E8 ? ? ? ?]",
		};
		static inline Method< void( C_BaseEntity* entity, const vector_t& angles ) > SetAbsAngles{ SetAbsOrigin.mark( 1 ) };

	private:
		static inline fields_t m_fields;
	};
	static_assert( sizeof( C_BaseEntity ) == 1, "nothing may stand before a Virtual" );

	// the first of the activities. no player's animation has it.
	inline constexpr int ACT_RESET{ 0 };

	class C_BaseAnimating : public C_BaseEntity {
	public:
		using pose_parameters_t = std::array< float, 24 >;

		struct fields_t {
			entity_field_t< std::uint8_t >      m_nSkin;
			entity_field_t< std::int16_t >      m_nModelIndex;
			entity_field_t< pose_parameters_t > m_flPoseParameter;

			// what a model is chosen, tinted and posed by.
			bool model_known( ) const noexcept {
				return m_nModelIndex.known( ) && C_BaseEntity::fields( ).m_clrRender.known( ) && m_flPoseParameter.known( );
			}
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		// the class as the server names it: an entity of exactly this class has it. null when the client has none.
		static const ClientClass* client_class( ) noexcept {
			return m_class;
		}

		static void find_fields( const ClientClass* classes ) noexcept;

		std::uint8_t m_nSkin( ) const noexcept {
			return m_fields.m_nSkin.of( this );
		}

		std::int16_t m_nModelIndex( ) const noexcept {
			return m_fields.m_nModelIndex.of( this );
		}

		// each 0 to 1 over its range.
		pose_parameters_t& m_flPoseParameter( ) noexcept {
			return m_fields.m_flPoseParameter.of( this );
		}

		// an animation's number by its name, or one of an activity by the activity's; -1 when the model has none of that
		// name (docs/re/ghost.md).
		static inline Method< int( C_BaseAnimating* entity, const char* name ) > LookupSequence{ SetAbsOrigin.mark( 2 ) };
		static inline Method< void( C_BaseAnimating* entity, int sequence ) >    SetSequence{ SetAbsOrigin.mark( 3 ) };
		static inline Method< void( C_BaseAnimating* entity, float cycle ) >     SetCycle{ SetAbsOrigin.mark( 4 ) };

		// one of an activity's animations, at random by their weights; -1 when the model has none. it numbers the
		// activities of a model that has no numbers for them yet.
		static inline Method< int( C_BaseAnimating* entity, int activity ) > SelectWeightedSequence{
		    client,
		    "[E8 ? ? ? ?] 83 F8 FF 0F 95",
		    "[E8 ? ? ? ?] 5A 59 89 43 54 6A",
		};

		// a pose parameter by its name, in the model's own range. nothing happens when the model has none of that name.
		static inline Method< void( C_BaseAnimating* entity, const char* name, float value ) > ScriptSetPoseParameter{
		    client,
		    "B8 [? ? ? ?] 50 C1 E6 04 03",
		    "[? ? ? ?] C7 43 2C 01 00 00 00 FF",
		};

	private:
		static inline fields_t           m_fields;
		static inline const ClientClass* m_class{ };
	};

	class C_BasePlayer : public C_BaseAnimating {
	public:
		// of a split-screen slot, or of the active one for -1.
		static inline Function< C_BasePlayer*( int slot ) > GetLocalPlayer{ C_Paint_Input::ApplyMouse.mark( 1 ) };

		// the entity handles of what the player wears, a hat or a flag: each an entity of this client alone, which the
		// client makes from the player's items (docs/re/coop_campaign.md). only once find_wearables( ) found it.
		const CUtlVector< std::uint32_t >& m_hMyWearables( ) const noexcept {
			return m_wearables.of( this );
		}

		static bool wearables_known( ) noexcept {
			return m_wearables.known( );
		}

		// looks in the client's module where a player has them.
		static void find_wearables( const Module& module ) {
			m_wearables = wearables_checked.find( module ).mark( 1 ).value< std::int32_t >( );
		}

		// where the client looks whether a player still has the items it wears. 1 is the list's offset in the player.
		// the name is ours.
		static constexpr Signature wearables_checked{
		    client,
		    "48 89 7D F4 89 45 EC 0F 88 ? ? ? ? 8B 8B [1: ? ? ? ?] 8D 04 81",
		    "8B 83 [1: ? ? ? ?] 8B 0D ? ? ? ? 8B 04 B0 83 F8 FF 74 E7",
		};

	private:
		static inline entity_field_t< CUtlVector< std::uint32_t > > m_wearables;
	};

	// what the client knows of its own Portal 2 player alone.
	struct C_PortalPlayerLocalData {
		std::uint8_t m_unknown_00[ 0xc4 ];
		vector_t     m_Up;  // away from the surface the player stands on
	};

	static_assert( offsetof( C_PortalPlayerLocalData, m_Up ) == 0xc4, "C_PortalPlayerLocalData ABI changed" );

	class C_Portal_Player final : public C_BasePlayer {
	public:
		static inline Method< const C_PortalPlayerLocalData*( C_Portal_Player* player ) > GetPortalPlayerLocalData{ C_Paint_Input::ApplyMouse.mark( 2 ) };

		struct fields_t {
			entity_field_t< float >         fNumSecondsTaken;    // m_StatsThisLevel.fNumSecondsTaken
			entity_field_t< std::int32_t >  iNumPortalsPlaced;   // m_StatsThisLevel.iNumPortalsPlaced
			entity_field_t< vector_t >      local_vecOrigin;     // portallocaldata.m_vecOrigin
			entity_field_t< vector_t >      nonlocal_vecOrigin;  // portalnonlocaldata.m_vecOrigin
			entity_field_t< vector_t >      m_vecVelocity;
			entity_field_t< vector_t >      m_vecViewOffset;
			entity_field_t< std::uint32_t > m_fFlags;
			entity_field_t< std::uint8_t >  m_lifeState;
			entity_field_t< std::uint32_t > m_hActiveWeapon;
			entity_field_t< float >         eye_pitch;  // m_angEyeAngles[0]
			entity_field_t< float >         eye_yaw;    // m_angEyeAngles[1]

			// what the local player's movement is read from.
			bool movement_known( ) const noexcept {
				return local_vecOrigin.known( ) && m_vecVelocity.known( ) && m_fFlags.known( );
			}

			bool eye_angles_known( ) const noexcept {
				return eye_pitch.known( ) && eye_yaw.known( );
			}
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		static const ClientClass* client_class( ) noexcept {
			return m_class;
		}

		static void find_fields( const ClientClass* classes ) noexcept;

		// this level's statistics.
		float fNumSecondsTaken( ) const noexcept {
			return m_fields.fNumSecondsTaken.of( this );
		}

		std::int32_t iNumPortalsPlaced( ) const noexcept {
			return m_fields.iNumPortalsPlaced.of( this );
		}

		// the server sends a player's own place to its client, and to every other client in another field.
		const vector_t& local_vecOrigin( ) const noexcept {
			return m_fields.local_vecOrigin.of( this );
		}

		const vector_t& nonlocal_vecOrigin( ) const noexcept {
			return m_fields.nonlocal_vecOrigin.of( this );
		}

		// the local player's only.
		const vector_t& m_vecVelocity( ) const noexcept {
			return m_fields.m_vecVelocity.of( this );
		}

		// the local player's only.
		const vector_t& m_vecViewOffset( ) const noexcept {
			return m_fields.m_vecViewOffset.of( this );
		}

		std::uint32_t m_fFlags( ) const noexcept {
			return m_fields.m_fFlags.of( this );
		}

		std::uint8_t m_lifeState( ) const noexcept {
			return m_fields.m_lifeState.of( this );
		}

		std::uint32_t m_hActiveWeapon( ) const noexcept {
			return m_fields.m_hActiveWeapon.of( this );
		}

		// m_angEyeAngles, from 0 to 360 degrees.
		float eye_pitch( ) const noexcept {
			return m_fields.eye_pitch.of( this );
		}

		float eye_yaw( ) const noexcept {
			return m_fields.eye_yaw.of( this );
		}

	private:
		static inline fields_t           m_fields;
		static inline const ClientClass* m_class{ };
	};

	class C_BaseCombatWeapon : public C_BaseAnimating {
	public:
		// what draws the weapon in a player's hands, the weapon itself being unseen there: an entity of this client
		// alone (docs/re/coop_campaign.md). null without one. only once find_clone( ) found it.
		C_BaseAnimating* clone( ) const noexcept {
			return m_clone.of( this );
		}

		static bool clone_known( ) noexcept {
			return m_clone.known( );
		}

		// looks in the client's module where a weapon has its clone.
		static void find_clone( const Module& module ) {
			m_clone = clone_freed.find( module ).mark( 1 ).value< std::int32_t >( );
		}

		// where a weapon that goes away frees its clone. 1 is the clone's offset in the weapon. the name is ours.
		static constexpr Signature clone_freed{
		    client,
		    "8B 86 [1: ? ? ? ?] 85 C0 74 0A 8D",
		    "83 [1: ? ? ? ?] 85 C0 74 0C 8B 10 83 EC 0C 50 FF 52 2C",
		};

	private:
		static inline entity_field_t< C_BaseAnimating* > m_clone;
	};

	class C_WeaponPortalgun final : public C_BaseCombatWeapon {
	public:
		struct fields_t {
			entity_field_t< std::uint8_t > m_bCanFirePortal1;
			entity_field_t< std::uint8_t > m_bCanFirePortal2;
			entity_field_t< vector_t >     m_vecBluePortalPos;
			entity_field_t< vector_t >     m_vecOrangePortalPos;

			bool portals_known( ) const noexcept {
				const bool fires  = m_bCanFirePortal1.known( ) && m_bCanFirePortal2.known( );
				const bool places = m_vecBluePortalPos.known( ) && m_vecOrangePortalPos.known( );

				return fires && places;
			}
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		static const ClientClass* client_class( ) noexcept {
			return m_class;
		}

		static void find_fields( const ClientClass* classes ) noexcept;

		// whether it fires the first (blue) and the second (orange) portal.
		bool m_bCanFirePortal1( ) const noexcept {
			return m_fields.m_bCanFirePortal1.of( this ) != 0;
		}

		bool m_bCanFirePortal2( ) const noexcept {
			return m_fields.m_bCanFirePortal2.of( this ) != 0;
		}

		// where its portals are (docs/re/crosshair.md).
		const vector_t& m_vecBluePortalPos( ) const noexcept {
			return m_fields.m_vecBluePortalPos.of( this );
		}

		const vector_t& m_vecOrangePortalPos( ) const noexcept {
			return m_fields.m_vecOrangePortalPos.of( this );
		}

	private:
		static inline fields_t           m_fields;
		static inline const ClientClass* m_class{ };
	};

	class C_Prop_Portal final : public C_BaseEntity {
	public:
		struct fields_t {
			entity_field_t< vector_t >      m_ptOrigin;
			entity_field_t< std::uint8_t >  m_bIsPortal2;
			entity_field_t< std::uint8_t >  m_bActivated;
			entity_field_t< std::uint32_t > m_hFiredByPlayer;

			bool all_known( ) const noexcept {
				const bool state = m_bIsPortal2.known( ) && m_bActivated.known( );
				return m_ptOrigin.known( ) && state && m_hFiredByPlayer.known( );
			}
		};

		static const fields_t& fields( ) noexcept {
			return m_fields;
		}

		static const ClientClass* client_class( ) noexcept {
			return m_class;
		}

		static void find_fields( const ClientClass* classes ) noexcept;

		// its place in the world: m_vecOrigin is from a panel it stands on.
		const vector_t& m_ptOrigin( ) const noexcept {
			return m_fields.m_ptOrigin.of( this );
		}

		// the second portal of a pair.
		bool m_bIsPortal2( ) const noexcept {
			return m_fields.m_bIsPortal2.of( this ) != 0;
		}

		bool m_bActivated( ) const noexcept {
			return m_fields.m_bActivated.of( this ) != 0;
		}

		std::uint32_t m_hFiredByPlayer( ) const noexcept {
			return m_fields.m_hFiredByPlayer.of( this );
		}

	private:
		static inline fields_t           m_fields;
		static inline const ClientClass* m_class{ };
	};

}
