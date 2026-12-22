#pragma once

#include "callback.h"
#include "config.h"
#include "coop/coop_link.h"
#include "coop_lobby/progress_reset.h"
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
// both players' progress first and waits until it arrived, #399, #1376). Auto-restart (row auto_restart)
// restarts the chamber once the attempt falls further behind PB pace than a
// margin; it never resets a fullgame run. A coop guest's Restart (#993) has
// the host restart for both: a level through the host's server, which takes
// mp_restart_level from either player, a run by asking a P2SR host's client
// over the coop link. A guest is told when the restart didn't show.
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
		// a coop guest (#993), whose restart is the host's:
		host_level,  // the host's server restarts the level for both: m_target is the command it takes from either player
		host_run,    // the host's client resets the run for both, asked over the coop link (a stock host can't be)
	};

	// how long a guest waits for its restart to show before it says the
	// host didn't (#993): the level ending, or the host's answer.
	inline constexpr float host_answer_seconds{ 1.5f };

	struct reset_plan_t {
		reset_kind_t m_kind;
		const char*  m_target;  // the command, save or map; null when unavailable
		const char*  m_why;     // why nothing happens; null otherwise
	};

	// in a challenge mode chamber, or in practice in any map, the level
	// restarts (a coop guest's through the host's server, which restarts
	// both, #993); anywhere else the fullgame category's run starts again
	// from its start (start_plan), a coop category's by the host of a coop
	// game (its guest asks the host, #993), and a Solo Co-op one not yet
	// (#401). Without a fullgame timer (null category) only chambers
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
		// a coop run's progress reset on the host's server, as the coop
		// lobby's (#399, #1343); without m_command a coop run doesn't restart.
		coop_lobby::reset_calls_t m_coop{ };
		// how that reset is seen to arrive: the course starts once it has (#1376).
		coop_lobby::reset_wait_calls_t m_coop_wait{ };
		coop_partner_t ( *m_partner )( void* context ){ };  // null: no partner to wait for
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
		// a coop guest's run reset (#993): asks the host's client over the
		// coop link; false when the host doesn't run P2SR Client or the
		// request couldn't go out. null: the guest can't ask.
		bool ( *m_ask_host )( void* context ){ };
		void* m_ask_context{ };
		// a short message for the player (a guest's restart the host didn't
		// make); null prints it only.
		void ( *m_toast )( void* context, const char* text ){ };
		void* m_toast_context{ };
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

		// a coop guest's run reset (#993): the host's answer, from the coop link.
		void host_answered( coop::restart_answer_t answer );

		// a guest's restart still waits to show (#993).
		bool waiting( ) const noexcept {
			return m_waiting;
		}

		// a coop run's progress reset is on its way; the course starts after it (#1376).
		bool resetting( ) const noexcept {
			return m_reset_map != nullptr;
		}

	private:
		static void on_start( void* context, const cm_timer_start_event_t& event );
		static void on_frame( void* context, const frame_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );

		void say_once( const char* why );
		void arm( );
		bool restart_chamber( const char* command );
		bool reset_run( const reset_plan_t& plan );
		bool start_run( const char* map );

		// a coop run's progress reset on its way to both games (#1376): the
		// course starts once it arrived.
		bool reset_coop( const char* map );
		void wait_for_reset( float frame_time );

		// a guest's restart: sent, then waited for; the toast when it doesn't show.
		bool ask_host( const reset_plan_t& plan );
		void tell( const char* text );
		void wait( float frame_time );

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

		// a guest's restart waiting to show (#993): its kind and the time it waited.
		bool         m_waiting{ };
		reset_kind_t m_wait_kind{ reset_kind_t::host_level };
		float        m_waited{ };

		// a coop run's reset under way: the map that starts after it, else null.
		const char*           m_reset_map{ };
		coop_lobby::ResetWait m_reset_wait{ };
	};
}
