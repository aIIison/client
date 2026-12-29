#pragma once

#include "game_state.h"
#include "outcomes.h"
#include "partner_body.h"
#include "partner_relations.h"
#include "presses.h"
#include "recovery.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

// the numbers and states of a replay's clock (partner_clock.cpp) and of its waiting shots (shots.cpp).
namespace p2sr::recorded_partner {
	// -- the partner's clock --

	// standing at a link, the partner looks at the player when they are this near, in units, turning at most
	// idle_turn degrees a tick; once it goes on its view eases back to the run's over idle_ease ticks.
	inline constexpr float        idle_watch_reach{ 512.0f };
	inline constexpr float        idle_turn{ 1.5f };
	inline constexpr std::int32_t idle_ease{ 15 };

	// a laser thinks every portal_laser_normal_update, 0.05 s: 3 ticks (docs/re/lasers.md). on the run's strike
	// its think saw what the run's tick before had done; ours sees the track's tick before its think.
	inline constexpr std::int64_t laser_think_ticks{ 3 };

	// so in the phase_lead ticks before a strike on what the run held, a track whose tick before the strike
	// won't play just before our laser's think plays at phase_rate until it does: at most 6 ticks to come
	// 2 ticks later.
	inline constexpr std::int32_t phase_lead{ 60 };
	inline constexpr double       phase_rate{ 2.0 / 3.0 };

	// how many server ticks back the track's position is kept (command_for).
	inline constexpr std::size_t track_history{ 16 };

	// what a tick of following did, for the owner to say.
	enum class follow_t : std::uint8_t {
		none,
		ended,   // the run's last command is past, once
		failed,  // it can't be placed in this game: it stopped (fail closed)
	};

	// a start's tick while the run's isn't there yet: its timer's start sets it.
	inline constexpr std::int32_t starts_later{ ( std::numeric_limits< std::int32_t >::max )( ) };

	// where the track is beside its path at a tick, for the placements: written as the track comes to the
	// tick and by each walking step.
	struct aside_at_t {
		std::int32_t m_tick;
		vector_t     m_off;
		vector_t     m_move;  // in its last tick; 0 through a portal
	};

	// where its clock and its way stood before a tick's steps.
	struct step_start_t {
		double        m_into;
		aside_state_t m_aside;
	};

	// how far the game's ticks had the player from its run, and at which tick the most.
	struct off_run_t {
		double        m_total{ };
		std::uint32_t m_ticks{ };
		std::uint32_t m_trips{ };  // portal trips the game made it since its placement
		float         m_most{ };
		std::int32_t  m_at{ };
	};

	// one link of the track in our game, per server tick.
	struct link_state_t {
		std::int32_t m_since{ -1 };  // when its live check first passed (an event's tick); -1 not passing
		bool         m_free{ };      // kept once it is
		std::int32_t m_blocked{ };   // the server ticks the partner stood at it
	};

	// what a link's live check found of our game (Replay::look_up).
	struct link_live_t {
		watched_t m_entity{ };      // the gate's entity, a mover's with its rest
		bool      m_unreadable{ };  // an entity or field this game hasn't: it is never waited for
	};

	// a test's hold (Replay::hold): the track stands at m_tick until it has
	// been blocked there m_ticks server ticks.
	struct test_hold_t {
		std::int32_t m_tick;
		std::int32_t m_ticks;
		link_state_t m_state;
		bool         m_once{ };  // gone at the next level start
	};

	// the clock, the links' and the ties' states as a savestate saw them, why the partner was off its track (none:
	// on it) and what its damage was before the run: a load puts them back.
	struct clock_save_t {
		bool                        m_kept{ };  // false: nothing saved
		std::int32_t                m_start_tick{ -1 };
		std::int32_t                m_track_tick{ -1 };
		double                      m_into{ };
		double                      m_rate{ 1.0 };
		std::int32_t                m_waited{ };
		bool                        m_ended{ };
		body_reason_t               m_fell{ body_reason_t::none };
		vector_t                    m_off{ };  // how far beside its path it was (partner_aside.h)
		std::uint8_t                m_damage{ };
		std::vector< link_state_t > m_links;
		std::vector< link_state_t > m_holds;
		std::vector< tie_state_t >  m_ties;

		// where it plays a second time, and what was done by then, kept only while it may go back
		// (Replay::set_recovers): its outcomes, presses and portals, the carries done and the drops left alone.
		recovery_t                       m_recovery;
		bool                             m_unseen{ };  // it was faded out, or not yet in again
		std::vector< partner_outcome_t > m_outcomes;
		std::vector< press_pair_t >      m_pairs;
		std::vector< button_rest_t >     m_buttons;
		own_portal_t                     m_own_portals[ 2 ]{ };
		std::vector< bool >              m_carried;
		std::vector< bool >              m_left;
	};

	// -- a shot that waits for the other player --

	// a shot of the player's own moves a portal of its pair; with the other player going into that pair it
	// waits at most this many ticks (Replay::shot_until), within outcome_late, so it still counts as the run's.
	// ours can come a tick or two off the run's order (Doors' orange portal 2 at 564).
	inline constexpr std::int32_t shot_wait_most{ 4 };

	// the other player is going into a portal when their middle closes on it from no further than
	// shot_wait_reach, fast enough to be within portal_mouth (half a portal's height) in shot_wait_most ticks.
	// moving away, they are coming out of it.
	inline constexpr float shot_wait_reach{ 128.0f };
	inline constexpr float portal_mouth{ 56.0f };
	bool                   going_into( const player_state_t& other, const vector_t& portal ) noexcept;

	// how long before its press can be seen a shot is fired, in ticks
	// (press_act).
	inline constexpr std::int32_t shot_span{ 4 };

	// how far a shot's view may be off the line from its eye to where it lands, in degrees:
	// further off it went through a portal.
	inline constexpr float straight_shot{ 10.0f };
}
