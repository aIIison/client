#pragma once

#include "bridge_types.h"
#include "client/entities.h"
#include "client/entity_list.h"
#include "console_commands.h"
#include "coop_logic.h"
#include "engine/engine_client.h"
#include "engine/models.h"
#include "events.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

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
		sdk::C_BaseEntity* entity( std::int32_t index ) const noexcept;

		// one of this client alone too; null for none.
		sdk::C_BaseEntity* entity_from_handle( std::uint32_t handle ) const noexcept {
			return m_sources.m_entities ? m_sources.m_entities->GetClientEntityFromHandle( handle ) : nullptr;
		}

		// a player's entity: online the host is number 1 and the guest 2, in split screen a slot's number is one more.
		// null when the entity with that number isn't a player, as 2 in a single-player map.
		sdk::C_Portal_Player* player_entity( std::int32_t number ) const noexcept {
			return entity_of_class< sdk::C_Portal_Player >( number );
		}

		// the local player's entity; null outside a level.
		const sdk::C_Portal_Player* own_player( ) const noexcept;

		// both players as the client sees them: its own with its buttons, the other at its networked position.
		void players( player_state_t& player, player_state_t& partner );

		// the player's view: its eye less its origin, and the angles the server sent. false when not known.
		bool view_offset( vector_t& offset ) const noexcept;
		bool sent_angles( vector_t& angles ) const noexcept;

		// the entity index of the weapon the player with that number holds; -1 when it isn't known. nothing says that
		// an entity is there.
		std::int32_t held_weapon( std::int32_t number ) const noexcept;

		// the entity at index when it is a portal gun, else null.
		sdk::C_WeaponPortalgun* portal_gun_at( std::int32_t index ) const noexcept {
			return entity_of_class< sdk::C_WeaponPortalgun >( index );
		}

		// whether players and their guns can be told from other entities. without it both of the above are null.
		bool players_known( ) const noexcept {
			return m_sources.m_entities && sdk::C_Portal_Player::client_class( ) && sdk::C_WeaponPortalgun::client_class( );
		}

		// the portal gun of the player with that number. false, out untouched, when the fields aren't known.
		bool portal_gun( std::int32_t number, portal_gun_t& out ) const noexcept;

		// the portals the player placed since the last frame, as events.
		void report_portals( const sdk::C_Portal_Player* player, std::int32_t tick );

		// the end flags newly touched, as events. touched is what is known of them, the player's own first.
		// true when both are in with this: the game ended the run.
		bool report_flags( const sdk::C_Portal_Player* player, std::int32_t tick, player_flags_t& touched );

		// p2sr_debug_client_player: a split-screen slot read the way a guest reads its own player; -1 for none.
		std::int32_t view_slot( ) const noexcept {
			return m_view_slot;
		}

		void read_slot( std::int32_t slot ) noexcept {
			m_view_slot = slot;
		}

		// for the development commands.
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

		static void button_command( const sdk::CCommand& command );

		void report_missing_fields( problem_fn_t problem, void* context ) const;
		void find_events( problem_fn_t problem, void* context );
		void wrap_buttons( problem_fn_t problem, void* context );
		void unwrap_buttons( );

		void set_fires( event_t event, bool fires ) noexcept {
			m_fires[ static_cast< std::size_t >( event ) ] = fires;
		}

		// the entity at index when it is exactly of that class, else null.
		template < typename entity_t >
		entity_t* entity_of_class( std::int32_t index ) const noexcept {
			if( !m_sources.m_entities || !entity_t::client_class( ) )
				return nullptr;

			// the list doesn't check an index, and the invalid handle's is past every entity.
			if( index <= 0 || index > m_sources.m_entities->GetHighestEntityIndex( ) )
				return nullptr;

			sdk::IClientNetworkable* networkable = m_sources.m_entities->GetClientNetworkable( index );
			if( !networkable || networkable->GetClientClass( ) != entity_t::client_class( ) )
				return nullptr;

			return static_cast< entity_t* >( entity( index ) );
		}

		// the entity index of the player that is read: the local one, or p2sr_debug_client_player's slot's.
		std::int32_t read_player( ) const noexcept;

		// takes the statistic's new count; true when the portals that are there now are only to be noted.
		bool count_portals( std::int32_t placed );

		// whether the portal stands elsewhere than when it was last seen.
		bool portal_moved( std::int32_t index, const vector_t& origin );

		bool         find_end_node( );
		std::int32_t end_node_model( ) const noexcept;

		static CoopGuest* m_instance;

		sources_t    m_sources{ };
		bool         m_fires[ event_count ]{ };
		std::int32_t m_view_slot{ -1 };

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
		std::int32_t                m_end_node_index{ -1 };
		const sdk::C_BaseAnimating* m_end_node{ };
		std::uint32_t               m_end_node_search{ };  // frames until the next search
	};

}
