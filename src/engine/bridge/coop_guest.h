#pragma once

#include "abi.h"
#include "bridge_types.h"
#include "console_commands.h"
#include "coop_logic.h"
#include "events.h"
#include "game_state.h"
#include "interfaces/entity_field.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the networked fields the client's own entities are read by, as offsets into the entity; -1 where the
	// client has none (docs/re/coop.md).
	struct client_fields_t {
		const sdk::ClientClass*              m_base_animating{ };
		const sdk::ClientClass*              m_portal{ };
		sdk::entity_field_t< float >         m_seconds_taken;   // CPortal_Player m_StatsThisLevel.fNumSecondsTaken
		sdk::entity_field_t< std::int32_t >  m_portals_placed;  // CPortal_Player m_StatsThisLevel.iNumPortalsPlaced
		sdk::entity_field_t< std::int32_t >  m_team;            // CPortal_Player m_iTeamNum
		sdk::entity_field_t< std::uint8_t >  m_skin;            // CBaseAnimating m_nSkin
		sdk::entity_field_t< std::int16_t >  m_model_index;     // CBaseAnimating m_nModelIndex
		sdk::entity_field_t< vector_t >      m_local_origin;    // CPortal_Player portallocaldata.m_vecOrigin
		sdk::entity_field_t< vector_t >      m_other_origin;    // CPortal_Player portalnonlocaldata.m_vecOrigin
		sdk::entity_field_t< vector_t >      m_velocity;        // CPortal_Player m_vecVelocity[0], the local player's
		sdk::entity_field_t< std::uint32_t > m_flags;           // CPortal_Player m_fFlags
		sdk::entity_field_t< float >         m_eye_pitch;       // CPortal_Player m_angEyeAngles[0]
		sdk::entity_field_t< float >         m_eye_yaw;         // CPortal_Player m_angEyeAngles[1]
		sdk::entity_field_t< vector_t >      m_view_offset;     // CPortal_Player m_vecViewOffset[0], the local player's

		// a portal. its m_ptOrigin is its place in the world: m_vecOrigin is from a panel it stands on.
		sdk::entity_field_t< vector_t >      m_portal_origin;     // CProp_Portal m_ptOrigin
		sdk::entity_field_t< std::uint8_t >  m_portal_secondary;  // CProp_Portal m_bIsPortal2
		sdk::entity_field_t< std::uint8_t >  m_portal_activated;  // CProp_Portal m_bActivated
		sdk::entity_field_t< std::uint32_t > m_portal_fired_by;   // CProp_Portal m_hFiredByPlayer

		// the portal gun the player holds (docs/re/crosshair.md).
		const sdk::ClientClass*              m_portalgun{ };     // CWeaponPortalgun
		sdk::entity_field_t< std::uint32_t > m_active_weapon;    // CPortal_Player m_hActiveWeapon
		sdk::entity_field_t< std::uint8_t >  m_can_fire_blue;    // CWeaponPortalgun m_bCanFirePortal1
		sdk::entity_field_t< std::uint8_t >  m_can_fire_orange;  // CWeaponPortalgun m_bCanFirePortal2
		sdk::entity_field_t< vector_t >      m_blue_portal;      // CWeaponPortalgun m_vecBluePortalPos
		sdk::entity_field_t< vector_t >      m_orange_portal;    // CWeaponPortalgun m_vecOrangePortalPos

		// whether every field that part reads was found.
		bool own_player_known( ) const noexcept;
		bool gun_known( ) const noexcept;
		bool portals_known( ) const noexcept;
		bool end_node_known( ) const noexcept;
	};

	// a portal gun as the stock crosshair's portal indicators read it.
	struct portal_gun_t {
		bool m_held;           // the active weapon is a portal gun
		bool m_can_fire[ 2 ];  // blue (primary), orange (secondary)
		bool m_placed[ 2 ];    // that portal is on a wall
	};

	// what the client sees without the server (docs/re/coop.md): a coop guest's players, buttons and events
	// come from the entities the server sends it and from its own button commands. game thread only.
	class CoopGuest {
	public:
		// the game's interfaces, null where one wasn't found, and what else the events need.
		struct sources_t {
			Events*                 m_events;
			sdk::ICvar*             m_cvar;
			sdk::IBaseClientDLL*    m_base_client;
			sdk::IVEngineClient*    m_engine;
			sdk::IClientEntityList* m_entities;
			sdk::IVModelInfoClient* m_models;      // null where its lookup by name isn't known either
			bool                    m_challenges;  // challenge mode can be told from the campaign
			bool                    m_scoreboard;  // the official coop result reaches the bridge
		};

		// told each part that is missing, as a fixed string for p2sr_status.
		using problem_fn_t = void ( * )( void* context, const char* text );

		CoopGuest( ) = default;
		~CoopGuest( );
		CoopGuest( const CoopGuest& )            = delete;
		CoopGuest& operator=( const CoopGuest& ) = delete;

		void connect( const sources_t& sources, problem_fn_t problem, void* context );
		void disconnect( ) noexcept;

		// a level loaded: nothing of the last one's portals and end flags counts any more.
		void level_loaded( ) noexcept;

		// whether a guest's own client can fire the event.
		bool fires( event_t event ) const noexcept {
			return m_fires[ static_cast< std::size_t >( event ) ];
		}

		// a client entity by its index; null for none.
		void* entity( std::int32_t index ) const noexcept;

		// the local player's entity; null outside a level.
		const void* own_player( ) const noexcept;

		// both players as the client sees them: its own with its buttons, the other at its networked position.
		void players( player_state_t& player, player_state_t& partner );

		// the seconds the game's challenge mode timer has counted for the player.
		float seconds_taken( const void* player ) const noexcept {
			return m_fields.m_seconds_taken.of( player );
		}

		// the player's view: its eye less its origin, and the angles the server sent. false when not known.
		bool view_offset( vector_t& offset ) const noexcept;
		bool sent_angles( vector_t& angles ) const noexcept;

		// the portal gun of the player with that entity index. false, out untouched, when the fields aren't known.
		bool portal_gun( std::int32_t player, portal_gun_t& out ) const noexcept;

		// the portals the player placed since the last frame, as events.
		void report_portals( const void* player, std::int32_t tick );

		// the end flags newly touched, as events. touched is what is known of them, the player's own first.
		// true when both are in with this: the game ended the run.
		bool report_flags( const void* player, std::int32_t tick, player_flags_t& touched );

		// p2sr_debug_client_player: a split-screen slot read the way a guest reads its own player; -1 for none.
		std::int32_t view_slot( ) const noexcept {
			return m_view_slot;
		}

		void read_slot( std::int32_t slot ) noexcept {
			m_view_slot = slot;
		}

		// for the development commands.
		const client_fields_t& fields( ) const noexcept {
			return m_fields;
		}

		bool buttons_wrapped( ) const noexcept {
			return m_buttons_wrapped;
		}

		void print_end_node( ) const;

	private:
		// one of the player's portals and where it was last seen.
		struct seen_portal_t {
			std::int32_t m_index{ -1 };
			vector_t     m_origin{ };
		};

		static void P2SR_CDECL ButtonCommand( const sdk::CCommand& command );

		void find_fields( );
		void report_missing_fields( problem_fn_t problem, void* context ) const;
		void find_events( problem_fn_t problem, void* context );
		void wrap_buttons( problem_fn_t problem, void* context );
		void unwrap_buttons( );

		void set_fires( event_t event, bool fires ) noexcept {
			m_fires[ static_cast< std::size_t >( event ) ] = fires;
		}

		// the entity at index when it is of that class, else null.
		const void* entity_of_class( std::int32_t index, const sdk::ClientClass* wanted ) const;

		// the entity index of the player that is read: the local one, or p2sr_debug_client_player's slot's.
		std::int32_t read_player( ) const noexcept;

		// takes the statistic's new count; true when the portals that are there now are only to be noted.
		bool count_portals( std::int32_t placed );

		// whether the portal stands elsewhere than when it was last seen.
		bool portal_moved( std::int32_t index, const vector_t& origin );

		bool         find_end_node( );
		std::int32_t end_node_model( ) const noexcept;

		static CoopGuest* m_instance;

		sources_t       m_sources{ };
		client_fields_t m_fields;
		bool            m_fires[ event_count ]{ };
		std::int32_t    m_view_slot{ -1 };

		// its buttons, from the client's commands: '+' then '-' for each.
		ClientButtons m_buttons;
		CommandWrap   m_button_wraps[ client_button_count * 2 ];
		bool          m_buttons_wrapped{ };

		// its portals.
		bool          m_counted{ };          // the count was read this level
		std::int32_t  m_portals{ };          // the player's portals placed, last seen
		std::int32_t  m_pending_portals{ };  // placements whose portal wasn't seen moving yet
		std::uint32_t m_pending_frames{ };
		seen_portal_t m_seen_portals[ 4 ]{ };

		// the end node.
		std::int32_t  m_end_node_index{ -1 };
		const void*   m_end_node{ };
		std::uint32_t m_end_node_search{ };  // frames until the next search
	};

}
