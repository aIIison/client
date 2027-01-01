#pragma once

#include "callback.h"
#include "config.h"
#include "coop/coop_link.h"
#include "coop/progress_reset.h"
#include "events.h"
#include "feature.h"
#include "fullgame/fullgame.h"
#include "game_state.h"
#include "run/timer.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// restart: p2sr_restart, which the Restart bind runs, and auto-restart, once the attempt falls further behind the PB
// than a margin. a chamber, a workshop map, or in practice any level, restarts as the game's own Restart does
// (docs/re/restart.md); else the fullgame run ends as a reset and starts again. a guest's restart is the host's.
namespace p2sr::restart {
	inline constexpr const char* margin_setting{ "auto_restart_margin" };
	inline constexpr float       default_margin_seconds{ 0.5f };

	// -- the decision --

	// whether an attempt is further behind its PB than margin_ticks: its running time passed the PB's time plus the
	// margin, or one of its splits came more than the margin after the PB's split of the same name. never without a PB
	// (pb_ticks is no_time).
	bool behind_pace( std::int32_t ticks, std::int32_t pb_ticks, const timer::live_split_t* splits,
	                  std::size_t split_count, std::int32_t margin_ticks ) noexcept;

	// a margin in seconds as whole ticks (rounded to nearest), never negative.
	std::int32_t margin_ticks( float seconds, float interval_per_tick ) noexcept;

	// what the Restart key does in this state.
	enum class reset_kind_t : std::uint8_t {
		chamber,      // restart the chamber or the level: m_target is the command
		load_save,    // end the fullgame run as a reset, load the run save m_target
		start_map,    // end it, start the category's first map m_target
		coop_map,     // a coop host: end it, reset both players' progress, start m_target for both
		unavailable,  // nothing: m_why says why
		// a coop guest, whose restart is the host's:
		// the host's server restarts the level for both: m_target is the command it takes from either player.
		host_level,
		host_run,  // the host's client resets the run for both, asked over the coop link (a stock host can't be)
	};

	// how long a guest waits for its restart to show before it says the
	// host didn't: the level ending, or the host's answer.
	inline constexpr float host_answer_seconds{ 1.5f };

	struct reset_plan_t {
		reset_kind_t m_kind;
		const char*  m_target;  // the command, save or map; null when unavailable
		const char*  m_why;     // why nothing happens; null otherwise
	};

	// the game's own restart of a level, for the player who runs its server (docs/re/restart.md).
	const char* level_command( const game_state_t& state ) noexcept;

	// in a challenge mode chamber, a workshop map played alone, or in practice in any map, the level restarts;
	// anywhere else the fullgame category's run starts again (start_plan), a coop one by the host. an online host with
	// another category restarts the level. without a fullgame timer (null category) only levels restart.
	reset_plan_t plan_reset( const game_state_t& state, const fullgame::category_t* category,
	                         const fullgame::start_choice_t* choice, bool practice = false ) noexcept;

	// the level alone restarts, for both players in coop: by this game's server, or a guest's by the host's.
	reset_plan_t plan_level( const game_state_t& state ) noexcept;

	// whether it starts the fullgame run again; anything else leaves the run alone.
	bool resets_run( reset_kind_t kind ) noexcept;

	// -- the feature --

	// how a fullgame run starts again, as the Fullgame screen's Play does
	// it; the client's own, kept out of the run mode (a reset in
	// practice stays in practice).
	struct reset_actions_t {
		bool ( *m_load )( void* context, const char* save );  // false when the save isn't there
		bool ( *m_start )( void* context, const char* map );
		void* m_context;

		// a coop run's progress reset on the host's server, as the coop
		// lobby's; without m_command a coop run doesn't restart.
		coop_lobby::reset_calls_t m_coop{ };

		// how that reset is seen to arrive: the course starts once it has.
		coop_lobby::reset_wait_calls_t m_coop_wait{ };
		coop_partner_t ( *m_partner )( void* context ){ };  // null: no partner to wait for

		// who that is, to tell them from the next one (lobby_state_t::m_partner_id). may be null.
		std::uint64_t ( *m_partner_id )( void* context ){ };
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

		// the fullgame reset; with a null timer only levels restart.
		fullgame::Timer* m_fullgame{ };
		reset_actions_t  m_reset{ };

		// the run mode: in practice any level restarts; null is run mode.
		run_mode_t ( *m_mode )( void* context ){ };
		void* m_mode_context{ };

