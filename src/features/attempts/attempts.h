#pragma once

#include "events.h"
#include "store.h"
#include "timer/timer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// the numbers behind the attempt displays: the history graph of a chamber's
// last finished attempts (the CM browser's detail panel), and this session's
// attempt stats per chamber and for the whole session (the HUD's attempt
// element and the CM browser). No UI. Every algorithm is a free function
// below so the tests check it directly; SessionStats only feeds them from
// the timer's attempts. Everything runs on the game thread, nothing
// allocates after install and nothing runs per frame.
namespace p2sr::attempts {
	// ---- the history graph ------------------------------------------------------

	// the CM browser shows the last 16 finished attempts.
	inline constexpr std::size_t max_graph_bars{ 16 };

	// one bar: a finished run-mode attempt.
	struct graph_bar_t {
		std::int32_t m_ticks;
		float        m_height;  // 0 at the PB, 1 at the slowest bar shown
		bool         m_pb;      // this bar is the PB: the oldest shown with the PB's time
	};

	struct history_graph_t {
		std::array< graph_bar_t, max_graph_bars > m_bars{ };  // oldest first
		std::size_t                               m_count{ };
		std::int32_t                              m_median_ticks{ no_time };  // of the bars shown
	};

	// the median of up to max_store_history times, rounded to the nearest
	// tick (an even count averages the middle two, halves round up). no_time
	// without times or with more than max_store_history.
	std::int32_t median_ticks( const std::int32_t* ticks, std::size_t count ) noexcept;

	// the graph of finished times, oldest first; the newest max_graph_bars
	// are shown. heights run from the PB (or the fastest bar shown, when
	// there is no PB or it is slower) to the slowest bar shown; when they are
	// all the same every height is 0. false, with an empty graph, without times.
	bool build_graph( const std::int32_t* ticks, std::size_t count, std::int32_t pb_ticks, history_graph_t& graph ) noexcept;

	// a chamber's graph from the store's cache: its history and its PB. call
	// it when the store's revision changes, never per frame.
	bool chamber_graph( const Store& store, const char* map, const char* category, history_graph_t& graph );

	// ---- session stats ----------------------------------------------------------

	// where a reset attempt ended: the index of the split it was heading for,
	// so 0 is the first segment and max_store_splits is after the last split.
	inline constexpr std::size_t reset_segment_count{ max_store_splits + 1 };

	// finished times kept per chamber for the session median; the mean and
	// the best cover every finished attempt.
	inline constexpr std::size_t max_session_times{ max_store_history };

	// what is counted for the whole session and for each chamber.
	struct attempt_counts_t {
		std::uint32_t                                    m_attempts{ };  // every attempt, finished or reset
		std::uint32_t                                    m_finished{ };
		std::array< std::uint32_t, reset_segment_count > m_resets{ };  // reset attempts by the segment they ended in
	};

	// one chamber this session, with its finished times. times of different
	// chambers don't compare, so the whole session has counts only.
	struct chamber_session_t {
		attempt_counts_t                              m_counts{ };
		std::int32_t                                  m_best_ticks{ no_time };
		std::int64_t                                  m_total_ticks{ };  // every finished time, for the mean
		std::uint32_t                                 m_timed{ };        // finished times counted in the total
		std::array< std::int32_t, max_session_times > m_recent{ };       // the newest finished times, a ring
	};

	// one ended attempt. segment is the number of splits it reached; past
	// the last segment it counts in the last.
	void count_attempt( attempt_counts_t& counts, attempt_result_t result, std::size_t segment ) noexcept;

	// the same for a chamber, with the final time of a finished attempt.
	void count_attempt( chamber_session_t& chamber, attempt_result_t result, std::int32_t ticks, std::size_t segment ) noexcept;

	// finished attempts in whole percent, rounded down so 100 means every
	// one; 0 without attempts.
	std::uint32_t finish_rate( const attempt_counts_t& counts ) noexcept;

	// the mean of every finished time, rounded to the nearest tick, and the
	// median of the newest max_session_times. no_time without one.
	std::int32_t mean_ticks( const chamber_session_t& chamber ) noexcept;
	std::int32_t median_ticks( const chamber_session_t& chamber ) noexcept;

	// what SessionStats watches; install takes it.
	struct session_sources_t {
		Events*             m_events;
		const timer::Timer* m_timer;
	};

	// this session's attempts, counted as the timer ends them: the same
	// attempts the timer records in the store, run and practice apart.
	// install it before the timer: its listeners then run first and still
	// see the attempt that is ending, with the splits it reached.
	class SessionStats {
	public:
		SessionStats( ) = default;
		~SessionStats( );
		SessionStats( const SessionStats& )            = delete;
		SessionStats& operator=( const SessionStats& ) = delete;

		// makes the table of every challenge mode chamber and listens to the
		// events; false without events or a timer, or when a listener couldn't
		// be added.
		bool install( const session_sources_t& sources );
		void remove( );

		// a map outside the challenge mode list has no chamber stats; its
		// attempts count for the whole session only. null for such a map.
		const chamber_session_t* chamber( const char* map, bool practice ) const noexcept;

		const attempt_counts_t& session( bool practice ) const noexcept {
			return m_session[ practice ? 1 : 0 ];
		}

		// bumped with every counted attempt, so a screen refreshes only then.
		std::uint32_t revision( ) const noexcept {
			return m_revision;
		}

	private:
		static void on_start( void* context, const cm_timer_start_event_t& event );
		static void on_stop( void* context, const cm_timer_stop_event_t& event );
		static void on_restart( void* context, const restart_event_t& event );
		static void on_level_end( void* context, const level_end_event_t& event );
		static void on_mode_changed( void* context, const mode_changed_event_t& event );

		// the timer's running attempt ends now, before the timer handles it.
		void end( attempt_result_t result, std::int32_t ticks );

		// the map's entry in m_chambers; m_chambers.size( ) for none.
		std::size_t chamber_index( const char* map, bool practice ) const noexcept;

		bool running( ) const noexcept {
			return m_sources.m_timer && m_sources.m_timer->state( ) == timer::timer_state_t::running;
		}

		session_sources_t                 m_sources{ };
		std::vector< chamber_session_t >  m_chambers;  // run then practice for each of cm_maps, made by install
		std::array< attempt_counts_t, 2 > m_session{ };
		std::uint32_t                     m_revision{ };
		bool                              m_practice{ };       // the running attempt touched practice mode
		bool                              m_practice_mode{ };  // the mode right now is practice
	};
}
