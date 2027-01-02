#pragma once

#include "feature_table.h"
#include "game_state.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the game events features and mods listen to, and the table that calls their listeners.
namespace p2sr {

	// every game event the engine bridge produces. features and mods listen; only engine/ (and the client, for
	// mode_changed, and the timers, for timer_*) dispatch.
	enum class event_t : std::uint8_t {
		map_loaded,
		level_start,
		level_end,
		cm_timer_start,
		cm_timer_stop,
		player_spawn,
		restart,
		demo_start,
		demo_stop,
		mode_changed,
		frame,
		entity_input,
		portal_placed,
		cm_flags,
		timer_start,
		timer_split,
		timer_reset,
		timer_finish,
		client_shutdown,
		coop_level_resume,
		coop_level_transition,
		crouch_fly,
		server_tick,
		count
	};

	inline constexpr std::size_t event_count{ static_cast< std::size_t >( event_t::count ) };

	inline constexpr const char* event_names[]{
	    "map_loaded",
	    "level_start",
	    "level_end",
	    "cm_timer_start",
	    "cm_timer_stop",
	    "player_spawn",
	    "restart",
	    "demo_start",
	    "demo_stop",
	    "mode_changed",
	    "frame",
	    "entity_input",
	    "portal_placed",
	    "cm_flags",
	    "timer_start",
	    "timer_split",
	    "timer_reset",
	    "timer_finish",
	    "client_shutdown",
	    "coop_level_resume",
	    "coop_level_transition",
	    "crouch_fly",
	    "server_tick",
	};
	static_assert( sizeof( event_names ) / sizeof( event_names[ 0 ] ) == event_count, "every event needs a name" );

	inline const char* event_name( event_t event ) noexcept {
		const auto index = static_cast< std::size_t >( event );
		return index < event_count ? event_names[ index ] : "unknown";
	}

	// payloads are plain data. strings and pointers in them are borrowed: valid only for the duration of the listener
	// call, so copy what you keep. players are numbered 0 for the local player (or splitscreen slot 0) and 1 for the
	// partner (or slot 1).

	// a map finished loading; fires before level_start.
	struct map_loaded_event_t {
		static constexpr event_t type{ event_t::map_loaded };

		const char* m_map;
	};

	// the level is running and the player can move.
	struct level_start_event_t {
		static constexpr event_t type{ event_t::level_start };

		const char*  m_map;
		std::int32_t m_tick;
	};

	// the level ends: map change, disconnect or quit to menu.
	struct level_end_event_t {
		static constexpr event_t type{ event_t::level_end };

		const char*  m_map;
		std::int32_t m_tick;
	};

	// the game's own challenge mode timer started.
	struct cm_timer_start_event_t {
		static constexpr event_t type{ event_t::cm_timer_start };

		std::int32_t m_tick;
	};

	// the game's own challenge mode timer stopped: the chamber was finished, or the attempt ended without finishing.
	struct cm_timer_stop_event_t {
		static constexpr event_t type{ event_t::cm_timer_stop };

		std::int32_t m_tick;
		std::int32_t m_ticks;     // the time the game's timer counted, in ticks
		bool         m_finished;  // true when the chamber was completed
	};

	struct player_spawn_event_t {
		static constexpr event_t type{ event_t::player_spawn };

		std::int32_t m_player;
		std::int32_t m_tick;
	};

	// the level restarted (restart_level, the CM restart, or our instant restart).
	struct restart_event_t {
		static constexpr event_t type{ event_t::restart };

		const char*  m_map;
		std::int32_t m_tick;
	};

	// a demo recording started, ours or another tool's.
	struct demo_start_event_t {
		static constexpr event_t type{ event_t::demo_start };

		const char*  m_name;  // the name given to record, as the game knows it
		std::int32_t m_tick;
	};

	struct demo_stop_event_t {
		static constexpr event_t type{ event_t::demo_stop };

		const char*  m_name;
		std::int32_t m_ticks;  // ticks recorded
	};

	// the player switched between run and practice mode.
	struct mode_changed_event_t {
		static constexpr event_t type{ event_t::mode_changed };

		run_mode_t m_mode;
		run_mode_t m_previous;
	};

	// once per rendered frame on the game thread, after the game state was refreshed. keep listeners cheap: this is the
	// per-frame path.
	struct frame_event_t {
		static constexpr event_t type{ event_t::frame };

		std::uint64_t       m_frame;       // frames since the client started
		float               m_frame_time;  // seconds since the previous frame
		const game_state_t* m_state;       // never null
	};

	// an entity received an input on the server (the I/O system's AcceptInput). what mtriggers' entity rules match on.
	struct entity_input_event_t {
		static constexpr event_t type{ event_t::entity_input };

		const char*  m_target_name;  // the receiving entity's targetname; may be empty
		const char*  m_class_name;   // the receiving entity's class name
		const char*  m_input_name;   // e.g. "Trigger"
		const char*  m_parameter;    // the input's parameter; empty when none
		std::int32_t m_tick;
	};

	// a player placed a portal.
	struct portal_placed_event_t {
		static constexpr event_t type{ event_t::portal_placed };

		std::int32_t m_player;
		std::int32_t m_portal;  // 0 primary (blue or purple), 1 secondary (orange or red)
		vector_t     m_position;
		std::int32_t m_tick;
	};

	// a player touched the challenge mode end flags.
	struct cm_flags_event_t {
		static constexpr event_t type{ event_t::cm_flags };

		std::int32_t m_player;
		std::int32_t m_tick;
	};

	// which of the client's timers a timer event comes from.
	enum class timer_kind_t : std::uint8_t {
		challenge_mode,  // features/run (the CM timer)
		fullgame,        // features/fullgame (the autosplitter)
	};

