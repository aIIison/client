#pragma once

#include "bridge_logic.h"
#include "server/entities.h"
#include "server/global_vars.h"
#include "server/variant.h"

#include <array>
#include <cstddef>
#include <cstdint>

// what happens in the level, as this computer's server has it, for the demos: entity inputs, portals, crouch fly and who
// finished a challenge mode run.
namespace p2sr {
	// who something in the level came from.
	enum class actor_t : std::uint8_t {
		unknown,
		nobody,  // the level itself
		entity,  // no player, such as a cube on a button
		first,   // the player in the server's slot 0
		second,
	};

	enum class parameter_t : std::uint8_t {
		none,
		text,
		other,     // no text, such as an entity's handle
		left_out,  // a console command
	};

	// an input on its way to an entity. whether it did anything isn't known.
	struct seen_input_t {
		const char*  m_map{ "" };
		std::int32_t m_tick{ };
		const char*  m_target{ "" };
		const char*  m_class{ "" };
		const char*  m_input{ "" };
		const char*  m_parameter{ "" };
		parameter_t  m_kind{ };
		actor_t      m_actor{ };
	};

	enum class portal_step_t : std::uint8_t {
		there,   // open when the client began to look
		placed,  // by a shot
		opened,  // without one
		moved,   // without one: with its surface, or by an input
		gone,    // fizzled or closed, at its last place
	};

	struct seen_portal_t {
		std::int32_t  m_tick{ };
		std::int32_t  m_entity{ };  // its index
		portal_step_t m_step{ };
		actor_t       m_player{ };  // whose shot it is
		bool          m_orange{ };  // the second one of its pair
		std::uint8_t  m_pair{ };    // its linkage group
		vector_t      m_position{ };
	};

	enum class crouch_fly_t : std::uint8_t { unknown, off, on };

	struct seen_crouch_fly_t {
		std::int32_t m_tick{ };
		actor_t      m_player{ };
		crouch_fly_t m_state{ };
		bool         m_changed{ };  // the client saw it begin or end; false: it is so as the client begins to look
	};

	// what a challenge mode run's finish is known from.
	enum class finish_source_t : std::uint8_t {
		unknown,
		flag,     // the player on the end flags
		result,   // the game's result message
		partner,  // the partner's client
		exit,     // the level's exit, in a chamber without flags
	};

	struct cm_finish_t {
		finish_source_t m_source{ };
		actor_t         m_player{ };
	};

	// why a part isn't seen; null while it is.
	struct gameplay_sight_t {
		coop_role_t m_role{ };
		const char* m_inputs{ };
		const char* m_portals{ };
		const char* m_crouch_fly{ };

		bool operator==( const gameplay_sight_t& other ) const noexcept {
			return m_role == other.m_role && m_inputs == other.m_inputs && m_portals == other.m_portals &&
			       m_crouch_fly == other.m_crouch_fly;
		}
	};

	// the player with this number on the server; unknown for no player's number.
	actor_t player_actor( std::int32_t number ) noexcept;

	// on a guest: whose flag came last, by the ones that were touched before, the guest's own first. the guest is the
	// server's second player.
	actor_t guest_finisher( const std::array< bool, 2 >& touched_before ) noexcept;

	// one portal from tick to tick.
	class PortalTracker {
	public:
		// a moving portal is told this often at most, and where it comes to rest.
		static constexpr std::int32_t move_ticks{ 15 };

		struct look_t {
			bool     m_active{ };
			bool     m_shot{ };  // a shot placed it in this tick
			vector_t m_position{ };
		};

		PortalTracker( ) = default;

		// at_start: it was there when the client began to look.
		explicit PortalTracker( bool at_start ) noexcept : m_at_start{ at_start } {
		}

		// once a tick. true: there is something to tell, and seen has its tick, step and place.
		bool look( const look_t& now, std::int32_t tick, seen_portal_t& seen ) noexcept;

	private:
		bool moves( bool changed, std::int32_t tick ) noexcept;

		bool         m_at_start{ };
		bool         m_active{ };
		bool         m_untold{ };  // it moved since it was last told
		std::int32_t m_told_tick{ };
		vector_t     m_position{ };
	};

	// tells one listener. game thread, inside a call of the server's; without a listener that listens, each call is a
	// check.
	class GameplayWatch {
	public:
		struct listener_t {
			// false: nothing is looked at.
			bool ( *m_listens )( void* context ){ };

			void ( *m_input )( void* context, const seen_input_t& input ){ };
			void ( *m_portal )( void* context, const seen_portal_t& portal ){ };
			void ( *m_crouch_fly )( void* context, const seen_crouch_fly_t& crouch_fly ){ };

			// before the event of the timer's stop.
			void ( *m_finish )( void* context, const cm_finish_t& finish, std::int32_t tick ){ };
			void* m_context{ };
		};

		void listen( const listener_t& listener ) noexcept {
			m_listener = listener;
		}

		bool listened( ) const noexcept {
			return m_listener.m_listens && m_listener.m_listens( m_listener.m_context );
		}

		// the listener begins anew, or the level is another: what is there is told once more.
		void look_again( ) noexcept;

		void input( const sdk::CGlobalVars& globals, const sdk::CBaseEntity& entity, const char* name,
		            const sdk::variant_t& value, const sdk::CBaseEntity* activator );

		// a shot placed this portal in the tick that runs; and every portal, once the tick is over.
		void portal_shot( const sdk::CBaseEntity* portal ) noexcept;
		void look_at_portals( const sdk::CGlobalVars& globals );

		// beam: the player's funnel, null when it can't be read. true on the tick a crouch fly starts, also without a
		// listener.
		bool sample_crouch_fly( std::int32_t number, const sdk::tractor_beam_t* beam, std::int32_t tick );

		void finished( const cm_finish_t& finish, std::int32_t tick );

		// why the portals aren't told, or not all of them; null while they are.
		const char* portals_problem( ) const noexcept {
			return m_portals_problem;
		}

	private:
		// far more than a level has: two for each player, and the map's own.
		static constexpr std::size_t max_portals{ 32 };

		// portals made by a map are found this often at the latest.
		static constexpr std::int32_t search_ticks{ 60 };

		struct portal_t {
			const sdk::CBaseEntity* m_entity{ };  // null: free
			PortalTracker           m_tracker;
			seen_portal_t           m_seen{ };
		};

		void find_portals( const sdk::CGlobalVars& globals );
		void look_at( const sdk::CGlobalVars& globals, portal_t& portal );
		bool shot( const sdk::CBaseEntity* portal ) const noexcept;

		listener_t m_listener{ };

		std::array< portal_t, max_portals >          m_portals{ };
		std::array< const sdk::CBaseEntity*, 4 >     m_shots{ };  // this tick's
		std::size_t                                  m_shot_count{ };
		std::int32_t                                 m_next_search{ };
		bool                                         m_search{ true };
		bool                                         m_begins{ true };  // what the next search finds was there before
		const char*                                  m_portals_problem{ };

		struct flight_t {
			CrouchFlyTracker m_tracker;
			crouch_fly_t     m_told{ };
			bool             m_begins{ true };  // nothing of it is told yet
		};

		std::array< flight_t, 2 > m_flights{ };
	};
}
