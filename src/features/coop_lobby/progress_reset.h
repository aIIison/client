#pragma once

#include "coop_logic.h"

#include <cstdint>

// the coop progress reset (#399, docs/re/coop.md "Coop progress reset"):
// rules.portal2.sr wants coop progress fully reset before every online
// coop run. the game's own commands do it, but only on a running coop
// server, and there for every player connected: the host's server marks
// each map incomplete and sends every player's game the new values, which
// that game keeps in its own Steam stats; the taunts lock the same way.
// a guest's own server isn't running, so only the host resets, and the
// match session keeps the progress it was created with, so the rules'
// "back to the main menu, invite the partner again" follows. the server
// also keeps GLaDOS's dialogue flags and the DLC reveal in global states
// that a changelevel carries over (#1343): the reset clears them too.
//
// ProgressReset runs that pass: once this game hosts a coop map with its
// partner in it, it runs the two commands, asks a partner on the client to
// confirm over the coop link, then leaves to the main menu. it remembers
// who is reset until the next run starts. plain logic: the lobby feeds it
// frames and gives it its actions, so the tests drive it without the game.
// everything on the game thread.
namespace p2sr::coop_lobby {

	// the game's own reset, in order: every map incomplete, every taunt locked.
	inline constexpr const char* reset_progress_commands[]{ "mp_mark_all_maps_incomplete", "mp_lock_all_taunts" };

	// the server's global states the game's commands leave (#1343): which
	// lines GLaDOS has said, and the DLC course's reveal; 0 is never.
	inline constexpr const char* reset_progress_globals[]{ "glados_spoken_flags0", "glados_spoken_flags1", "glados_spoken_flags2", "glados_spoken_flags3", "have_seen_dlc_tubes_reveal" };

	// how the host's server resets: a console line as the console runs it,
	// and a global state's counter set (null: not known on this build).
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

	// the whole reset on this game's server, the lobby's and Restart's
	// alike: the two commands, then every global state back to 0.
	reset_result_t reset_progress( const reset_calls_t& calls );

	enum class reset_phase_t : std::uint8_t {
		idle,
		loading,   // waiting for a coop map this game hosts, with its partner in it
		settling,  // the commands ran: the partner's game gets them, a partner on the client confirms
		leaving,   // back to the main menu, so the next session starts from the reset progress
	};

	// what is known of one player's progress this session.
	enum class reset_mark_t : std::uint8_t {
		none,         // not reset since the last run
		reset,        // reset: this game, or a partner that confirmed it
		unconfirmed,  // the host's server sent it, but the partner's game can't say (no client)
	};

	// what the pass sees of the game, once per frame.
	struct reset_frame_t {
		bool           m_host_in_map;      // a coop map runs on this game's server and finished loading
		bool           m_partner_present;  // the partner's player is in it
		bool           m_at_menu;          // no map, nothing loading
		coop_partner_t m_partner;
		float          m_frame_time;  // seconds
	};

	// what the lobby says of a campaign run's progress: while a pass runs,
	// or from the two marks; a guest is reset by its host.
	const char* reset_status_text( bool resetting, reset_mark_t you, reset_mark_t partner, bool guest ) noexcept;

	// the notice when a pass ended well; online: the partner is on another
	// computer, not a second splitscreen player.
	const char* reset_notice( reset_mark_t partner, bool online ) noexcept;

	struct reset_actions_t {
		bool ( *m_command )( void* context, const char* line );  // a console line, as the console runs it
		bool ( *m_leave_map )( void* context );                  // back to the main menu
		// a server global state's counter set; null keeps the dialogue flags.
		bool ( *m_set_global )( void* context, const char* name, std::int32_t counter );
		// the coop link: ask a partner on the client to confirm, then read its answer. may be null.
		bool ( *m_send )( void* context, std::uint32_t request );
		bool ( *m_confirmed )( void* context, std::uint32_t request );
		void* m_context;
	};

	class ProgressReset {
	public:
		// how long the session may take to load, how long the commands get
		// to reach the partner, and how long a partner on the client gets to
		// confirm (longer than the coop link takes to know it, 10 s).
		static constexpr float load_seconds{ 90.0f };
		static constexpr float settle_seconds{ 1.0f };
		static constexpr float confirm_seconds{ 12.0f };
		static constexpr float leave_seconds{ 30.0f };

		void set_actions( const reset_actions_t& actions ) noexcept {
			m_actions = actions;
		}

		// starts a pass: it runs at the first frame this game hosts a coop
		// map with its partner in it, now or once the map the caller started
		// has loaded. false while a pass runs or without the actions.
		bool begin( );

		// one frame; true on the frame the pass ended, back at the menu or
		// failed (failure( ) says why).
		bool frame( const reset_frame_t& frame );

		// a P2SR host reset this guest's progress (the coop link's line).
		void reset_by_host( ) noexcept;

		// a run started: progress isn't reset any more.
		void clear( ) noexcept;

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
			return m_request;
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
		void settle( const reset_frame_t& frame );
		void fail( const char* why ) noexcept;

		reset_actions_t m_actions{ };
		reset_phase_t   m_phase{ reset_phase_t::idle };
		reset_mark_t    m_you{ reset_mark_t::none };
		reset_mark_t    m_partner{ reset_mark_t::none };
		std::uint32_t   m_request{ };
		float           m_elapsed{ };
		bool            m_sent{ };
		bool            m_dialogue_kept{ };
		const char*     m_failure{ "" };
	};

}