	// one of the client's timers started a run.
	struct timer_start_event_t {
		static constexpr event_t type{ event_t::timer_start };

		timer_kind_t m_timer;
		const char*  m_map;         // the chamber, or the category's first map
		const char*  m_category;    // the store category: "cm" or "fullgame:<id>"
		std::int32_t m_tick;        // the game tick the run started on
		bool         m_goes_on{ };  // a coop guest is back in the host's run: no new one, but the one it had last
	};

	// the running timer split.
	struct timer_split_event_t {
		static constexpr event_t type{ event_t::timer_split };

		timer_kind_t m_timer;
		const char*  m_name;     // the split's name as stored
		std::int32_t m_index;    // 0 for the run's first split
		std::int32_t m_ticks;    // the run's time at the split
		std::int32_t m_segment;  // this segment's time
		bool         m_trigger;  // a split trigger rule fired it; false for a fullgame map or chapter split
	};

	// the running timer stopped without finishing (restart, level end, a new start, category change).
	struct timer_reset_event_t {
		static constexpr event_t type{ event_t::timer_reset };

		timer_kind_t m_timer;
		std::int32_t m_ticks;  // the time when it was reset
	};

	// the running timer reached the end of its run.
	struct timer_finish_event_t {
		static constexpr event_t type{ event_t::timer_finish };

		timer_kind_t m_timer;
		std::int32_t m_ticks;              // the final time; for CM the game's own count
		float        m_interval_per_tick;  // seconds per tick for this run
		double       m_seconds;            // m_ticks * m_interval_per_tick
	};

	// the game quits: the client's Shutdown is about to run, and the engine bridge takes its own hooks out right after
	// this. listeners take theirs out now, while the game's modules are still loaded. internal: the mod API doesn't
	// mirror it.
	struct client_shutdown_event_t {
		static constexpr event_t type{ event_t::client_shutdown };
	};

	// coop level timing: in a coop session out of challenge mode, the first time in a level that
	// ss_force_primary_fullscreen goes to 0 after stop_transition_videos_fadeout ran. where the rules start timing a
	// coop level.
	struct coop_level_resume_event_t {
		static constexpr event_t type{ event_t::coop_level_resume };

		const char*  m_map;
		std::int32_t m_tick;
	};

	// in a coop session out of challenge mode, playvideo_end_level_transition ran: the end-of-level transition video
	// starts. where the rules stop timing a coop level.
	struct coop_level_transition_event_t {
		static constexpr event_t type{ event_t::coop_level_transition };

		const char*  m_map;
		std::int32_t m_tick;
	};

	// a player started to crouch fly: the game still counts them as in a funnel's beam, but they are in none. once when
	// it starts, not every tick.
	struct crouch_fly_event_t {
		static constexpr event_t type{ event_t::crouch_fly };

		std::int32_t m_player;
		std::int32_t m_tick;
	};

	// the server ran a tick: what moves, moved. internal: the mod API doesn't mirror it.
	struct server_tick_event_t {
		static constexpr event_t type{ event_t::server_tick };

		std::int32_t m_tick;
	};

	// typed listeners: plain function pointers plus a void* context, kept in fixed tables so adding, removing and
	// dispatching never allocate. used on the game thread only; a listener may remove itself or others while an event
	// is being dispatched.
	class Events {
	public:
		static constexpr std::size_t max_listeners{ 128 };

		template < typename event_payload_t >
		using listener_fn_t = void ( * )( void* context, const event_payload_t& event );

		// false when the listener is null, already added with this context, or the event's table is full.
		template < typename event_payload_t >
		bool add_listener( listener_fn_t< event_payload_t > listener, void* context ) noexcept {
			return add( event_payload_t::type, reinterpret_cast< raw_fn_t >( listener ), context );
		}

		template < typename event_payload_t >
		void remove_listener( listener_fn_t< event_payload_t > listener, void* context ) noexcept {
			remove( event_payload_t::type, reinterpret_cast< raw_fn_t >( listener ), context );
		}

		// remove every listener registered with this context, for a feature's remove( ).
		void remove_listeners( void* context ) noexcept;

		// call every listener of this event. a new listener takes the first free slot, so the call order is the add
		// order until one is removed.
		template < typename event_payload_t >
		void dispatch( const event_payload_t& event ) const noexcept {
			const auto  index     = static_cast< std::size_t >( event_payload_t::type );
			const auto& listeners = m_listeners[ index ];

			for( std::size_t slot = 0; slot < m_used[ index ]; ++slot ) {
				const listener_t listener = listeners[ slot ];
				if( listener.m_function )
					reinterpret_cast< listener_fn_t< event_payload_t > >( listener.m_function )( listener.m_context,
					                                                                             event );
			}
		}

		// whether the producer can fire this event in the current session; a coop guest of a stock host, for one, can't
		// see server-only events. false until the engine bridge says otherwise.
		bool available( event_t event ) const noexcept;
		void set_available( event_t event, bool available ) noexcept;

		std::size_t listener_count( event_t event ) const noexcept;

	private:
		// a generic function pointer; dispatch casts it back to its real type.
		using raw_fn_t = void ( * )( );

		struct listener_t {
			raw_fn_t m_function;
			void*    m_context;
		};

		bool add( event_t event, raw_fn_t function, void* context ) noexcept;
		void remove( event_t event, raw_fn_t function, void* context ) noexcept;
		void forget_free_slots( std::size_t index ) noexcept;

		std::array< std::array< listener_t, max_listeners >, event_count > m_listeners{ };

		std::array< std::size_t, event_count > m_used{ };  // slots in use, removed ones included
		std::array< bool, event_count >        m_available{ };
	};

}
