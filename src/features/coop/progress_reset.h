#pragma once

#include "bridge/coop_logic.h"

#include <array>
#include <cstdint>
#include <iterator>

// the coop progress reset (docs/re/coop.md, "Coop progress reset"), which the rules want before
// every online coop run: the host's server runs the game's own commands for both players, then the run
// starts again for both, or everyone goes back to the menu.
namespace p2sr {
	class Report;
}

namespace p2sr::coop_lobby {

	// the game's own reset, in order: every map incomplete, every taunt locked.
	inline constexpr const char* reset_progress_commands[]{ "mp_mark_all_maps_incomplete", "mp_lock_all_taunts" };

	// the server's global states the game's commands leave: which lines GLaDOS has said, and the DLC
	// course's reveal.
	inline constexpr const char* reset_progress_globals[]{ "glados_spoken_flags0", "glados_spoken_flags1",
	                                                       "glados_spoken_flags2", "glados_spoken_flags3",
	                                                       "have_seen_dlc_tubes_reveal" };

	// how the host's server resets: a console line as the console runs it, and a global state's counter
	// set (null: not known on this build).
	struct reset_calls_t {
		bool ( *m_command )( void* context, const char* line );
		bool ( *m_set_global )( void* context, const char* name, std::int32_t counter );
		void* m_context;
	};

	enum class reset_result_t : std::uint8_t {
		done,
		dialogue_kept,  // progress reset, but the dialogue flags couldn't be cleared
		refused,        // the game refused a command: nothing to count on
	};

	// what became of one of those global states in a reset.
	enum class global_reset_t : std::uint8_t {
		not_tried,
		unavailable,  // nothing here can set it
		failed,       // it couldn't be set
		cleared,
	};

	// this player's coop progress as the game keeps it (every map's MP.complete value,
	// docs/re/coop.md).
	enum class coop_progress_t : std::uint8_t {
		unknown,  // the game's values can't be read
		kept,     // at least one map is complete
		cleared,  // no map is
	};

	// how a reset is seen to arrive; each may be null.
	struct reset_wait_calls_t {
		coop_progress_t ( *m_progress )( void* context );  // this player's, now

		// the coop link: ask a partner on the client to confirm, then read its answer.
		bool ( *m_send )( void* context, std::uint32_t request );
		bool ( *m_confirmed )( void* context, std::uint32_t request );
		void* m_context;
	};

	// the wait after reset_progress: the commands reach the players' games as messages, which a level
	// change right behind them drops. a timeout ends the wait without confirming the reset.
	class ResetWait {
	public:
		// the least it takes without the partner's answer: a few server ticks, so the messages are out even when the
		// progress was clear before.
		static constexpr float send_seconds{ 0.1f };
		// how long the messages get where nothing can tell they arrived, and how long a partner on the
		// client gets to confirm (longer than the 10 s the coop link may take to know it).
		static constexpr float settle_seconds{ 1.0f };
		static constexpr float confirm_seconds{ 12.0f };

		// a new wait, right after reset_progress.
		void begin( ) noexcept;

		// one frame; true once the reset arrived, or its limit passed.
		bool frame( const reset_wait_calls_t& calls, coop_partner_t partner, float frame_time );

		// the local readback is independent of the partner's answer and either timeout.
		coop_progress_t progress( ) const noexcept {
			return m_progress;
		}

		// a partner on the client was asked whether its game has the reset.
		bool asked( ) const noexcept {
			return m_sent;
		}

		// it said so.
		bool confirmed( ) const noexcept {
			return m_confirmed;
		}

		// the request the coop link carries for this wait; 0 before any.
		std::uint32_t request( ) const noexcept {
			return m_request;
		}

	private:
		// the request, how long it has waited, and the partner's part.
		std::uint32_t   m_request{ };
		float           m_elapsed{ };
		bool            m_commands_ran{ };
		bool            m_sent{ };
		bool            m_confirmed{ };
		coop_progress_t m_progress{ coop_progress_t::unknown };
	};

	// what is known of one player's progress this session.
	enum class reset_mark_t : std::uint8_t {
		none,         // not reset since the last run
		reset,        // reset: this game, or a partner that confirmed it
		unconfirmed,  // sent, but no local reading or no answer from the partner
		kept,         // local progress still shows completed maps
	};

	// how a reset showed at the partner's, for the demos.
	enum class partner_reset_t : std::uint8_t {
		none,       // no reset with this partner
		unknown,    // the wait was cut short, or a guest's host doesn't say
		same_game,  // splitscreen: this game's progress is theirs too
		answered,   // their client said its game has this reset
		no_answer,  // their client was asked and didn't say so in time
		not_asked,  // no client to ask: the stock game, or one that isn't linked yet
	};

	// what became of the last reset, for the demo of the level that starts after it: both players' progress and
	// each global state.
	class LastReset {
	public:
		// a new reset with this partner (lobby_state_t::m_partner_id), which has tried nothing yet.
		void begin( std::uint64_t partner ) noexcept;

		// the commands went out, which alone shows nothing.
		void sent( ) noexcept;

		// sets every global state back to 0; false when one stays as it was.
		bool clear_globals( const reset_calls_t& calls );

		// the wait ended: what it saw here and at the partner's.
		void waited( const ResetWait& wait, coop_partner_t partner ) noexcept;

		// this guest's host reset them both; the guest's own progress now reads as this.
		void by_host( coop_progress_t progress, std::uint64_t host ) noexcept;

		// the first level after a reset is the one it was for, and only for the partner who was there. a
		// later one had none of its own.
		void level_loaded( std::uint64_t partner ) noexcept;

