#pragma once

#include "config.h"
#include "events.h"
#include "game_state.h"
#include "hotkeys/hotkeys.h"
#include "timer/timer.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// restart (task 3.3): the restart key and p2sr_restart restart the challenge
// mode chamber the way the game's own Restart does (restart_level, or
// mp_restart_level for a coop host; docs/re/restart.md), so the attempt ends
// as a normal reset. Auto-restart (row auto_restart) does the same once the
// attempt falls further behind PB pace than a margin.
namespace p2sr::restart {
	inline constexpr const char*  restart_key_setting{ "restart_key" };
	inline constexpr const char*  margin_setting{ "auto_restart_margin" };
	inline constexpr std::int32_t default_restart_key{ 28 };  // the engine's code for R
	inline constexpr float        default_margin_seconds{ 0.5f };

	// ---- the decision -----------------------------------------------------------

	// whether an attempt is further behind its PB than margin_ticks: its
	// running time passed the PB's time plus the margin, or one of its
	// splits came more than the margin after the PB's split of the same
	// name. never without a PB (pb_ticks is no_time).
	bool behind_pace( std::int32_t ticks, std::int32_t pb_ticks, const timer::live_split_t* splits, std::size_t split_count, std::int32_t margin_ticks ) noexcept;

	// a margin in seconds as whole ticks (rounded to nearest), never negative.
	std::int32_t margin_ticks( float seconds, float interval_per_tick ) noexcept;

	// ---- the feature --------------------------------------------------------------

	// runs one console command through the engine bridge; false when it couldn't.
	using run_fn_t = bool ( * )( void* context, const char* command );

	// prints one console line (console_print_line in the game).
	using print_fn_t = void ( * )( void* context, const char* line );

	struct restart_sources_t {
		Events*             m_events;
		Config*             m_config;
		const timer::Timer* m_timer;
		hotkeys::Hotkeys*   m_hotkeys;  // null: no key
		const game_state_t* m_state;
		run_fn_t            m_run;
		void*               m_run_context;
		print_fn_t          m_print;  // null prints nothing
		void*               m_print_context;
	};

	class Restart {
	public:
		Restart( ) = default;
		~Restart( );
		Restart( const Restart& )            = delete;
		Restart& operator=( const Restart& ) = delete;

		// adds restart_key and auto_restart_margin, binds the key and listens
		// to the events. false when any of that failed.
		bool install( const restart_sources_t& sources );
		void remove( );

		// the auto_restart row: off costs nothing per frame.
		void set_auto( bool enabled ) noexcept {
			m_auto.store( enabled, std::memory_order_relaxed );
		}

		// the key and p2sr_restart: restart the chamber now. false, with one
		// line saying why, outside challenge mode or on a coop guest.
		bool request( );

		std::uint32_t auto_restarts( ) const noexcept {
			return m_auto_restarts;
		}

	private:
		static void on_start( void* context, const cm_timer_start_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_key( void* context );

		void say_once( const char* why );
		void arm( );

		restart_sources_t m_sources{ };
		setting_id_t      m_key_setting{ invalid_setting };
		setting_id_t      m_margin_setting{ invalid_setting };
		bool              m_installed{ };
		std::atomic_bool  m_auto{ };
		const char*       m_said{ };  // the last reason printed, so it's printed once

		// auto-restart for the running attempt.
		bool          m_armed{ };        // an attempt with a PB runs and hasn't been restarted yet
		std::int32_t  m_deadline{ };     // PB plus the margin, in ticks
		std::int32_t  m_margin{ };       // the margin in ticks
		std::size_t   m_seen_splits{ };  // splits already checked
		std::uint32_t m_auto_restarts{ };
	};
}