		// a coop guest's run reset: asks the host's client over the
		// coop link; false when the host doesn't run P2SR Client or the
		// request couldn't go out. null: the guest can't ask.
		bool ( *m_ask_host )( void* context ){ };
		void* m_ask_context{ };

		// a takeover played this attempt's start, so its time says nothing: it never restarts by itself.
		// null: none does.
		bool ( *m_taken_over )( void* context ){ };
		void* m_taken_over_context{ };

		// a short message for the player (a guest's restart the host didn't
		// make, where Reload level works); null prints it only.
		void ( *m_toast )( void* context, const char* text ){ };
		void* m_toast_context{ };

		// an instant restart (instant_restart.h): false when the level has to load. null: it always does.
		bool ( *m_instant )( void* context ){ };
		void* m_instant_context{ };
	};

	// what asks for a new attempt or run.
	enum class restart_t : std::uint8_t {
		quick,              // the Restart key's and the run-finished panel's: instant where it can be
		reload,             // the Reload level key's: the level loads
		resume_and_reload,  // the pause menu's and a workshop map's panel's: the same, once the game runs
	};

	// the row switches auto-restart only: p2sr_restart always works, as a game bind runs it.
	class Restart : public Feature< Restart > {
	public:
		Restart( );
		~Restart( ) override;

		void install( ) override;
		void remove( ) override;
		void first_frame( ) override;  // p2sr_restart
		void report( Report& report ) const override;

		// adds auto_restart_margin and listens to the events. false when any of that failed.
		bool install( const restart_sources_t& sources );

		// off costs nothing per frame.
		void set_enabled( bool enabled ) noexcept override {
			m_auto.store( enabled, std::memory_order_relaxed );
		}

		// a new attempt or run, which the pre-run check may hold first.
		bool request_checked( restart_t how = restart_t::quick );

		// p2sr_restart, the Restart key: as request( ), but a level goes back to its start without a load where it can.
		bool request_quick( );

		// load the chamber again, or the fullgame run out of challenge mode
		// (plan_reset). false, with one line saying why, when it can't.
		bool request( );

		// p2sr_restart full, the Reload level key: as request( ), but a fullgame run goes on: a coop one in the level, which
		// restarts for both, any other where it is, and a toast says where the key works.
		bool request_reload( );

		// the coop lobby's progress reset, in the run's first map that just loaded for both: as request( ), but without the
		// second load where the run starts later in the level, and both games confirm their reset before that.
		bool reset_before_start( );

		// what request( ) would do now; the pause menu names its entry by it.
		reset_plan_t plan( ) const noexcept;

		std::uint32_t auto_restarts( ) const noexcept {
			return m_auto_restarts;
		}

		// a coop guest's run reset: the host's answer, from the coop link.
		void host_answered( coop::restart_answer_t answer );

		// a guest's restart still waits to show.
		bool waiting( ) const noexcept {
			return m_waiting;
		}

		// a coop run's progress reset is on its way; the course starts after it.
		bool resetting( ) const noexcept {
			return m_reset_map != nullptr;
		}

	private:
		// what the pre-run check runs once nothing holds the run.
		bool restart_now( const char*, const char* );
		bool reload_now( const char*, const char* );
		bool resume_and_restart( const char*, const char* );

		void on_start( const cm_timer_start_event_t& event );
		void on_frame( const frame_event_t& event );
		void on_level_end( const level_end_event_t& event );
		void on_map_loaded( const map_loaded_event_t& event );

		void say_once( const char* why );
		void arm( );
		bool carry_out( const reset_plan_t& plan );
		bool restart_quickly( );
		bool restart_chamber( const char* command );
		bool reset_run( const reset_plan_t& plan );
		bool start_run( const char* map );

		// a coop run's progress reset on its way to both games: the
		// course starts once it arrived.
		bool reset_coop( const char* map );
		bool partner_loads( ) const;
		bool send_reset( );
		void wait_for_reset( float frame_time );
		bool run_can_start_here( ) const;

		// who the partner is now (lobby_state_t::m_partner_id).
		std::uint64_t partner_now( ) const;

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

		// a guest's restart waiting to show: its kind and the time it waited.
		bool         m_waiting{ };
		reset_kind_t m_wait_kind{ reset_kind_t::host_level };
		float        m_waited{ };

		// a coop run's reset under way: the map that starts after it, else null. the run may start in this level instead.
		const char*           m_reset_map{ };
		bool                  m_start_here{ };
		bool                  m_partner_loads{ };  // it isn't sent before the partner is in the level
		coop_lobby::ResetWait m_reset_wait{ };
		coop_lobby::LastReset m_last_reset;  // for the demos
	};
}