		// both players' progress, as values of the state being reported. a coop guest can't rule out a reset its
		// host didn't tell it of.
		void report_progress( Report& report, bool guest ) const;

		// the global states, as the state of this name. a coop guest doesn't see what its host's server did.
		void report_dialogue( Report& report, const char* name, bool guest ) const;

	private:
		std::array< global_reset_t, std::size( reset_progress_globals ) > m_globals{ };
		reset_mark_t                                                      m_own{ reset_mark_t::none };
		partner_reset_t                                                   m_partner{ partner_reset_t::none };
		std::uint64_t                                                     m_partner_id{ };
		bool                                                              m_level_loaded{ };
	};

	// the whole reset on this game's server, the lobby's and Restart's alike: the commands, then every
	// global state back to 0. last has begun, and keeps what became of them.
	reset_result_t reset_progress( const reset_calls_t& calls, LastReset& last );

	enum class reset_phase_t : std::uint8_t {
		idle,
		loading,   // waiting for a coop map this game hosts, with its partner in it
		settling,  // the commands ran: the partner's game gets them, a partner on the client confirms
		leaving,   // back to the main menu, for a session of its own
	};

	// what the pass sees of the game, once per frame.
	struct reset_frame_t {
		bool           m_host_in_map;      // a coop map runs on this game's server and finished loading
		bool           m_partner_present;  // the partner is in it, and done loading
		bool           m_at_menu;          // no map, nothing loading
		coop_partner_t m_partner;
		float          m_frame_time;  // seconds
	};

	// what the lobby says of a campaign run's progress: while a pass runs, or from the two marks. a
	// guest is reset by its host.
	const char* reset_status_text( bool resetting, reset_mark_t you, reset_mark_t partner, bool guest ) noexcept;

	// the notice when a pass ended well; online: the partner is on another computer.
	const char* reset_notice( reset_mark_t partner, bool online ) noexcept;

	// what the pass does to the game.
	struct reset_actions_t {
		bool ( *m_command )( void* context, const char* line );  // a console line, as the console runs it
		bool ( *m_leave_map )( void* context );                  // back to the main menu

		// the Restart key's own reset, which starts the run again for both in this session. false when that key
		// doesn't start this run; may be null.
		bool ( *m_restart_run )( void* context );

		// a server global state's counter set; null keeps the dialogue flags.
		bool ( *m_set_global )( void* context, const char* name, std::int32_t counter );

		// the coop link: ask a partner on the client to confirm, then read its answer. may be null.
		bool ( *m_send )( void* context, std::uint32_t request );
		bool ( *m_confirmed )( void* context, std::uint32_t request );
		void* m_context;

		// this player's progress, read back; null waits a fixed time.
		coop_progress_t ( *m_progress )( void* context ){ };
	};

	// one pass: wait for a coop map this game hosts and restart the run there with its reset, or reset and go back
	// to the menu. it remembers who is reset until the next run. plain logic, fed with frames by the lobby.
	class ProgressReset {
	public:
		// how long the session may take to load, and the menu to come back.
		static constexpr float load_seconds{ 90.0f };
		static constexpr float leave_seconds{ 30.0f };

		void set_actions( const reset_actions_t& actions ) noexcept {
			m_actions = actions;
		}

		// starts a pass with this partner: it runs once this game hosts a coop map with its partner in it. false
		// while one runs or without the actions.
		bool begin( std::uint64_t partner );

		// one frame; true on the frame the pass ended: the run restarts (restarts( )), back at the menu or failed
		// (failure( ) says why).
		bool frame( const reset_frame_t& frame );

		// guest: this player is one, so the server is the host's.
		void report( Report& report, bool guest ) const;

		// a P2SR host reset this guest's progress (the coop link's line), which now reads as progress.
		void reset_by_host( coop_progress_t progress, std::uint64_t host ) noexcept;

		// a run started with this partner: progress isn't reset any more.
		void run_started( std::uint64_t partner ) noexcept;

		// a run is in its next level: the last reset was for one before it.
		void run_goes_on( ) noexcept;

		bool active( ) const noexcept {
			return m_phase != reset_phase_t::idle;
		}

		reset_phase_t phase( ) const noexcept {
			return m_phase;
		}

		reset_mark_t you( ) const noexcept {
			return m_you;
		}

		reset_mark_t partner( ) const noexcept {
			return m_partner;
		}

		// the request the coop link carries for this pass; 0 before any.
		std::uint32_t request( ) const noexcept {
			return m_wait.request( );
		}

		// the last pass ended with the run's restart, which resets both players and says how that went.
		bool restarts( ) const noexcept {
			return m_restarts;
		}

		// why the last pass failed; empty when it didn't.
		const char* failure( ) const noexcept {
			return m_failure;
		}

		// the last pass reset progress but kept the dialogue flags.
		bool dialogue_kept( ) const noexcept {
			return m_dialogue_kept;
		}

	private:
		void run( );
		void clear_marks( ) noexcept;
		void settle( const reset_frame_t& frame );
		void fail( const char* why ) noexcept;

		// the pass, and who is reset.
		reset_actions_t m_actions{ };
		reset_phase_t   m_phase{ reset_phase_t::idle };
		reset_mark_t    m_you{ reset_mark_t::none };
		reset_mark_t    m_partner{ reset_mark_t::none };

		// how it is going.
		ResetWait   m_wait{ };
		float       m_elapsed{ };
		bool        m_dialogue_kept{ };
		bool        m_restarts{ };
		const char* m_failure{ "" };

		// for the demos.
		LastReset m_last;
	};

}
