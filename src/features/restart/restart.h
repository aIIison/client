#pragma once

#include "callback.h"
#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "game_state.h"
#include "timer/timer.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// restart (task 3.3): p2sr_restart, which the Restart bind on the Controls
// page runs (#424), restarts the challenge mode chamber the way the game's
// own Restart does (restart_level, or mp_restart_level for a coop host;
// docs/re/restart.md), so the attempt ends as a normal reset. In practice
// mode it restarts any level the same way, challenge mode or not (#832).
// Out of challenge mode in run mode it resets the fullgame category's run
// (#400): the run ends
// as a reset and the category starts again as the Fullgame screen's Play
// starts it (a run save loads, or the first map starts; a coop host resets
// both players' progress first, #399). Auto-restart (row auto_restart)
// restarts the chamber once the attempt falls further behind PB pace than a
// margin; it never resets a fullgame run.
namespace p2sr::restart {
	inline constexpr const char* margin_setting{ "auto_restart_margin" };
	inline constexpr float       default_margin_seconds{ 0.5f };

	// ---- the decision -----------------------------------------------------------

	// whether an attempt is further behind its PB than margin_ticks: its
	// running time passed the PB's time plus the margin, or one of its
	// splits came more than the margin after the PB's split of the same
	// name. never without a PB (pb_ticks is no_time).
	bool behind_pace( std::int32_t ticks, std::int32_t pb_ticks, const timer::live_split_t* splits, std::size_t split_count, std::int32_t margin_ticks ) noexcept;

	// a margin in seconds as whole ticks (rounded to nearest), never negative.
	std::int32_t margin_ticks( float seconds, float interval_per_tick ) noexcept;

	// what the Restart key does in this state (#400).
	enum class reset_kind_t : std::uint8_t {
		chamber,      // restart the chamber (or in practice the level): m_target is the command
		load_save,    // end the fullgame run as a reset, load the run save m_target
		start_map,    // end it, start the category's first map m_target
		coop_map,     // a coop host: end it, reset both players' progress, start m_target for both
		unavailable,  // nothing: m_why says why
	};

	struct reset_plan_t {
		reset_kind_t m_kind;
		const char*  m_target;  // the command, save or map; null when unavailable
		const char*  m_why;     // why nothing happens; null otherwise
	};

	// in a challenge mode chamber, or in practice in any map, the level
	// restarts (a coop guest's doesn't: the host restarts both); anywhere
	// else the fullgame
	// category's run starts again from its start (start_plan), a coop
	// category's only by the host of a coop game, and a Solo Co-op one not
	// yet (#401). Without a fullgame timer (null category) only chambers
	// restart.
	reset_plan_t plan_reset( const game_state_t& state, const fullgame::category_t* category, const fullgame::start_choice_t* choice, bool practice = false ) noexcept;

	// ---- the feature --------------------------------------------------------------

	// how a fullgame run starts again, as the Fullgame screen's Play does
	// it (#400); the client's own, kept out of the run mode (a reset in
	// practice stays in practice).
	struct reset_actions_t {
		bool ( *m_load )( void* context, const char* save );  // false when the save isn't there
		bool ( *m_start )( void* context, const char* map );
		void* m_context;
	};

	struct restart_sources_t {
		Events*             m_events;
		Config*             m_config;
		const timer::Timer* m_timer;
		const game_state_t* m_state;
		run_command_fn_t    m_run;
		void*               m_run_context;
		print_fn_t          m_print;  // null prints nothing
		void*               m_print_context;
		// the fullgame reset (#400); with a null timer only chambers restart.
		fullgame::Timer* m_fullgame{ };
		reset_actions_t  m_reset{ };
		// the run mode: in practice any level restarts (#832); null is run mode.
		run_mode_t ( *m_mode )( void* context ){ };
		void* m_mode_context{ };
	};

	class Restart {
	public:
		Restart( ) = default;
		~Restart( );
		Restart( const Restart& )            = delete;
		Restart& operator=( const Restart& ) = delete;

		// adds auto_restart_margin and listens to the events. false when any of that failed.
		bool install( const restart_sources_t& sources );
		void remove( );

		// the auto_restart row: off costs nothing per frame.
		void set_auto( bool enabled ) noexcept {
			m_auto.store( enabled, std::memory_order_relaxed );
		}

		// p2sr_restart, the Restart key: restart the chamber, or the
		// fullgame run out of challenge mode (plan_reset). false, with one
		// line saying why, when it can't.
		bool request( );

		// what request( ) would do now; the pause menu names its entry by it.
		reset_plan_t plan( ) const noexcept;

		std::uint32_t auto_restarts( ) const noexcept {
			return m_auto_restarts;
		}

	private:
		static void on_start( void* context, const cm_timer_start_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );

		void say_once( const char* why );
		void arm( );
		bool restart_chamber( const char* command );
		bool reset_run( const reset_plan_t& plan );

		restart_sources_t m_sources{ };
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
